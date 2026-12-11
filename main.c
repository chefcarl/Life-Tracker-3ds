/*
 * LifeTracker 3DS - an MTG life counter for the (New) Nintendo 3DS.
 * libctru + citro2d. Mirrors the browser preview design.
 *
 * Bottom screen: one square per player, each facing its player around the
 * table. Tap left/right for -1/+1 (hold to repeat). Swipe sideways for
 * commander damage, swipe "up" (towards the middle) for colour settings.
 * Top screen: logo over a glowing, spinning d20; the shared dice table for
 * the high roll; the life squares while commander damage is open.
 */
#include <3ds.h>
#include <citro2d.h>

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "audio.h"
#include "dice.h"
#include "game.h"

#define PI_F 3.14159265f
#define SAVE_DIR      "sdmc:/3ds/LifeTracker3DS"
#define SAVE_PATH     SAVE_DIR "/state.bin"
#define SETTINGS_PATH SAVE_DIR "/settings.bin"
#define GAP   4.0f
#define RAD   10.0f
#define Z     0.5f

/* ------------------------------------------------------------------ colours */
static const char *COL_NAME[NUM_COLORS] = { "Red", "Blue", "Green", "Purple", "Orange", "Teal", "Pink", "Gold", "Gray", "Black" };
static const u32 COL_HEX[NUM_COLORS] = { 0xec2f3b, 0x2d7ff9, 0x1fbf5a, 0x9b4dff, 0xff7a1a, 0x00bfae, 0xff3d9a, 0xf5b800, 0x7c8591, 0x2b2b33 };
static const u32 PASTEL[7] = { 0xffc4d6, 0xffd9b3, 0xfff1a8, 0xc9f2c7, 0xbfe6ff, 0xd9ccff, 0xffcdef };
#define HEX_BG    0x0e0e11
#define HEX_TABLE 0x17171c
#define HEX_TEXT  0xf4f4f4
#define HEX_HI    0xffd54f
#define HEX_GREY  0x2c2c31
#define HEX_GREYE 0x3b3b42
#define HEX_INK   0x141414

static float GA = 1.0f;   /* global alpha multiplier, used for fades */

