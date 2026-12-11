/*
 * dice.h - 3D d20 geometry and the "one big table" dice physics.
 * Platform-independent (plain C + libm) so it can be tested on a PC.
 *
 * World coordinates: the top screen is x 0..400, y 0..240. The bottom screen
 * sits centred underneath it at x 40..360, y 240..480.
 */
#ifndef DICE_H
#define DICE_H

#include <stdbool.h>

#define DIE_MAX_PLAYERS 4
#define DIE_MAX_STEPS   1000      /* physics runs at 120 steps per second */
#define DIE_STEP_HZ     120
#define DIE_RADIUS      36.0f     /* about 20 mm on a New 3DS XL screen */
#define TABLE_BX        40.0f     /* bottom screen offset inside the world */
#define TABLE_BY        240.0f
#define DIE_MAX_EVENTS  64

typedef struct { float x, y, hz; float R[9]; } DieStep;
typedef struct { int step; float vol; } DieEvent;   /* a wall, floor or dice hit */

typedef struct {
    bool     active;       /* has a path to show */
    bool     out;          /* not part of the current re-roll */
    int      final;        /* the number it lands on */
    int      nsteps;
    DieStep  path[DIE_MAX_STEPS + 1];
    float    M0[9];        /* starting orientation, chosen so it lands on `final` */
    DieEvent ev[DIE_MAX_EVENTS];
    int      nev;
    int      lastStep;     /* last step whose sounds were played */
} Die;

typedef struct {
    float x[3], y[3];      /* projected corners, in die units (multiply by R/1.902) */
    float cx, cy;          /* projected centre */
    float depth, nz, bright;
    float ux, uy, rx, ry;  /* projected "up" and "right" of the number */
    int   num;
} DieFace;

void dice_init(void);

/* Throw every die with roll[i] set, starting at (sx[i], sy[i]) in world
 * coordinates. Dice that are active but not rolling stay put as obstacles. */
void dice_sim(Die *dice, int n, const bool *roll, const float *sx, const float *sy);

/* Orientation of a die at a given step (path rotation x starting orientation). */
void dice_matrix_at(const Die *d, int step, float out[9]);

/* Visible faces of a die with orientation M, sorted back to front.
 * *front gets the index (into out) of the face pointing most at the viewer. */
int dice_faces(const float M[9], DieFace out[20], int *front);

/* For tests: orientation that shows `num` facing the viewer. */
void dice_end_matrix(int num, float out[9]);
int  dice_front_number(const float M[9]);
int  dice_face_number(int face);

#endif
