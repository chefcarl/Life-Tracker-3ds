/*
 * game.c - platform-independent game logic for LifeTracker 3DS.
 */
#include "game.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { const char *name; int sides; } Die;

static const Die DICE[] = {
    { "Coin", 2 }, { "D4", 4 }, { "D6", 6 }, { "D8", 8 },
    { "D10", 10 }, { "D12", 12 }, { "D20", 20 }, { "D100", 100 },
};
#define NUM_DICE ((int)(sizeof(DICE) / sizeof(DICE[0])))
#define D20_INDEX 6

static int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

void game_new(Game *g, int numPlayers, int startingLife, uint64_t now)
{
    bool keep = g->magic == SAVE_MAGIC;
    int keepDie = keep ? g->dieIndex : D20_INDEX;
    int32_t col[MAX_PLAYERS] = {0, 1, 2, 3}, par[MAX_PLAYERS] = {0, 0, 0, 0};
    if (keep) { memcpy(col, g->color, sizeof col); memcpy(par, g->partner, sizeof par); }
    memset(g, 0, sizeof(*g));
    g->magic        = SAVE_MAGIC;
    g->version      = SAVE_VERSION;
    g->numPlayers   = clampi(numPlayers, MIN_PLAYERS, MAX_PLAYERS);
    g->startingLife = startingLife > 0 ? startingLife : 40;
    g->dieIndex     = clampi(keepDie, 0, NUM_DICE - 1);
    g->startTime    = now;
    memcpy(g->color, col, sizeof col);
    memcpy(g->partner, par, sizeof par);
    for (int i = 0; i < MAX_PLAYERS; i++)
        g->p[i].life = g->startingLife;
}

void game_set_color(Game *g, int i, int k)
{
    if (i < 0 || i >= MAX_PLAYERS || k < 0 || k >= NUM_COLORS) return;
    for (int j = 0; j < MAX_PLAYERS; j++)
        if (j != i && g->color[j] == k) g->color[j] = g->color[i];
    g->color[i] = k;
}

static void bump_delta(Player *p, int change, uint64_t now)
{
    if (now - p->deltaTime > DELTA_TIMEOUT_MS)
        p->delta = 0;
    p->delta    += change;
    p->deltaTime = now;
    if (change < 0) { p->hurtTime = now; p->healTime = 0; }
    else if (change > 0) { p->healTime = now; p->hurtTime = 0; }
}

bool game_change_life(Game *g, int target, int amount, uint64_t now)
{
    if (target < 0 || target >= g->numPlayers || amount == 0)
        return false;
    g->p[target].life += amount;
    bump_delta(&g->p[target], amount, now);
    return true;
}

bool game_change_cmdr(Game *g, int victim, int src, int which, int amount, uint64_t now)
{
    if (victim < 0 || victim >= g->numPlayers || src < 0 || src >= g->numPlayers || victim == src)
        return false;
    Player *p = &g->p[victim];
    int32_t *slot = (which && g->partner[src]) ? &p->cmdr2[src] : &p->cmdr[src];
    int old = *slot;
    int nv  = old + amount;
    if (nv < 0) nv = 0;
    int applied = nv - old;
    if (applied == 0) return false;
    *slot    = nv;
    p->life -= applied;
    bump_delta(p, -applied, now);
    return true;
}

int game_display_delta(const Player *p, uint64_t now)
{
    if (p->delta == 0 || now - p->deltaTime > DELTA_TIMEOUT_MS)
        return 0;
    return p->delta;
}

bool game_player_out(const Game *g, int i)
{
    const Player *p = &g->p[i];
    if (p->life <= 0)
        return true;
    for (int j = 0; j < g->numPlayers; j++)
        if (p->cmdr[j] >= CMDR_LETHAL || (g->partner[j] && p->cmdr2[j] >= CMDR_LETHAL))
            return true;
    return false;
}

void game_select_next(Game *g, int dir)
{
    g->selected = (g->selected + dir + g->numPlayers) % g->numPlayers;
}

int         game_num_dice(void)     { return NUM_DICE; }
const char *game_die_name(int idx)  { return DICE[clampi(idx, 0, NUM_DICE - 1)].name; }
int         game_die_sides(int idx) { return DICE[clampi(idx, 0, NUM_DICE - 1)].sides; }
void        game_next_die(Game *g)  { g->dieIndex = (g->dieIndex + 1) % NUM_DICE; g->rollText[0] = '\0'; }

void game_roll_die(Game *g)
{
    int sides = game_die_sides(g->dieIndex);
    int r = 1 + rand() % sides;
    if (sides == 2) {
        snprintf(g->rollName, sizeof g->rollName, "Coin flip");
        snprintf(g->rollText, sizeof g->rollText, "%s", r == 1 ? "Heads" : "Tails");
    } else {
        snprintf(g->rollName, sizeof g->rollName, "%s", game_die_name(g->dieIndex));
        snprintf(g->rollText, sizeof g->rollText, "%d", r);
    }
}

bool game_save(const Game *g, const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    bool ok = fwrite(g, sizeof(*g), 1, f) == 1;
    fclose(f);
    return ok;
}

bool game_load(Game *g, const char *path)
{
    Game tmp;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    bool ok = fread(&tmp, sizeof tmp, 1, f) == 1;
    fclose(f);
    if (!ok || tmp.magic != SAVE_MAGIC || tmp.version != SAVE_VERSION) return false;
    if (tmp.numPlayers < MIN_PLAYERS || tmp.numPlayers > MAX_PLAYERS)  return false;
    if (tmp.selected < 0 || tmp.selected >= tmp.numPlayers)            return false;
    if (tmp.dieIndex < 0 || tmp.dieIndex >= NUM_DICE)                  return false;
    for (int i = 0; i < MAX_PLAYERS; i++)
        if (tmp.color[i] < 0 || tmp.color[i] >= NUM_COLORS)           return false;
    tmp.rollName[sizeof tmp.rollName - 1] = '\0';
    tmp.rollText[sizeof tmp.rollText - 1] = '\0';
    for (int i = 0; i < MAX_PLAYERS; i++) { tmp.p[i].delta = 0; tmp.p[i].hurtTime = tmp.p[i].healTime = 0; }
    *g = tmp;
    return true;
}

void history_clear(History *h) { h->count = 0; h->head = 0; }

void history_push(History *h, const Game *g)
{
    h->snaps[h->head] = *g;
    h->head = (h->head + 1) % UNDO_DEPTH;
    if (h->count < UNDO_DEPTH) h->count++;
}

bool history_pop(History *h, Game *g)
{
    if (h->count == 0) return false;
    h->head = (h->head - 1 + UNDO_DEPTH) % UNDO_DEPTH;
    h->count--;
    *g = h->snaps[h->head];
    for (int i = 0; i < MAX_PLAYERS; i++) g->p[i].delta = 0;
    return true;
}
