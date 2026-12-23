// Duo screens, with themes. A theme is more than colors: it picks the shape of the cards, the
// style of the tabs and chips, the background, the top bar and the fonts.
// Everything is drawn into an off-screen 320x240 canvas and pushed to the panel in one go.
// The LCD's power is the backlight, not the pixels, so a nicer picture costs next to nothing.
#pragma once
#include <Adafruit_GFX.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <Fonts/FreeSansOblique9pt7b.h>
#include <Fonts/FreeSansBoldOblique9pt7b.h>
#include <Fonts/FreeMono9pt7b.h>
#include <Fonts/FreeMonoBold9pt7b.h>
#include "duo_state.h"

namespace UI {

constexpr uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
// t = 0..255, how much of b
static uint16_t mix(uint16_t a, uint16_t b, int t) {
    const int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31, br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
    return (uint16_t)((((ar * (255 - t) + br * t) / 255) << 11) | (((ag * (255 - t) + bg * t) / 255) << 5) | ((ab * (255 - t) + bb * t) / 255));
}
static int luma(uint16_t c) { return (((c >> 11) & 31) * 8 * 30 + ((c >> 5) & 63) * 4 * 59 + (c & 31) * 8 * 11) / 100; }
static uint16_t onCol(uint16_t fill) { return luma(fill) > 120 ? rgb(8, 8, 12) : rgb(250, 250, 252); }

enum PanelStyle : uint8_t { P_ROUND, P_SQUARE, P_CHAMFER, P_NEON, P_BRUTAL, P_BRACKET };
enum ChipStyle  : uint8_t { C_PILL, C_TAB, C_BRACKET, C_CHAMFER, C_NEON };
enum BgStyle    : uint8_t { B_FLAT, B_GRID, B_SCAN, B_SYNTH };
enum BarStyle   : uint8_t { T_FLAT, T_TRI, T_NEON, T_SOLID };

struct Theme {
    const char* name;
    uint16_t bg, bar, card, card2, line, txt, dim, acc, mc, mt, warn, bad;
    uint16_t ctxt, cdim;           // text on cards
    uint16_t barTxt, barDim;       // text on the top bar
    uint16_t deco;                 // grid / scanline / outline accent
    uint8_t  panel, chip, bgs, bars;
    bool     upper, edge, nameNet;
    const GFXfont* reg;
    const GFXfont* bold;
};

#define RGB(r,g,b) rgb(r,g,b)
static const Theme THEMES[] = {
  // name         bg              bar             card            card2           line            txt              dim              acc              mc               mt               warn             bad
  { "Slate",     RGB(8,12,20),   RGB(15,21,33),  RGB(23,30,45),  RGB(30,42,66),  RGB(44,54,74),  RGB(232,237,245),RGB(128,140,162),RGB(64,128,255), RGB(255,152,40), RGB(64,224,112), RGB(255,190,40), RGB(255,84,72),
                 RGB(232,237,245),RGB(128,140,162), RGB(232,237,245),RGB(128,140,162), RGB(20,28,42),
                 P_ROUND, C_PILL, B_FLAT, T_FLAT, false, true, true, &FreeSans9pt7b, &FreeSansBold9pt7b },
  { "Miami Vice",RGB(22,6,44),   RGB(40,8,70),   RGB(44,14,76),  RGB(62,20,100), RGB(255,70,170),RGB(255,244,252),RGB(190,150,225),RGB(255,150,60), RGB(255,80,180), RGB(0,232,236),  RGB(255,210,70), RGB(255,70,90),
                 RGB(255,244,252),RGB(200,160,235), RGB(255,244,252),RGB(200,160,235), RGB(255,70,170),
                 P_ROUND, C_PILL, B_SYNTH, T_TRI, false, false, true, &FreeSansOblique9pt7b, &FreeSansBoldOblique9pt7b },
  { "Tactical",  RGB(12,14,10),  RGB(22,26,18),  RGB(28,32,23),  RGB(40,46,32),  RGB(78,86,62),  RGB(226,220,192),RGB(142,140,114),RGB(196,176,96), RGB(236,172,48), RGB(120,214,96), RGB(236,172,48), RGB(226,80,60),
                 RGB(226,220,192),RGB(142,140,114), RGB(226,220,192),RGB(142,140,114), RGB(60,68,48),
                 P_SQUARE, C_BRACKET, B_FLAT, T_FLAT, true, true, true, &FreeMono9pt7b, &FreeMonoBold9pt7b },
  { "Futuristic",RGB(3,6,14),    RGB(5,12,26),   RGB(8,18,36),   RGB(12,30,58),  RGB(24,100,150),RGB(210,242,255),RGB(104,146,176),RGB(0,196,255),  RGB(255,150,60), RGB(64,255,200), RGB(255,200,60), RGB(255,80,100),
                 RGB(210,242,255),RGB(104,146,176), RGB(210,242,255),RGB(104,146,176), RGB(10,22,40),
                 P_CHAMFER, C_CHAMFER, B_GRID, T_NEON, false, true, true, &FreeSans9pt7b, &FreeSansBold9pt7b },
  { "Tron",      RGB(0,0,0),     RGB(2,6,12),    RGB(2,8,16),    RGB(4,18,34),   RGB(0,70,110),  RGB(228,250,255),RGB(90,150,176), RGB(0,214,255),  RGB(255,128,16), RGB(0,224,255),  RGB(255,180,40), RGB(255,60,60),
                 RGB(228,250,255),RGB(90,150,176), RGB(228,250,255),RGB(90,150,176), RGB(0,26,44),
                 P_NEON, C_NEON, B_GRID, T_NEON, false, false, true, &FreeSans9pt7b, &FreeSansBold9pt7b },
  { "Punk",      RGB(14,14,14),  RGB(255,28,136),RGB(238,232,214),RGB(255,244,120),RGB(10,10,10),  RGB(250,248,240),RGB(170,166,150),RGB(255,232,0),  RGB(255,28,136), RGB(176,240,0),  RGB(255,232,0),  RGB(255,60,60),
                 RGB(10,10,10),  RGB(90,86,72),     RGB(10,10,10),  RGB(60,10,34),     RGB(255,28,136),
                 P_BRUTAL, C_TAB, B_FLAT, T_SOLID, false, false, false, &FreeSansBold9pt7b, &FreeSansBold9pt7b },
  { "Phosphor",  RGB(0,6,2),     RGB(0,14,6),    RGB(0,16,8),    RGB(0,32,14),   RGB(0,96,44),   RGB(96,255,132), RGB(0,150,70),   RGB(96,255,132), RGB(255,176,0),  RGB(96,255,132), RGB(255,176,0),  RGB(255,80,60),
                 RGB(96,255,132),RGB(0,150,70),   RGB(96,255,132),RGB(0,150,70),   RGB(0,26,12),
                 P_SQUARE, C_BRACKET, B_SCAN, T_FLAT, true, false, true, &FreeMono9pt7b, &FreeMonoBold9pt7b },
  { "Night Red", RGB(0,0,0),     RGB(18,0,0),    RGB(26,2,2),    RGB(44,4,4),    RGB(80,10,10),  RGB(255,70,58),  RGB(130,28,24),  RGB(255,70,58),  RGB(255,120,40), RGB(210,24,60),  RGB(255,120,40), RGB(255,70,58),
                 RGB(255,70,58), RGB(130,28,24),  RGB(255,70,58), RGB(130,28,24),  RGB(40,0,0),
                 P_SQUARE, C_TAB, B_FLAT, T_FLAT, false, true, true, &FreeSans9pt7b, &FreeSansBold9pt7b },
  { "Daylight",  RGB(246,247,250),RGB(222,228,238),RGB(255,255,255),RGB(226,236,252),RGB(176,186,204),RGB(18,22,32), RGB(96,106,124), RGB(30,90,225),  RGB(214,96,0),   RGB(8,140,64),   RGB(200,120,0),  RGB(210,40,40),
                 RGB(18,22,32),  RGB(96,106,124), RGB(18,22,32),  RGB(70,80,98),   RGB(210,216,228),
                 P_ROUND, C_PILL, B_FLAT, T_FLAT, false, true, true, &FreeSans9pt7b, &FreeSansBold9pt7b },
};
static const int NTHEMES = sizeof THEMES / sizeof THEMES[0];
static const Theme* T = &THEMES[0];
static void setTheme(int i) { T = &THEMES[(i % NTHEMES + NTHEMES) % NTHEMES]; }

static GFXcanvas16* cv = nullptr;
static const int W = 320, H = 240, TOP = 28, PAD = 6;
static uint16_t netCol(bool mt) { return mt ? T->mt : T->mc; }
static int bottom() { return g_diag ? 212 : ((g_footer && !g_compose) ? 224 : 240); }

// ---- text helpers ------------------------------------------------------------------
static int tw(const char* s) { int16_t x, y; uint16_t w, h; cv->getTextBounds(s, 0, 0, &x, &y, &w, &h); return (int)w; }
static void font(bool bold) { cv->setFont(bold ? T->bold : T->reg); cv->setTextSize(1); }
static void text(int x, int base, const char* s, uint16_t col, bool bold = false) {
    font(bold); cv->setTextColor(col); cv->setCursor(x, base); cv->print(s);
}
static void tiny(int x, int y, const char* s, uint16_t col) {          // 6x8 built-in, top-left origin
    cv->setFont(NULL); cv->setTextSize(1); cv->setTextColor(col); cv->setCursor(x, y); cv->print(s);
}
static int tinyW(const char* s) { return (int)strlen(s) * 6; }
static void upr(const char* s, char* out, size_t cap) {
    size_t i = 0; for (; s[i] && i + 1 < cap; i++) out[i] = (T->upper && s[i] >= 'a' && s[i] <= 'z') ? (char)(s[i] - 32) : s[i];
    out[i] = 0;
}
// Cut with ".." so it fits maxW in the current font.
static void fit(const char* s, int maxW, char* out, size_t cap, bool bold = false) {
    font(bold);
    upr(s, out, cap);
    if (tw(out) <= maxW) return;
    size_t n = strlen(out);
    while (n > 1) { out[--n] = 0; char t[80]; snprintf(t, sizeof t, "%s..", out); if (tw(t) <= maxW) { snprintf(out, cap, "%s", t); return; } }
}
// Word wrap to at most maxLines lines; the last one ends in ".." when text is left over.
static int wrap(const char* t, int maxW, char lines[][64], int maxLines) {
    font(false);
    int n = 0; char cur[64]; cur[0] = 0;
    const char* p = t;
    while (*p == ' ') p++;
    while (*p && n < maxLines) {
        const char* e = p; while (*e && *e != ' ') e++;
        char word[48]; int wl = (int)(e - p); if (wl > 46) wl = 46; memcpy(word, p, wl); word[wl] = 0;
        char trial[128];
        if (cur[0]) snprintf(trial, sizeof trial, "%s %s", cur, word); else snprintf(trial, sizeof trial, "%s", word);
        if (tw(trial) <= maxW && strlen(trial) < 63) { snprintf(cur, sizeof cur, "%s", trial); p = e; while (*p == ' ') p++; continue; }
        if (cur[0]) { snprintf(lines[n++], 64, "%s", cur); cur[0] = 0; continue; }
        snprintf(cur, sizeof cur, "%s", word);
        while (tw(cur) > maxW && strlen(cur) > 1) cur[strlen(cur) - 1] = 0;
        p = e; while (*p == ' ') p++;
    }
    if (cur[0] && n < maxLines) snprintf(lines[n++], 64, "%s", cur);
    if (*p && n == maxLines) {
        char t2[80]; snprintf(t2, sizeof t2, "%s", lines[n - 1]);
        while (strlen(t2) > 1) { char t3[84]; snprintf(t3, sizeof t3, "%s..", t2); if (tw(t3) <= maxW) { snprintf(lines[n - 1], 64, "%s", t3); break; } t2[strlen(t2) - 1] = 0; }
    }
    return n;
}

// ---- shapes that change with the theme ------------------------------------------------------------
static void chamfer(int x, int y, int w, int h, int c, uint16_t fill, uint16_t under) {
    cv->fillRect(x, y, w, h, fill);
    cv->fillTriangle(x, y, x + c, y, x, y + c, under);
    cv->fillTriangle(x + w - 1, y + h - 1, x + w - 1 - c, y + h - 1, x + w - 1, y + h - 1 - c, under);
}
static void chamferLine(int x, int y, int w, int h, int c, uint16_t col) {
    cv->drawLine(x + c, y, x + w - 1, y, col);               cv->drawLine(x + w - 1, y, x + w - 1, y + h - 1 - c, col);
    cv->drawLine(x + w - 1 - c, y + h - 1, x, y + h - 1, col); cv->drawLine(x, y + h - 1, x, y + c, col);
    cv->drawLine(x, y + c, x + c, y, col);                   cv->drawLine(x + w - 1, y + h - 1 - c, x + w - 1 - c, y + h - 1, col);
}
static void corners(int x, int y, int w, int h, int l, uint16_t col) {   // L-shaped corner brackets
    cv->drawFastHLine(x, y, l, col);             cv->drawFastVLine(x, y, l, col);
    cv->drawFastHLine(x + w - l, y, l, col);     cv->drawFastVLine(x + w - 1, y, l, col);
    cv->drawFastHLine(x, y + h - 1, l, col);     cv->drawFastVLine(x, y + h - l, l, col);
    cv->drawFastHLine(x + w - l, y + h - 1, l, col); cv->drawFastVLine(x + w - 1, y + h - l, l, col);
}

// A card. `acc` is the network color; `mine` is a message from us; `sel` marks a selected row.
static void panel(int x, int y, int w, int h, uint16_t acc, bool mine, bool sel) {
    const uint16_t fill = (mine || sel) ? T->card2 : T->card;
    switch (T->panel) {
        case P_ROUND:
            cv->fillRoundRect(x, y, w, h, 6, fill);
            if (sel) cv->drawRoundRect(x, y, w, h, 6, T->acc);
            else if (T == &THEMES[1]) cv->drawRoundRect(x, y, w, h, 6, mix(T->card, acc, 150));
            if (T->edge) cv->fillRoundRect(mine ? x + w - 5 : x, y + 3, 5, h - 6, 2, acc);
            break;
        case P_SQUARE:
            cv->fillRect(x, y, w, h, fill);
            cv->drawRect(x, y, w, h, sel ? T->acc : T->line);
            if (T->edge) cv->fillRect(mine ? x + w - 3 : x, y, 3, h, acc);
            else corners(x, y, w, h, 5, acc);
            break;
        case P_CHAMFER:
            chamfer(x, y, w, h, 8, fill, T->bg);
            chamferLine(x, y, w, h, 8, sel ? T->acc : T->line);
            if (T->edge) cv->fillRect(mine ? x + w - 3 : x, y + 8, 3, h - 16, acc);
            corners(x, y, w, h, 0, acc);
            break;
        case P_NEON: {
            cv->fillRect(x, y, w, h, fill);
            const uint16_t c = sel ? T->acc : acc;
            cv->drawRect(x, y, w, h, c);
            cv->drawRect(x + 1, y + 1, w - 2, h - 2, mix(fill, c, 70));
            corners(x, y, w, h, 7, T->txt);
            break; }
        case P_BRUTAL: {
            const int fw = w - 4, fh = h - 4;
            cv->fillRect(x + 4, y + 4, fw, fh, sel ? T->acc : acc);          // hard offset shadow
            cv->fillRect(x, y, fw, fh, fill);
            cv->drawRect(x, y, fw, fh, T->line); cv->drawRect(x + 1, y + 1, fw - 2, fh - 2, T->line);
            // a strip of tape across the corner
            const uint16_t tape = rgb(236, 226, 150);
            cv->fillTriangle(x + fw - 26, y - 2, x + fw - 8, y - 2, x + fw - 20, y + 8, tape);
            cv->fillTriangle(x + fw - 8, y - 2, x + fw - 2, y + 8, x + fw - 20, y + 8, tape);
            break; }
        case P_BRACKET:
            cv->fillRect(x, y, w, h, fill);
            corners(x, y, w, h, 8, acc);
            break;
    }
}
static int chipW(const char* label) { font(true); return tw(label) + (T->chip == C_BRACKET ? 22 : 16); }
// A button-like label: tabs, the network selector, the compose chips.
static void chip(int x, int y, int h, int w, bool on, uint16_t col, const char* label, uint16_t offTxt) {
    const uint16_t fillTxt = onCol(col);
    switch (T->chip) {
        case C_PILL:
            if (on) cv->fillRoundRect(x, y, w, h, h / 2, col); else cv->drawRoundRect(x, y, w, h, h / 2, T->line);
            text(x + 8, y + h - 5, label, on ? fillTxt : offTxt, true); break;
        case C_TAB:
            if (on) { cv->fillRect(x, y, w, h, col); cv->drawRect(x, y, w, h, T->line); } else cv->drawRect(x, y, w, h, T->line);
            text(x + 8, y + h - 5, label, on ? fillTxt : offTxt, true); break;
        case C_BRACKET:
            if (on) { text(x, y + h - 5, "[", col, true); text(x + w - 8, y + h - 5, "]", col, true); }
            text(x + 11, y + h - 5, label, on ? col : offTxt, true); break;
        case C_CHAMFER:
            if (on) { chamfer(x, y, w, h, 6, col, T->bg); } else chamferLine(x, y, w, h, 6, T->line);
            text(x + 8, y + h - 5, label, on ? fillTxt : offTxt, true); break;
        case C_NEON:
            if (on) { cv->drawRect(x, y, w, h, col); cv->drawRect(x + 1, y + 1, w - 2, h - 2, mix(T->bg, col, 80)); }
            else cv->drawRect(x, y, w, h, T->line);
            text(x + 8, y + h - 5, label, on ? col : offTxt, true); break;
    }
}

// ---- small widgets ---------------------------------------------------------------------
static void bars(int x, int yBottom, int rssi, uint16_t col) {          // four signal bars
    const int lvl = rssi > -75 ? 4 : rssi > -90 ? 3 : rssi > -105 ? 2 : rssi > -120 ? 1 : 0;
    for (int i = 0; i < 4; i++) {
        const int h = 3 + i * 2;
        cv->fillRect(x + i * 4, yBottom - h, 3, h, i < lvl ? col : mix(T->card, T->dim, 80));
    }
}
static void battery(int x, int y, int pct, uint16_t dim) {
    const uint16_t col = pct < 15 ? T->bad : (pct < 35 ? T->warn : T->mt);
    cv->drawRoundRect(x, y, 24, 12, 3, dim);
    cv->fillRect(x + 24, y + 4, 2, 4, dim);
    const int w = (20 * pct) / 100;
    if (w > 0) cv->fillRoundRect(x + 2, y + 2, w, 8, 1, col);
}
static void badge(int x, int y, bool mt) {                              // MC / MT tag
    const uint16_t c = netCol(mt);
    if (T->panel == P_ROUND) cv->fillRoundRect(x, y, 22, 13, 3, c); else cv->fillRect(x, y, 22, 13, c);
    if (T->panel == P_BRUTAL || T->panel == P_NEON) cv->drawRect(x, y, 22, 13, T->panel == P_BRUTAL ? T->line : mix(T->bg, c, 90));
    tiny(x + 4, y + 3, mt ? "MT" : "MC", onCol(c));
}
static char typeChar(const Node& n) {
    switch (n.type) { case NT_REPEATER: return 'R'; case NT_CHAT: return 'C'; case NT_ROOM: return 'S'; case NT_SENSOR: return 'T'; default: return '?'; }
}
static const char* typeName(const Node& n) {
    switch (n.type) { case NT_REPEATER: return "Repeater"; case NT_CHAT: return "Chat"; case NT_ROOM: return "Room"; case NT_SENSOR: return "Sensor"; default: return "Node"; }
}

// ---- background and top bar ------------------------------------------------------------------------
static void drawBg() {
    cv->fillScreen(T->bg);
    switch (T->bgs) {
        case B_GRID:
            for (int x = 0; x < W; x += 20) cv->drawFastVLine(x, TOP, H - TOP, T->deco);
            for (int y = TOP; y < H; y += 20) cv->drawFastHLine(0, y, W, T->deco);
            break;
        case B_SCAN:
            for (int y = TOP; y < H; y += 3) cv->drawFastHLine(0, y, W, T->deco);
            break;
        case B_SYNTH: {                                                 // dusk gradient, a striped sun, a horizon
            for (int i = 0; i < 26; i++) cv->fillRect(0, TOP + i * 9, W, 9, mix(rgb(22, 6, 44), rgb(70, 14, 78), i * 255 / 26));
            const int sx = 160, sy = 196, r = 46;
            for (int i = 0; i < 9; i++) {
                const uint16_t c = mix(rgb(120, 24, 96), rgb(150, 50, 70), i * 255 / 9);
                const int y0 = sy - r + i * 10;
                for (int yy = y0; yy < y0 + 7 && yy < sy + 8; yy++) {
                    const int dy = yy - sy; const int hw = (int)sqrtf((float)(r * r - dy * dy > 0 ? r * r - dy * dy : 0));
                    if (hw > 0) cv->drawFastHLine(sx - hw, yy, 2 * hw, c);
                }
            }
            for (int i = 0; i < 6; i++) cv->drawFastHLine(0, 208 + i * i / 2 + i * 2, W, rgb(110, 20, 110));
            break; }
        default: break;
    }
}

static void drawStatus(uint32_t mv) {
    const int pct = battPct(mv);
    cv->fillRect(0, 0, W, TOP, T->bar);
    switch (T->bars) {
        case T_TRI:  cv->drawFastHLine(0, TOP - 3, W, rgb(255, 80, 180)); cv->drawFastHLine(0, TOP - 2, W, rgb(255, 150, 60)); cv->drawFastHLine(0, TOP - 1, W, rgb(0, 232, 236)); break;
        case T_NEON: cv->drawFastHLine(0, TOP - 2, W, mix(T->bar, T->acc, 90)); cv->drawFastHLine(0, TOP - 1, W, T->acc); break;
        case T_SOLID: cv->drawFastHLine(0, TOP - 1, W, T->line); cv->drawFastHLine(0, TOP - 2, W, T->line); break;
        default:     cv->drawFastHLine(0, TOP - 1, W, T->line); break;
    }
    battery(7, 8, pct, T->barDim);
    char b[24]; snprintf(b, sizeof b, "%d%%", pct);
    text(38, 19, b, pct < 15 ? T->bad : T->barTxt, T->panel == P_BRUTAL);
    uint16_t gcol = g_fix ? T->mt : (g_gpsLines ? T->warn : T->bad);
    if (g_safe) gcol = T->bad;
    if (T->bars == T_SOLID) gcol = T->barTxt;
    const int gx = 84;
    if (g_fix) cv->fillCircle(gx, 14, 4, gcol); else cv->drawCircle(gx, 14, 4, gcol);
    if (g_safe)          snprintf(b, sizeof b, "safe");
    else if (g_fix)      snprintf(b, sizeof b, "GPS %d", g_sats);
    else if (g_gpsLines) snprintf(b, sizeof b, "GPS --");
    else                 snprintf(b, sizeof b, "GPS ?");
    tiny(gx + 9, 10, b, g_fix ? T->barTxt : gcol);
    static const char* longNames[SCR_COUNT] = { "Chat", "Nodes", "Map" };
    static const char* shortNames[SCR_COUNT] = { "Msg", "Node", "Map" };           // wide fonts need the room
    const char* const* names = T->chip == C_BRACKET ? shortNames : longNames;
    char nm[SCR_COUNT][12]; int widths[SCR_COUNT], total = 0;
    for (int i = 0; i < SCR_COUNT; i++) { upr(names[i], nm[i], sizeof nm[i]); if (i == 0 && g_unread > 0) { char u[12]; snprintf(u, sizeof u, "%s %d", nm[i], g_unread > 99 ? 99 : g_unread); snprintf(nm[i], sizeof nm[i], "%s", u); } widths[i] = chipW(nm[i]); total += widths[i] + 2; }
    int x = W - PAD - total + 2;
    for (int i = 0; i < SCR_COUNT; i++) {
        chip(x, 4, 20, widths[i], i == g_screen, T->acc, nm[i], T->barDim);
        hit(x - 1, 0, widths[i] + 2, TOP, H_TAB, i);
        x += widths[i] + 2;
    }
}

// ---- network selector -------------------------------------------------------------------------
static void drawViewBar(int y, int count) {
    static const char* lab[V_COUNT] = { "All", "MeshCore", "Meshtastic" };
    const uint16_t col[V_COUNT] = { T->acc, T->mc, T->mt };
    int x = PAD;
    for (int i = 0; i < V_COUNT; i++) {
        char l[16]; upr(lab[i], l, sizeof l);
        const int w = chipW(l);
        chip(x, y, 20, w, i == g_view, col[i], l, i == 0 ? T->dim : col[i]);
        hit(x - 2, y - 3, w + 4, 26, H_VIEW, i);
        x += w + 5;
    }
    char b[24]; snprintf(b, sizeof b, "%d", count);
    tiny(W - PAD - tinyW(b), y + 6, b, T->dim);
}

// ---- Chat ----------------------------------------------------------------------------------------
static void drawCompose() {
    const int top = 140;
    cv->fillRect(0, top, W, H - top, T->bar == T->bg ? T->card : T->bar);
    cv->drawFastHLine(0, top, W, T->acc);
    if (T->bars == T_SOLID) { cv->fillRect(0, top, W, H - top, T->bg); cv->drawFastHLine(0, top, W, T->bar); cv->drawFastHLine(0, top + 1, W, T->bar); }
    static const char* lab[3] = { "Both", "MeshCore", "Meshtastic" };
    const uint16_t col[3] = { T->acc, T->mc, T->mt };
    tiny(PAD, top + 9, g_dmTo ? "DM" : "To", g_dmTo ? T->warn : T->dim);
    if (g_addChan) { text(PAD + 4, top + 19, "Join a MeshCore #channel", T->txt, true); }
    int x = 24;
    if (g_dmTo) {
        badge(x, top + 7, g_dmMt);
        char nm[28]; fit(g_dmName, 200, nm, sizeof nm, true);
        text(x + 28, top + 19, nm, netCol(g_dmMt), true);
    }
    for (int i = 0; i < 3 && !g_dmTo && !g_addChan; i++) {
        char l[16]; upr(lab[i], l, sizeof l);
        if (i == 1 && g_mcTag[0]) snprintf(l, sizeof l, "#%s", g_mcTag);
        const int w = chipW(l);
        chip(x, top + 4, 20, w, i == g_dest, col[i], l, i == 0 ? T->dim : col[i]);
        hit(x - 2, top + 1, w + 4, 26, H_DEST, i);
        x += w + 5;
    }
    const uint16_t boxFill = T->bars == T_SOLID ? T->card : T->bg;
    cv->fillRect(PAD, top + 30, W - 2 * PAD, 46, boxFill);
    if (T->panel == P_ROUND) { cv->fillRoundRect(PAD, top + 30, W - 2 * PAD, 46, 6, boxFill); cv->drawRoundRect(PAD, top + 30, W - 2 * PAD, 46, 6, T->line); }
    else cv->drawRect(PAD, top + 30, W - 2 * PAD, 46, T->line);
    const uint16_t inTxt = T->bars == T_SOLID ? T->ctxt : T->txt;
    char lines[2][64];
    char tmp[104]; snprintf(tmp, sizeof tmp, "%s", g_txt);
    int n = wrap(tmp, W - 2 * PAD - 16, lines, 2);
    if (n == 0) { lines[0][0] = 0; n = 1; }
    for (int i = 0; i < n; i++) text(PAD + 8, top + 48 + i * 18, lines[i], inTxt);
    {
        const int cx = PAD + 8 + (lines[n - 1][0] ? tw(lines[n - 1]) + 2 : 0);
        if (g_txtLen == 0) text(PAD + 8, top + 48, g_addChan ? "channel name" : "Type a message", T->bars == T_SOLID ? T->cdim : T->dim);
        cv->fillRect(cx, top + 36 + (n - 1) * 18, 2, 16, (T->bars == T_SOLID ? T->bar : T->acc));
    }
    tiny(PAD, top + 82, g_addChan ? "type the tag, no #   Enter: join   Del: back" : (g_dmTo ? "private message   Enter: send   Del: back" : "up/dn: network  left/right: #channel  Enter: send"), T->dim);
    char b[12]; snprintf(b, sizeof b, "%d/100", g_txtLen);
    tiny(W - PAD - tinyW(b), top + 82, b, T->dim);
}

static void drawMessages() {
    int shown = 0;
    for (int i = 0; i < g_nmsg; i++) if (g_msgs[i].kind == 2 || viewOk(g_msgs[i].mt)) shown++;
    drawViewBar(TOP + 4, shown);
    if (g_msgOff > 0) { char nb[20]; snprintf(nb, sizeof nb, "%d newer", g_msgOff > shown - 1 ? shown - 1 : g_msgOff); tiny(W - PAD - 40 - tinyW(nb), TOP + 10, nb, T->warn); }
    int y = TOP + 30;
    const int yMax = g_compose ? 134 : bottom() - 2;
    int drawn = 0, skip = g_msgOff;
    if (skip > shown - 1) skip = shown > 0 ? shown - 1 : 0;
    for (int i = 0; i < g_nmsg; i++) {
        const Msg& m = g_msgs[i];
        if (m.kind != 2 && !viewOk(m.mt)) continue;
        if (skip > 0) { skip--; continue; }
        if (m.kind == 2) {                                        // a note from the Duo itself
            if (y + 20 > yMax) break;
            char note[130]; upr(m.text, note, sizeof note);
            const int w = tinyW(note) + 20;
            if (T->panel == P_ROUND) cv->fillRoundRect((W - w) / 2, y, w, 18, 9, T->card); else { cv->fillRect((W - w) / 2, y, w, 18, T->card); cv->drawRect((W - w) / 2, y, w, 18, T->line); }
            tiny((W - w) / 2 + 10, y + 5, note, T->panel == P_BRUTAL ? T->ctxt : T->dim);
            y += 22; drawn++; continue;
        }
        char lines[3][64];
        const int n = wrap(m.text, W - 2 * PAD - 26, lines, 3);
        const int h = 38 + (n > 0 ? (n - 1) * 16 : 0) + 7;
        if (y + h > yMax) { if (drawn) break; }
        const bool mine = m.kind == 1;
        const uint16_t acc = netCol(m.mt);
        panel(PAD, y, W - 2 * PAD, h, acc, mine, false);
        hit(PAD, y, W - 2 * PAD, h, H_MSG, i);
        const int x0 = PAD + (mine ? 10 : 14);
        badge(x0, y + 6, m.mt);
        char who[24], age[12];
        fit(mine ? "You" : m.who, 140, who, sizeof who, true);
        if (mine && m.dm) { char w2[24]; snprintf(w2, sizeof w2, "To %s", m.who); fit(w2, 140, who, sizeof who, true); }
        font(true); const int nameW = tw(who);
        text(x0 + 28, y + 18, who, T->nameNet ? acc : T->ctxt, true);
        if (m.dm) {                                                 // private: a small DM flag after the name
            const int fx = x0 + 28 + nameW + 6;
            cv->fillRect(fx, y + 8, 16, 11, T->warn); tiny(fx + 2, y + 10, "DM", onCol(T->warn));
        }
        if (m.tag[0]) {                                              // a hashtag channel, not Public
            char tg[14]; snprintf(tg, sizeof tg, "#%s", m.tag);
            const int fx = x0 + 28 + nameW + 6 + (m.dm ? 22 : 0);
            if (fx + tinyW(tg) < W - 90) tiny(fx, y + 10, tg, T->nameNet ? T->cdim : T->cdim);
        }
        fmtAge(m.ms, age, sizeof age);
        const int xr = W - PAD - (mine ? 14 : 10) - (T->panel == P_BRUTAL ? 4 : 0);
        tiny(xr - tinyW(age), y + 9, age, T->cdim);
        if (!mine) bars(xr - tinyW(age) - 24, y + 17, m.rssi, T->nameNet ? acc : T->ctxt);
        else if (m.dm && m.st) {
            static const char* const SN[5] = { "", "sending", "delivered", "FAILED", "waiting for key" };
            char sb[20]; upr(SN[m.st > 4 ? 0 : m.st], sb, sizeof sb);
            tiny(xr - tinyW(age) - 8 - tinyW(sb), y + 9, sb, T->panel == P_BRUTAL ? T->ctxt : (m.st == 2 ? T->mt : (m.st == 3 ? T->bad : T->cdim)));
        }
        for (int k = 0; k < n; k++) text(x0, y + 37 + k * 16, lines[k], T->ctxt);
        y += h + 5; drawn++;
    }
    if (!shown) {
        char a[48]; upr(g_view == V_ALL ? "Listening on MeshCore and Meshtastic" : "Nothing heard on this network yet", a, sizeof a);
        font(false);
        text((W - tw(a)) / 2, 110, a, T->dim);
        char b[64]; upr("Enter to write   a to announce this node", b, sizeof b);
        tiny((W - tinyW(b)) / 2, 128, b, T->dim);
    }
    if (g_compose) drawCompose();
}

// ---- Nodes ------------------------------------------------------------------------------------------
static void drawNodes() {
    int idx[MAXNODES]; const int n = sortedNodes(idx);
    drawViewBar(TOP + 4, n);
    const int rowH = T->panel == P_BRUTAL ? 34 : 30;
    const int y0 = TOP + 30, yEnd = bottom();
    const int rows = (yEnd - y0) / rowH;
    if (!n) {
        char a[40]; upr("No nodes heard yet", a, sizeof a);
        text((W - tw(a)) / 2, 116, a, T->dim);
        char b[64]; upr("Adverts and NodeInfo fill this list as they arrive", b, sizeof b);
        tiny((W - tinyW(b)) / 2, 134, b, T->dim);
        return;
    }
    if (g_row >= n) g_row = n - 1;
    double clat = 0, clon = 0; bool gps = false;
    const bool have = ownPos(clat, clon, gps);
    const int first = max(0, min(g_row - rows / 2, n - rows));
    const bool cardRows = T->panel == P_BRUTAL || T->panel == P_NEON || T->panel == P_CHAMFER || T->panel == P_BRACKET;
    for (int r = 0; r < rows && first + r < n; r++) {
        const Node& nd = g_nodes[idx[first + r]];
        const int y = y0 + r * rowH;
        const bool sel = (first + r == g_row);
        hit(PAD, y, W - 2 * PAD, rowH, H_ROW, first + r);
        const uint16_t col = netCol(nd.mt);
        const bool lightCard = T->panel == P_BRUTAL;
        if (sel || cardRows) panel(PAD, y, W - 2 * PAD - 6, rowH - (T->panel == P_BRUTAL ? 2 : 4), col, false, sel);
        if (!sel && !cardRows && r) cv->drawFastHLine(PAD + 34, y - 2, W - 2 * PAD - 40, mix(T->bg, T->line, 110));
        const uint16_t nameCol = (sel && T->panel != P_ROUND && T->panel != P_SQUARE) || lightCard ? T->ctxt : T->txt;
        const uint16_t subCol  = lightCard ? T->cdim : T->dim;
        // type badge
        if (T->panel == P_BRUTAL) { cv->fillCircle(PAD + 17, y + 12, 10, col); cv->drawCircle(PAD + 17, y + 12, 10, T->line); }
        else cv->drawCircle(PAD + 17, y + 13, 11, col);
        char tc[2] = { typeChar(nd), 0 };
        font(true); { const int w = tw(tc); text(PAD + 17 - w / 2, y + (T->panel == P_BRUTAL ? 18 : 19), tc, T->panel == P_BRUTAL ? onCol(col) : col, true); }
        char tmp[14], nm[28];
        fit(nodeLabel(nd, tmp, sizeof tmp), 180, nm, sizeof nm);
        text(PAD + 36, y + 14, nm, nameCol);
        if (nd.dm) { const int fx = PAD + 36 + tw(nm) + 6; cv->fillRect(fx, y + 4, 16, 11, T->warn); tiny(fx + 2, y + 6, "DM", onCol(T->warn)); }
        char dist[12] = "", dir[4] = "", age[10], sub[56], ty[12];
        fmtAge(nd.lastMs, age, sizeof age);
        upr(typeName(nd), ty, sizeof ty);
        if (nd.hasPos && have) { float k, b, dx, dy; relTo(clat, clon, nd, k, b, dx, dy); fmtDist(k, dist, sizeof dist); snprintf(dir, sizeof dir, "%s", compass(b)); }
        if (dist[0]) snprintf(sub, sizeof sub, "%s  %s %s  %s ago", ty, dist, dir, age);
        else         snprintf(sub, sizeof sub, "%s  no position  %s ago", ty, age);
        tiny(PAD + 36, y + (T->panel == P_BRUTAL ? 17 : 19), sub, subCol);
        bars(W - PAD - 6 - 26, y + 13, nd.rssi, T->panel == P_BRUTAL ? T->ctxt : col);
        char rs[8]; snprintf(rs, sizeof rs, "%d", nd.rssi);
        tiny(W - PAD - 6 - 4 - tinyW(rs) + 2, y + (T->panel == P_BRUTAL ? 16 : 18), rs, subCol);
    }
    if (n > rows) {                                                      // scrollbar
        const int th = max(10, (yEnd - y0) * rows / n);
        const int ty = y0 + ((yEnd - y0 - th) * first) / max(1, n - rows);
        cv->fillRect(W - 4, ty, 3, th, T->line);
    }
}

// ---- Map ---------------------------------------------------------------------------------------------------
static void drawMap() {
    double clat, clon; bool gps;
    const int cx = 160, cy = 121, R = 71;
    if (!ownPos(clat, clon, gps)) {
        char a[40]; upr("No position yet", a, sizeof a);
        text((W - tw(a)) / 2, 112, a, T->dim);
        char b[64]; upr("Needs a GPS fix, or a node that shares its location", b, sizeof b);
        tiny((W - tinyW(b)) / 2, 130, b, T->dim);
        return;
    }
    const float scale = g_scales[g_scaleIdx];
    const uint16_t mapBg = T->panel == P_BRUTAL ? rgb(20, 20, 20) : mix(T->bg, T->card, 140);
    const uint16_t ring = mix(mapBg, T->line, 200), faint = mix(mapBg, T->line, 90);
    cv->fillCircle(cx, cy, R, mapBg);
    cv->drawCircle(cx, cy, R, ring);
    cv->drawCircle(cx, cy, R / 2, faint);
    cv->drawFastHLine(cx - R, cy, 2 * R, faint);
    cv->drawFastVLine(cx, cy - R, 2 * R, faint);
    if (T->panel == P_NEON || T->panel == P_CHAMFER) cv->drawCircle(cx, cy, R + 2, mix(T->bg, T->acc, 90));
    char b[40];
    fmtDist(scale, b, sizeof b);            tiny(cx + R + 4, cy - 4, b, T->dim);
    fmtDist(scale / 2, b, sizeof b);        tiny(cx + R / 2 + 3, cy + 3, b, mix(T->bg, T->dim, 150));
    tiny(cx - 2, cy - R - 10, "N", T->dim);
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
        if (abs(px - cx) > R || abs(py - cy) > R) continue;
        onMap++;
        hit(px - 9, py - 9, 18, 18, H_DOT, i);
        const uint16_t col = netCol(n.mt);
        if (n.type == NT_REPEATER) { if (T->panel == P_ROUND) cv->fillRoundRect(px - 4, py - 4, 9, 9, 2, col); else cv->fillRect(px - 4, py - 4, 9, 9, col); }
        else                       { cv->fillCircle(px, py, 3, col); }
        if (isSel) { cv->drawCircle(px, py, 8, T->txt); cv->drawCircle(px, py, 9, T->acc); }
    }
    cv->fillCircle(cx, cy, 3, T->txt); cv->drawCircle(cx, cy, 5, T->acc);      // us
    snprintf(b, sizeof b, "%d of %d", onMap, withPos);
    tiny(PAD, TOP + 6, b, T->dim);
    char g2[24]; upr(gps ? "from GPS" : "from node average", g2, sizeof g2);
    tiny(PAD, TOP + 16, g2, T->dim);
    char l1[24], l2[24]; upr("squares = repeaters", l1, sizeof l1); upr(g_repOnly ? "r: repeaters only" : "r: all nodes", l2, sizeof l2);
    tiny(W - PAD - tinyW(l1), TOP + 6, l1, T->dim);
    tiny(W - PAD - tinyW(l2), TOP + 16, l2, g_repOnly ? T->warn : T->dim);
    const int cyT = 194;
    const bool lightCard = T->panel == P_BRUTAL;
    if (sel) {
        const uint16_t col = netCol(sel->mt);
        panel(PAD, cyT, W - 2 * PAD, 30, col, false, false);
        char tmp[14], nm[28], dist[12], age[10], line[64], ty[12];
        fit(nodeLabel(*sel, tmp, sizeof tmp), 200, nm, sizeof nm, true);
        text(PAD + 14, cyT + 13, nm, lightCard ? T->ctxt : (T->nameNet ? col : T->txt), true);
        fmtDist(selKm, dist, sizeof dist); fmtAge(sel->lastMs, age, sizeof age); upr(typeName(*sel), ty, sizeof ty);
        snprintf(line, sizeof line, "%s  %s %s  %ddBm  %s ago", ty, dist, compass(selBrg), sel->rssi, age);
        tiny(PAD + 14, cyT + 18, line, lightCard ? T->cdim : T->dim);
        bars(W - PAD - 30, cyT + 18, sel->rssi, lightCard ? T->ctxt : col);
    } else {
        panel(PAD, cyT, W - 2 * PAD, 30, T->dim, false, false);
        char l1[48], l2[48]; upr("Up/down zoom   click picks the next node", l1, sizeof l1); upr("Nodes screen + click shows one here", l2, sizeof l2);
        tiny(PAD + 12, cyT + 5, l1, lightCard ? T->cdim : T->dim);
        tiny(PAD + 12, cyT + 16, l2, lightCard ? T->cdim : T->dim);
    }
}

