// Duo stage 3a: dual MeshCore + Meshtastic receive, a node table with positions,
// the T-Deck's GPS, and three screens: Messages, Nodes, Map. Receive only.
//
// One radio hears one setting at a time, so the radio lives on MeshCore (US,
// 910.525 MHz, SF7 BW62.5, long preamble) and every 33 ms steps over to
// Meshtastic LongFast (906.875 MHz, SF11 BW250) for a two symbol channel
// activity check. A hit stays on Meshtastic until the frame is in or proves
// false; a miss goes straight back. A MeshCore frame already in the air is
// never interrupted. Decoders are SquachWatch's (GPLv3), unchanged.
//
// Trackball: left and right change screen, up and down scroll (Nodes) or zoom
// (Map), click selects. Keys: [ ] backlight, c clear messages, g glance on/off,
// n glance interval, r repeaters only (Map), m all / MeshCore / Meshtastic,
// x retry GPS and trackball after a safe-mode boot.
#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <math.h>
#include <Preferences.h>
#include <esp_system.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <RadioLib.h>
#include "lora_pkt.h"
#include "lora_meshtastic.h"
#include "lora_meshcore.h"
#include "lora_mcdm.h"
#include "lora_dm.h"
#include "duo_state.h"
#include "ui.h"
#ifndef BUILD_EPOCH
#define BUILD_EPOCH 1795638314
#endif

// ---- board --------------------------------------------------------------
static const int PIN_POWERON = 10, PIN_BL = 42, PIN_SD_CS = 39;
static const int PIN_LORA_CS = 9, PIN_LORA_DIO1 = 45, PIN_LORA_BUSY = 13, PIN_LORA_RST = 17;
static const int PIN_BAT = 4, PIN_KBD_SDA = 18, PIN_KBD_SCL = 8;
static const int PIN_GPS_TX = 43, PIN_GPS_RX = 44;       // named from the ESP32's side
static const int PIN_TB_CLICK = 0, PIN_TB_UP = 3, PIN_TB_DOWN = 15, PIN_TB_LEFT = 1, PIN_TB_RIGHT = 2;
static const uint8_t KBD_ADDR = 0x55;
static const int PIN_TOUCH_INT = 16;                         // GT911 touch controller, on the keyboard's I2C bus
static const int TFT_CS = 12, TFT_DC = 11;


SPIClass spiBus(FSPI);
Adafruit_ST7789 tft(&spiBus, TFT_CS, TFT_DC, -1);
SX1262 radio = new Module(PIN_LORA_CS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY, spiBus,
                          SPISettings(8000000, MSBFIRST, SPI_MODE0));
Preferences prefs;

// ---- the two networks -----------------------------------------------------
struct Net { const char* tag; float mhz; float bw; uint8_t sf; uint8_t sync; uint16_t pre; };
static const Net NET_MC = { "MC", 910.525f, 62.5f,  7, 0x12, 32 };
static const Net NET_MT = { "MT", 906.875f, 250.0f, 11, 0x2B, 16 };
static uint32_t g_glanceUsTotal = 0;
static const uint32_t HOLD_MC_MS = 800;
static const uint32_t HOLD_MT_MS = 2200;

static volatile bool dioFlag = false;
static void IRAM_ATTR onDio1() { dioFlag = true; }

