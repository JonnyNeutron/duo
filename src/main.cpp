// Duo stage 2: listen to MeshCore and Meshtastic at once on one SX1262.
//
// One radio hears one setting at a time, so the radio lives on MeshCore (US,
// 910.525 MHz, SF7 BW62.5, which sends a long preamble) and every 33 ms or so
// steps over to Meshtastic LongFast (906.875 MHz, SF11 BW250) for a two symbol
// channel activity check. Meshtastic's preamble is 131 ms long, so a check
// that often cannot miss it. A hit stays on Meshtastic until the frame is in;
// a miss goes straight back to MeshCore. A frame that is mid-air on MeshCore
// is never interrupted: the glance waits until the radio says it is idle.
//
// Receive only. Decoders are SquachWatch's (GPLv3), unchanged.
#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <RadioLib.h>
#include "lora_pkt.h"
#include "lora_meshtastic.h"
#include "lora_meshcore.h"

// ---- board --------------------------------------------------------------
static const int PIN_POWERON = 10, PIN_BL = 42, PIN_SD_CS = 39;
static const int PIN_LORA_CS = 9, PIN_LORA_DIO1 = 45, PIN_LORA_BUSY = 13, PIN_LORA_RST = 17;
static const int PIN_BAT = 4, PIN_KBD_SDA = 18, PIN_KBD_SCL = 8;
static const uint8_t KBD_ADDR = 0x55;
static const int TFT_CS = 12, TFT_DC = 11;

#define COL_BLACK 0x0000
#define COL_WHITE 0xFFFF
#define COL_GREEN 0x07E0
#define COL_CYAN  0x07FF
#define COL_AMBER 0xFD20
#define COL_GREY  0x7BEF

SPIClass spiBus(FSPI);
Adafruit_ST7789 tft(&spiBus, TFT_CS, TFT_DC, -1);
SX1262 radio = new Module(PIN_LORA_CS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY, spiBus,
                          SPISettings(8000000, MSBFIRST, SPI_MODE0));
Preferences prefs;

// ---- the two networks -----------------------------------------------------
struct Net { const char* tag; float mhz; float bw; uint8_t sf; uint8_t sync; uint16_t pre; };
static const Net NET_MC = { "MC", 910.525f, 62.5f,  7, 0x12, 32 };
static const Net NET_MT = { "MT", 906.875f, 250.0f, 11, 0x2B, 16 };
static uint32_t g_glanceMs = 33;          // how long MeshCore gets between looks at Meshtastic
static bool     g_glanceOn = true;
static uint32_t g_glanceUsTotal = 0;      // time spent away from MeshCore, for the average
static const uint32_t HOLD_MC_MS = 800;   // longest a MeshCore frame is waited for once its preamble was heard
static const uint32_t HOLD_MT_MS = 2200;  // same for Meshtastic (LongFast frames are long)

static volatile bool dioFlag = false;
static void IRAM_ATTR onDio1() { dioFlag = true; }

static const Net* g_cur = nullptr;
static bool tune(const Net& n) {
    radio.standby();
    if (radio.setFrequency(n.mhz, true) != RADIOLIB_ERR_NONE) return false;   // one band, one calibration
    radio.setBandwidth(n.bw);
    radio.setSpreadingFactor(n.sf);
    radio.setCodingRate(5);
    radio.setSyncWord(n.sync);
    radio.setPreambleLength(n.pre);
    radio.setCRC(2);
    g_cur = &n;
    return true;
}
static const uint32_t RX_FLAGS = RADIOLIB_IRQ_RX_DEFAULT_FLAGS | (1UL << RADIOLIB_IRQ_PREAMBLE_DETECTED);
static void listen() {
    dioFlag = false;
    radio.startReceive(RADIOLIB_SX126X_RX_TIMEOUT_INF, RX_FLAGS, RADIOLIB_IRQ_RX_DEFAULT_MASK, 0);
}

// ---- messages ---------------------------------------------------------------
struct Msg {
    bool     mt;
    int16_t  rssi;
    uint32_t ms;
    char     who[14];
    char     text[121];
};
static const int MAXMSG = 24;
static Msg  g_msgs[MAXMSG];
static int  g_nmsg = 0;           // how many are held (newest at index 0)
static bool g_listDirty = true;

