/* PC-side tests:  gcc -Isource source/game.c source/dice.c tests/test_game.c -lm -o t && ./t */
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "game.h"
#include "dice.h"

static Die dice[4];

int main(void)
{
    static Game g; static History h;
    game_new(&g, 4, 40, 1000);
    assert(g.numPlayers == 4 && g.p[3].life == 40);

    /* life + delta bubble */
    assert(game_change_life(&g, 1, -3, 1000));
    assert(g.p[1].life == 37 && game_display_delta(&g.p[1], 1500) == -3);
    game_change_life(&g, 1, -2, 2000);
    assert(game_display_delta(&g.p[1], 2100) == -5);
    assert(game_display_delta(&g.p[1], 5000) == 0);

    /* commander damage */
    assert(!game_change_cmdr(&g, 0, 0, 0, 5, 0));
    game_change_cmdr(&g, 3, 0, 0, 21, 0);
    assert(g.p[3].cmdr[0] == 21 && g.p[3].life == 19 && game_player_out(&g, 3));
    game_change_cmdr(&g, 3, 0, 0, -30, 0);
    assert(g.p[3].cmdr[0] == 0 && g.p[3].life == 40 && !game_player_out(&g, 3));

    /* partners: second commander tracked separately */
    g.partner[1] = 1;
    game_change_cmdr(&g, 2, 1, 1, 21, 0);
    assert(g.p[2].cmdr2[1] == 21 && g.p[2].cmdr[1] == 0 && game_player_out(&g, 2));
    game_change_cmdr(&g, 2, 1, 1, -21, 0);
    g.partner[1] = 0;
    game_change_cmdr(&g, 2, 1, 1, 3, 0);          /* no partner: goes to commander 1 */
    assert(g.p[2].cmdr[1] == 3);
    game_change_cmdr(&g, 2, 1, 0, -3, 0);

    /* colours swap */
    game_set_color(&g, 0, 1);
    assert(g.color[0] == 1 && g.color[1] == 0);
    game_set_color(&g, 0, 0);
    game_new(&g, 4, 40, 0);
    assert(g.color[1] == 1 && g.color[0] == 0);   /* kept across new games */

    /* undo */
    history_clear(&h);
    history_push(&h, &g);
    game_change_life(&g, 0, -40, 0);
    assert(game_player_out(&g, 0));
    assert(history_pop(&h, &g) && g.p[0].life == 40);
    assert(!history_pop(&h, &g));

    /* quick die */
    for (int i = 0; i < 100; i++) { game_roll_die(&g); int v = atoi(g.rollText); assert(v >= 1 && v <= 20); }

    /* save / load */
    assert(game_save(&g, "/tmp/lt3d.bin"));
    static Game g2;
    assert(game_load(&g2, "/tmp/lt3d.bin") && g2.p[1].life == g.p[1].life);

    /* dice: numbering, landing, staying on the table */
    dice_init();
    int seen[21] = {0};
    for (int f = 0; f < 20; f++) seen[dice_face_number(f)]++;
    for (int v = 1; v <= 20; v++) assert(seen[v] == 1);
    for (int v = 1; v <= 20; v++) { float M[9]; dice_end_matrix(v, M); assert(dice_front_number(M) == v); }

    bool roll[4] = {true, true, true, true};
    float sx[4] = {120, 280, 120, 280}, sy[4] = {300, 300, 420, 420};
    int crossed = 0, wrong = 0, outside = 0, overlaps = 0;
    for (int t = 0; t < 200; t++) {
        memset(dice, 0, sizeof dice);
        dice_sim(dice, 4, roll, sx, sy);
        for (int i = 0; i < 4; i++) {
            Die *d = &dice[i]; bool top = false, bot = false;
            for (int k = 0; k < d->nsteps; k++) {
                float x = d->path[k].x, y = d->path[k].y, R = DIE_RADIUS;
                if (x < R - 1 || x > 400 - R + 1 || y < R - 1 || y > 480 - R + 1 ||
                    (y > TABLE_BY - R + 1 && (x < TABLE_BX + R - 1 || x > TABLE_BX + 320 - R + 1))) outside++;
                if (y < TABLE_BY) top = true; else bot = true;
            }
            if (top && bot) crossed++;
            float M[9]; dice_matrix_at(d, d->nsteps - 1, M);
            if (dice_front_number(M) != d->final) wrong++;
        }
        for (int i = 0; i < 4; i++) for (int j = i + 1; j < 4; j++) {
            DieStep *a = &dice[i].path[dice[i].nsteps - 1], *b = &dice[j].path[dice[j].nsteps - 1];
            if (hypotf(a->x - b->x, a->y - b->y) < 2 * DIE_RADIUS - 1) overlaps++;
        }
    }
    printf("dice: crossed screens %d/800, wrong faces %d, outside steps %d, final overlaps %d\n", crossed, wrong, outside, overlaps);
    assert(wrong == 0 && outside == 0 && overlaps == 0);

    /* re-roll only some dice: the others stay where they were */
    bool some[4] = {true, false, true, false};
    float keepX = dice[1].path[dice[1].nsteps - 1].x;
    dice_sim(dice, 4, some, sx, sy);
    assert(dice[1].out && dice[1].path[dice[1].nsteps - 1].x == keepX && !dice[0].out);

    DieFace faces[20]; int front; float M[9]; dice_end_matrix(17, M);
    int nf = dice_faces(M, faces, &front);
    assert(nf >= 8 && nf <= 12 && faces[front].num == 17);

    puts("all tests passed");
    return 0;
}
