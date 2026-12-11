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
#define POISON_LETHAL     10
#define CMDR_LETHAL       21
#define DELTA_TIMEOUT_MS  2000   /* how long the "+3" bubble stays up */
#define UNDO_DEPTH        64
#define SAVE_MAGIC        0x4C543344u /* 'LT3D' */
#define SAVE_VERSION      1

typedef enum {
    MODE_LIFE = 0,
    MODE_POISON,
    MODE_CMDR,      /* tap = commander damage from the selected player */
    MODE_COUNT
} AdjustMode;

typedef struct {
    int32_t  life;
    int32_t  poison;
    int32_t  cmdr[MAX_PLAYERS];  /* commander damage received FROM player j */
    int32_t  delta;              /* running life change shown as a bubble */
    uint64_t deltaTime;          /* ms timestamp of the last life change */
} Player;

typedef struct {
    uint32_t magic;
    uint32_t version;
    int32_t  numPlayers;
    int32_t  startingLife;
    int32_t  selected;           /* highlighted player / commander source */
    int32_t  mode;               /* AdjustMode */
    int32_t  dieIndex;           /* index into the dice table */
    uint64_t startTime;          /* ms timestamp the game started */
    char     rollText[96];       /* last dice / high-roll result */
    Player   p[MAX_PLAYERS];
} Game;

typedef struct {
    Game snaps[UNDO_DEPTH];
    int  count;
    int  head;
} History;

/* Game lifecycle */
void game_new(Game *g, int numPlayers, int startingLife, uint64_t now);

/* Apply +/- amount to target according to g->mode. Returns true if anything changed. */
bool game_adjust(Game *g, int target, int amount, uint64_t now);

/* Life delta to display for a player right now (0 = hide bubble). */
int  game_display_delta(const Player *p, uint64_t now);

/* A player is out at <=0 life, 10+ poison, or 21+ damage from one commander. */
bool game_player_out(const Game *g, int i);

void game_next_mode(Game *g);
void game_select_next(Game *g, int dir);

/* Dice */
int         game_num_dice(void);
const char *game_die_name(int idx);
int         game_die_sides(int idx);
void        game_next_die(Game *g);
void        game_roll_die(Game *g);    /* rolls the current die into rollText */
int         game_high_roll(Game *g);   /* every player rolls d20; returns winner */

/* Persistence (crash / power-off protection) */
bool game_save(const Game *g, const char *path);
bool game_load(Game *g, const char *path);

/* Undo */
void history_clear(History *h);
void history_push(History *h, const Game *g);
bool history_pop(History *h, Game *g);

#endif