static const Net* g_cur = nullptr;
static bool tune(const Net& n) {
    radio.standby();
    if (radio.setFrequency(n.mhz, true) != RADIOLIB_ERR_NONE) return false;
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

// ---- screens and redraw flags -------------------------------------------------

// ---- clock: GPS time when there is a fix, else the build time plus uptime ------------
static uint32_t g_epochAnchor = BUILD_EPOCH, g_epochAnchorMs = 0, g_lastStamp = 0;
static bool     g_epochGps = false;
static int32_t daysFromCivil(int y, int m, int d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (int)doe - 719468;
}

// ---- GPS (own position) -------------------------------------------------------
static char     gpsBuf[110]; static int gpsLen = 0;

static double nmeaCoord(const char* s, char hemi) {
    const double v = atof(s);
    const int deg = (int)(v / 100.0);
    double r = deg + (v - deg * 100.0) / 60.0;
    if (hemi == 'S' || hemi == 'W') r = -r;
    return r;
}
static void gpsLine(char* l) {
    if (l[0] != '$') return;
    g_gpsLines++;
    char* f[10]; int n = 0; f[n++] = l;
    for (char* p = l; *p && n < 10; p++) if (*p == ',') { *p = 0; f[n++] = p + 1; }
    if (strncmp(l + 3, "RMC", 3) == 0) {                      // the time and date, for message stamps
        if (n >= 10 && f[2][0] == 'A' && strlen(f[1]) >= 6 && strlen(f[9]) >= 6) {
            auto d2 = [](const char* p) { return (p[0] - '0') * 10 + (p[1] - '0'); };
            g_epochAnchor = (uint32_t)daysFromCivil(2000 + d2(f[9] + 4), d2(f[9] + 2), d2(f[9])) * 86400UL
                          + d2(f[1]) * 3600UL + d2(f[1] + 2) * 60UL + d2(f[1] + 4);
            g_epochAnchorMs = millis(); g_epochGps = true;
        }
        return;
    }
    if (strncmp(l + 3, "GGA", 3) != 0 || n < 8) return;
    if (f[6][0] > '0' && f[2][0] && f[4][0]) {
        const bool had = g_fix;
        g_lat = nmeaCoord(f[2], f[3][0]); g_lon = nmeaCoord(f[4], f[5][0]);
        g_sats = atoi(f[7]); g_fix = true; g_fixAt = millis();
        if (!had) g_dirty = true;
    }
}
static bool g_gpsOn = false;
static void gpsPoll() {
    if (!g_gpsOn) return;
    static uint32_t checkAt = 0; static int rateIdx = 0;
    while (Serial1.available()) {
        const char c = (char)Serial1.read();
        if (c == '\n' || c == '\r') { if (gpsLen) { gpsBuf[gpsLen] = 0; gpsLine(gpsBuf); gpsLen = 0; } }
        else if (gpsLen < (int)sizeof gpsBuf - 1) gpsBuf[gpsLen++] = c;
        else gpsLen = 0;
    }
    if (g_fix && millis() - g_fixAt > 15000) { g_fix = false; g_dirty = true; }
    // No sentences at all after a few seconds: the module may talk at another speed.
    if (!g_gpsLines && millis() - checkAt > 4000) {
        checkAt = millis();
        static const uint32_t rates[] = { 9600, 38400, 115200 };
        rateIdx = (rateIdx + 1) % 3;
        Serial1.updateBaudRate(rates[rateIdx]);
    }
}

// ---- node table ---------------------------------------------------------------

static Node* nodeFor(bool mt, uint32_t id) {
    int free_ = -1, oldest = 0;
    for (int i = 0; i < MAXNODES; i++) {
        Node& n = g_nodes[i];
        if (n.used && n.mt == mt && n.id == id) return &n;
        if (!n.used && free_ < 0) free_ = i;
        if (n.used && n.lastMs < g_nodes[oldest].lastMs) oldest = i;
    }
    Node& n = g_nodes[free_ >= 0 ? free_ : oldest];
    memset(&n, 0, sizeof n);
    n.used = true; n.mt = mt; n.id = id;
    return &n;
}
static bool validPos(int32_t latE6, int32_t lonE6) {
    if (latE6 == 0 && lonE6 == 0) return false;
    return latE6 >= -90000000 && latE6 <= 90000000 && lonE6 >= -180000000 && lonE6 <= 180000000;
}
static void setPos(Node* n, int32_t latE6, int32_t lonE6) {
    if (!validPos(latE6, lonE6)) return;
    if (!n->hasPos || n->latE6 != latE6 || n->lonE6 != lonE6) g_dirty = true;
    n->hasPos = true; n->latE6 = latE6; n->lonE6 = lonE6; n->posMs = millis();
}
static uint8_t mtRoleToType(uint8_t role) {
    switch (role) { case 2: case 3: case 4: case 11: return NT_REPEATER; case 6: return NT_SENSOR; default: return NT_CHAT; }
}

// Where the map and the distances are measured from: the GPS fix, else the
// average of the nodes that have positions.

// ---- messages ---------------------------------------------------------------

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
static void asciiCopy(char* dst, size_t cap, const char* src) {
    size_t o = 0;
    for (const uint8_t* p = (const uint8_t*)src; *p && o + 1 < cap; p++) {
        if (*p >= 0x80) { if (*p >= 0xC0) dst[o++] = '?'; continue; }
        dst[o++] = (*p < 32) ? ' ' : (char)*p;
    }
    dst[o] = 0;
}
static void addMsg(bool mt, const char* who, const char* text, int16_t rssi, uint8_t kind = 0) {
    memmove(&g_msgs[1], &g_msgs[0], sizeof(Msg) * (MAXMSG - 1));
    Msg& m = g_msgs[0];
    m.mt = mt; m.kind = kind; m.rssi = rssi; m.ms = millis();
    asciiCopy(m.who, sizeof m.who, who);
    asciiCopy(m.text, sizeof m.text, text);
    m.dm = false; m.st = 0; m.id = 0; m.peer = 0; m.tag[0] = 0;
    if (g_nmsg < MAXMSG) g_nmsg++;
    if (kind == 0 && (g_screen != SCR_MSG || g_msgOff > 0)) g_unread++;
    g_dirty = true;
}
static void addDm(bool mt, bool mine, const char* who, const char* text, int16_t rssi, uint32_t peer, uint32_t id, uint8_t st) {
    addMsg(mt, who, text, rssi, mine ? 1 : 0);
    Msg& m = g_msgs[0]; m.dm = true; m.peer = peer; m.id = id; m.st = st;
}
static void setDmState(uint32_t id, uint8_t st) {
    for (int i = 0; i < g_nmsg; i++) if (g_msgs[i].dm && g_msgs[i].id == id && g_msgs[i].kind == 1) { g_msgs[i].st = st; g_dirty = true; }
}

// ---- receive ------------------------------------------------------------------
static const uint8_t TX_HOPS = 3;        // Meshtastic hop limit on what we send
static int      g_mcPub = 0, g_mtLF = 0; // channel indexes: MeshCore Public, Meshtastic LongFast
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
    if (!MeshCore::decode(g_pk, g_mcd)) return;
    Lora::McDm::onFrame(g_mcd, millis());              // contacts from adverts, DMs to us, receipts
    if (g_mcd.haveAdvert) {
        const MeshCore::Advert& a = g_mcd.adv;
        const uint32_t id = ((uint32_t)a.pubkey[0] << 24) | ((uint32_t)a.pubkey[1] << 16) | ((uint32_t)a.pubkey[2] << 8) | a.pubkey[3];
        Node* n = nodeFor(false, id);
        n->type = (a.nodeType >= 1 && a.nodeType <= 4) ? a.nodeType : NT_UNKNOWN;
        if (a.hasName) asciiCopy(n->name, sizeof n->name, a.name);
        if (a.hasLatLon) setPos(n, a.latE6, a.lonE6);
        n->rssi = g_pk.rssi; n->lastMs = millis();
        n->dm = Lora::McDm::hasContact(id);
        g_dirty = true;
        return;
    }
    if (!g_mcd.haveGroup) return;
    if (!firstTime(fnv(g_mcd.grp.sender, g_mcd.grp.text, g_mcd.grp.timestamp))) return;
    cMcRead++;
    addMsg(false, g_mcd.grp.sender, g_mcd.grp.text, g_pk.rssi);
    if (g_mcd.channelIdx != g_mcPub) { const MeshCore::Channel c = MeshCore::channel(g_mcd.channelIdx); asciiCopy(g_msgs[0].tag, sizeof g_msgs[0].tag, c.name); }
}
static void handleMt() {
    cMtHeard++;
    if (!Meshtastic::decode(g_pk, g_mtd)) return;
    Lora::Dm::onFrame(g_mtd, millis(), TX_HOPS);        // keys from NodeInfos, ACKs, DMs to us
    if (!g_mtd.haveData) return;
    const uint32_t from = g_mtd.hdr.from;
    Node* n = nodeFor(true, from);
    n->rssi = g_pk.rssi; n->lastMs = millis();
    n->dm = Lora::Dm::hasKey(from);
    switch (g_mtd.data.portnum) {
        case Meshtastic::PORT_NODEINFO:
            asciiCopy(n->name, sizeof n->name, g_mtd.user.longName);
            asciiCopy(n->sname, sizeof n->sname, g_mtd.user.shortName);
            n->type = mtRoleToType(g_mtd.user.role);
            g_dirty = true;
            return;
        case Meshtastic::PORT_POSITION:
            if (g_mtd.pos.hasLatLon) setPos(n, g_mtd.pos.latI / 10, g_mtd.pos.lonI / 10);
            return;
        case Meshtastic::PORT_TEXT: case Meshtastic::PORT_ALERT: break;
        default: return;
    }
    if (!firstTime(from * 2654435761u + g_mtd.hdr.id)) return;
    cMtRead++;
    char tmp[14];
    if (g_mtd.pki) { addDm(true, false, nodeLabel(*n, tmp, sizeof tmp), g_mtd.text, g_pk.rssi, from, 0, 0); return; }
    if (g_mtd.hdr.to != 0xFFFFFFFFu) return;               // a private message between two other nodes
    addMsg(true, nodeLabel(*n, tmp, sizeof tmp), g_mtd.text, g_pk.rssi);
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
    if (dioFlag) {
        dioFlag = false;
        const Net& n = *g_cur;
        if (readFrame(n)) { if (&n == &NET_MC) handleMc(); else handleMt(); }
        goHome();
        return;
    }
    if (g_mode == ON_MT) {
        const uint32_t irq = radio.getIrqFlags();
        const bool header = irq & RADIOLIB_SX126X_IRQ_HEADER_VALID;
        const bool preamble = irq & (RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX126X_IRQ_HEADER_VALID);
        const uint32_t el = now - g_modeSince;
        if ((!preamble && el > 80) || (!header && el > 300) || now > g_holdUntil) { cFalse++; goHome(); }
        return;
    }
    const uint32_t irq = radio.getIrqFlags();
    if (irq & (RADIOLIB_SX126X_IRQ_PREAMBLE_DETECTED | RADIOLIB_SX126X_IRQ_HEADER_VALID)) {
        if (!g_preambleAt) g_preambleAt = now;
        const bool header = irq & RADIOLIB_SX126X_IRQ_HEADER_VALID;
        if ((!header && now - g_preambleAt > 140) || now - g_preambleAt > HOLD_MC_MS) {
            radio.clearIrqFlags(0xFFFF); listen(); g_preambleAt = 0; g_nextGlance = now + g_glanceMs;
        }
        return;
    }
    if (g_glanceOn && now >= g_nextGlance) {
        const uint32_t t0 = micros();
        const bool hit = glanceMt();
        if (!hit) { goHome(); g_glanceUsTotal += micros() - t0; }
        else {
            cCad++;
            listen();
            g_mode = ON_MT; g_modeSince = millis(); g_holdUntil = g_modeSince + HOLD_MT_MS;
        }
    }
}

