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
// n glance interval, r repeaters only (Map).
#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <math.h>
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
static const int PIN_GPS_TX = 43, PIN_GPS_RX = 44;       // named from the ESP32's side
static const int PIN_TB_CLICK = 0, PIN_TB_UP = 3, PIN_TB_DOWN = 15, PIN_TB_LEFT = 1, PIN_TB_RIGHT = 2;
static const uint8_t KBD_ADDR = 0x55;
static const int TFT_CS = 12, TFT_DC = 11;

#define COL_BLACK 0x0000
#define COL_WHITE 0xFFFF
#define COL_GREEN 0x07E0
#define COL_CYAN  0x07FF
#define COL_AMBER 0xFD20
#define COL_RED   0xF800
#define COL_GREY  0x7BEF
#define COL_DGREY 0x2104

SPIClass spiBus(FSPI);
Adafruit_ST7789 tft(&spiBus, TFT_CS, TFT_DC, -1);
SX1262 radio = new Module(PIN_LORA_CS, PIN_LORA_DIO1, PIN_LORA_RST, PIN_LORA_BUSY, spiBus,
                          SPISettings(8000000, MSBFIRST, SPI_MODE0));
Preferences prefs;

// ---- the two networks -----------------------------------------------------
struct Net { const char* tag; float mhz; float bw; uint8_t sf; uint8_t sync; uint16_t pre; };
static const Net NET_MC = { "MC", 910.525f, 62.5f,  7, 0x12, 32 };
static const Net NET_MT = { "MT", 906.875f, 250.0f, 11, 0x2B, 16 };
static uint32_t g_glanceMs = 33;
static bool     g_glanceOn = true;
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
enum Screen : uint8_t { SCR_MSG = 0, SCR_NODES, SCR_MAP, SCR_COUNT };
static uint8_t g_screen = SCR_MSG;
static bool    g_dirty = true;

