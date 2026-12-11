/*
 * LifeTracker 3DS - an MTG life counter for (New) Nintendo 3DS.
 * Inspired by the Lotus life counter app. Built with libctru + citro2d.
 *
 * Bottom screen: one panel per player. Tap the top half for +1, bottom half
 * for -1; hold to keep counting. Top screen: full game overview.
 */
#include <3ds.h>
#include <citro2d.h>

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

#include "game.h"

#define TOP_W 400
#define BOT_W 320
#define SCR_H 240

#define SAVE_DIR   "sdmc:/3ds/LifeTracker3DS"
#define SAVE_PATH  SAVE_DIR "/state.bin"

#define HOLD_DELAY_MS   450
#define HOLD_REPEAT_MS  100
#define BURST_GAP_MS    1500   /* changes closer than this share one undo step */
#define SAVE_DELAY_MS   1500

static C2D_TextBuf g_textBuf;
static Game        g_game;
static History     g_hist;

/* ---------- colours ---------- */
static u32 COL_BG, COL_TEXT, COL_DIM, COL_HILITE, COL_GAIN, COL_LOSS, COL_POISON, COL_OUT;
static u32 COL_PLAYER[MAX_PLAYERS];

static void init_colors(void)
{
    COL_BG     = C2D_Color32(0x12, 0x12, 0x16, 0xFF);
    COL_TEXT   = C2D_Color32(0xF2, 0xF2, 0xF2, 0xFF);
    COL_DIM    = C2D_Color32(0xFF, 0xFF, 0xFF, 0x60);
    COL_HILITE = C2D_Color32(0xFF, 0xD5, 0x4F, 0xFF);
    COL_GAIN   = C2D_Color32(0x7C, 0xE0, 0x8A, 0xFF);
    COL_LOSS   = C2D_Color32(0xFF, 0x7A, 0x7A, 0xFF);
    COL_POISON = C2D_Color32(0x9C, 0xE0, 0x4F, 0xFF);
    COL_OUT    = C2D_Color32(0x00, 0x00, 0x00, 0xA8);
    COL_PLAYER[0] = C2D_Color32(0x8E, 0x2E, 0x3A, 0xFF); /* red   */
    COL_PLAYER[1] = C2D_Color32(0x24, 0x52, 0x8C, 0xFF); /* blue  */
    COL_PLAYER[2] = C2D_Color32(0x2E, 0x6B, 0x3E, 0xFF); /* green */
    COL_PLAYER[3] = C2D_Color32(0x6A, 0x3E, 0x8C, 0xFF); /* purple*/
}

/* ---------- drawing helpers ---------- */
static void text(float x, float y, float s, u32 col, u32 align, bool vcenter, const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);

    C2D_Text t;
    C2D_TextParse(&t, g_textBuf, buf);
    C2D_TextOptimize(&t);
    if (vcenter) {
        float w, h;
        C2D_TextGetDimensions(&t, s, s, &w, &h);
        y -= h / 2.0f;
    }
    C2D_DrawText(&t, C2D_WithColor | align, x, y, 0.5f, s, s, col);
}

static void rect(float x, float y, float w, float h, u32 c) { C2D_DrawRectSolid(x, y, 0.5f, w, h, c); }

static void outline(float x, float y, float w, float h, float t, u32 c)
{
    rect(x, y, w, t, c);
    rect(x, y + h - t, w, t, c);
    rect(x, y, t, h, c);
    rect(x + w - t, y, t, h, c);
}

/* ---------- layout ---------- */
typedef struct { float x, y, w, h; } Rect;

static Rect panel_rect(int n, int i)
{
    switch (n) {
    case 2:  return (Rect){ i * 160.0f, 0, 160, 240 };
    case 3:  return i < 2 ? (Rect){ i * 160.0f, 0, 160, 120 } : (Rect){ 0, 120, 320, 120 };
    default: return (Rect){ (i % 2) * 160.0f, (i / 2) * 120.0f, 160, 120 };
    }
}

static int panel_at(int px, int py)
{
    for (int i = 0; i < g_game.numPlayers; i++) {
        Rect r = panel_rect(g_game.numPlayers, i);
        if (px >= r.x && px < r.x + r.w && py >= r.y && py < r.y + r.h)
            return i;
    }
    return -1;
}

static const char *mode_name(int m)
{
    switch (m) {
    case MODE_LIFE:   return "LIFE";
    case MODE_POISON: return "POISON";
    default:          return "COMMANDER DMG";
    }
}

/* ---------- state changes (with undo + autosave) ---------- */
static int  g_lastTarget = -1, g_lastMode = -1;
static u64  g_lastChange = 0;
static bool g_dirty = false;