// ---- identity and transmit --------------------------------------------------------
static const int8_t  TX_DBM  = 20;       // SX1262 output power
static char     g_name[24] = "Duo", g_short[5] = "DUO";
static uint32_t g_myNum = 0;

static void rndFill(uint8_t* o, size_t n) {
    for (size_t i = 0; i < n; i += 4) { const uint32_t r = esp_random(); for (size_t j = 0; j < 4 && i + j < n; j++) o[i + j] = (uint8_t)(r >> (8 * j)); }
}
static void addSys(const char* t) { addMsg(false, "Duo", t, 0, 2); }

// Seconds since 1970 for message stamps: never goes backwards, even across a reboot.
static uint32_t stamp() {
    uint32_t e = g_epochAnchor + (millis() - g_epochAnchorMs) / 1000;
    if (e <= g_lastStamp) e = g_lastStamp + 1;
    g_lastStamp = e;
    prefs.putUInt("ep", e);
    return e;
}

// One frame out on one network. Waits for a frame in the air to finish, listens
// before talking, and goes back to listening afterwards.
static bool txFrame(const Net& n, const uint8_t* f, size_t len) {
    if (!len) return false;
    const uint32_t t0 = millis();
    while ((g_mode == ON_MT || g_preambleAt) && millis() - t0 < 700) { schedulerTick(); delay(2); }
    tune(n);
    radio.setOutputPower(TX_DBM);
    bool clear = false;
    for (int k = 0; k < 4; k++) {
        if (radio.scanChannel() != RADIOLIB_LORA_DETECTED) { clear = true; break; }
        delay(60 + (esp_random() % 240));
    }
    if (!clear) { goHome(); return false; }
    const int16_t st = radio.transmit(f, len);
    goHome();
    if (st == RADIOLIB_ERR_NONE) cTx++;
    return st == RADIOLIB_ERR_NONE;
}

static int mcChanIdx() { if (!g_mcTag[0]) return g_mcPub; const int i = MeshCore::findChannel(g_mcTag); return i < 0 ? g_mcPub : i; }
static bool sendMc(const char* text) {
    const MeshCore::Channel c = MeshCore::channel(mcChanIdx());
    uint8_t f[256]; MeshCore::GroupText echo;
    const uint16_t n = MeshCore::sealGroupText(c, stamp(), g_name, text, f, &echo);
    if (!n) return false;
    firstTime(fnv(echo.sender, echo.text, echo.timestamp));       // a relay's copy is not a new message
    return txFrame(NET_MC, f, n);
}
static bool sendMt(uint8_t port, const uint8_t* pl, size_t plen, bool dedupe) {
    const Meshtastic::Channel c = Meshtastic::channel(g_mtLF);
    uint8_t f[256]; const uint32_t id = esp_random();
    const uint16_t n = Meshtastic::buildFrame(c, g_myNum, id, TX_HOPS, port, pl, plen, f);
    if (!n) return false;
    if (dedupe) firstTime(g_myNum * 2654435761u + id);
    return txFrame(NET_MT, f, n);
}

// Our Meshtastic User: id, names, hardware, and the public key that lets a node DM us.
static size_t ourUser(uint8_t* user /* room for 120 */) {
    char idStr[12];
    snprintf(idStr, sizeof idStr, "!%08lx", (unsigned long)g_myNum);
    const size_t il = strlen(idStr), ln = strlen(g_name), sn = strlen(g_short);
    size_t u = 0;
    user[u++] = 0x0A; user[u++] = (uint8_t)il; memcpy(user + u, idStr, il);    u += il;
    user[u++] = 0x12; user[u++] = (uint8_t)ln; memcpy(user + u, g_name, ln);   u += ln;
    user[u++] = 0x1A; user[u++] = (uint8_t)sn; memcpy(user + u, g_short, sn);  u += sn;
    user[u++] = 0x28; user[u++] = 0xFF; user[u++] = 0x01;                      // hw_model 255, PRIVATE_HW
    if (Lora::Dm::ready()) { user[u++] = 0x42; user[u++] = 32; memcpy(user + u, Lora::Dm::publicKey(), 32); u += 32; }
    return u;
}

// A flood advert on MeshCore and a NodeInfo on Meshtastic: "here I am".
static void sendAdvert() {
    static Lora::McDm::Out o;
    bool okMc = false;
    Lora::McDm::advertNow();
    if (Lora::McDm::next(millis(), stamp(), g_name, o) && o.job == Lora::McDm::J_ADVERT) {
        okMc = txFrame(NET_MC, o.frame, o.len);
        Lora::McDm::sent(o, okMc, millis());
    }
    delay(300);
    uint8_t user[120];
    const size_t u = ourUser(user);
    const bool okMt = sendMt(Meshtastic::PORT_NODEINFO, user, u, false);
    char t[64]; snprintf(t, sizeof t, "advert: MeshCore %s, Meshtastic %s", okMc ? "sent" : "FAILED", okMt ? "sent" : "FAILED");
    addSys(t);
}