static u32 C(u32 hex, float a)
{
    a *= GA;
    if (a < 0) a = 0; if (a > 1) a = 1;
    return C2D_Color32((hex >> 16) & 255, (hex >> 8) & 255, hex & 255, (u8)(a * 255));
}
static u32 Crgb(int r, int g, int b, float a)
{
    a *= GA;
    if (a < 0) a = 0; if (a > 1) a = 1;
    if (r < 0) r = 0; if (r > 255) r = 255; if (g < 0) g = 0; if (g > 255) g = 255; if (b < 0) b = 0; if (b > 255) b = 255;
    return C2D_Color32(r, g, b, (u8)(a * 255));
}
static u32 shadeHex(u32 hex, float f)
{
    int r = (int)(((hex >> 16) & 255) * f), g = (int)(((hex >> 8) & 255) * f), b = (int)((hex & 255) * f);
    return (r << 16) | (g << 8) | b;
}
static u32 hsl(float h, float s, float l, float a)
{
    h = fmodf(h, 360); if (h < 0) h += 360;
    float c = (1 - fabsf(2 * l - 1)) * s, x = c * (1 - fabsf(fmodf(h / 60, 2) - 1)), m = l - c / 2, r, g, b;
    if (h < 60) { r = c; g = x; b = 0; } else if (h < 120) { r = x; g = c; b = 0; } else if (h < 180) { r = 0; g = c; b = x; }
    else if (h < 240) { r = 0; g = x; b = c; } else if (h < 300) { r = x; g = 0; b = c; } else { r = c; g = 0; b = x; }
    return Crgb((int)((r + m) * 255), (int)((g + m) * 255), (int)((b + m) * 255), a);
}
static float frand(void) { return (float)rand() / (float)RAND_MAX; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* ------------------------------------------------------------------- state */
static Game    G;
static History H;
static Die     DICE[DIE_MAX_PLAYERS];
static bool    g_sound = true;

static C2D_TextBuf     g_buf;
static C2D_Font        g_font = NULL;       /* JSL Blackletter (falls back to system font) */
static float           g_fontLF = 30, g_sysLF = 30;
static C2D_SpriteSheet g_nums = NULL;       /* printed Boots digits */

static int view  = -1;    /* commander damage: index of the damaged player */
static int editP = -1;    /* colour settings open for this player */

typedef struct { bool on; int i, mode, dir; float q, from, to, w, sx, sy; bool drag; u64 t0; } CmdrT;   /* mode 0 open, 1 close */
typedef struct { bool on; int i; float p, from, to; bool drag; u64 t0; } SlideT;
typedef struct { bool on; int mode, i; float sx, sy, ang; } SwipeT;
static CmdrT  CT;
static SlideT SL;
static SwipeT SD;

typedef struct { float x, y, r, rot; u64 born, life; u32 col; } Star;
#define MAX_STARS 90
typedef struct {
    bool on; int phase;        /* 0 rolling, 1 tie, 2 win */
    int round, win;
    bool set[DIE_MAX_PLAYERS], tied[DIE_MAX_PLAYERS];
    u64 t0[DIE_MAX_PLAYERS], tieAt, winAt;
    char msg[48];
    Star bs[MAX_STARS], ts[MAX_STARS];
    int nbs, nts;
} RollT;
static RollT RA;

static const char *LOSS[] = { "Mana Flooded.", "Out.", "Chudmaxxing.", "Combo missed.", "Unwound.", "Ran out of answers.",
                              "Oops!", "Forgot to untap.", "Countered.", "Milled out.", "Burned out.", "Not enough Lands." };
#define NUM_LOSS ((int)(sizeof LOSS / sizeof LOSS[0]))
static int omK[MAX_PLAYERS] = { -1, -1, -1, -1 };
static u64 omT[MAX_PLAYERS];
static float glf[MAX_PLAYERS] = { -1, -1, -1, -1 };

static bool menuOpen = false;
static int  menuSel = 0, menuPlayers = 4, menuLifeIdx = 3;
static const int LIFE_OPTS[] = { 20, 25, 30, 40 };
enum { MI_RESUME, MI_NEW, MI_PLAYERS, MI_LIFE, MI_HIGHROLL, MI_SOUND, MI_EXIT, MI_COUNT };

static int   tp = -1, tsgn = 0, thalf = 0;
static float tsx, tsy, lastPx, lastPy;
static u64   tt0, tlr;
static bool  moved, repeating;

static int  lastKey = -1;
static u64  lastChange = 0;
static bool dirty = false;
static u64  dirtyAt = 0;
static u64  quickRollAt = 0;
static u64  g_start = 0;      /* app start: keeps animation times small enough for float maths */

static void markDirty(u64 now) { dirty = true; dirtyAt = now; }

/* ---------------------------------------------------------------- geometry */
typedef struct { float x, y, w, h; } Rect;

static Rect prect(int n, int i)
{
    Rect r;
    if (n == 2)      r = (Rect){ i * 160.0f, 0, 160, 240 };
    else if (n == 3) r = i < 2 ? (Rect){ i * 160.0f, 0, 160, 120 } : (Rect){ 0, 120, 320, 120 };
    else             r = (Rect){ (i % 2) * 160.0f, (i / 2) * 120.0f, 160, 120 };
    r.x += GAP / 2; r.y += GAP / 2; r.w -= GAP; r.h -= GAP;
    return r;
}
static float angOf(int i)  { if (G.numPlayers == 2) return i == 0 ? PI_F / 2 : -PI_F / 2; return i < 2 ? PI_F : 0; }
static bool  sideOf(int i) { (void)i; return G.numPlayers == 2; }
static bool  editFlip(int i) { return G.numPlayers != 2 && i < 2; }
static Rect drect(int i)
{
    Rect r = prect(G.numPlayers, i);
    if (!sideOf(i)) return r;
    return (Rect){ r.x + r.w / 2 - r.h / 2, r.y + r.h / 2 - r.w / 2, r.h, r.w };
}
static void toLocal(int i, float dx, float dy, float *lx, float *ly)
{
    float a = -angOf(i), c = cosf(a), s = sinf(a);
    *lx = dx * c - dy * s;
    *ly = dx * s + dy * c;
}
static bool inRect(float x, float y, float rx, float ry, float rw, float rh) { return x >= rx && x < rx + rw && y >= ry && y < ry + rh; }

/* view matrix stack */
static C3D_Mtx mstack[16];
static int msp = 0;
static void push(void) { if (msp < 16) C2D_ViewSave(&mstack[msp++]); }
static void pop(void)  { if (msp > 0) C2D_ViewRestore(&mstack[--msp]); }
static void rotAbout(float cx, float cy, float a) { C2D_ViewTranslate(cx, cy); C2D_ViewRotate(a); C2D_ViewTranslate(-cx, -cy); }
static void orient(int i) { if (angOf(i) != 0) { Rect r = prect(G.numPlayers, i); rotAbout(r.x + r.w / 2, r.y + r.h / 2, angOf(i)); } }

/* ------------------------------------------------------------- primitives */
static void rect(float x, float y, float w, float h, u32 c) { C2D_DrawRectSolid(x, y, Z, w, h, c); }

static void quarter(float cx, float cy, float r, float a0, u32 c)
{
    const int seg = 6;
    for (int k = 0; k < seg; k++) {
        float a1 = a0 + (PI_F / 2) * k / seg, a2 = a0 + (PI_F / 2) * (k + 1) / seg;
        C2D_DrawTriangle(cx, cy, c, cx + cosf(a1) * r, cy + sinf(a1) * r, c, cx + cosf(a2) * r, cy + sinf(a2) * r, c, Z);
    }
}
/* rounded rectangle from non-overlapping pieces, so translucent colours work */
static void rrect(float x, float y, float w, float h, float r, u32 c)
{
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    rect(x, y + r, w, h - 2 * r, c);
    rect(x + r, y, w - 2 * r, r, c);
    rect(x + r, y + h - r, w - 2 * r, r, c);
    quarter(x + r, y + r, r, PI_F, c);
    quarter(x + w - r, y + r, r, -PI_F / 2, c);
    quarter(x + w - r, y + h - r, r, 0, c);
    quarter(x + r, y + h - r, r, PI_F / 2, c);
}
static void line(float x0, float y0, float x1, float y1, float t, u32 c) { C2D_DrawLine(x0, y0, c, x1, y1, c, t, Z); }

/* radial fan: centre colour -> edge colour */
static void fan(float cx, float cy, float r, u32 c0, u32 c1)
{
    const int seg = 28;
    for (int k = 0; k < seg; k++) {
        float a1 = 2 * PI_F * k / seg, a2 = 2 * PI_F * (k + 1) / seg;
        C2D_DrawTriangle(cx, cy, c0, cx + cosf(a1) * r, cy + sinf(a1) * r, c1, cx + cosf(a2) * r, cy + sinf(a2) * r, c1, Z);
    }
}
static void ring(float cx, float cy, float r1, float r2, u32 c1, u32 c2)
{
    const int seg = 28;
    for (int k = 0; k < seg; k++) {
        float a1 = 2 * PI_F * k / seg, a2 = 2 * PI_F * (k + 1) / seg;
        float ax = cosf(a1), ay = sinf(a1), bx = cosf(a2), by = sinf(a2);
        C2D_DrawTriangle(cx + ax * r1, cy + ay * r1, c1, cx + ax * r2, cy + ay * r2, c2, cx + bx * r2, cy + by * r2, c2, Z);
        C2D_DrawTriangle(cx + ax * r1, cy + ay * r1, c1, cx + bx * r2, cy + by * r2, c2, cx + bx * r1, cy + by * r1, c1, Z);
    }
}
static void star5(float x, float y, float R, float rot, u32 c)
{
    if (R < 0.4f) return;
    float px[10], py[10];
    for (int k = 0; k < 10; k++) {
        float a = rot + k * PI_F / 5, q = (k % 2) ? R * 0.42f : R;
        px[k] = x + cosf(a) * q; py[k] = y + sinf(a) * q;
    }
    for (int k = 0; k < 10; k++) {
        int n = (k + 1) % 10;
        C2D_DrawTriangle(x, y, c, px[k], py[k], c, px[n], py[n], c, Z);
    }
}
static void rainbow(float x, float y, float w, float h, float tt, int strips)
{
    for (int k = 0; k < strips; k++) {
        float h0 = k * 360.0f / strips - tt * 55, h1 = (k + 1) * 360.0f / strips - tt * 55;
        u32 c0 = hsl(h0, 0.88f, 0.72f, 1), c1 = hsl(h1, 0.88f, 0.72f, 1);
        C2D_DrawRectangle(x + w * k / strips, y, Z, w / strips + 0.5f, h, c0, c1, c0, c1);
    }
}

/* ------------------------------------------------------------------- text */
/* s = the preview's size unit (about 25*s px). fancy = blackletter */
static void text(float x, float y, float s, u32 col, int align, bool vc, bool fancy, const char *str)
{
    C2D_Text t;
    C2D_Font f = fancy ? g_font : NULL;
    C2D_TextFontParse(&t, f, g_buf, str);
    C2D_TextOptimize(&t);
    float px = fancy && g_font ? 25 * s * 1.15f : 25 * s;
    float sc = px / (fancy && g_font ? g_fontLF : g_sysLF);
    if (vc) { float w, h; C2D_TextGetDimensions(&t, sc, sc, &w, &h); y -= h / 2; }
    u32 flags = C2D_WithColor | (align == 1 ? C2D_AlignCenter : align == 2 ? C2D_AlignRight : C2D_AlignLeft);
    C2D_DrawText(&t, flags, x, y, Z, sc, sc, col);
}
static float textW(float s, bool fancy, const char *str)
{
    C2D_Text t;
    C2D_Font f = fancy ? g_font : NULL;
    C2D_TextFontParse(&t, f, g_buf, str);
    float px = fancy && g_font ? 25 * s * 1.15f : 25 * s;
    float sc = px / (fancy && g_font ? g_fontLF : g_sysLF), w, h;
    C2D_TextGetDimensions(&t, sc, sc, &w, &h);
    return w;
}

/* printed Boots numbers from the sprite sheet (white glyphs, tinted) */
static int glyphIndex(char ch) { if (ch >= '0' && ch <= '9') return ch - '0'; if (ch == '+') return 10; if (ch == '-') return 11; return -1; }
static void num(float x, float y, float s, u32 col, int align, bool vc, const char *str)
{
    if (!g_nums) { text(x, y, s * 1.1f, col, align, vc, false, str); return; }
    float sz = 25 * s * 1.25f, k = sz / 100.0f, total = 0;
    for (const char *c = str; *c; c++) { int gi = glyphIndex(*c); if (gi < 0) continue; total += (C2D_SpriteSheetGetImage(g_nums, gi).subtex->width - 12) * k; }
    float xs = align == 1 ? x - total / 2 : align == 2 ? x - total : x;
    float cy = vc ? y : y + sz * 0.6f;
    C2D_ImageTint tint;
    C2D_PlainImageTint(&tint, col, 1.0f);
    for (const char *c = str; *c; c++) {
        int gi = glyphIndex(*c); if (gi < 0) continue;
        C2D_Image img = C2D_SpriteSheetGetImage(g_nums, gi);
        float gw = img.subtex->width, gh = img.subtex->height;
        C2D_DrawImageAt(img, xs - 6 * k, cy - gh * k / 2, Z, &tint, k, k);
        xs += (gw - 12) * k;
    }
}

/* ------------------------------------------------------------- game moves */
static void snapshot(int key, u64 now)
{
    if (key != lastKey || now - lastChange > 1500) history_push(&H, &G);
    lastKey = key; lastChange = now;
}
static void changeLife(int i, int a, u64 now)
{
    snapshot(100 + i, now);
    game_change_life(&G, i, a, now);
    markDirty(now);
}
static void changeCmdr(int victim, int src, int a, int which, u64 now)
{
    Game before = G;
    if (game_change_cmdr(&G, victim, src, which, a, now)) {
        int key = 200 + victim * 16 + src * 2 + which;
        if (key != lastKey || now - lastChange > 1500) history_push(&H, &before);
        lastKey = key; lastChange = now;
        markDirty(now);
    }
}
static void tapAction(int i, int sgn, u64 now)
{
    if (view < 0) { G.selected = i; changeLife(i, sgn, now); }
    else if (i != view) { G.selected = i; changeCmdr(view, i, sgn, thalf, now); }
}
static void cmdrOpen(int i, int dir, u64 now)
{
    if (CT.on || view >= 0) return;
    CT = (CmdrT){ .on = true, .i = i, .mode = 0, .dir = dir, .q = 0, .from = 0, .to = 1, .t0 = now, .w = drect(i).w };
}
static void cmdrClose(int dir, u64 now)
{
    if (CT.on || view < 0) return;
    CT = (CmdrT){ .on = true, .i = view, .mode = 1, .dir = dir, .q = 1, .from = 1, .to = 0, .t0 = now, .w = drect(view).w };
}
static void closeEditor(u64 now)
{
    if (editP < 0) return;
    SL = (SlideT){ .on = true, .i = editP, .p = 1, .from = 1, .to = 0, .t0 = now };
    editP = -1;
}

/* ------------------------------------------------------------------- dice */
static const float DR = DIE_RADIUS;

static void drawD20(float cx, float gy, float R, const float M[9], bool dim, float lift, u32 hex, bool bold)
{
    DieFace F[20];
    int front, n = dice_faces(M, F, &front);
    float s = R / 1.902f, sh = 1 / (1 + lift / 30);
    C2D_DrawEllipseSolid(cx + lift * 0.25f - R * 0.85f * sh, gy + R * 0.85f - R * 0.3f * sh, Z, R * 1.7f * sh, R * 0.6f * sh, Crgb(0, 0, 0, 0.32f * sh));
    float cy = gy - lift * 0.6f;
    int pr = (hex >> 16) & 255, pg = (hex >> 8) & 255, pb = hex & 255;
    for (int k = 0; k < n; k++) {
        DieFace *f = &F[k];
        float br = f->bright, m = (dim ? 0.35f : 0.6f) + (dim ? 0.3f : 0.65f) * br, hl = br * br * 40;
        u32 fc = Crgb((int)(pr * m + hl), (int)(pg * m + hl), (int)(pb * m + hl), 1);
        float x0 = cx + f->x[0] * s, y0 = cy + f->y[0] * s, x1 = cx + f->x[1] * s, y1 = cy + f->y[1] * s, x2 = cx + f->x[2] * s, y2 = cy + f->y[2] * s;
        C2D_DrawTriangle(x0, y0, fc, x1, y1, fc, x2, y2, fc, Z);
        u32 lc = Crgb(0, 0, 0, 0.45f);
        line(x0, y0, x1, y1, 1, lc); line(x1, y1, x2, y2, 1, lc); line(x2, y2, x0, y0, 1, lc);
        if (f->nz < 0.18f) continue;
        float k2 = s / 20, rl = sqrtf(f->rx * f->rx + f->ry * f->ry), ul = sqrtf(f->ux * f->ux + f->uy * f->uy);
        char nb[4]; snprintf(nb, sizeof nb, "%d", f->num);
        bool fr = bold && k == front;
        float fs = ((f->num > 9 ? 11 : 13) + (fr ? 4 : bold ? 1 : 0)) / 25.0f;
        u32 tc = Crgb(12, 12, 12, fminf(1, 0.45f + f->nz));
        push();
        C2D_ViewTranslate(cx + f->cx * s, cy + f->cy * s);
        C2D_ViewRotate(atan2f(f->ry, f->rx));
        C2D_ViewScale(rl * k2, ul * k2);
        text(0, 1, fs, tc, 1, true, false, nb);
        if (bold) text(0.6f, 1, fs, tc, 1, true, false, nb);
        if (f->num == 6 || f->num == 9) rect(fr ? -4.5f : -3.5f, fr ? 8 : 6.5f, fr ? 9 : 7, fr ? 1.8f : 1.3f, tc);
        pop();
    }
}

static int dieStep(int i, u64 now)
{
    Die *d = &DICE[i];
    int k = (int)((now >= RA.t0[i] ? now - RA.t0[i] : 0) * DIE_STEP_HZ / 1000);
    if (k > d->nsteps - 1) k = d->nsteps - 1;
    return k;
}

static void startRoll(const bool *only, u64 now)
{
    bool roll[DIE_MAX_PLAYERS];
    float sx[DIE_MAX_PLAYERS], sy[DIE_MAX_PLAYERS];
    if (!only) { memset(&RA, 0, sizeof RA); memset(DICE, 0, sizeof DICE); RA.round = 1; }
    else RA.round++;
    RA.on = true; RA.phase = 0;
    int n = G.numPlayers;
    for (int i = 0; i < n; i++) {
        roll[i] = only ? only[i] : true;
        Rect r = prect(n, i);
        sx[i] = TABLE_BX + r.x + r.w / 2;
        sy[i] = TABLE_BY + r.y + r.h / 2;
        RA.set[i] = roll[i];
        if (roll[i]) RA.t0[i] = now;
    }
    dice_sim(DICE, n, roll, sx, sy);
    if (RA.round > 1) snprintf(RA.msg, sizeof RA.msg, "Tie! Re-rolling...");
    else snprintf(RA.msg, sizeof RA.msg, "High roll...");
}

static void updateRoll(u64 now)
{
    if (!RA.on) return;
    int n = G.numPlayers;
    if (RA.phase == 0) {
        bool all = true;
        for (int i = 0; i < n; i++) {
            if (!RA.set[i]) continue;
            Die *d = &DICE[i];
            int kn = (int)((now - RA.t0[i]) * DIE_STEP_HZ / 1000);
            for (int e = 0; e < d->nev; e++)
                if (d->ev[e].step > d->lastStep && d->ev[e].step <= kn) audio_thock(d->ev[e].vol);
            if (kn > d->lastStep) d->lastStep = kn;
            if (kn < d->nsteps - 1) all = false;
        }
        if (all) {
            int best = 0, cnt = 0, w = 0;
            for (int i = 0; i < n; i++) if (RA.set[i] && DICE[i].final > best) best = DICE[i].final;
            for (int i = 0; i < n; i++) { RA.tied[i] = RA.set[i] && DICE[i].final == best; if (RA.tied[i]) { cnt++; w = i; } }
            if (cnt > 1) { RA.phase = 1; RA.tieAt = now; snprintf(RA.msg, sizeof RA.msg, "Tie at %d!", best); }
            else {
                RA.phase = 2; RA.win = w; RA.winAt = now; G.selected = w; RA.nbs = RA.nts = 0;
                snprintf(RA.msg, sizeof RA.msg, "%s goes first!", COL_NAME[G.color[w]]);
                audio_win();
            }
        }
    } else if (RA.phase == 1 && now - RA.tieAt > 1000) {
        bool t[DIE_MAX_PLAYERS];
        memcpy(t, RA.tied, sizeof t);
        startRoll(t, now);
    } else if (RA.phase == 2 && now - RA.winAt > 9000) {
        RA.on = false;
    }
}

static void drawDice(float ox, float oy, u64 now)
{
    int order[DIE_MAX_PLAYERS], n = 0;
    for (int i = 0; i < G.numPlayers; i++) if (DICE[i].active && DICE[i].nsteps > 0) order[n++] = i;
    for (int a = 1; a < n; a++) {               /* sort by y so lower dice draw on top */
        int t = order[a], b = a - 1;
        float ty = DICE[t].path[dieStep(t, now)].y;
        while (b >= 0 && DICE[order[b]].path[dieStep(order[b], now)].y > ty) { order[b + 1] = order[b]; b--; }
        order[b + 1] = t;
    }
    for (int k = 0; k < n; k++) {
        int i = order[k];
        int st = dieStep(i, now);
        DieStep *p = &DICE[i].path[st];
        float x = p->x - ox, y = p->y - oy;
        if (x < -50 || x > 450 || y < -50 || y > 290) continue;
        float M[9];
        dice_matrix_at(&DICE[i], st, M);
        bool win = RA.phase == 2 && RA.win == i;
        drawD20(x, y, DR, M, DICE[i].out || (RA.phase == 2 && !win), win ? 0 : p->hz, COL_HEX[G.color[i]], win);
    }
}

static void spotlight(float ox, float oy, u64 now)
{
    if (RA.phase != 2) return;
    int i = RA.win, st = dieStep(i, now);
    float x = DICE[i].path[st].x - ox, y = DICE[i].path[st].y - oy, a = clampf((now - RA.winAt) / 500.0f, 0, 1);
    ring(x, y, DR * 1.25f, DR * 3.4f, Crgb(0, 0, 0, 0), Crgb(0, 0, 0, 0.45f * a));
    ring(x, y, DR * 3.4f, 700, Crgb(0, 0, 0, 0.45f * a), Crgb(0, 0, 0, 0.45f * a));
    fan(x, y - DR * 0.3f, DR * 1.7f, Crgb(255, 244, 214, 0.32f * a), Crgb(255, 244, 214, 0));
}

static void spawnStar(Star *arr, int *n, float x, float y, float r, u64 now, u64 life)
{
    if (*n >= MAX_STARS) return;
    arr[(*n)++] = (Star){ x, y, r, frand() * 6, now, life, PASTEL[rand() % 7] };
}
static void drawStars(Star *arr, int *n, u64 now)
{
    int w = 0;
    for (int k = 0; k < *n; k++) {
        Star *s = &arr[k];
        if (now - s->born >= s->life) continue;
        float a = 1 - (float)(now - s->born) / s->life, sc = sinf(PI_F * (1 - a));
        star5(s->x, s->y, s->r * sc + 1, s->rot + (now - s->born) / 300.0f, C(s->col, a));
        arr[w++] = *s;
    }
    *n = w;
}

/* --------------------------------------------------------------- panels */
static void lossMessage(int i, Rect r, float big, u64 now)
{
    if (omK[i] < 0 || now - omT[i] > 10000) {
        int k;
        do { k = rand() % NUM_LOSS; } while (omK[i] >= 0 && k == omK[i]);
        omK[i] = k; omT[i] = now;
    }
    const char *msg = LOSS[omK[i]];
    float fa = clampf((now - omT[i]) / 450.0f, 0, 1), sc = big * 0.5f, maxw = r.w - 24, cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    float saveGA = GA; GA *= fa;
    u32 col = C(0xe9e4dc, 1);
    if (textW(sc, true, msg) <= maxw) text(cx, cy, sc, col, 1, true, true, msg);
    else {
        char l1[40] = "", l2[40] = "";
        float bestm = 1e9f;
        const char *sp = msg;
        while ((sp = strchr(sp, ' '))) {             /* best place to split into two lines */
            char a[40], b[40];
            int len = (int)(sp - msg);
            snprintf(a, sizeof a, "%.*s", len, msg);
            snprintf(b, sizeof b, "%s", sp + 1);
            float m = fmaxf(textW(1, true, a), textW(1, true, b));
            if (m < bestm) { bestm = m; strcpy(l1, a); strcpy(l2, b); }
            sp++;
        }
        sc = fminf(big * 0.42f, maxw / bestm);
        float lh = sc * 30;
        text(cx, cy - lh * 0.52f, sc, col, 1, true, true, l1);
        text(cx, cy + lh * 0.52f, sc, col, 1, true, true, l2);
    }
    GA = saveGA;
}

static void panelMain(int i, u64 now, float big, bool noHint)
{
    Rect r = drect(i);
    Player *p = &G.p[i];
    float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    u32 pc = COL_HEX[G.color[i]];
    rrect(r.x, r.y, r.w, r.h, RAD, C(pc, 1));
    if (game_player_out(&G, i)) {
        rrect(r.x, r.y, r.w, r.h, RAD, Crgb(0, 0, 0, 0.58f));
        lossMessage(i, r, big, now);
        return;
    }
    omK[i] = -1;
    if (!noHint) {
        u32 hc = Crgb(0, 0, 0, 0.42f);
        line(r.x + 11, cy, r.x + 23, cy, 3.6f, hc);
        line(r.x + r.w - 23, cy, r.x + r.w - 11, cy, 3.6f, hc);
        line(r.x + r.w - 17, cy - 6, r.x + r.w - 17, cy + 6, 3.6f, hc);
        line(cx - 7, r.y + r.h - 7, cx, r.y + r.h - 12, 3.6f, hc);
        line(cx, r.y + r.h - 12, cx + 7, r.y + r.h - 7, 3.6f, hc);
    }
    char life[12];
    snprintf(life, sizeof life, "%d", (int)p->life);
    float hk = p->hurtTime ? (now - p->hurtTime) / 420.0f : 1, lk = p->healTime ? (now - p->healTime) / 650.0f : 1;
    if (hk < 1) {
        float e = 1 - hk, sx = sinf(hk * PI_F * 9) * 5 * e, sc = 1 + 0.14f * e * e, t = fminf(1, hk * 1.6f);
        if (e > 0.55f) rrect(r.x, r.y, r.w, r.h, RAD, Crgb(255, 40, 40, (e - 0.55f) * 0.5f));
        push();
        C2D_ViewTranslate(cx + sx, cy + 2 + sinf(hk * PI_F * 7) * 1.5f * e);
        C2D_ViewScale(sc, sc);
        num(0, 0, big, Crgb((int)(225 - 205 * t), (int)(35 - 15 * t), (int)(35 - 15 * t), 1), 1, true, life);
        pop();
    } else if (lk < 1) {
        float e = 1 - lk, hop = -fabsf(sinf(lk * PI_F * 1.6f)) * 9 * e * e, sc = 1 + 0.1f * sinf(fminf(1, lk * 2.2f) * PI_F), t = fminf(1, lk * 1.5f);
        if (e > 0.4f) rrect(r.x, r.y, r.w, r.h, RAD, Crgb(255, 214, 60, (e - 0.4f) * 0.38f));
        push();
        C2D_ViewTranslate(cx, cy + 2 + hop);
        C2D_ViewScale(sc, sc);
        num(0, 0, big, Crgb((int)(185 - 165 * t), (int)(135 - 115 * t), (int)(20 * t), 1), 1, true, life);
        pop();
        for (int q = 0; q < 3; q++) {
            float ph = q * 0.27f + 0.05f, k2 = (lk - ph * 0.4f) / (1 - ph * 0.4f);
            if (k2 < 0 || k2 > 1) continue;
            float x2 = cx + (q - 1) * big * 13 + sinf(k2 * 6 + q) * 3, y2 = cy - big * 6 - k2 * big * 16;
            star5(x2, y2, 2.2f + big * 0.9f, k2 * 3 + q, C(PASTEL[(i * 2 + q) % 7], sinf(PI_F * k2)));
        }
    } else {
        num(cx, cy + 2, big, C(HEX_INK, 1), 1, true, life);
    }
    int d = game_display_delta(p, now);
    if (d) {
        char db[12];
        snprintf(db, sizeof db, "%+d", d);
        num(cx, cy - big * 16, 0.6f, C(HEX_INK, 1), 1, true, db);
    }
}

static Rect doneRect(Rect r) { return (Rect){ r.x + r.w / 2 - 26, r.y + r.h - 26, 52, 20 }; }

static void panelOwn(int i, bool noDone)
{
    Rect r = drect(i);
    float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    rrect(r.x, r.y, r.w, r.h, RAD, C(HEX_HI, 1));
    rrect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, RAD - 2, C(shadeHex(COL_HEX[G.color[i]], 0.72f), 1));
    float hs = r.h > 150 ? 0.66f : 0.52f, lh = hs * 30;
    const char *L[3] = { "Commander", "Damage You've", "Received" };
    for (int k = 0; k < 3; k++) text(cx, cy - lh * 1.15f + k * lh, hs, C(HEX_INK, 1), 1, true, true, L[k]);
    if (noDone) return;
    Rect dr = doneRect(r);
    rrect(dr.x, dr.y, dr.w, dr.h, 10, Crgb(0, 0, 0, 0.35f));
    text(cx, dr.y + dr.h / 2, 0.42f, C(HEX_INK, 1), 1, true, false, "Done");
}