static void mark_dirty(u64 now) { g_dirty = true; g_lastChange = now; }

static void apply(int target, int amount, u64 now)
{
    bool newBurst = target != g_lastTarget || g_game.mode != g_lastMode ||
                    now - g_lastChange > BURST_GAP_MS;
    Game before = g_game;
    if (game_adjust(&g_game, target, amount, now)) {
        if (newBurst) history_push(&g_hist, &before);
        g_lastTarget = target;
        g_lastMode   = g_game.mode;
        mark_dirty(now);
    }
}

static void save_now(void)
{
    mkdir("sdmc:/3ds", 0777);
    mkdir(SAVE_DIR, 0777);
    game_save(&g_game, SAVE_PATH);
    g_dirty = false;
}

/* ---------- menu ---------- */
enum { MI_RESUME, MI_NEWGAME, MI_PLAYERS, MI_LIFE, MI_HIGHROLL, MI_EXIT, MI_COUNT };
static const int LIFE_OPTIONS[] = { 20, 25, 30, 40 };
#define NUM_LIFE_OPTIONS 4

static bool g_menuOpen = false;
static int  g_menuSel = 0, g_menuPlayers = 2, g_menuLifeIdx = 0;

static void open_menu(void)
{
    g_menuOpen = true;
    g_menuSel = MI_RESUME;
    g_menuPlayers = g_game.numPlayers;
    g_menuLifeIdx = 0;
    for (int i = 0; i < NUM_LIFE_OPTIONS; i++)
        if (LIFE_OPTIONS[i] == g_game.startingLife) g_menuLifeIdx = i;
}

/* returns false if the user chose Exit */
static bool update_menu(u32 kDown, u32 kRep, u64 now)
{
    if (kDown & (KEY_B | KEY_START)) { g_menuOpen = false; return true; }
    if (kRep & KEY_UP)   g_menuSel = (g_menuSel + MI_COUNT - 1) % MI_COUNT;
    if (kRep & KEY_DOWN) g_menuSel = (g_menuSel + 1) % MI_COUNT;

    int dir = (kRep & KEY_RIGHT) ? 1 : (kRep & KEY_LEFT) ? -1 : 0;
    if (dir && g_menuSel == MI_PLAYERS) {
        g_menuPlayers += dir;
        if (g_menuPlayers < MIN_PLAYERS) g_menuPlayers = MAX_PLAYERS;
        if (g_menuPlayers > MAX_PLAYERS) g_menuPlayers = MIN_PLAYERS;
    }
    if (dir && g_menuSel == MI_LIFE)
        g_menuLifeIdx = (g_menuLifeIdx + dir + NUM_LIFE_OPTIONS) % NUM_LIFE_OPTIONS;

    if (kDown & KEY_A) {
        switch (g_menuSel) {
        case MI_RESUME:
            g_menuOpen = false;
            break;
        case MI_NEWGAME:
        case MI_PLAYERS:
        case MI_LIFE:
            history_push(&g_hist, &g_game);   /* a new game can be undone too */
            game_new(&g_game, g_menuPlayers, LIFE_OPTIONS[g_menuLifeIdx], now);
            mark_dirty(now);
            g_menuOpen = false;
            break;
        case MI_HIGHROLL:
            game_high_roll(&g_game);
            mark_dirty(now);
            g_menuOpen = false;
            break;
        case MI_EXIT:
            return false;
        }
    }
    return true;
}

/* ---------- rendering ---------- */
static void draw_bottom(u64 now)
{
    int n = g_game.numPlayers;
    float bigScale = (n == 2) ? 2.4f : 1.7f;

    for (int i = 0; i < n; i++) {
        Rect r = panel_rect(n, i);
        const Player *p = &g_game.p[i];
        float cx = r.x + r.w / 2, cy = r.y + r.h / 2;

        rect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, COL_PLAYER[i]);

        /* +/- hints */
        text(cx, r.y + 6, 0.6f, COL_DIM, C2D_AlignCenter, false, "+");
        text(cx, r.y + r.h - 24, 0.6f, COL_DIM, C2D_AlignCenter, false, "-");
        text(r.x + 8, r.y + 6, 0.45f, COL_DIM, 0, false, "P%d", i + 1);

        /* main number */
        if (g_game.mode == MODE_POISON) {
            text(cx, cy, bigScale, COL_POISON, C2D_AlignCenter, true, "%d", (int)p->poison);
            text(cx, cy + bigScale * 17, 0.45f, COL_DIM, C2D_AlignCenter, false, "poison  (life %d)", (int)p->life);
        } else {
            text(cx, cy, bigScale, COL_TEXT, C2D_AlignCenter, true, "%d", (int)p->life);
            if (g_game.mode == MODE_CMDR) {
                if (i == g_game.selected)
                    text(cx, cy + bigScale * 17, 0.45f, COL_HILITE, C2D_AlignCenter, false, "COMMANDER");
                else
                    text(cx, cy + bigScale * 17, 0.45f, COL_DIM, C2D_AlignCenter, false,
                         "from P%d: %d", g_game.selected + 1, (int)p->cmdr[g_game.selected]);
            } else if (p->poison > 0) {
                text(cx, cy + bigScale * 17, 0.45f, COL_POISON, C2D_AlignCenter, false, "poison %d", (int)p->poison);
            }
        }

        /* Lotus-style running change bubble */
        int d = game_display_delta(p, now);
        if (d != 0)
            text(r.x + r.w - 10, r.y + 6, 0.65f, d > 0 ? COL_GAIN : COL_LOSS, C2D_AlignRight, false,
                 "%+d", d);

        if (i == g_game.selected)
            outline(r.x + 2, r.y + 2, r.w - 4, r.h - 4, 3, COL_HILITE);

        if (game_player_out(&g_game, i)) {
            rect(r.x + 2, r.y + 2, r.w - 4, r.h - 4, COL_OUT);
            text(cx, cy, 1.0f, COL_LOSS, C2D_AlignCenter, true, "OUT");
        }
    }
}