// ---- private messages ---------------------------------------------------------------
// The libraries keep the books (keys, tries, receipts); this pumps what they owe onto the air.
static void onMcText(uint32_t peer, const char* name, const MeshCore::DirectText& t, uint32_t) {
    if (!firstTime(fnv(name, t.text, t.timestamp ^ peer))) return;
    cMcRead++;
    Node* n = nodeFor(false, peer);
    n->dm = true; n->lastMs = millis();
    char who[14]; asciiCopy(who, sizeof who, name[0] ? name : "?");
    char tmp[14]; if (!name[0]) snprintf(who, sizeof who, "%s", nodeLabel(*n, tmp, sizeof tmp));
    addDm(false, false, who, t.text, g_pk.rssi, peer, 0, 0);
}
static void onMcState(uint32_t id, uint32_t, Lora::McDm::State s) { setDmState(id, (uint8_t)s); }
static void onMtState(uint32_t id, uint32_t, Lora::Dm::State s, uint8_t) { setDmState(id, (uint8_t)s); }

static void dmPump() {
    static uint32_t at = 0;
    const uint32_t now = millis();
    if (now - at < 250) return;
    at = now;
    static Lora::McDm::Out mo;
    if (Lora::McDm::next(now, stamp(), g_name, mo)) {
        const bool ok = txFrame(NET_MC, mo.frame, mo.len);
        Lora::McDm::sent(mo, ok, millis());
        return;
    }
    static Lora::Dm::Out o;
    if (!Lora::Dm::next(now, TX_HOPS, o)) return;
    uint16_t n = 0; uint8_t f[256], data[220];
    const Meshtastic::Channel ch = Meshtastic::channel(g_mtLF);
    switch (o.job) {
        case Lora::Dm::J_DM: memcpy(f, o.frame, o.len); n = o.len; break;
        case Lora::Dm::J_ACK: case Lora::Dm::J_NAK: {
            const uint8_t routing[2] = { 0x18, (uint8_t)(o.job == Lora::Dm::J_ACK ? 0 : o.err) };
            const size_t dn = Meshtastic::encodeData((uint8_t)Meshtastic::PORT_ROUTING, routing, 2, false, o.id, data);
            n = Meshtastic::buildChannelFrame(ch, g_myNum, o.to, esp_random() | 1u, o.hops, false, data, dn, f);
            break; }
        case Lora::Dm::J_NODEINFO: {
            uint8_t user[120];
            const size_t u = ourUser(user);
            const size_t dn = Meshtastic::encodeData((uint8_t)Meshtastic::PORT_NODEINFO, user, u, o.wantResponse, 0, data);
            n = Meshtastic::buildChannelFrame(ch, g_myNum, o.to, esp_random() | 1u, o.hops, false, data, dn, f);
            break; }
        default: break;
    }
    const bool ok = n && txFrame(NET_MT, f, n);
    Lora::Dm::sent(o, ok, millis());
}
// Contacts and keys survive a reboot: saved a little after they change.
static void saveKeysIfDirty() {
    static uint32_t at = 0;
    if (millis() - at < 20000) return;
    at = millis();
    static uint8_t buf[2100];
    if (Lora::McDm::contactsDirty()) {
        const size_t n = Lora::McDm::saveContacts(buf, sizeof buf);
        if (n) { prefs.putBytes("mccon", buf, n); Lora::McDm::contactsSaved(); }
    }
    if (Lora::Dm::keysDirty()) {
        const size_t n = Lora::Dm::saveKeys(buf, sizeof buf);
        if (n) { prefs.putBytes("mtkeys", buf, n); Lora::Dm::keysSaved(); }
    }
}
static void startDmCompose(bool mt, uint32_t peer, const char* name) {
    g_compose = true; g_txtLen = 0; g_txt[0] = 0;
    g_dmTo = peer; g_dmMt = mt; asciiCopy(g_dmName, sizeof g_dmName, name);
    g_screen = SCR_MSG; g_dirty = true;
}
static void sendDm() {
    g_txt[g_txtLen] = 0;
    const uint32_t id = esp_random() | 1u;
    uint32_t r = 0;
    if (g_dmMt) r = Lora::Dm::send(g_dmTo, g_txt, id, millis());
    else        r = Lora::McDm::send(g_dmTo, g_txt, id, millis());
    if (!r) { addSys(g_dmMt ? "DM not queued" : "DM not queued: no advert from them yet"); return; }
    addDm(g_dmMt, true, g_dmName, g_txt, 0, g_dmTo, id, 1);
}

// ---- composing a public message --------------------------------------------------------

static void saveTags() {
    char buf[120]; buf[0] = 0;
    const int nUser = MeshCore::userChannelCount(), first = MeshCore::channelCount() - nUser;
    for (int i = first; i < first + nUser; i++) {
        const MeshCore::Channel c = MeshCore::channel(i);
        if (!c.derived) continue;                                  // only name-derived hashtag channels are kept
        if (strlen(buf) + strlen(c.name) + 2 >= sizeof buf) break;
        if (buf[0]) strcat(buf, ",");
        strcat(buf, c.name);
    }
    prefs.putString("mctags", buf);
}
static void addTagChannel() {
    char nm[12]; size_t o = 0;
    for (int i = 0; i < g_txtLen && o + 1 < sizeof nm; i++) { const char ch = g_txt[i]; if (ch == '#' || ch == ' ') continue; nm[o++] = (ch >= 'A' && ch <= 'Z') ? (char)(ch + 32) : ch; }
    nm[o] = 0;
    if (!o) return;
    if (o > 9) { addSys("channel name is 9 letters at most"); return; }
    if (MeshCore::findChannel(nm) < 0 && !MeshCore::addChannel(nm, nullptr)) { addSys("could not add channel (list full?)"); return; }
    saveTags();
    snprintf(g_mcTag, sizeof g_mcTag, "%s", nm);
    char t[48]; snprintf(t, sizeof t, "joined #%s on MeshCore", nm); addSys(t);
}
static void removeTagChannel() {
    if (!g_mcTag[0]) { addSys("Public cannot be removed"); return; }
    const int i = MeshCore::findChannel(g_mcTag);
    char t[48]; snprintf(t, sizeof t, "left #%s", g_mcTag);
    if (i > 0 && MeshCore::removeChannel((uint8_t)i)) { saveTags(); g_mcTag[0] = 0; g_mcPub = MeshCore::findChannel("Public"); if (g_mcPub < 0) g_mcPub = 0; addSys(t); }
}
// Left/right in the compose box: step through Public and the hashtag channels.
static void cycleChan(int dir) {
    const int n = MeshCore::channelCount();
    int cur = mcChanIdx();
    for (int k = 0; k < n; k++) {
        cur = (cur + dir + n) % n;
        const MeshCore::Channel c = MeshCore::channel(cur);
        if (!c.enabled && cur != g_mcPub) continue;
        if (cur == g_mcPub) g_mcTag[0] = 0; else snprintf(g_mcTag, sizeof g_mcTag, "%s", c.name);
        return;
    }
}
static void startAddChan() {
    g_compose = true; g_addChan = true; g_dmTo = 0; g_txtLen = 0; g_txt[0] = 0; g_screen = SCR_MSG; g_dirty = true;
}