// ---- GPS (own position) -------------------------------------------------------
static bool     g_fix = false;
static double   g_lat = 0, g_lon = 0;
static int      g_sats = 0;
static uint32_t g_fixAt = 0, g_gpsLines = 0;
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
    if (strncmp(l + 3, "GGA", 3) != 0) return;
    char* f[10]; int n = 0; f[n++] = l;
    for (char* p = l; *p && n < 10; p++) if (*p == ',') { *p = 0; f[n++] = p + 1; }
    if (n < 8) return;
    if (f[6][0] > '0' && f[2][0] && f[4][0]) {
        const bool had = g_fix;
        g_lat = nmeaCoord(f[2], f[3][0]); g_lon = nmeaCoord(f[4], f[5][0]);
        g_sats = atoi(f[7]); g_fix = true; g_fixAt = millis();
        if (!had) g_dirty = true;
    }
}
static void gpsPoll() {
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
enum NodeType : uint8_t { NT_UNKNOWN = 0, NT_CHAT = 1, NT_REPEATER = 2, NT_ROOM = 3, NT_SENSOR = 4 };
struct Node {
    bool     used, mt, hasPos;
    uint8_t  type;
    uint32_t id;           // Meshtastic node number; MeshCore: first four bytes of the public key
    char     name[17];
    char     sname[5];
    int32_t  latE6, lonE6;
    int16_t  rssi;
    uint32_t lastMs, posMs;
};
static const int MAXNODES = 96;
static Node g_nodes[MAXNODES];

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
static const char* nodeLabel(const Node& n, char* buf, size_t cap) {
    if (n.name[0]) return n.name;
    if (n.sname[0]) return n.sname;
    if (n.mt) snprintf(buf, cap, "!%08x", (unsigned)n.id);
    else      snprintf(buf, cap, "%08x", (unsigned)n.id);
    return buf;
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
static bool ownPos(double& lat, double& lon, bool& fromGps) {
    if (g_fix) { lat = g_lat; lon = g_lon; fromGps = true; return true; }
    double sa = 0, so = 0; int c = 0;
    for (int i = 0; i < MAXNODES; i++) if (g_nodes[i].used && g_nodes[i].hasPos) { sa += g_nodes[i].latE6 / 1e6; so += g_nodes[i].lonE6 / 1e6; c++; }
    fromGps = false;
    if (!c) return false;
    lat = sa / c; lon = so / c; return true;
}
static void relTo(double clat, double clon, const Node& n, float& km, float& brg, float& dxKm, float& dyKm) {
    const double lat = n.latE6 / 1e6, lon = n.lonE6 / 1e6;
    dyKm = (float)((lat - clat) * 111.32);
    dxKm = (float)((lon - clon) * 111.32 * cos(clat * M_PI / 180.0));
    km = sqrtf(dxKm * dxKm + dyKm * dyKm);
    float b = atan2f(dxKm, dyKm) * 180.0f / (float)M_PI;
    if (b < 0) b += 360.0f;
    brg = b;
}
static const char* compass(float b) {
    static const char* p[8] = { "N", "NE", "E", "SE", "S", "SW", "W", "NW" };
    return p[((int)((b + 22.5f) / 45.0f)) % 8];
}
static void fmtDist(float km, char* b, size_t cap) {
    if (km < 1.0f)       snprintf(b, cap, "%dm", (int)(km * 1000.0f));
    else if (km < 10.0f) snprintf(b, cap, "%.1fkm", km);
    else                 snprintf(b, cap, "%dkm", (int)km);
}
static void fmtAge(uint32_t ms, char* b, size_t cap) {
    const uint32_t s = (millis() - ms) / 1000;
    if (s < 90) snprintf(b, cap, "%lus", (unsigned long)s);
    else if (s < 5400) snprintf(b, cap, "%lum", (unsigned long)(s / 60));
    else snprintf(b, cap, "%luh", (unsigned long)(s / 3600));
}

// ---- messages ---------------------------------------------------------------
struct Msg { bool mt; int16_t rssi; uint32_t ms; char who[14]; char text[121]; };
static const int MAXMSG = 24;
static Msg g_msgs[MAXMSG];
static int g_nmsg = 0;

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
static void addMsg(bool mt, const char* who, const char* text, int16_t rssi) {
    memmove(&g_msgs[1], &g_msgs[0], sizeof(Msg) * (MAXMSG - 1));
    Msg& m = g_msgs[0];
    m.mt = mt; m.rssi = rssi; m.ms = millis();
    asciiCopy(m.who, sizeof m.who, who);
    asciiCopy(m.text, sizeof m.text, text);
    if (g_nmsg < MAXMSG) g_nmsg++;
    g_dirty = true;
}

// ---- receive ------------------------------------------------------------------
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
    if (!MeshCore::decode(g_pk, g_mcd)) return;
    if (g_mcd.haveAdvert) {
        const MeshCore::Advert& a = g_mcd.adv;
        const uint32_t id = ((uint32_t)a.pubkey[0] << 24) | ((uint32_t)a.pubkey[1] << 16) | ((uint32_t)a.pubkey[2] << 8) | a.pubkey[3];
        Node* n = nodeFor(false, id);
        n->type = (a.nodeType >= 1 && a.nodeType <= 4) ? a.nodeType : NT_UNKNOWN;
        if (a.hasName) asciiCopy(n->name, sizeof n->name, a.name);
        if (a.hasLatLon) setPos(n, a.latE6, a.lonE6);
        n->rssi = g_pk.rssi; n->lastMs = millis();
        g_dirty = true;
        return;
    }
    if (!g_mcd.haveGroup) return;
    if (!firstTime(fnv(g_mcd.grp.sender, g_mcd.grp.text, g_mcd.grp.timestamp))) return;
    cMcRead++;
    addMsg(false, g_mcd.grp.sender, g_mcd.grp.text, g_pk.rssi);
}
static void handleMt() {
    cMtHeard++;
    if (!Meshtastic::decode(g_pk, g_mtd) || !g_mtd.haveData) return;
    const uint32_t from = g_mtd.hdr.from;
    Node* n = nodeFor(true, from);
    n->rssi = g_pk.rssi; n->lastMs = millis();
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

static float g_scales[] = { 0.5f, 1, 2, 5, 10, 25, 50, 100, 250, 500, 1000, 3000 };
static const int NSCALE = sizeof g_scales / sizeof g_scales[0];
static int  g_scaleIdx = 5;
static bool g_repOnly = false;
static int  g_row = 0;                  // selected row on the Nodes screen
static bool g_selValid = false, g_selMt = false; static uint32_t g_selId = 0;   // selected node on the Map

static int sortedNodes(int* idx) {
    int n = 0;
    for (int i = 0; i < MAXNODES; i++) if (g_nodes[i].used) idx[n++] = i;
    for (int a = 1; a < n; a++) {                    // newest first
        const int v = idx[a]; int b = a - 1;
        while (b >= 0 && g_nodes[idx[b]].lastMs < g_nodes[v].lastMs) { idx[b + 1] = idx[b]; b--; }
        idx[b + 1] = v;
    }
    return n;
}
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
    } else if (k == 'c') { g_nmsg = 0; g_dirty = true; }
    else if (k == 'g') { g_glanceOn = !g_glanceOn; if (!g_glanceOn && g_mode == ON_MT) goHome(); }
    else if (k == 'n') {
        static const uint32_t steps[] = { 33, 60, 100, 150 };
        int i = 0; while (i < 3 && steps[i] != g_glanceMs) i++;
        g_glanceMs = steps[(i + 1) % 4];
    } else if (k == 'r') { g_repOnly = !g_repOnly; g_dirty = true; }
}