static void panelGrey(int i, int v, float big)
{
    Rect r = drect(i);
    float cx = r.x + r.w / 2, cy = r.y + r.h / 2;
    Player *pv = &G.p[v];
    u32 pc = COL_HEX[G.color[i]];
    rrect(r.x, r.y, r.w, r.h, RAD, C(HEX_GREYE, 1));
    rrect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, RAD - 1, C(HEX_GREY, 1));
    char nb[8];
    if (G.partner[i]) {
        rrect(r.x + 8, r.y + 8, 6, r.h / 2 - 12, 3, C(pc, 1));
        rrect(r.x + 8, r.y + r.h / 2 + 4, 6, r.h / 2 - 12, 3, C(pc, 1));
        rect(r.x + 20, r.y + r.h / 2 - 0.75f, r.w - 28, 1.5f, C(HEX_GREYE, 1));
        int vals[2] = { (int)pv->cmdr[i], (int)pv->cmdr2[i] };
        float ys[2] = { r.y + r.h / 4 + 1, r.y + 3 * r.h / 4 - 1 };
        for (int k = 0; k < 2; k++) {
            text(r.x + 22, ys[k], 0.6f, C(0xffffff, 0.22f), 0, true, false, "-");
            text(r.x + r.w - 12, ys[k], 0.6f, C(0xffffff, 0.22f), 2, true, false, "+");
            snprintf(nb, sizeof nb, "%d", vals[k]);
            num(cx + 4, ys[k], big * 0.55f, vals[k] >= CMDR_LETHAL ? C(0xff7a7a, 1) : C(HEX_TEXT, 1), 1, true, nb);
        }
    } else {
        rrect(r.x + 8, r.y + 8, 6, r.h - 16, 3, C(pc, 1));
        text(r.x + 22, cy, 0.7f, C(0xffffff, 0.22f), 0, true, false, "-");
        text(r.x + r.w - 12, cy, 0.7f, C(0xffffff, 0.22f), 2, true, false, "+");
        snprintf(nb, sizeof nb, "%d", (int)pv->cmdr[i]);
        num(cx + 4, cy, big * 0.85f, pv->cmdr[i] >= CMDR_LETHAL ? C(0xff7a7a, 1) : C(HEX_TEXT, 1), 1, true, nb);
    }
}