static void startCompose() {
    g_dmTo = 0;
    g_compose = true; g_txtLen = 0; g_txt[0] = 0;
    g_dest = (g_view == V_MC) ? 1 : (g_view == V_MT ? 2 : 0);
    g_dirty = true;
}
static void doSend() {
    g_txt[g_txtLen] = 0;
    if (g_addChan) { addTagChannel(); g_addChan = false; g_compose = false; g_dirty = true; return; }
    if (g_dmTo) { sendDm(); g_compose = false; g_dmTo = 0; g_dirty = true; return; }
    if (g_dest == 0 || g_dest == 1) {
        if (sendMc(g_txt)) { addMsg(false, "You", g_txt, 0, 1); asciiCopy(g_msgs[0].tag, sizeof g_msgs[0].tag, g_mcTag); } else addSys("MeshCore send failed (channel busy?)");
    }
    if (g_dest == 0) delay(300);
    if (g_dest == 0 || g_dest == 2) {
        if (sendMt(Meshtastic::PORT_TEXT, (const uint8_t*)g_txt, (size_t)g_txtLen, true)) addMsg(true, "You", g_txt, 0, 1);
        else addSys("Meshtastic send failed (channel busy?)");
    }
    g_compose = false; g_dirty = true;
}
static void composeKey(uint8_t k) {
    if (k == 13 || k == 10) { if (g_txtLen > 0) doSend(); else { g_compose = false; g_dmTo = 0; g_addChan = false; g_dirty = true; } }
    else if (k == 8 || k == 127) { if (g_txtLen > 0) { g_txtLen--; g_txt[g_txtLen] = 0; g_cdirty = true; } else { g_compose = false; g_dmTo = 0; g_addChan = false; g_dirty = true; } }
    else if (k >= 32 && k < 127 && g_txtLen < 100) { g_txt[g_txtLen++] = (char)k; g_txt[g_txtLen] = 0; g_cdirty = true; }
}

// ---- backlight, keyboard, trackball ---------------------------------------------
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

static volatile uint32_t tbU, tbD, tbL, tbR;
static void IRAM_ATTR isrU() { tbU++; }
static void IRAM_ATTR isrD() { tbD++; }
static void IRAM_ATTR isrL() { tbL++; }
static void IRAM_ATTR isrR() { tbR++; }



static void selectNextOnMap() {
    double clat, clon; bool gps;
    if (!ownPos(clat, clon, gps)) return;
    float bestKm = 1e9f; int best = -1;
    // the nearest positioned node farther away than the current selection, wrapping round
    float curKm = -1;
    for (int i = 0; i < MAXNODES; i++) if (g_nodes[i].used && g_selValid && g_nodes[i].mt == g_selMt && g_nodes[i].id == g_selId && g_nodes[i].hasPos) {
        float k, b, dx, dy; relTo(clat, clon, g_nodes[i], k, b, dx, dy); curKm = k;
    }
    for (int pass = 0; pass < 2 && best < 0; pass++) {
        for (int i = 0; i < MAXNODES; i++) {
            const Node& n = g_nodes[i];
            if (!n.used || !n.hasPos) continue;
            if (g_repOnly && n.type != NT_REPEATER) continue;
            float k, b, dx, dy; relTo(clat, clon, n, k, b, dx, dy);
            if (pass == 0 && k <= curKm) continue;
            if (k < bestKm) { bestKm = k; best = i; }
        }
        curKm = -1;
    }
    if (best >= 0) { g_selValid = true; g_selMt = g_nodes[best].mt; g_selId = g_nodes[best].id; }
}

static void startCalib();
static void doClick();
static void handleKey(uint8_t k) {
    if (g_calib) { g_calib = 0; g_dirty = true; return; }
    if (g_help) { g_help = false; g_dirty = true; return; }
    if (g_compose) { composeKey(k); return; }
    if (k == 1) { doClick(); return; }                       // a tap on the "Click" hint
    if (k == 'k') { startCalib(); return; }
    if (k == 'h' || k == '?') { g_help = true; g_dirty = true; return; }       // h for help; ? still works too
    if (k == 'f') { g_footer = !g_footer; prefs.putUChar("foot", g_footer); g_dirty = true; return; }
    if (k == 'j') { startAddChan(); return; }                                 // join a #channel
    if (k == 'l') { removeTagChannel(); return; }                             // leave the selected one
    if (k == 13 || k == 10) {
        if (g_screen == SCR_MSG) startCompose();
        else if (g_screen == SCR_NODES) {
            int idx[MAXNODES]; const int n = sortedNodes(idx);
            if (g_row < n) { const Node& nd = g_nodes[idx[g_row]]; char tmp[14]; startDmCompose(nd.mt, nd.id, nodeLabel(nd, tmp, sizeof tmp)); }
        }
        return;
    }
    if (k == 'p') {                                            // reply to the last private message
        for (int i = 0; i < g_nmsg; i++) if (g_msgs[i].dm && g_msgs[i].kind == 0) { startDmCompose(g_msgs[i].mt, g_msgs[i].peer, g_msgs[i].who); break; }
        return;
    }
    if (k == 'a') { sendAdvert(); return; }
    if (k == '[' || k == ']') {
        setBacklight(g_bl + (k == ']' ? 1 : -1));
        prefs.putUChar("bl", (uint8_t)g_bl);
    } else if (k == 'c') { g_nmsg = 0; g_msgOff = 0; g_dirty = true; }
    else if (k == 'g') { g_glanceOn = !g_glanceOn; if (!g_glanceOn && g_mode == ON_MT) goHome(); }
    else if (k == 'n') {
        static const uint32_t steps[] = { 33, 60, 100, 150 };
        int i = 0; while (i < 3 && steps[i] != g_glanceMs) i++;
        g_glanceMs = steps[(i + 1) % 4];
    } else if (k == 'r') { g_repOnly = !g_repOnly; g_dirty = true; }
    else if (k == 'd') { g_diag = !g_diag; g_dirty = true; }
    else if (k == 't') { g_theme = (g_theme + 1) % UI::NTHEMES; UI::setTheme(g_theme); prefs.putUChar("theme", (uint8_t)g_theme); g_toastUntil = millis() + 1600; g_dirty = true; }
    else if (k == 'x') { prefs.putUChar("rg", 0); prefs.putUChar("ri", 0); ESP.restart(); }
    else if (k == 'm') { g_view = (g_view + 1) % V_COUNT; g_row = 0; g_msgOff = 0; g_dirty = true; }
}
static void pollKeyboard() {
    static uint32_t at = 0;
    if (millis() - at < 50) return;
    at = millis();
    if (Wire.requestFrom((int)KBD_ADDR, 1) != 1) return;
    const uint8_t k = (uint8_t)Wire.read();
    if (k) handleKey(k);
}