// ---- diagnostics strip (d) and the theme name (t) ------------------------------------------------------------
static void drawDiag() {
    cv->fillRect(0, 214, W, 26, T->bar);
    char b[96];
    snprintf(b, sizeof b, "MC %lu/%lu  MT %lu/%lu  %s%lums h%lu m%lu tx%lu rst %s",
             (unsigned long)cMcRead, (unsigned long)cMcHeard, (unsigned long)cMtRead, (unsigned long)cMtHeard,
             g_glanceOn ? "GL" : "NOGL", (unsigned long)g_glanceMs, (unsigned long)cCad, (unsigned long)cFalse, (unsigned long)cTx, g_rst);
    tiny(PAD, 218, b, T->barDim);
    snprintf(b, sizeof b, "touch %s  raw %d,%d  cal %s", g_touchOn ? "ok" : "none", g_traw0, g_traw1, g_touchCal ? "yes" : "no");
    tiny(PAD, 229, b, T->barDim);
}
static void drawToast() {
    char nm[24]; upr(T->name, nm, sizeof nm);
    font(true);
    const int w = tw(nm) + 28, x = (W - w) / 2, y = 104;
    cv->fillRect(x - 2, y - 2, w + 4, 36, T->bg);
    cv->fillRect(x, y, w, 32, T->card2); cv->drawRect(x, y, w, 32, T->acc); cv->drawRect(x + 1, y + 1, w - 2, 30, T->acc);
    text(x + 14, y + 21, nm, T->txt, true);
}