/* ----------------------------------------------------------- bottom screen */
static void drawMainBottom(u64 now)
{
    int n = G.numPlayers;
    float big = n == 2 ? 2.6f : 1.9f;
    rect(0, 0, 320, 240, C(HEX_BG, 1));
    if (CT.on) {
        int v = CT.i;
        float q = CT.q, w = drect(v).w, om, oc;
        if (CT.mode == 0) { om = CT.dir * w * q; oc = -CT.dir * w * (1 - q); }
        else { oc = CT.dir * w * (1 - q); om = -CT.dir * w * q; }
        push(); orient(v); C2D_ViewTranslate(om, 0); panelMain(v, now, big, false); pop();
        push(); orient(v); C2D_ViewTranslate(oc, 0); panelOwn(v, false); pop();
        Rect r = prect(n, v);                     /* hide anything that slid outside its square */
        u32 bg = C(HEX_BG, 1);
        rect(0, 0, r.x, 240, bg); rect(r.x + r.w, 0, 320 - r.x - r.w, 240, bg);
        rect(r.x, 0, r.w, r.y, bg); rect(r.x, r.y + r.h, r.w, 240 - r.y - r.h, bg);
        for (int i = 0; i < n; i++) {
            if (i == v) continue;
            push(); orient(i); panelMain(i, now, big, false);
            float sg = GA; GA = q; panelGrey(i, v, big); GA = sg;
            pop();
        }
        return;
    }
    for (int i = 0; i < n; i++) {
        push(); orient(i);
        if (view < 0) panelMain(i, now, big, false);
        else if (i == view) panelOwn(i, false);
        else panelGrey(i, view, big);
        pop();
    }
}