static void doClick() {
    g_dirty = true;
    if (g_screen == SCR_NODES) {
        int idx[MAXNODES]; const int n = sortedNodes(idx);
        if (g_row < n) { const Node& nd = g_nodes[idx[g_row]]; g_selValid = true; g_selMt = nd.mt; g_selId = nd.id; g_screen = SCR_MAP; }
    } else if (g_screen == SCR_MAP) selectNextOnMap();
}

// ---- touch (Goodix GT911) ---------------------------------------------------------------------------
static uint8_t g_tAddr = 0;
static bool g_tSwap = false; static int16_t g_tAx = 0, g_tAy = 0, g_tBx = 1, g_tBy = 1;     // calibration: raw readings at (24,24) and (296,216)
static bool gtRead(uint16_t reg, uint8_t* b, size_t n) {
    Wire.beginTransmission(g_tAddr); Wire.write((uint8_t)(reg >> 8)); Wire.write((uint8_t)reg);
    if (Wire.endTransmission(true) != 0) return false;
    if (Wire.requestFrom((int)g_tAddr, (int)n) != (int)n) return false;
    for (size_t i = 0; i < n; i++) b[i] = (uint8_t)Wire.read();
    return true;
}
static void gtClear() { Wire.beginTransmission(g_tAddr); Wire.write((uint8_t)0x81); Wire.write((uint8_t)0x4E); Wire.write((uint8_t)0); Wire.endTransmission(true); }
static void touchInit() {
    pinMode(PIN_TOUCH_INT, INPUT);
    const uint8_t cand[2] = { 0x5D, 0x14 };
    for (int i = 0; i < 2 && !g_tAddr; i++) {
        Wire.beginTransmission(cand[i]);
        if (Wire.endTransmission(true) == 0) g_tAddr = cand[i];
    }
    g_touchOn = g_tAddr != 0;
    uint8_t cb[10];
    if (prefs.getBytes("tcal", cb, 9) == 9 && cb[0] == 1) {
        g_tSwap = cb[1]; memcpy(&g_tAx, cb + 2, 2); memcpy(&g_tAy, cb + 4, 2); memcpy(&g_tBx, cb + 6, 2);
        int16_t by; if (prefs.getBytes("tcal2", &by, 2) == 2) g_tBy = by;
        g_touchCal = true;
    }
}
static void saveCal() {
    uint8_t cb[9]; cb[0] = 1; cb[1] = g_tSwap; memcpy(cb + 2, &g_tAx, 2); memcpy(cb + 4, &g_tAy, 2); memcpy(cb + 6, &g_tBx, 2);
    prefs.putBytes("tcal", cb, 9); prefs.putBytes("tcal2", &g_tBy, 2);
}
static void startCalib() { if (!g_touchOn) return; g_calib = 1; g_calibNote = ""; g_dirty = true; }
// raw -> screen pixels using the two calibration points
static void mapTouch(int rx, int ry, int& sx, int& sy) {
    const int a = g_tSwap ? ry : rx, b = g_tSwap ? rx : ry;
    const int a0 = g_tSwap ? g_tAy : g_tAx, a1 = g_tSwap ? g_tBy : g_tBx;
    const int b0 = g_tSwap ? g_tAx : g_tAy, b1 = g_tSwap ? g_tBx : g_tBy;
    sx = 24 + (a1 == a0 ? 0 : (a - a0) * 272 / (a1 - a0));
    sy = 24 + (b1 == b0 ? 0 : (b - b0) * 192 / (b1 - b0));
    sx = constrain(sx, 0, 319); sy = constrain(sy, 0, 239);
}
static void tapAt(int x, int y) {
    if (g_help) { g_help = false; g_dirty = true; return; }
    for (int i = g_nhits - 1; i >= 0; i--) {
        const Hit& h = g_hits[i];
        if (x < h.x || x >= h.x + h.w || y < h.y || y >= h.y + h.h) continue;
        g_dirty = true;
        switch (h.kind) {
            case H_TAB:  if (!g_compose) g_screen = h.arg; return;
            case H_VIEW: g_view = h.arg; g_row = 0; g_msgOff = 0; return;
            case H_DEST: if (g_compose && !g_dmTo && !g_addChan) { if (g_dest == h.arg && h.arg == 1) cycleChan(1); g_dest = h.arg; g_cdirty = true; } return;
            case H_ROW: {
                if (g_compose) return;
                int idx[MAXNODES]; const int n = sortedNodes(idx);
                if (h.arg >= n) return;
                if (g_row == h.arg) { const Node& nd = g_nodes[idx[h.arg]]; char tmp[14]; startDmCompose(nd.mt, nd.id, nodeLabel(nd, tmp, sizeof tmp)); }
                else g_row = h.arg;
                return; }
            case H_MSG: {
                if (g_compose || h.arg >= g_nmsg) return;
                const Msg& m = g_msgs[h.arg];
                if (m.dm && m.kind == 0) startDmCompose(m.mt, m.peer, m.who);
                return; }
            case H_DOT: g_selValid = true; g_selMt = g_nodes[h.arg].mt; g_selId = g_nodes[h.arg].id; return;
            case H_KEY: if (!g_compose) handleKey((uint8_t)h.arg); return;
        }
    }
}
static void swipe(int dx, int dy) {
    g_dirty = true;
    if (abs(dx) > abs(dy)) {
        if (g_compose) return;
        g_screen = dx < 0 ? (g_screen + 1) % SCR_COUNT : (g_screen + SCR_COUNT - 1) % SCR_COUNT;
        return;
    }
    const int steps = min(5, max(1, abs(dy) / 25));
    const bool older = dy < 0;                                    // finger moves up: content moves up, reveal what is below
    if (g_screen == SCR_MSG && !g_compose) g_msgOff = older ? g_msgOff + steps : max(0, g_msgOff - steps);
    else if (g_screen == SCR_NODES) { int idx[MAXNODES]; const int n = sortedNodes(idx); g_row = older ? min(max(0, n - 1), g_row + steps) : max(0, g_row - steps); }
    else if (g_screen == SCR_MAP) g_scaleIdx = older ? min(NSCALE - 1, g_scaleIdx + 1) : max(0, g_scaleIdx - 1);
}
static void pollTouch() {
    static uint32_t at = 0; static bool down = false; static int rx0, ry0, sx0, sy0, sxl, syl, rxl, ryl; static uint32_t t0 = 0;
    if (!g_touchOn || millis() - at < 30) return;
    at = millis();
    uint8_t s;
    if (!gtRead(0x814E, &s, 1) || !(s & 0x80)) return;
    const int n = s & 0x0F;
    uint8_t p[4];
    const bool got = n > 0 && gtRead(0x8150, p, 4);
    gtClear();
    if (got) {
        const int rx = p[0] | (p[1] << 8), ry = p[2] | (p[3] << 8);
        g_traw0 = rx; g_traw1 = ry; if (g_diag) g_dirty = true;
        if (!down) { down = true; t0 = millis(); rx0 = rx; ry0 = ry; if (g_touchCal) mapTouch(rx, ry, sx0, sy0); }
        rxl = rx; ryl = ry; if (g_touchCal) mapTouch(rx, ry, sxl, syl);
    } else if (down) {
        down = false;
        if (g_calib) {                                             // two taps work out the orientation
            if (g_calib == 1) { g_tAx = rx0; g_tAy = ry0; g_calib = 2; g_calibNote = ""; }
            else {
                const int dxr = rx0 - g_tAx, dyr = ry0 - g_tAy;
                g_tSwap = abs(dyr) > abs(dxr);
                const int along = g_tSwap ? dyr : dxr, across = g_tSwap ? dxr : dyr;
                if (abs(along) < 40 || abs(across) < 40) { g_calib = 1; g_calibNote = "too close, try again"; }
                else { g_tBx = rx0; g_tBy = ry0; g_touchCal = true; saveCal(); g_calib = 0; g_toastUntil = 0; addSys("touch calibrated"); }
            }
            g_dirty = true; return;
        }
        if (!g_touchCal) { startCalib(); return; }
        const int dx = sxl - sx0, dy = syl - sy0;
        if (abs(dx) < 14 && abs(dy) < 14) tapAt(sx0, sy0);
        else if (abs(dx) > 40 || abs(dy) > 30) swipe(dx, dy);
    }
}