static uint32_t g_seen[48]; static int g_seenAt = 0;
static bool firstTime(uint32_t key) {
    for (int i = 0; i < 48; i++) if (g_seen[i] == key) return false;
    g_seen[g_seenAt] = key; g_seenAt = (g_seenAt + 1) % 48;
    return true;
}
static uint32_t fnv(const char* a, const char* b, uint32_t seed) {
    uint32_t h = 2166136261u ^ seed;
    for (const char* p = a; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    h ^= 0x7C; h *= 16777619u;
    for (const char* p = b; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
    return h ? h : 1;
}

// The screen's font is plain ASCII: anything else becomes '?', one per character.
static void asciiCopy(char* dst, size_t cap, const char* src) {
    size_t o = 0;
    for (const uint8_t* p = (const uint8_t*)src; *p && o + 1 < cap; p++) {
        if (*p >= 0x80) { if (*p >= 0xC0) dst[o++] = '?'; continue; }   // skip continuation bytes
        dst[o++] = (*p < 32) ? ' ' : (char)*p;
    }
    dst[o] = 0;
}

static void addMsg(bool mt, const char* who, const char* text, int16_t rssi) {
    memmove(&g_msgs[1], &g_msgs[0], sizeof(Msg) * (MAXMSG - 1));
    Msg& m = g_msgs[0];
    m.mt = mt; m.rssi = rssi; m.ms = millis();
    asciiCopy(m.who, sizeof m.who, who);
    asciiCopy(m.text, sizeof m.text, text);
    if (g_nmsg < MAXMSG) g_nmsg++;
    g_listDirty = true;
}

// Meshtastic names arrive in NodeInfo frames; keep the short ones so a text from
// !a1b2c3d4 reads as the name that node gave itself, once it has said it.
struct NameRow { uint32_t num; char name[5]; };
static NameRow g_names[40]; static int g_nameAt = 0;
static const char* nameFor(uint32_t num) {
    for (int i = 0; i < 40; i++) if (g_names[i].num == num) return g_names[i].name;
    return nullptr;
}
static void learnName(uint32_t num, const char* shortName) {
    if (!shortName[0]) return;
    for (int i = 0; i < 40; i++) if (g_names[i].num == num) { strlcpy(g_names[i].name, shortName, 5); return; }
    g_names[g_nameAt].num = num; strlcpy(g_names[g_nameAt].name, shortName, 5);
    g_nameAt = (g_nameAt + 1) % 40;
}

// ---- counters ---------------------------------------------------------------
static uint32_t cFalse, cMcHeard, cMcRead, cMtHeard, cMtRead, cBad, cGlance, cCad;
static Lora::Packet g_pk;
static Meshtastic::Decoded g_mtd;
static MeshCore::Decoded   g_mcd;

static bool readFrame(const Net& n) {
    const uint32_t irq = radio.getIrqFlags();
    size_t len = radio.getPacketLength(true);
    if (len > sizeof g_pk.data) len = sizeof g_pk.data;
    const int16_t st = radio.readData(g_pk.data, sizeof g_pk.data);
    if (st != RADIOLIB_ERR_NONE || (irq & RADIOLIB_SX126X_IRQ_CRC_ERR) || len == 0) { cBad++; return false; }
    g_pk.len = (uint8_t)len;
    g_pk.rssi = (int16_t)lroundf(radio.getRSSI());
    g_pk.snr4 = (int8_t)lroundf(radio.getSNR() * 4.0f);
    g_pk.freqHz = (uint32_t)(n.mhz * 1e6f); g_pk.bwKhz10 = (uint16_t)(n.bw * 10); g_pk.sf = n.sf; g_pk.sync = n.sync;
    g_pk.flags = Lora::PK_CRC_PRESENT | Lora::PK_CRC_OK; g_pk.cr = 5; g_pk.ms = millis();
    return true;
}

static void handleMc() {
    cMcHeard++;
    if (!MeshCore::decode(g_pk, g_mcd) || !g_mcd.haveGroup) return;
    if (!firstTime(fnv(g_mcd.grp.sender, g_mcd.grp.text, g_mcd.grp.timestamp))) return;
    cMcRead++;
    addMsg(false, g_mcd.grp.sender, g_mcd.grp.text, g_pk.rssi);
}
static void handleMt() {
    cMtHeard++;
    if (!Meshtastic::decode(g_pk, g_mtd) || !g_mtd.haveData) return;
    const uint32_t from = g_mtd.hdr.from;
    if (g_mtd.data.portnum == Meshtastic::PORT_NODEINFO) { learnName(from, g_mtd.user.shortName); return; }
    if (g_mtd.data.portnum != Meshtastic::PORT_TEXT && g_mtd.data.portnum != Meshtastic::PORT_ALERT) return;
    if (!firstTime(from * 2654435761u + g_mtd.hdr.id)) return;
    cMtRead++;
    char who[14];
    const char* nm = nameFor(from);
    if (nm) snprintf(who, sizeof who, "%s", nm);
    else    snprintf(who, sizeof who, "!%08x", (unsigned)from);
    if (g_mtd.hdr.to != Meshtastic::BROADCAST) { /* a direct message to someone else: still heard in the clear? no, sealed */ }
    addMsg(true, who, g_mtd.text, g_pk.rssi);
}

// ---- the scheduler ----------------------------------------------------------
enum Mode : uint8_t { HOME, ON_MT };
static Mode     g_mode = HOME;
static uint32_t g_nextGlance = 0, g_holdUntil = 0, g_preambleAt = 0, g_modeSince = 0;

static void goHome() {
    tune(NET_MC); listen();
    g_mode = HOME; g_preambleAt = 0;
    g_nextGlance = millis() + g_glanceMs;
}

// Two symbols of Meshtastic LongFast. The chip does its own timing; we wait on DIO1.
static bool glanceMt() {
    cGlance++;
    tune(NET_MT);
    ChannelScanConfig_t cfg = {
        .cad = { .symNum = RADIOLIB_SX126X_CAD_ON_2_SYMB, .detPeak = RADIOLIB_SX126X_CAD_PARAM_DEFAULT,
                 .detMin = RADIOLIB_SX126X_CAD_PARAM_DEFAULT, .exitMode = RADIOLIB_SX126X_CAD_PARAM_DEFAULT,
                 .timeout = 0, .irqFlags = RADIOLIB_IRQ_CAD_DEFAULT_FLAGS, .irqMask = RADIOLIB_IRQ_CAD_DEFAULT_MASK } };
    dioFlag = false;
    if (radio.startChannelScan(cfg) != RADIOLIB_ERR_NONE) return false;
    const uint32_t t0 = millis();
    while (!dioFlag && millis() - t0 < 60) delayMicroseconds(200);
    const int16_t r = radio.getChannelScanResult();
    radio.clearIrqFlags(RADIOLIB_IRQ_CAD_DEFAULT_FLAGS);
    return r == RADIOLIB_LORA_DETECTED;
}

static void schedulerTick() {
    const uint32_t now = millis();
    if (dioFlag) {                                  // a frame finished on whatever we are listening to
        dioFlag = false;
        const Net& n = *g_cur;
        if (readFrame(n)) { if (&n == &NET_MC) handleMc(); else handleMt(); }
        goHome();
        return;
    }
    if (g_mode == ON_MT) {
        // A real Meshtastic frame shows a preamble within a few symbols of the check and a
        // valid header within about 230 ms. A check that hit on noise shows neither, so it is
        // let go fast: every millisecond spent here is a millisecond MeshCore is not heard.
        const uint32_t irq = radio.getIrqFlags();
        const bool header = irq & RADIOLIB_SX126X_IRQ_HEADER_VALID;
        const bool preamble = irq & (RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX126X_IRQ_HEADER_VALID);
        const uint32_t el = now - g_modeSince;
        if ((!preamble && el > 80) || (!header && el > 300) || now > g_holdUntil) { cFalse++; goHome(); }
        return;
    }
    // HOME on MeshCore
    const uint32_t irq = radio.getIrqFlags();
    if (irq & (RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX126X_IRQ_HEADER_VALID)) {
        if (!g_preambleAt) g_preambleAt = now;
        const bool header = irq & RADIOLIB_SX126X_IRQ_HEADER_VALID;
        if ((!header && now - g_preambleAt > 140) || now - g_preambleAt > HOLD_MC_MS) {   // noise, or never finished
            radio.clearIrqFlags(0xFFFF); listen(); g_preambleAt = 0; g_nextGlance = now + g_glanceMs;
        }
        return;                                     // never cut into a MeshCore frame
    }
    if (g_glanceOn && now >= g_nextGlance) {
        const uint32_t t0 = micros();
        const bool hit = glanceMt();
        if (!hit) { goHome(); g_glanceUsTotal += micros() - t0; }
        if (hit) {
            cCad++;
            listen();   // the check left the radio tuned to Meshtastic already
            g_mode = ON_MT; g_modeSince = millis(); g_holdUntil = g_modeSince + HOLD_MT_MS;
        }
    }
}

// ---- backlight, keyboard ----------------------------------------------------
static int g_bl = 16;
static void setBacklight(int want) {
    want = constrain(want, 1, 16);
    digitalWrite(PIN_BL, LOW); delay(3);
    g_bl = want;
    noInterrupts();
    digitalWrite(PIN_BL, HIGH); delayMicroseconds(50);
    for (int i = 0; i < 16 - want && want != 16; i++) {
        digitalWrite(PIN_BL, LOW);  delayMicroseconds(8);
        digitalWrite(PIN_BL, HIGH); delayMicroseconds(8);
    }
    interrupts();
}
static void pollKeyboard() {
    static uint32_t at = 0;
    if (millis() - at < 50) return;
    at = millis();
    if (Wire.requestFrom((int)KBD_ADDR, 1) != 1) return;
    const uint8_t k = (uint8_t)Wire.read();
    if (!k) return;
    if (k == '[' || k == ']') {
        setBacklight(g_bl + (k == ']' ? 1 : -1));
        prefs.putUChar("bl", (uint8_t)g_bl);
    } else if (k == 'c') { g_nmsg = 0; g_listDirty = true; }
    else if (k == 'g') { g_glanceOn = !g_glanceOn; if (!g_glanceOn && g_mode == ON_MT) goHome(); }
    else if (k == 'n') {
        static const uint32_t steps[] = { 33, 60, 100, 150 };
        int i = 0; while (i < 3 && steps[i] != g_glanceMs) i++;
        g_glanceMs = steps[(i + 1) % 4];
    }
}

// ---- screen -------------------------------------------------------------------
static void drawStatus() {
    char b[80];
    const uint32_t mv = analogReadMilliVolts(PIN_BAT) * 2;
    tft.fillRect(0, 0, 320, 22, COL_BLACK);
    tft.setTextSize(1);
    tft.setTextColor(COL_CYAN, COL_BLACK);
    snprintf(b, sizeof b, "MC %lu/%lu", (unsigned long)cMcRead, (unsigned long)cMcHeard);
    tft.setCursor(4, 3); tft.print(b);
    tft.setTextColor(COL_GREEN, COL_BLACK);
    snprintf(b, sizeof b, "MT %lu/%lu", (unsigned long)cMtRead, (unsigned long)cMtHeard);
    tft.setCursor(80, 3); tft.print(b);
    tft.setTextColor(COL_WHITE, COL_BLACK);
    snprintf(b, sizeof b, "%u.%02uV", (unsigned)(mv / 1000), (unsigned)((mv % 1000) / 10));
    tft.setCursor(160, 3); tft.print(b);
    snprintf(b, sizeof b, "%lus", (unsigned long)(millis() / 1000));
    tft.setCursor(230, 3); tft.print(b);
    tft.setTextColor(COL_GREY, COL_BLACK);
    snprintf(b, sizeof b, "%s %lums took %luus looks %lu hits %lu miss %lu", g_glanceOn ? "GLANCE" : "NO GLANCE",
             (unsigned long)g_glanceMs, (unsigned long)(cGlance ? g_glanceUsTotal / (cGlance - cCad ? cGlance - cCad : 1) : 0),
             (unsigned long)cGlance, (unsigned long)cCad, (unsigned long)cFalse);
    tft.setCursor(4, 13); tft.print(b);
    tft.drawFastHLine(0, 22, 320, COL_GREY);
}

static void drawList() {
    tft.fillRect(0, 23, 320, 217, COL_BLACK);
    int y = 26;
    const uint32_t now = millis();
    for (int i = 0; i < g_nmsg && y < 226; i++) {
        const Msg& m = g_msgs[i];
        char head[64];
        const uint32_t age = (now - m.ms) / 1000;
        if (age < 90)        snprintf(head, sizeof head, "%s %s  %ddBm  %lus", m.mt ? "MT" : "MC", m.who, m.rssi, (unsigned long)age);
        else if (age < 5400) snprintf(head, sizeof head, "%s %s  %ddBm  %lum", m.mt ? "MT" : "MC", m.who, m.rssi, (unsigned long)(age / 60));
        else                 snprintf(head, sizeof head, "%s %s  %ddBm  %luh", m.mt ? "MT" : "MC", m.who, m.rssi, (unsigned long)(age / 3600));
        tft.setTextSize(1);
        tft.setTextColor(m.mt ? COL_GREEN : COL_CYAN, COL_BLACK);
        tft.setCursor(4, y); tft.print(head);
        y += 9;
        // up to two lines of 52 characters
        char l1[54], l2[54];
        const size_t n = strlen(m.text);
        size_t c1 = n < 52 ? n : 52;
        memcpy(l1, m.text, c1); l1[c1] = 0;
        tft.setTextColor(COL_WHITE, COL_BLACK);
        tft.setCursor(4, y); tft.print(l1); y += 9;
        if (n > 52 && y < 226) {
            size_t c2 = n - 52 < 52 ? n - 52 : 52;
            memcpy(l2, m.text + 52, c2); l2[c2] = 0;
            tft.setCursor(4, y); tft.print(l2); y += 9;
        }
        y += 4;
    }
    if (!g_nmsg) {
        tft.setTextSize(1); tft.setTextColor(COL_GREY, COL_BLACK);
        tft.setCursor(4, 40); tft.print("Listening on MeshCore and Meshtastic. Nothing heard yet.");
        tft.setCursor(4, 54); tft.print("[ dim  ] bright  c clear  g glance on/off  n interval");
    }
}

// ---- setup / loop ---------------------------------------------------------------
void setup() {
    pinMode(PIN_POWERON, OUTPUT); digitalWrite(PIN_POWERON, HIGH);
    pinMode(PIN_SD_CS, OUTPUT);   digitalWrite(PIN_SD_CS, HIGH);
    pinMode(PIN_LORA_CS, OUTPUT); digitalWrite(PIN_LORA_CS, HIGH);
    pinMode(TFT_CS, OUTPUT);      digitalWrite(TFT_CS, HIGH);
    pinMode(38, INPUT_PULLUP);
    pinMode(PIN_BL, OUTPUT);      digitalWrite(PIN_BL, LOW);
    delay(60);
    Serial.begin(115200);
    Serial.setTxTimeoutMs(0);

    spiBus.begin(40, 38, 41, -1);
    tft.init(240, 320);
    tft.setSPISpeed(40000000);
    tft.setRotation(3);
    tft.setTextWrap(false);
    tft.fillScreen(COL_BLACK);
    prefs.begin("duo", false);
    setBacklight(prefs.getUChar("bl", 16));

    Wire.begin(PIN_KBD_SDA, PIN_KBD_SCL);
    analogReadResolution(12);

    int st = radio.begin(NET_MC.mhz, NET_MC.bw, NET_MC.sf, 5, NET_MC.sync, 10, NET_MC.pre, 1.8, false);
    if (st != RADIOLIB_ERR_NONE) {
        tft.setTextSize(2); tft.setTextColor(0xF800, COL_BLACK);
        tft.setCursor(4, 4); tft.printf("Radio failed: %d", st);
        for (;;) delay(1000);
    }
    radio.setDio2AsRfSwitch(true);
    radio.setRxBoostedGainMode(true);
    radio.setCRC(2);
    radio.setDio1Action(onDio1);
    goHome();
    drawStatus(); drawList();
}

void loop() {
    schedulerTick();
    pollKeyboard();
    static uint32_t statusAt = 0, listAt = 0;
    const uint32_t now = millis();
    // Drawing takes the bus for tens of milliseconds, so only when something changed
    // and never in the middle of a frame.
    const bool busy = (g_mode == ON_MT) || g_preambleAt;
    if (!busy) {
        if (g_listDirty || now - listAt > 30000) { drawList(); g_listDirty = false; listAt = now; }
        if (now - statusAt > 1000) { drawStatus(); statusAt = now; }
    }
    delay(1);
}