/* colour settings */
static const float DONEB[4] = { 206, 196, 96, 34 }, PARTB[4] = { 18, 196, 176, 34 };
static void swatchPos(int k, float *x, float *y) { *x = 160 + ((k % 5) - 2) * 56; *y = 84 + (k / 5) * 58; }

static void drawEditBottom(int i, float off)
{
    push();
    if (editFlip(i)) rotAbout(160, 120, PI_F);
    C2D_ViewTranslate(0, off);
    rect(0, 0, 320, 240, C(HEX_BG, 1));
    if (off > 0) rect(130, 5, 60, 4, C(0xffffff, 0.18f));
    text(160, 28, 0.6f, C(HEX_TEXT, 1), 1, true, true, "Choose a color");
    for (int k = 0; k < NUM_COLORS; k++) {
        float x, y; swatchPos(k, &x, &y);
        int own = -1;
        for (int j = 0; j < G.numPlayers; j++) if (G.color[j] == k) own = j;
        if (G.color[i] == k) { C2D_DrawCircleSolid(x, y, Z, 24.5f, C(0xffffff, 1)); C2D_DrawCircleSolid(x, y, Z, 21.5f, C(HEX_BG, 1)); }
        C2D_DrawCircleSolid(x, y, Z, 21, C(COL_HEX[k], 1));
        if (own >= 0 && own != i) {
            char ab[4]; snprintf(ab, sizeof ab, "%.3s", COL_NAME[G.color[own]]);
            text(x, y, 0.38f, C(0xffffff, 0.8f), 1, true, false, ab);
        }
    }
    bool on = G.partner[i];
    rrect(PARTB[0], PARTB[1], PARTB[2], PARTB[3], 10, C(0xffffff, on ? 0.16f : 0.06f));
    if (on) {
        rrect(PARTB[0] + 10, PARTB[1] + 9, 16, 16, 4, C(HEX_HI, 1));
        line(PARTB[0] + 14, PARTB[1] + 17, PARTB[0] + 17, PARTB[1] + 20.5f, 2.2f, C(0x1b1b1b, 1));
        line(PARTB[0] + 17, PARTB[1] + 20.5f, PARTB[0] + 23, PARTB[1] + 13, 2.2f, C(0x1b1b1b, 1));
    } else {
        rrect(PARTB[0] + 10, PARTB[1] + 9, 16, 16, 4, C(0xffffff, 0.5f));
        rrect(PARTB[0] + 11.5f, PARTB[1] + 10.5f, 13, 13, 3, C(0x2a2a2e, 1));
    }
    text(PARTB[0] + 34, PARTB[1] + 17, 0.46f, C(HEX_TEXT, 1), 0, true, false, "Partners");
    rrect(DONEB[0], DONEB[1], DONEB[2], DONEB[3], 10, C(HEX_HI, 1));
    text(DONEB[0] + DONEB[2] / 2, DONEB[1] + 17, 0.55f, C(0x1b1b1b, 1), 1, true, false, "Done");
    pop();
}