static void pollTrackball() {
    static uint32_t at = 0, lu = 0, ld = 0, ll = 0, lr = 0; static bool wasDown = false;
    if (millis() - at < 70) return;
    at = millis();
    noInterrupts(); const uint32_t u = tbU, d = tbD, l = tbL, r = tbR; interrupts();
    const uint32_t du = u - lu, dd = d - ld, dl = l - ll, dr = r - lr;
    lu = u; ld = d; ll = l; lr = r;
    const uint32_t m = max(max(du, dd), max(dl, dr));
    if (m && g_compose) {
        if (!g_dmTo && !g_addChan && m != dl && m != dr) { g_dest = (g_dest + (m == du ? 2 : 1)) % 3; g_cdirty = true; }
        else if (!g_dmTo && !g_addChan && (g_dest == 0 || g_dest == 1)) { cycleChan(m == dr ? 1 : -1); g_cdirty = true; }
    } else if (m) {
        g_dirty = true;
        if (m == dl)      g_screen = (g_screen + SCR_COUNT - 1) % SCR_COUNT;
        else if (m == dr) g_screen = (g_screen + 1) % SCR_COUNT;
        else if (g_screen == SCR_NODES) {
            int idx[MAXNODES]; const int n = sortedNodes(idx);
            if (m == du) g_row = max(0, g_row - 1); else g_row = min(max(0, n - 1), g_row + 1);
        } else if (g_screen == SCR_MSG) {
            if (m == du) g_msgOff = max(0, g_msgOff - 1); else g_msgOff = g_msgOff + 1;       // down: older
        } else if (g_screen == SCR_MAP) {
            if (m == du) g_scaleIdx = max(0, g_scaleIdx - 1); else g_scaleIdx = min(NSCALE - 1, g_scaleIdx + 1);
        }
    }
    const bool down = digitalRead(PIN_TB_CLICK) == LOW;
    if (down && !wasDown) doClick();
    wasDown = down;
}

// ---- screen ---------------------------------------------------------------------
static uint32_t battMv() {
    const uint32_t mv = analogReadMilliVolts(PIN_BAT) * 2;
    g_mvAvg = g_mvAvg ? (g_mvAvg * 7 + mv) / 8 : mv;      // smoothed: the reading jitters
    return g_mvAvg;
}
// The picture is drawn into a canvas and pushed to the panel whole (or just the top bar).
static void flush(int y0, int y1) {
    tft.startWrite();
    tft.setAddrWindow(0, y0, 320, y1 - y0);
    tft.writePixels(UI::cv->getBuffer() + (size_t)y0 * 320, (uint32_t)320 * (y1 - y0));
    tft.endWrite();
}
static void render()    { UI::drawScreen(battMv()); flush(0, 240); }
static void renderBar() { UI::drawStatus(battMv()); flush(0, UI::TOP); }
static uint32_t barSignature() {                         // what the top bar shows, so it is only redrawn when that changes
    return (uint32_t)battPct(g_mvAvg ? g_mvAvg : 0) | ((uint32_t)g_fix << 8) | ((uint32_t)(g_sats & 31) << 9) | ((uint32_t)(g_gpsLines > 0) << 14) | ((uint32_t)g_safe << 15) | ((uint32_t)g_screen << 16) | ((uint32_t)g_theme << 20) | ((uint32_t)(g_unread > 99 ? 99 : g_unread) << 24);
}

// ---- setup / loop ---------------------------------------------------------------
static int g_cy = 4;
static void crumb(const char* t) {          // a line of boot progress; the first thing on a blank screen
    tft.setTextSize(1); tft.setTextColor(COL_WHITE, COL_BLACK);
    tft.setCursor(4, g_cy); tft.print(t); g_cy += 10;
}
static bool g_safeGps = false, g_safeTb = false;