static void pollTrackball() {
    static uint32_t at = 0, lu = 0, ld = 0, ll = 0, lr = 0; static bool wasDown = false;
    if (millis() - at < 70) return;
    at = millis();
    noInterrupts(); const uint32_t u = tbU, d = tbD, l = tbL, r = tbR; interrupts();
    const uint32_t du = u - lu, dd = d - ld, dl = l - ll, dr = r - lr;
    lu = u; ld = d; ll = l; lr = r;
    const uint32_t m = max(max(du, dd), max(dl, dr));
    if (m) {
        g_dirty = true;
        if (m == dl)      g_screen = (g_screen + SCR_COUNT - 1) % SCR_COUNT;
        else if (m == dr) g_screen = (g_screen + 1) % SCR_COUNT;
        else if (g_screen == SCR_NODES) {
            int idx[MAXNODES]; const int n = sortedNodes(idx);
            if (m == du) g_row = max(0, g_row - 1); else g_row = min(max(0, n - 1), g_row + 1);
        } else if (g_screen == SCR_MAP) {
            if (m == du) g_scaleIdx = max(0, g_scaleIdx - 1); else g_scaleIdx = min(NSCALE - 1, g_scaleIdx + 1);
        }
    }
    const bool down = digitalRead(PIN_TB_CLICK) == LOW;
    if (down && !wasDown) {
        g_dirty = true;
        if (g_screen == SCR_NODES) {
            int idx[MAXNODES]; const int n = sortedNodes(idx);
            if (g_row < n) { const Node& nd = g_nodes[idx[g_row]]; g_selValid = true; g_selMt = nd.mt; g_selId = nd.id; g_screen = SCR_MAP; }
        } else if (g_screen == SCR_MAP) selectNextOnMap();
    }
    wasDown = down;
}