static void drawRollBottom(u64 now)
{
    int n = G.numPlayers;
    rect(0, 0, 320, 240, C(HEX_BG, 1));
    float tt = (now - RA.winAt) / 1000.0f;
    for (int i = 0; i < n; i++) {
        Rect r = prect(n, i);
        Die *d = &DICE[i];
        bool win = RA.phase == 2 && RA.win == i;
        if (win) {
            rainbow(r.x, r.y, r.w, r.h, tt, 6);
            if (frand() < 0.25f) spawnStar(RA.bs, &RA.nbs, r.x + frand() * r.w, r.y + frand() * r.h, 2.5f + frand() * 4.5f, now, 700 + rand() % 700);
        } else {
            rrect(r.x, r.y, r.w, r.h, RAD, C(COL_HEX[G.color[i]], 1));
            rrect(r.x, r.y, r.w, r.h, RAD, Crgb(0, 0, 0, (d->out || RA.phase == 2) ? 0.6f : 0.38f));
        }
        if (d->active && d->nsteps > 0 && RA.phase != 2 && (dieStep(i, now) >= d->nsteps - 1 || d->out)) {
            char fb[4]; snprintf(fb, sizeof fb, "%d", d->final);
            push(); orient(i);
            Rect q = drect(i);
            num(q.x + q.w - 10, q.y + 6, 0.6f, C(HEX_INK, 1), 2, false, fb);
            pop();
        }
    }
    drawDice(TABLE_BX, TABLE_BY, now);
    spotlight(TABLE_BX, TABLE_BY, now);
    if (RA.phase == 2) drawStars(RA.bs, &RA.nbs, now);
}

static void drawBottom(u64 now)
{
    C2D_ViewReset();
    if (RA.on) { drawRollBottom(now); return; }
    if (SL.on) {
        drawMainBottom(now);
        C2D_ViewReset();
        rect(0, 0, 320, 240, Crgb(0, 0, 0, 0.5f * SL.p));
        drawEditBottom(SL.i, 240 * (1 - SL.p));
        return;
    }
    if (editP >= 0) { drawEditBottom(editP, 0); return; }
    drawMainBottom(now);
}

/* -------------------------------------------------------------- top screen */
static void topBackground(u64 now)
{
    float t = (float)((now - g_start) % 3600000ULL) / 1000.0f;
    int n = G.numPlayers;
    for (int i = 0; i < n; i++) {
        float tgt = game_player_out(&G, i) ? 0 : clampf((float)G.p[i].life / (G.startingLife > 0 ? G.startingLife : 1), 0, 1.3f);
        glf[i] = glf[i] < 0 ? tgt : glf[i] + (tgt - glf[i]) * 0.06f;
        float f = glf[i];
        if (f < 0.01f) continue;
        float x = 200 + cosf(t * 0.13f + i * 1.7f) * 135, y = 120 + sinf(t * 0.17f + i * 2.3f) * 75;
        float R = 90 + 70 * fminf(1, f) + 30 * fmaxf(0, f - 1);
        u32 pc = COL_HEX[G.color[i]];
        fan(x, y, R, C(pc, 0.34f * fminf(1.25f, f)), C(pc, 0));
    }
    rect(0, 0, 400, 240, Crgb(14, 14, 17, 0.25f));
    float A[9], B[9], M[9];
    {   /* spinning d20: rotY(t*.35) * rotX(t*.23) */
        float cy = cosf(t * 0.35f), sy = sinf(t * 0.35f), cx = cosf(t * 0.23f), sx = sinf(t * 0.23f);
        float RY[9] = { cy, 0, sy, 0, 1, 0, -sy, 0, cy }, RX[9] = { 1, 0, 0, 0, cx, -sx, 0, sx, cx };
        memcpy(A, RY, sizeof A); memcpy(B, RX, sizeof B);
        for (int r = 0; r < 3; r++) for (int c = 0; c < 3; c++)
            M[r * 3 + c] = A[r * 3] * B[c] + A[r * 3 + 1] * B[3 + c] + A[r * 3 + 2] * B[6 + c];
    }
    float sg = GA; GA = 0.62f;
    drawD20(200, 108, 78, M, true, 0, 0xcdc6ba, false);
    GA = sg;
}

static void drawIdleTop(u64 now)
{
    topBackground(now);
    text(200, 104, 1.6f, C(HEX_TEXT, 1), 1, true, true, "LifeTracker");
    if (G.rollText[0] && now - quickRollAt < 3500) {
        float a = clampf((3500 - (now - quickRollAt)) / 400.0f, 0, 1), sg = GA; GA = a;
        rrect(130, 162, 140, 34, 17, C(0xffffff, 0.1f));
        char rb[48]; snprintf(rb, sizeof rb, "%s:  %s", G.rollName, G.rollText);
        text(200, 179, 0.6f, C(HEX_HI, 1), 1, true, true, rb);
        GA = sg;
    }
    text(200, 222, 0.36f, C(0xffffff, 0.55f), 1, false, false, "X: High Roll          Start: Menu");
}

static void drawCmdrTop(u64 now)
{
    float big = G.numPlayers == 2 ? 2.6f : 1.9f;
    push();
    C2D_ViewTranslate(40, 0);
    for (int k = 0; k < G.numPlayers; k++) { push(); orient(k); panelMain(k, now, big, true); pop(); }
    pop();
}

static void drawEditTop(int i)
{
    push();
    if (editFlip(i)) rotAbout(200, 120, PI_F);
    text(200, 16, 0.5f, C(0xffffff, 0.55f), 1, false, false, "Player settings");
    rrect(110, 44, 180, 130, 12, C(COL_HEX[G.color[i]], 1));
    char lb[12]; snprintf(lb, sizeof lb, "%d", (int)G.p[i].life);
    num(200, 114, 1.9f, C(HEX_INK, 1), 1, true, lb);
    if (G.partner[i]) text(200, 160, 0.42f, C(HEX_INK, 1), 1, true, true, "Partners");
    text(200, 196, 0.42f, C(0xffffff, 0.55f), 1, false, false, "Pick a color for this player");
    text(200, 214, 0.38f, C(0xffffff, 0.55f), 1, false, false, "Left/Right change color     A or B done     Swipe down to close");
    pop();
}

static void drawMenuTop(void)
{
    text(200, 10, 0.9f, C(HEX_HI, 1), 1, false, true, "Menu");
    char players[32], life[32], sound[24];
    snprintf(players, sizeof players, "Players:  < %d >", menuPlayers);
    snprintf(life, sizeof life, "Starting life:  < %d >", LIFE_OPTS[menuLifeIdx]);
    snprintf(sound, sizeof sound, "Sound:  %s", g_sound ? "On" : "Off");
    const char *L[MI_COUNT] = { "Resume", "New game", players, life, "High roll", sound, "Save & exit" };
    for (int i = 0; i < MI_COUNT; i++) {
        float y = 46 + i * 24;
        if (i == menuSel) rrect(60, y - 3, 280, 23, 6, C(0xffffff, 0.12f));
        text(200, y, 0.58f, i == menuSel ? C(HEX_HI, 1) : C(HEX_TEXT, 1), 1, false, true, L[i]);
    }
    text(200, 218, 0.42f, C(0xffffff, 0.55f), 1, false, false, "Up/Down choose   Left/Right change   A select   B back");
}

