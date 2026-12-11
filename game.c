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
    int keepDie = (g->magic == SAVE_MAGIC) ? g->dieIndex : D20_INDEX;
    memset(g, 0, sizeof(*g));
    g->magic        = SAVE_MAGIC;
    g->version      = SAVE_VERSION;
    g->numPlayers   = clampi(numPlayers, MIN_PLAYERS, MAX_PLAYERS);
    g->startingLife = startingLife > 0 ? startingLife : 20;
    g->selected     = 0;
    g->mode         = MODE_LIFE;
    g->dieIndex     = clampi(keepDie, 0, NUM_DICE - 1);
    g->startTime    = now;
    for (int i = 0; i < MAX_PLAYERS; i++)
        g->p[i].life = g->startingLife;
}

static void bump_delta(Player *p, int change, uint64_t now)
{
    if (now - p->deltaTime > DELTA_TIMEOUT_MS)
        p->delta = 0;
    p->delta    += change;
    p->deltaTime = now;
}

bool game_adjust(Game *g, int target, int amount, uint64_t now)
{
    if (target < 0 || target >= g->numPlayers || amount == 0)
        return false;
    Player *p = &g->p[target];

    switch (g->mode) {
    case MODE_LIFE:
        p->life += amount;
        bump_delta(p, amount, now);
        return true;

    case MODE_POISON: {
        int nv = p->poison + amount;
        if (nv < 0) nv = 0;
        if (nv == p->poison) return false;
        p->poison = nv;
        return true;
    }

    case MODE_CMDR: {
        int src = g->selected;
        if (src == target) return false;          /* can't hit yourself */
        int old = p->cmdr[src];
        int nv  = old + amount;
        if (nv < 0) nv = 0;
        int applied = nv - old;
        if (applied == 0) return false;
        p->cmdr[src] = nv;
        p->life     -= applied;                   /* commander damage is also life loss */
        bump_delta(p, -applied, now);
        return true;
    }
    }
    return false;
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
    if (p->life <= 0 || p->poison >= POISON_LETHAL)
        return true;
    for (int j = 0; j < g->numPlayers; j++)
        if (p->cmdr[j] >= CMDR_LETHAL)
            return true;
    return false;
}

void game_next_mode(Game *g) { g->mode = (g->mode + 1) % MODE_COUNT; }

void game_select_next(Game *g, int dir)
{
    g->selected = (g->selected + dir + g->numPlayers) % g->numPlayers;
}

int         game_num_dice(void)       { return NUM_DICE; }
const char *game_die_name(int idx)    { return DICE[clampi(idx, 0, NUM_DICE - 1)].name; }
int         game_die_sides(int idx)   { return DICE[clampi(idx, 0, NUM_DICE - 1)].sides; }
void        game_next_die(Game *g)    { g->dieIndex = (g->dieIndex + 1) % NUM_DICE; }

static int roll(int sides) { return 1 + rand() % sides; }

void game_roll_die(Game *g)
{
    int sides = game_die_sides(g->dieIndex);
    int r = roll(sides);
    if (sides == 2)
        snprintf(g->rollText, sizeof g->rollText, "Coin flip: %s", r == 1 ? "HEADS" : "TAILS");
    else
        snprintf(g->rollText, sizeof g->rollText, "%s: %d", game_die_name(g->dieIndex), r);
}

int game_high_roll(Game *g)
{
    int rolls[MAX_PLAYERS];
    int best, winner, ties;
    do {  /* re-roll the whole table until there's a single highest roll */
        best = 0; winner = 0; ties = 0;
        for (int i = 0; i < g->numPlayers; i++) {
            rolls[i] = roll(20);
            if (rolls[i] > best)       { best = rolls[i]; winner = i; ties = 0; }
            else if (rolls[i] == best) { ties++; }
        }
    } while (ties > 0);

    int n = snprintf(g->rollText, sizeof g->rollText, "High roll:");
    for (int i = 0; i < g->numPlayers && n < (int)sizeof g->rollText; i++)
        n += snprintf(g->rollText + n, sizeof g->rollText - n, " P%d=%d", i + 1, rolls[i]);
    if (n < (int)sizeof g->rollText)
        snprintf(g->rollText + n, sizeof g->rollText - n, "  P%d starts!", winner + 1);
    g->selected = winner;
    return winner;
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
    if (tmp.mode < 0 || tmp.mode >= MODE_COUNT)                        return false;
    if (tmp.dieIndex < 0 || tmp.dieIndex >= NUM_DICE)                  return false;
    tmp.rollText[sizeof tmp.rollText - 1] = '\0';
    for (int i = 0; i < MAX_PLAYERS; i++) tmp.p[i].delta = 0;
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