// ---- screen ---------------------------------------------------------------------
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
    tft.setCursor(64, 3); tft.print(b);
    tft.setTextColor(COL_WHITE, COL_BLACK);
    snprintf(b, sizeof b, "%u.%02uV", (unsigned)(mv / 1000), (unsigned)((mv % 1000) / 10));
    tft.setCursor(124, 3); tft.print(b);
    if (g_fix) { tft.setTextColor(COL_GREEN, COL_BLACK); snprintf(b, sizeof b, "GPS %d", g_sats); }
    else if (g_gpsLines) { tft.setTextColor(COL_AMBER, COL_BLACK); snprintf(b, sizeof b, "GPS --"); }
    else { tft.setTextColor(COL_RED, COL_BLACK); snprintf(b, sizeof b, "GPS ?"); }
    tft.setCursor(166, 3); tft.print(b);
    static const char* names[SCR_COUNT] = { "MSG", "NODES", "MAP" };
    int x = 216;
    for (int i = 0; i < SCR_COUNT; i++) {
        const bool on = (i == g_screen);
        tft.setTextColor(on ? COL_BLACK : COL_GREY, on ? COL_WHITE : COL_BLACK);
        tft.setCursor(x, 3); tft.print(names[i]);
        x += (int)strlen(names[i]) * 6 + 6;
    }
    tft.setTextColor(COL_GREY, COL_BLACK);
    snprintf(b, sizeof b, "%s %lums %luus  looks %lu hits %lu miss %lu", g_glanceOn ? "GLANCE" : "NO GLANCE",
             (unsigned long)g_glanceMs, (unsigned long)(cGlance > cCad ? g_glanceUsTotal / (cGlance - cCad) : 0),
             (unsigned long)cGlance, (unsigned long)cCad, (unsigned long)cFalse);
    tft.setCursor(4, 13); tft.print(b);
    tft.drawFastHLine(0, 22, 320, COL_GREY);
}

static void drawMessages() {
    tft.fillRect(0, 23, 320, 217, COL_BLACK);
    int y = 26;
    const uint32_t now = millis();
    for (int i = 0; i < g_nmsg && y < 226; i++) {
        const Msg& m = g_msgs[i];
        char head[64], age[12];
        fmtAge(m.ms, age, sizeof age);
        snprintf(head, sizeof head, "%s %s  %ddBm  %s", m.mt ? "MT" : "MC", m.who, m.rssi, age);
        tft.setTextSize(1);
        tft.setTextColor(m.mt ? COL_GREEN : COL_CYAN, COL_BLACK);
        tft.setCursor(4, y); tft.print(head);
        y += 9;
        char l1[54], l2[54];
        const size_t n = strlen(m.text);
        const size_t c1 = n < 52 ? n : 52;
        memcpy(l1, m.text, c1); l1[c1] = 0;
        tft.setTextColor(COL_WHITE, COL_BLACK);
        tft.setCursor(4, y); tft.print(l1); y += 9;
        if (n > 52 && y < 226) {
            const size_t c2 = n - 52 < 52 ? n - 52 : 52;
            memcpy(l2, m.text + 52, c2); l2[c2] = 0;
            tft.setCursor(4, y); tft.print(l2); y += 9;
        }
        y += 4;
    }
    (void)now;
    if (!g_nmsg) {
        tft.setTextSize(1); tft.setTextColor(COL_GREY, COL_BLACK);
        tft.setCursor(4, 40); tft.print("Listening on MeshCore and Meshtastic. Nothing heard yet.");
        tft.setCursor(4, 54); tft.print("Trackball left/right: screens.  [ ] backlight  c clear");
    }
}

static char typeChar(const Node& n) {
    switch (n.type) { case NT_REPEATER: return 'R'; case NT_CHAT: return 'C'; case NT_ROOM: return 'S'; case NT_SENSOR: return 'T'; default: return '?'; }
}