static void drawRollTop(u64 now)
{
    if (RA.phase == 2) {
        rainbow(0, 0, 400, 240, (now - RA.winAt) / 1000.0f, 8);
        if (frand() < 0.3f) spawnStar(RA.ts, &RA.nts, frand() * 400, frand() * 240, 3 + frand() * 5, now, 800 + rand() % 700);
    } else {
        rect(0, 0, 400, 240, C(HEX_TABLE, 1));
    }
    rect(0, 236, TABLE_BX, 4, Crgb(0, 0, 0, 0.35f));
    rect(TABLE_BX + 320, 236, TABLE_BX, 4, Crgb(0, 0, 0, 0.35f));
    drawDice(0, 0, now);
    spotlight(0, 0, now);
    if (RA.phase == 2) {
        drawStars(RA.ts, &RA.nts, now);
        float pu = 1 + 0.04f * sinf((now - RA.winAt) / 130.0f);
        text(200, 34, 1.15f * pu, C(HEX_INK, 1), 1, true, true, RA.msg);
        text(200, 214, 0.42f, C(HEX_INK, 1), 1, true, true, "Tap the screen or press any button to continue");
    } else {
        text(200, 22, 0.6f, C(HEX_TEXT, 1), 1, true, true, RA.msg);
    }
}

static void drawTop(u64 now)
{
    C2D_ViewReset();
    rect(0, 0, 400, 240, C(HEX_BG, 1));
    if (menuOpen) { drawMenuTop(); return; }
    if (RA.on) { drawRollTop(now); return; }
    if (CT.on) {
        drawIdleTop(now);
        float sg = GA; GA = CT.q;
        rect(0, 0, 400, 240, C(HEX_BG, 1));
        drawCmdrTop(now);
        GA = sg;
        return;
    }
    if (view >= 0) { drawCmdrTop(now); return; }
    if (SL.on) {
        drawIdleTop(now);
        float sg = GA; GA = SL.p;
        rect(0, 0, 400, 240, C(HEX_BG, 1));
        drawEditTop(SL.i);
        GA = sg;
        return;
    }
    if (editP >= 0) { drawEditTop(editP); return; }
    drawIdleTop(now);
}

/* ------------------------------------------------------------------ input */
static void pointerDown(float px, float py, u64 now)
{
    if (menuOpen || CT.on || SL.on) return;
    if (editP >= 0) {
        bool f = editFlip(editP);
        float lx = f ? 320 - px : px, ly = f ? 240 - py : py;
        if (inRect(lx, ly, DONEB[0], DONEB[1], DONEB[2], DONEB[3])) { closeEditor(now); return; }
        if (inRect(lx, ly, PARTB[0], PARTB[1], PARTB[2], PARTB[3])) { G.partner[editP] = !G.partner[editP]; markDirty(now); return; }
        for (int k = 0; k < NUM_COLORS; k++) {
            float x, y; swatchPos(k, &x, &y);
            if (hypotf(lx - x, ly - y) < 25) { game_set_color(&G, editP, k); markDirty(now); return; }
        }
        SD = (SwipeT){ .on = true, .mode = 1, .i = editP, .sx = px, .sy = py, .ang = f ? PI_F : 0 };
        return;
    }
    if (RA.on) { if (RA.phase == 2) RA.on = false; return; }
    for (int i = 0; i < G.numPlayers; i++) {
        Rect r = prect(G.numPlayers, i);
        if (!inRect(px, py, r.x, r.y, r.w, r.h)) continue;
        float ux, uy;
        toLocal(i, px - (r.x + r.w / 2), py - (r.y + r.h / 2), &ux, &uy);
        Rect D = drect(i);
        float lx = D.x + D.w / 2 + ux, ly = D.y + D.h / 2 + uy;
        if (view == i) {
            Rect dr = doneRect(D);
            if (inRect(lx, ly, dr.x, dr.y, dr.w, dr.h)) { cmdrClose(1, now); return; }
        }
        tp = i; tsgn = ux < 0 ? -1 : 1; thalf = uy < 0 ? 0 : 1;
        tsx = px; tsy = py; moved = false; repeating = false; tt0 = tlr = now;
        return;
    }
}

static void pointerMove(float px, float py)
{
    if (CT.on && CT.drag) {
        float lx, ly;
        toLocal(CT.i, px - CT.sx, py - CT.sy, &lx, &ly);
        float f = clampf(lx * CT.dir / (CT.w * 0.8f), 0, 1);
        CT.q = CT.mode == 0 ? f : 1 - f;
        return;
    }
    if (SD.on) {
        float a = -SD.ang, ddx = px - SD.sx, ddy = py - SD.sy, dy = ddx * sinf(a) + ddy * cosf(a);
        if (SD.mode == 0) SL.p = clampf(-dy / 130, 0, 1);
        else {
            if (!SL.on && dy > 8) { editP = -1; SL = (SlideT){ .on = true, .i = SD.i, .p = 1, .drag = true }; }
            if (SL.on) SL.p = clampf(1 - dy / 130, 0, 1);
        }
        return;
    }
    if (tp < 0 || moved) return;
    float dx = px - tsx, dy = py - tsy, ldx, ldy;
    toLocal(tp, dx, dy, &ldx, &ldy);
    if (view < 0 && !repeating && ldy < -14 && fabsf(ldy) > fabsf(ldx) * 1.2f) {
        moved = true;
        SD = (SwipeT){ .on = true, .mode = 0, .i = tp, .sx = tsx, .sy = tsy, .ang = angOf(tp) };
        SL = (SlideT){ .on = true, .i = tp, .p = fminf(1, -ldy / 130), .drag = true };
        tp = -1;
        return;
    }
    if (fabsf(ldx) > 12 && fabsf(ldx) > fabsf(ldy) * 1.2f && !repeating) {
        moved = true;
        float pw = drect(tp).w;
        int dir = ldx > 0 ? 1 : -1;
        if (view < 0) CT = (CmdrT){ .on = true, .i = tp, .mode = 0, .dir = dir, .w = pw, .sx = tsx, .sy = tsy, .drag = true, .q = 0 };
        else if (tp == view) CT = (CmdrT){ .on = true, .i = tp, .mode = 1, .dir = dir, .w = pw, .sx = tsx, .sy = tsy, .drag = true, .q = 1 };
        tp = -1;
        return;
    }
    if (!repeating && hypotf(dx, dy) > 14 && fabsf(ldy) >= fabsf(ldx)) { moved = true; tp = -1; }
}

static void pointerUp(u64 now)
{
    if (CT.on && CT.drag) {
        CT.drag = false; CT.from = CT.q;
        CT.to = CT.mode == 0 ? (CT.q > 0.3f ? 1 : 0) : (CT.q < 0.7f ? 0 : 1);
        CT.t0 = now;
        return;
    }
    if (SD.on) {
        if (SL.on && SL.drag) {
            SL.drag = false; SL.from = SL.p;
            SL.to = SD.mode == 0 ? (SL.p > 0.35f ? 1 : 0) : (SL.p < 0.75f ? 0 : 1);
            SL.t0 = now;
        }
        SD.on = false;
        return;
    }
    if (tp >= 0 && !moved && !repeating) tapAction(tp, tsgn, now);
    tp = -1;
}

static void adjustSelected(int a, u64 now)
{
    if (view < 0) changeLife(G.selected, a, now);
    else if (G.selected != view) changeCmdr(view, G.selected, a, 0, now);
}

static void openMenu(void)
{
    menuOpen = true; menuSel = MI_RESUME; menuPlayers = G.numPlayers; menuLifeIdx = 3;
    for (int i = 0; i < 4; i++) if (LIFE_OPTS[i] == G.startingLife) menuLifeIdx = i;
}