static void draw_menu(void)
{
    text(TOP_W / 2, 14, 0.8f, COL_HILITE, C2D_AlignCenter, false, "Menu");
    const char *labels[MI_COUNT];
    char players[32], life[32];
    snprintf(players, sizeof players, "Players:  < %d >", g_menuPlayers);
    snprintf(life, sizeof life, "Starting life:  < %d >", LIFE_OPTIONS[g_menuLifeIdx]);
    labels[MI_RESUME]   = "Resume";
    labels[MI_NEWGAME]  = "New game";
    labels[MI_PLAYERS]  = players;
    labels[MI_LIFE]     = life;
    labels[MI_HIGHROLL] = "High roll (who goes first)";
    labels[MI_EXIT]     = "Save & exit";

    for (int i = 0; i < MI_COUNT; i++) {
        float y = 54 + i * 26;
        if (i == g_menuSel) rect(60, y - 2, TOP_W - 120, 24, C2D_Color32(0xFF, 0xFF, 0xFF, 0x22));
        text(TOP_W / 2, y, 0.6f, i == g_menuSel ? COL_HILITE : COL_TEXT, C2D_AlignCenter, false, "%s", labels[i]);
    }
    text(TOP_W / 2, 214, 0.45f, COL_DIM, C2D_AlignCenter, false,
         "Up/Down choose   Left/Right change   A select   B back");
}

static void draw_top(u64 now)
{
    if (g_menuOpen) { draw_menu(); return; }

    /* header */
    u64 secs = (now - g_game.startTime) / 1000;
    text(10, 6, 0.6f, COL_TEXT, 0, false, "LifeTracker 3DS");
    if (secs >= 3600)
        text(TOP_W - 10, 6, 0.6f, COL_DIM, C2D_AlignRight, false, "%llu:%02llu:%02llu",
             secs / 3600, (secs / 60) % 60, secs % 60);
    else
        text(TOP_W - 10, 6, 0.6f, COL_DIM, C2D_AlignRight, false, "%02llu:%02llu", secs / 60, secs % 60);

    if (g_game.mode == MODE_CMDR)
        text(10, 28, 0.5f, COL_HILITE, 0, false, "Tap mode: %s from P%d  (L/R picks source)",
             mode_name(g_game.mode), g_game.selected + 1);
    else
        text(10, 28, 0.5f, COL_HILITE, 0, false, "Tap mode: %s  (Y to change)", mode_name(g_game.mode));

    /* player rows */
    int n = g_game.numPlayers;
    float rowH = 34, y0 = 50;
    for (int i = 0; i < n; i++) {
        const Player *p = &g_game.p[i];
        float y = y0 + i * rowH;
        bool out = game_player_out(&g_game, i);

        rect(10, y + 4, 8, rowH - 8, COL_PLAYER[i]);
        if (i == g_game.selected) rect(6, y + 4, 3, rowH - 8, COL_HILITE);
        text(26, y + rowH / 2, 0.6f, COL_TEXT, 0, true, "P%d", i + 1);
        text(110, y + rowH / 2, 0.9f, out ? COL_LOSS : COL_TEXT, C2D_AlignRight, true, "%d", (int)p->life);
        text(122, y + rowH / 2, 0.45f, p->poison ? COL_POISON : COL_DIM, 0, true, "psn %d", (int)p->poison);

        char cmd[64];
        int len = snprintf(cmd, sizeof cmd, "cmdr");
        for (int j = 0; j < n; j++) {
            if (j == i) continue;
            len += snprintf(cmd + len, sizeof cmd - len, "  P%d:%d", j + 1, (int)p->cmdr[j]);
        }
        text(190, y + rowH / 2, 0.45f, COL_DIM, 0, true, "%s", cmd);
        if (out) text(TOP_W - 10, y + rowH / 2, 0.5f, COL_LOSS, C2D_AlignRight, true, "OUT");
    }

    /* dice */
    text(10, 190, 0.5f, COL_TEXT, 0, false, "Die: %s", game_die_name(g_game.dieIndex));
    if (g_game.rollText[0])
        text(90, 190, 0.5f, COL_HILITE, 0, false, "%s", g_game.rollText);

    /* controls */
    text(TOP_W / 2, 210, 0.4f, COL_DIM, C2D_AlignCenter, false,
         "Up/Down +-1  Left/Right +-5  L/R select  Y mode  B undo");
    text(TOP_W / 2, 224, 0.4f, COL_DIM, C2D_AlignCenter, false,
         "X roll  SELECT change die  ZL high roll  START menu");
}