struct KeyHint { const char* k; const char* v; uint8_t kc; };
static void drawFooter() {
    static const KeyHint chat[]  = { {"Enter","write",13}, {"p","reply",'p'}, {"m","net",'m'}, {"j","#chan",'j'}, {"t","theme",'t'}, {"h","help",'h'} };
    static const KeyHint nodes[] = { {"Enter","DM",13}, {"Click","map",1}, {"m","net",'m'}, {"a","advert",'a'}, {"t","theme",'t'}, {"h","help",'h'} };
    static const KeyHint map[]   = { {"Up/Dn","zoom",0}, {"Click","next",1}, {"r","repeaters",'r'}, {"t","theme",'t'}, {"h","help",'h'} };
    const KeyHint* h = g_screen == SCR_MSG ? chat : (g_screen == SCR_NODES ? nodes : map);
    const int n = g_screen == SCR_MAP ? 5 : 6;
    cv->fillRect(0, 226, W, 14, T->bar);
    cv->drawFastHLine(0, 226, W, T->line);
    int x = PAD;
    for (int i = 0; i < n; i++) {
        char k[14], v[14]; upr(h[i].k, k, sizeof k); upr(h[i].v, v, sizeof v);
        const int x0 = x;
        tiny(x, 230, k, T->acc == T->bar ? T->barTxt : T->acc); x += tinyW(k) + 4;
        tiny(x, 230, v, T->barDim);                               x += tinyW(v) + 8;
        if (h[i].kc) hit(x0 - 3, 220, x - x0 + 2, 20, H_KEY, h[i].kc);
    }
}
static void drawHelp() {
    static const KeyHint L[] = { {"Enter","write or DM",0}, {"p","reply to last DM",0}, {"m","switch network",0}, {"a","announce this node",0},
                                 {"j","join a #channel",0}, {"l","leave #channel",0}, {"c","clear chat",0}, {"r","repeaters only",0}, {"k","calibrate touch",0} };
    static const KeyHint R[] = { {"t","next theme",0}, {"f","key strip",0}, {"[ ]","brightness",0}, {"g","glance on/off",0},
                                 {"n","glance rate",0}, {"d","diagnostics",0}, {"x","reset safe mode",0}, {"h","this page",0}, {"","",0} };
    cv->fillRect(0, TOP, W, H - TOP, T->bg);
    panel(PAD, TOP + 4, W - 2 * PAD, H - TOP - 10, T->acc, false, false);
    char t[16]; upr("Keys", t, sizeof t);
    text(PAD + 14, TOP + 24, t, T->ctxt, true);
    for (int i = 0; i < 9; i++) {
        char k[14], v[28];
        upr(L[i].k, k, sizeof k); upr(L[i].v, v, sizeof v);
        tiny(PAD + 14, TOP + 34 + i * 12, k, T->panel == P_BRUTAL ? T->mc : T->acc); tiny(PAD + 14 + 38, TOP + 34 + i * 12, v, T->ctxt);
        upr(R[i].k, k, sizeof k); upr(R[i].v, v, sizeof v);
        tiny(176, TOP + 34 + i * 12, k, T->panel == P_BRUTAL ? T->mc : T->acc); tiny(176 + 38, TOP + 34 + i * 12, v, T->ctxt);
    }
    char b[64]; upr("Touch: tap, swipe left/right = screens", b, sizeof b);
    tiny(PAD + 14, TOP + 148, b, T->cdim);
    upr("Ball: left/right screens, up/down scroll", b, sizeof b);
    tiny(PAD + 14, TOP + 160, b, T->cdim);
    upr("Tap or press any key to close", b, sizeof b);
    tiny(PAD + 14, TOP + 174, b, T->ctxt);
}