static void saveSettings(void)
{
    mkdir("sdmc:/3ds", 0777); mkdir(SAVE_DIR, 0777);
    FILE *f = fopen(SETTINGS_PATH, "wb");
    if (f) { u8 b = g_sound; fwrite(&b, 1, 1, f); fclose(f); }
}
static void loadSettings(void)
{
    FILE *f = fopen(SETTINGS_PATH, "rb");
    if (f) { u8 b = 1; if (fread(&b, 1, 1, f) == 1) g_sound = b != 0; fclose(f); }
}

/* returns false to exit */
static bool updateMenu(u32 kDown, u32 kRep, u64 now)
{
    if (kDown & (KEY_B | KEY_START)) { menuOpen = false; return true; }
    if (kRep & KEY_UP)   menuSel = (menuSel + MI_COUNT - 1) % MI_COUNT;
    if (kRep & KEY_DOWN) menuSel = (menuSel + 1) % MI_COUNT;
    int d = (kRep & KEY_RIGHT) ? 1 : (kRep & KEY_LEFT) ? -1 : 0;
    if (d && menuSel == MI_PLAYERS) { menuPlayers += d; if (menuPlayers < MIN_PLAYERS) menuPlayers = MAX_PLAYERS; if (menuPlayers > MAX_PLAYERS) menuPlayers = MIN_PLAYERS; }
    if (d && menuSel == MI_LIFE) menuLifeIdx = (menuLifeIdx + d + 4) % 4;
    if (d && menuSel == MI_SOUND) { g_sound = !g_sound; audio_set_enabled(g_sound); saveSettings(); }
    if (kDown & KEY_A) {
        switch (menuSel) {
        case MI_RESUME: menuOpen = false; break;
        case MI_NEW: case MI_PLAYERS: case MI_LIFE:
            history_push(&H, &G);
            game_new(&G, menuPlayers, LIFE_OPTS[menuLifeIdx], now);
            view = -1; editP = -1;
            for (int i = 0; i < MAX_PLAYERS; i++) { omK[i] = -1; glf[i] = -1; }
            markDirty(now); menuOpen = false; break;
        case MI_HIGHROLL: menuOpen = false; startRoll(NULL, now); break;
        case MI_SOUND: g_sound = !g_sound; audio_set_enabled(g_sound); saveSettings(); break;
        case MI_EXIT: return false;
        }
    }
    return true;
}

static void saveNow(void)
{
    mkdir("sdmc:/3ds", 0777); mkdir(SAVE_DIR, 0777);
    game_save(&G, SAVE_PATH);
    dirty = false;
}

/* ------------------------------------------------------------------- main */
int main(void)
{
    gfxInitDefault();
    romfsInit();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS * 4);
    C2D_Prepare();
    C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

    g_buf = C2D_TextBufNew(8192);
    g_font = C2D_FontLoad("romfs:/jsl.bcfnt");
    g_nums = C2D_SpriteSheetLoad("romfs:/gfx/nums.t3x");
    g_sysLF = C2D_FontGetInfo(NULL)->lineFeed;
    g_fontLF = g_font ? C2D_FontGetInfo(g_font)->lineFeed : g_sysLF;
    if (g_sysLF < 1) g_sysLF = 30;
    if (g_fontLF < 1) g_fontLF = g_sysLF;

    hidSetRepeatParameters(25, 5);
    u64 now = osGetTime();
    g_start = now;
    srand((unsigned)now);
    dice_init();
    loadSettings();
    audio_init();
    audio_set_enabled(g_sound);
    history_clear(&H);
    memset(&G, 0, sizeof G);
    if (!game_load(&G, SAVE_PATH)) { memset(&G, 0, sizeof G); game_new(&G, 4, 40, now); }

    bool running = true;
    while (running && aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown(), kHeld = hidKeysHeld(), kUp = hidKeysUp(), kRep = hidKeysDownRepeat();
        touchPosition t;
        hidTouchRead(&t);
        now = osGetTime();
        if (kHeld & KEY_TOUCH) { lastPx = t.px; lastPy = t.py; }

        if (menuOpen) {
            running = updateMenu(kDown, kRep, now);
        } else if (RA.on) {
            if ((kDown & ~KEY_TOUCH) && RA.phase == 2) RA.on = false;
            if ((kDown & KEY_TOUCH)) pointerDown(t.px, t.py, now);
        } else {
            if (kDown & KEY_TOUCH) pointerDown(t.px, t.py, now);
            else if (kHeld & KEY_TOUCH) pointerMove(t.px, t.py);
            if (kUp & KEY_TOUCH) pointerUp(now);

            if (editP >= 0) {
                if (kDown & (KEY_A | KEY_B | KEY_START)) closeEditor(now);
                if (kDown & KEY_RIGHT) { game_set_color(&G, editP, (G.color[editP] + 1) % NUM_COLORS); markDirty(now); }
                if (kDown & KEY_LEFT)  { game_set_color(&G, editP, (G.color[editP] + NUM_COLORS - 1) % NUM_COLORS); markDirty(now); }
            } else if (!CT.on && !SL.on) {
                if (kDown & KEY_START) openMenu();
                if (kRep & KEY_UP)    adjustSelected(1, now);
                if (kRep & KEY_DOWN)  adjustSelected(-1, now);
                if (kRep & KEY_RIGHT) adjustSelected(5, now);
                if (kRep & KEY_LEFT)  adjustSelected(-5, now);
                if (kDown & KEY_R) game_select_next(&G, 1);
                if (kDown & KEY_L) game_select_next(&G, -1);
                if (kDown & KEY_Y) { if (view < 0) cmdrOpen(G.selected, -1, now); else cmdrClose(1, now); }
                if (kDown & KEY_X) startRoll(NULL, now);
                if (kDown & KEY_ZL) { game_roll_die(&G); quickRollAt = now; markDirty(now); }
                if (kDown & KEY_SELECT) { game_next_die(&G); markDirty(now); }
                if (kDown & KEY_B) {
                    if (view >= 0) cmdrClose(1, now);
                    else if (history_pop(&H, &G)) { lastKey = -1; markDirty(now); }
                }
            }
        }

        /* hold to repeat */
        if (tp >= 0 && !moved && (kHeld & KEY_TOUCH) && now - tt0 > 450 && now - tlr >= 100) {
            if (!repeating) { repeating = true; tapAction(tp, tsgn, now); }
            tapAction(tp, tsgn, now);
            tlr = now;
        }
        /* transitions */
        if (CT.on && !CT.drag) {
            float e = clampf((now - CT.t0) / 260.0f, 0, 1), k = 1 - powf(1 - e, 3);
            CT.q = CT.from + (CT.to - CT.from) * k;
            if (e >= 1) {
                if (CT.to == 1) { view = CT.i; G.selected = (CT.i + 1) % G.numPlayers; }
                else { if (view >= 0) G.selected = view; view = -1; }
                CT.on = false;
            }
        }
        if (SL.on && !SL.drag) {
            float e = clampf((now - SL.t0) / 240.0f, 0, 1), k = 1 - powf(1 - e, 3);
            SL.p = SL.from + (SL.to - SL.from) * k;
            if (e >= 1) { if (SL.to == 1) editP = SL.i; SL.on = false; }
        }
        updateRoll(now);
        if (dirty && now - dirtyAt > 1500) saveNow();

        C2D_TextBufClear(g_buf);
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_TargetClear(top, C(HEX_BG, 1));
        C2D_SceneBegin(top);
        drawTop(now);
        C2D_TargetClear(bot, C(HEX_BG, 1));
        C2D_SceneBegin(bot);
        drawBottom(now);
        C3D_FrameEnd(0);
    }

    saveNow();
    audio_exit();
    if (g_nums) C2D_SpriteSheetFree(g_nums);
    if (g_font) C2D_FontFree(g_font);
    C2D_TextBufDelete(g_buf);
    C2D_Fini();
    C3D_Fini();
    romfsExit();
    gfxExit();
    return 0;
}