/* ---------- main ---------- */
int main(void)
{
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();

    C3D_RenderTarget *top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    C3D_RenderTarget *bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    g_textBuf = C2D_TextBufNew(4096);
    init_colors();
    hidSetRepeatParameters(25, 5);

    u64 now = osGetTime();
    srand((unsigned)now);
    history_clear(&g_hist);
    if (!game_load(&g_game, SAVE_PATH))   /* resume the last game if there is one */
        game_new(&g_game, 2, 20, now);

    int touchPanel = -1, touchSign = 0;
    u64 touchStart = 0, lastRepeat = 0;
    bool running = true;

    while (running && aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown(), kHeld = hidKeysHeld(), kRep = hidKeysDownRepeat();
        touchPosition tp;
        hidTouchRead(&tp);
        now = osGetTime();

        if (g_menuOpen) {
            running = update_menu(kDown, kRep, now);
        } else {
            if (kDown & KEY_START) open_menu();

            /* touch: top half +1, bottom half -1, hold to repeat */
            if (kDown & KEY_TOUCH) {
                touchPanel = panel_at(tp.px, tp.py);
                if (touchPanel >= 0) {
                    Rect r = panel_rect(g_game.numPlayers, touchPanel);
                    touchSign = (tp.py < r.y + r.h / 2) ? 1 : -1;
                    if (g_game.mode != MODE_CMDR) g_game.selected = touchPanel;
                    apply(touchPanel, touchSign, now);
                    touchStart = lastRepeat = now;
                }
            } else if ((kHeld & KEY_TOUCH) && touchPanel >= 0) {
                if (now - touchStart > HOLD_DELAY_MS && now - lastRepeat >= HOLD_REPEAT_MS) {
                    apply(touchPanel, touchSign, now);
                    lastRepeat = now;
                }
            }
            if (!(kHeld & KEY_TOUCH)) touchPanel = -1;

            /* buttons */
            if (kRep & KEY_UP)    apply(g_game.selected, 1, now);
            if (kRep & KEY_DOWN)  apply(g_game.selected, -1, now);
            if (kRep & KEY_RIGHT) apply(g_game.selected, 5, now);
            if (kRep & KEY_LEFT)  apply(g_game.selected, -5, now);
            if (kDown & KEY_R)    { game_select_next(&g_game, 1);  mark_dirty(now); }
            if (kDown & KEY_L)    { game_select_next(&g_game, -1); mark_dirty(now); }
            if (kDown & KEY_Y)    { game_next_mode(&g_game);       mark_dirty(now); }
            if (kDown & KEY_X)    { game_roll_die(&g_game);        mark_dirty(now); }
            if (kDown & KEY_SELECT) { game_next_die(&g_game);      mark_dirty(now); }
            if (kDown & KEY_ZL)   { game_high_roll(&g_game);       mark_dirty(now); }
            if (kDown & KEY_B) {
                if (history_pop(&g_hist, &g_game)) {
                    g_lastTarget = -1;
                    mark_dirty(now);
                }
            }
        }

        /* autosave shortly after things settle down */
        if (g_dirty && now - g_lastChange > SAVE_DELAY_MS)
            save_now();

        C2D_TextBufClear(g_textBuf);
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_TargetClear(top, COL_BG);
        C2D_SceneBegin(top);
        draw_top(now);
        C2D_TargetClear(bot, COL_BG);
        C2D_SceneBegin(bot);
        draw_bottom(now);
        C3D_FrameEnd(0);
    }

    save_now();
    C2D_TextBufDelete(g_textBuf);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
