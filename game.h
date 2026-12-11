/*
 * game.h - platform-independent game state for LifeTracker 3DS.
 * No libctru dependencies here, so this can be unit-tested on a PC.
 */
#ifndef GAME_H
#define GAME_H

#include <stdbool.h>
#include <stdint.h>

#define MAX_PLAYERS       4
#define MIN_PLAYERS       2
#define CMDR_LETHAL       21
#define DELTA_TIMEOUT_MS  2000   /* how long the "+3" bubble stays up */
#define UNDO_DEPTH        64
#define SAVE_MAGIC        0x4C543344u /* 'LT3D' */
#define SAVE_VERSION      3
#define NUM_COLORS        10

typedef struct {
    int32_t  life;
    int32_t  cmdr[MAX_PLAYERS];  /* commander damage received FROM player j */
    int32_t  cmdr2[MAX_PLAYERS]; /* ...from player j's second commander (Partners) */
    int32_t  delta;              /* running life change shown as a bubble */
    uint64_t deltaTime;          /* ms timestamp of the last life change */
    uint64_t hurtTime, healTime; /* for the hurt / heal animations */
} Player;

typedef struct {
    uint32_t magic;
    uint32_t version;
    int32_t  numPlayers;
    int32_t  startingLife;
    int32_t  selected;           /* highlighted player (D-pad target) */
    int32_t  dieIndex;           /* die used by the quick roll (ZL) */
    uint64_t startTime;          /* ms timestamp the game started */
    char     rollName[32];       /* e.g. "D20" or "Coin flip" */
    char     rollText[16];       /* e.g. "17" or "Heads" */
    int32_t  color[MAX_PLAYERS];   /* index into the colour palette */
    int32_t  partner[MAX_PLAYERS]; /* 1 = this player has Partners */
    Player   p[MAX_PLAYERS];
} Game;

typedef struct {
    Game snaps[UNDO_DEPTH];
    int  count;
    int  head;
} History;

void game_new(Game *g, int numPlayers, int startingLife, uint64_t now);

/* Life change for one player. Returns true if anything changed. */
bool game_change_life(Game *g, int target, int amount, uint64_t now);

/* Commander damage that `victim` received from `src`. Also changes life. */
bool game_change_cmdr(Game *g, int victim, int src, int which, int amount, uint64_t now);

/* Give player i colour k, swapping with whoever had it. */
void game_set_color(Game *g, int i, int k);

int  game_display_delta(const Player *p, uint64_t now);

/* A player is out at <= 0 life or 21+ damage from one commander (each Partner counts alone). */
bool game_player_out(const Game *g, int i);

void game_select_next(Game *g, int dir);

/* Quick die roll (ZL) */
int         game_num_dice(void);
const char *game_die_name(int idx);
int         game_die_sides(int idx);
void        game_next_die(Game *g);
void        game_roll_die(Game *g);

bool game_save(const Game *g, const char *path);
bool game_load(Game *g, const char *path);

void history_clear(History *h);
void history_push(History *h, const Game *g);
bool history_pop(History *h, Game *g);

#endif