static void drawCalib() {
    cv->fillScreen(T->bg);
    const int tx = g_calib == 1 ? 24 : 296, ty = g_calib == 1 ? 24 : 216;
    cv->drawCircle(tx, ty, 14, T->acc); cv->drawCircle(tx, ty, 6, T->acc);
    cv->drawFastHLine(tx - 22, ty, 44, T->acc); cv->drawFastVLine(tx, ty - 22, 44, T->acc);
    char a[40]; upr("Touch calibration", a, sizeof a);
    text((W - tw(a)) / 2, 100, a, T->txt, true);
    snprintf(a, sizeof a, g_calib == 1 ? "1 of 2: tap the top left target" : "2 of 2: tap the bottom right target");
    upr(a, a, sizeof a);
    font(false); text((W - tw(a)) / 2, 128, a, T->dim);
    if (g_calibNote[0]) { char n[40]; upr(g_calibNote, n, sizeof n); text((W - tw(n)) / 2, 156, n, T->warn); }
    char b[48]; upr("Any key to skip", b, sizeof b);
    tiny((W - tinyW(b)) / 2, 176, b, T->dim);
}
static void drawScreen(uint32_t mv) {
    if (g_calib) { drawCalib(); return; }
    g_nhits = 0;
    drawBg();
    if (g_screen == SCR_MSG) drawMessages();
    else if (g_screen == SCR_NODES) drawNodes();
    else drawMap();
    if (g_diag) drawDiag(); else if (g_footer && !g_compose) drawFooter();
    drawStatus(mv);
    if (g_help) drawHelp();
    if (millis() < g_toastUntil) drawToast();
}

}  // namespace UI