static void drawNodes() {
    tft.fillRect(0, 23, 320, 217, COL_BLACK);
    int idx[MAXNODES]; const int n = sortedNodes(idx);
    tft.setTextSize(1);
    if (!n) {
        tft.setTextColor(COL_GREY, COL_BLACK);
        tft.setCursor(4, 40); tft.print("No nodes heard yet. MeshCore adverts and Meshtastic");
        tft.setCursor(4, 52); tft.print("NodeInfo frames fill this list as they arrive.");
        return;
    }
    if (g_row >= n) g_row = n - 1;
    double clat = 0, clon = 0; bool gps = false;
    const bool have = ownPos(clat, clon, gps);
    tft.setTextColor(COL_GREY, COL_BLACK);
    tft.setCursor(4, 26);
    tft.print(have && !gps ? "T N Name             Dist  Dir  Age  dBm  (from node average)" : "T N Name             Dist  Dir  Age  dBm");
    const int rows = 17, first = max(0, min(g_row - rows / 2, n - rows));
    for (int r = 0; r < rows && first + r < n; r++) {
        const Node& nd = g_nodes[idx[first + r]];
        char tmp[14], dist[10] = "--", dir[4] = "", age[10], line[56];
        const char* nm = nodeLabel(nd, tmp, sizeof tmp);
        if (nd.hasPos && have) { float k, b, dx, dy; relTo(clat, clon, nd, k, b, dx, dy); fmtDist(k, dist, sizeof dist); snprintf(dir, sizeof dir, "%s", compass(b)); }
        fmtAge(nd.lastMs, age, sizeof age);
        snprintf(line, sizeof line, "%c %s %-16.16s %5s %-2s %4s %4d", typeChar(nd), nd.mt ? "M" : "C", nm, dist, dir, age, nd.rssi);
        const bool sel = (first + r == g_row);
        const int y = 38 + r * 11;
        tft.fillRect(0, y - 1, 320, 11, sel ? COL_WHITE : COL_BLACK);
        tft.setTextColor(sel ? COL_BLACK : (nd.mt ? COL_GREEN : COL_CYAN), sel ? COL_WHITE : COL_BLACK);
        tft.setCursor(4, y); tft.print(line);
    }
}

