// Duo shared state: the data the screens draw, and the small pure helpers that read it.
// Kept apart from the radio code so the screens can be compiled and rendered on a desktop.
#pragma once
#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define COL_BLACK 0x0000
#define COL_WHITE 0xFFFF
#define COL_GREEN 0x07E0
#define COL_CYAN  0x07FF
#define COL_AMBER 0xFD20
#define COL_MC    0xFD20   // MeshCore: orange
#define COL_MT    0x07E0   // Meshtastic: green
#define COL_RED   0xF800
#define COL_GREY  0x7BEF
#define COL_DGREY 0x2104

enum Screen : uint8_t { SCR_MSG = 0, SCR_NODES, SCR_MAP, SCR_COUNT };
static uint8_t g_screen = SCR_MSG;
static bool    g_dirty = true;
enum View : uint8_t { V_ALL = 0, V_MC, V_MT, V_COUNT };
static uint8_t g_view = V_ALL;                  // Messages and Nodes: blended, MeshCore only, Meshtastic only
static bool    g_safe = false;                  // last boot crashed: GPS and trackball interrupts stay off
static bool    g_risky = false;                 // the risky parts have been started
static const char* g_rst = "?";
static bool viewOk(bool mt) { return g_view == V_ALL || (g_view == V_MT) == mt; }

static bool g_diag = false;
static int  g_theme = 0;                       // t: cycles the look
static uint32_t g_toastUntil = 0;              // millis() until the theme name stays on screen
static int  g_msgOff = 0;                      // Chat scroll: how many messages are scrolled past (newest first)                    // d: show the scheduler counters strip
static bool     g_fix = false;
static double   g_lat = 0, g_lon = 0;
static int      g_sats = 0;
static uint32_t g_fixAt = 0, g_gpsLines = 0;

enum NodeType : uint8_t { NT_UNKNOWN = 0, NT_CHAT = 1, NT_REPEATER = 2, NT_ROOM = 3, NT_SENSOR = 4 };
struct Node {
    bool     used, mt, hasPos, dm;      // dm: we hold their key, so a private message can go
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
static const char* nodeLabel(const Node& n, char* buf, size_t cap) {
    if (n.name[0]) return n.name;
    if (n.sname[0]) return n.sname;
    if (n.mt) snprintf(buf, cap, "!%08x", (unsigned)n.id);
    else      snprintf(buf, cap, "%08x", (unsigned)n.id);
    return buf;
}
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

struct Msg { bool mt; uint8_t kind; int16_t rssi; uint32_t ms; char who[14]; char text[121];
             bool dm; uint8_t st; uint32_t id; uint32_t peer; char tag[10]; };   // kind 0 heard, 1 ours, 2 note; dm = private; st 0 none 1 sending 2 delivered 3 failed 4 waiting for key
static const int MAXMSG = 40;
static Msg g_msgs[MAXMSG];
static int g_nmsg = 0;
static uint32_t cTx, cFalse, cMcHeard, cMcRead, cMtHeard, cMtRead, cBad, cGlance, cCad;

static uint32_t g_glanceMs = 33;
static bool     g_glanceOn = true;
static bool g_compose = false, g_cdirty = false;
static uint8_t g_dest = 0;                       // 0 both, 1 MeshCore, 2 Meshtastic
static char g_txt[101]; static int g_txtLen = 0;
static uint32_t g_dmTo = 0;                      // compose: private message to this node (0 = public)
static bool     g_dmMt = false;
static char     g_dmName[17] = "";
// Touch: where things were drawn, so a tap can find what it landed on.
enum HitKind : uint8_t { H_TAB, H_VIEW, H_DEST, H_ROW, H_MSG, H_DOT, H_KEY };
struct Hit { int16_t x, y, w, h; uint8_t kind; int16_t arg; };
static Hit g_hits[64]; static int g_nhits = 0;
static void hit(int x, int y, int w, int h, uint8_t kind, int arg) {
    for (int i = 0; i < g_nhits; i++) { const Hit& o = g_hits[i]; if (o.x == x && o.y == y && o.w == w && o.h == h && o.kind == kind && o.arg == arg) return; }
    if (g_nhits < 64) g_hits[g_nhits++] = Hit{ (int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, kind, (int16_t)arg };
}
static uint8_t g_calib = 0;                      // touch calibration: 0 off, 1 tap top-left target, 2 tap bottom-right
static const char* g_calibNote = "";
static bool     g_touchOn = false, g_touchCal = false;
static int      g_traw0 = 0, g_traw1 = 0;        // last raw touch reading, for diagnostics
static bool     g_footer = true;                 // f: key guide strip along the bottom
static bool     g_help = false;                  // ?: full key list
static int      g_unread = 0;                    // messages that arrived while Chat was not in view
static bool     g_addChan = false;               // compose box is naming a new #channel
static char     g_mcTag[10] = "";                // MeshCore channel messages go to ("" = Public)

static float g_scales[] = { 0.5f, 1, 2, 5, 10, 25, 50, 100, 250, 500, 1000, 3000 };
static const int NSCALE = sizeof g_scales / sizeof g_scales[0];
static int  g_scaleIdx = 5;
static bool g_repOnly = false;
static int  g_row = 0;                  // selected row on the Nodes screen
static bool g_selValid = false, g_selMt = false; static uint32_t g_selId = 0;
static int sortedNodes(int* idx) {
    int n = 0;
    for (int i = 0; i < MAXNODES; i++) if (g_nodes[i].used && viewOk(g_nodes[i].mt)) idx[n++] = i;
    for (int a = 1; a < n; a++) {                    // newest first
        const int v = idx[a]; int b = a - 1;
        while (b >= 0 && g_nodes[idx[b]].lastMs < g_nodes[v].lastMs) { idx[b + 1] = idx[b]; b--; }
        idx[b + 1] = v;
    }
    return n;
}

// LiPo resting voltage to percent, a rough curve (the T-Deck's cell: 4.15 V full, 3.30 V empty).
static int battPct(uint32_t mv) {
    static const uint16_t v[] = { 3300, 3500, 3600, 3700, 3750, 3800, 3850, 3900, 3950, 4050, 4150 };
    static const uint8_t  p[] = {    0,    5,   10,   20,   30,   40,   50,   60,   70,   85,  100 };
    if (mv <= v[0]) return 0;
    if (mv >= v[10]) return 100;
    for (int i = 1; i < 11; i++) if (mv <= v[i]) return p[i - 1] + (int)((p[i] - p[i - 1]) * (mv - v[i - 1]) / (v[i] - v[i - 1]));
    return 100;
}
static uint32_t g_mvAvg = 0;