static void startGps() {
    Serial1.setRxBufferSize(512);
    Serial1.begin(38400, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
    g_gpsOn = true;
}
static void startTrackball() {
    pinMode(PIN_TB_CLICK, INPUT_PULLUP);
    pinMode(PIN_TB_UP, INPUT_PULLUP);    attachInterrupt(PIN_TB_UP, isrU, CHANGE);
    pinMode(PIN_TB_DOWN, INPUT_PULLUP);  attachInterrupt(PIN_TB_DOWN, isrD, CHANGE);
    pinMode(PIN_TB_LEFT, INPUT_PULLUP);  attachInterrupt(PIN_TB_LEFT, isrL, CHANGE);
    pinMode(PIN_TB_RIGHT, INPUT_PULLUP); attachInterrupt(PIN_TB_RIGHT, isrR, CHANGE);
}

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
    g_theme = prefs.getUChar("theme", 0) % UI::NTHEMES; UI::setTheme(g_theme);
    g_footer = prefs.getUChar("foot", 1) != 0;
    setBacklight(prefs.getUChar("bl", 16));

    switch (esp_reset_reason()) {
        case ESP_RST_POWERON: g_rst = "pwr"; break;   case ESP_RST_SW: g_rst = "sw"; break;
        case ESP_RST_PANIC: g_rst = "panic"; break;   case ESP_RST_INT_WDT: g_rst = "iwdt"; break;
        case ESP_RST_TASK_WDT: g_rst = "twdt"; break; case ESP_RST_WDT: g_rst = "wdt"; break;
        case ESP_RST_BROWNOUT: g_rst = "brown"; break; default: g_rst = "other"; break;
    }
    char t[48];
    snprintf(t, sizeof t, "Duo 3h   reset: %s", g_rst); crumb(t);
    g_safeGps = prefs.getUChar("rg", 0) == 1;           // set just before each risky start,
    g_safeTb  = prefs.getUChar("ri", 0) == 1;           // cleared after the boot stays up 8 s
    g_safe = g_safeGps || g_safeTb;
    if (g_safe) { crumb(g_safeGps ? "last boot crashed in GPS start: GPS off" : "last boot crashed in trackball start: trackball off"); crumb("press x on the keyboard to retry"); }
    crumb("display ok");

    Wire.begin(PIN_KBD_SDA, PIN_KBD_SCL);
    analogReadResolution(12);
    pinMode(PIN_TB_CLICK, INPUT_PULLUP);
    crumb("keyboard ok");
    touchInit();
    crumb(g_touchOn ? "touch ok" : "touch not found");

    int st = radio.begin(NET_MC.mhz, NET_MC.bw, NET_MC.sf, 5, NET_MC.sync, 10, NET_MC.pre, 1.8, false);
    if (st != RADIOLIB_ERR_NONE) {
        tft.setTextSize(2); tft.setTextColor(COL_RED, COL_BLACK);
        tft.setCursor(4, 4); tft.printf("Radio failed: %d", st);
        for (;;) delay(1000);
    }
    radio.setDio2AsRfSwitch(true);
    radio.setRxBoostedGainMode(true);
    radio.setCRC(2);
    radio.setDio1Action(onDio1);
    goHome();
    crumb("radio ok");
    {   // identity: node number and names from the chip, keys made once and kept
        const uint64_t mac = ESP.getEfuseMac();
        g_myNum = (uint32_t)(mac ^ (mac >> 32));
        if (g_myNum < 4 || g_myNum == 0xFFFFFFFFu) g_myNum += 0x10000;
        snprintf(g_name, sizeof g_name, "Duo-%04X", (unsigned)(mac & 0xFFFF));
        snprintf(g_short, sizeof g_short, "%04X", (unsigned)(mac & 0xFFFF));
        uint8_t k1[32], k2[32];
        const bool h1 = prefs.getBytes("mcseed", k1, 32) == 32, h2 = prefs.getBytes("mtpriv", k2, 32) == 32;
        if (Lora::McDm::begin(h1 ? k1 : nullptr, rndFill)) prefs.putBytes("mcseed", Lora::McDm::seed(), 32);
        if (Lora::Dm::begin(g_myNum, h2 ? k2 : nullptr, rndFill)) prefs.putBytes("mtpriv", Lora::Dm::privateKey(), 32);
        Meshtastic::setPkiOpener(Lora::Dm::open);
        Lora::McDm::onText(onMcText); Lora::McDm::onState(onMcState); Lora::Dm::onState(onMtState);
        {   static uint8_t kb[2100];
            size_t n = prefs.getBytes("mccon", kb, sizeof kb);  if (n) Lora::McDm::loadContacts(kb, n);
            n = prefs.getBytes("mtkeys", kb, sizeof kb);        if (n) Lora::Dm::loadKeys(kb, n);
            Lora::McDm::contactsSaved(); Lora::Dm::keysSaved(); }
        int i = MeshCore::findChannel("Public");   g_mcPub = i < 0 ? 0 : i;
        i = Meshtastic::findChannel("LongFast");   g_mtLF = i < 0 ? 0 : i;
        {   String tags = prefs.getString("mctags", "");
            int p = 0;
            while (p < (int)tags.length()) { int e = tags.indexOf(',', p); if (e < 0) e = tags.length(); String t1 = tags.substring(p, e); if (t1.length()) MeshCore::addChannel(t1.c_str(), nullptr); p = e + 1; } }
        g_epochAnchor = max((uint32_t)BUILD_EPOCH, prefs.getUInt("ep", 0));
        g_epochAnchorMs = millis(); g_lastStamp = g_epochAnchor;
        crumb("identity ok");
    }
    delay(400);
    UI::cv = new GFXcanvas16(320, 240);
    if (!UI::cv || !UI::cv->getBuffer()) { crumb("no memory for the screen canvas"); for (;;) delay(1000); }
    if (g_touchOn && !g_touchCal) startCalib();            // first run: two taps teach it the panel's orientation
    render();

    // The two parts new in 3a start last, after the screen is up, one flag each.
    if (!g_safeGps) { prefs.putUChar("rg", 1); startGps(); g_risky = true; }
    delay(200);
    if (!g_safeTb)  { prefs.putUChar("ri", 1); startTrackball(); g_risky = true; }
}

void loop() {
    schedulerTick();
    gpsPoll();
    if (g_mode == HOME && !g_preambleAt && !g_compose) { dmPump(); saveKeysIfDirty(); }
    pollKeyboard();
    pollTouch();
    pollTrackball();
    static uint32_t statusAt = 0, bodyAt = 0;
    const uint32_t now = millis();
    if (g_unread && g_screen == SCR_MSG && g_msgOff == 0) { g_unread = 0; g_dirty = true; }
    if (g_toastUntil && now > g_toastUntil) { g_toastUntil = 0; g_dirty = true; }
    if (g_risky && now > 8000) {                       // survived the first 8 s: not a start-up crash
        prefs.putUChar("rg", 0); prefs.putUChar("ri", 0); g_risky = false;
    }
    // Drawing holds the bus for tens of milliseconds, so only when something
    // changed, at most twice a second, and never in the middle of a frame.
    const bool busy = (g_mode == ON_MT) || g_preambleAt;
    if (!busy) {
        static uint32_t barSig = 0;
        const bool typing = g_cdirty && g_compose;
        if (((g_dirty || typing) && now - bodyAt > (typing ? 70 : 250)) || now - bodyAt > 20000) {
            g_dirty = false; g_cdirty = false; bodyAt = now; statusAt = now; render(); barSig = barSignature();
        } else if (now - statusAt > 2000) {
            statusAt = now;
            if (barSignature() != barSig) { barSig = barSignature(); renderBar(); }
        }
    }
    delay(1);
}