static void drawMap() {
    tft.fillRect(0, 23, 320, 217, COL_BLACK);
    double clat, clon; bool gps;
    const int cx = 160, cy = 112, R = 84;
    tft.setTextSize(1);
    if (!ownPos(clat, clon, gps)) {
        tft.setTextColor(COL_GREY, COL_BLACK);
        tft.setCursor(4, 40); tft.print("No position yet. The map needs a GPS fix or at least one");
        tft.setCursor(4, 52); tft.print("node that has shared its position.");
        return;
    }
    const float scale = g_scales[g_scaleIdx];
    tft.drawCircle(cx, cy, R, COL_GREY);
    tft.drawCircle(cx, cy, R / 2, COL_DGREY);
    tft.drawFastHLine(cx - 4, cy, 9, COL_WHITE); tft.drawFastVLine(cx, cy - 4, 9, COL_WHITE);
    char b[40];
    fmtDist(scale, b, sizeof b);
    tft.setTextColor(COL_GREY, COL_BLACK); tft.setCursor(cx + R + 4 > 280 ? 280 : cx + R + 4, cy - 4); tft.print(b);
    fmtDist(scale / 2, b, sizeof b);
    tft.setTextColor(COL_DGREY + 0x2104, COL_BLACK); tft.setCursor(cx + R / 2 + 3, cy + 3); tft.print(b);
    tft.setTextColor(COL_GREY, COL_BLACK); tft.setCursor(cx - 3, cy - R - 10); tft.print("N");

    int onMap = 0, withPos = 0;
    const Node* sel = nullptr; float selKm = 0, selBrg = 0;
    for (int i = 0; i < MAXNODES; i++) {
        const Node& n = g_nodes[i];
        if (!n.used || !n.hasPos) continue;
        if (g_repOnly && n.type != NT_REPEATER) continue;
        withPos++;
        float km, brg, dx, dy; relTo(clat, clon, n, km, brg, dx, dy);
        const bool isSel = g_selValid && n.mt == g_selMt && n.id == g_selId;
        if (isSel) { sel = &n; selKm = km; selBrg = brg; }
        const int px = cx + (int)(dx / scale * R), py = cy - (int)(dy / scale * R);
        if (abs(px - cx) > R + 2 || abs(py - cy) > R + 2) continue;
        onMap++;
        const uint16_t col = n.mt ? COL_GREEN : COL_CYAN;
        if (n.type == NT_REPEATER) tft.fillRect(px - 3, py - 3, 7, 7, col);
        else                       tft.fillCircle(px, py, 2, col);
        if (isSel) tft.drawCircle(px, py, 7, COL_WHITE);
    }
    tft.setTextColor(COL_GREY, COL_BLACK);
    snprintf(b, sizeof b, "%d of %d%s", onMap, withPos, g_repOnly ? " rptr" : "");
    tft.setCursor(4, 26); tft.print(b);
    tft.setCursor(4, 36); tft.print(gps ? "GPS" : "avg");
    tft.setCursor(228, 26); tft.print("square=rptr");
    tft.setCursor(228, 36); tft.print("[r] rptr only");
    tft.drawFastHLine(0, 212, 320, COL_DGREY);
    if (sel) {
        char tmp[14], dist[10], age[10], line[60];
        fmtDist(selKm, dist, sizeof dist); fmtAge(sel->lastMs, age, sizeof age);
        tft.setTextColor(sel->mt ? COL_GREEN : COL_CYAN, COL_BLACK);
        snprintf(line, sizeof line, "%s %c %s", sel->mt ? "MT" : "MC", typeChar(*sel), nodeLabel(*sel, tmp, sizeof tmp));
        tft.setCursor(4, 216); tft.print(line);
        tft.setTextColor(COL_WHITE, COL_BLACK);
        snprintf(line, sizeof line, "%s %s  %ddBm  heard %s ago", dist, compass(selBrg), sel->rssi, age);
        tft.setCursor(4, 228); tft.print(line);
    } else {
        tft.setTextColor(COL_GREY, COL_BLACK);
        tft.setCursor(4, 216); tft.print("Up/down zoom, click picks the next node.");
        tft.setCursor(4, 228); tft.print("Nodes screen + click shows one here.");
    }
}

static void drawBody() {
    if (g_screen == SCR_MSG) drawMessages();
    else if (g_screen == SCR_NODES) drawNodes();
    else drawMap();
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
    pinMode(PIN_TB_CLICK, INPUT_PULLUP);
    pinMode(PIN_TB_UP, INPUT_PULLUP);    attachInterrupt(PIN_TB_UP, isrU, CHANGE);
    pinMode(PIN_TB_DOWN, INPUT_PULLUP);  attachInterrupt(PIN_TB_DOWN, isrD, CHANGE);
    pinMode(PIN_TB_LEFT, INPUT_PULLUP);  attachInterrupt(PIN_TB_LEFT, isrL, CHANGE);
    pinMode(PIN_TB_RIGHT, INPUT_PULLUP); attachInterrupt(PIN_TB_RIGHT, isrR, CHANGE);
    Serial1.setRxBufferSize(512);
    Serial1.begin(38400, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);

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
    drawStatus(); drawBody();
}

void loop() {
    schedulerTick();
    gpsPoll();
    pollKeyboard();
    pollTrackball();
    static uint32_t statusAt = 0, bodyAt = 0;
    const uint32_t now = millis();
    // Drawing holds the bus for tens of milliseconds, so only when something
    // changed, at most twice a second, and never in the middle of a frame.
    const bool busy = (g_mode == ON_MT) || g_preambleAt;
    if (!busy) {
        if ((g_dirty && now - bodyAt > 250) || now - bodyAt > 20000) { g_dirty = false; bodyAt = now; drawStatus(); statusAt = now; drawBody(); }
        else if (now - statusAt > 1000) { drawStatus(); statusAt = now; }
    }
    delay(1);
}
