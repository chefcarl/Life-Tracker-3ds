/* PC-side tests for game.c:  gcc -Isource source/game.c tests/test_game.c -o t && ./t */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "game.h"

int main(void)
{
    static Game g; static History h;
    game_new(&g, 4, 40, 1000);
    assert(g.numPlayers == 4 && g.p[3].life == 40);

    /* life + delta bubble */
    assert(game_adjust(&g, 1, -3, 1000));
    assert(g.p[1].life == 37 && game_display_delta(&g.p[1], 1500) == -3);
    game_adjust(&g, 1, -2, 2000);
    assert(game_display_delta(&g.p[1], 2100) == -5);
    assert(game_display_delta(&g.p[1], 5000) == 0);      /* timed out */
    game_adjust(&g, 1, 1, 6000);
    assert(game_display_delta(&g.p[1], 6000) == 1);      /* fresh bubble */

    /* poison clamps at 0, lethal at 10 */
    g.mode = MODE_POISON;
    assert(!game_adjust(&g, 2, -1, 0));
    for (int i = 0; i < 10; i++) game_adjust(&g, 2, 1, 0);
    assert(g.p[2].poison == 10 && game_player_out(&g, 2));

    /* commander damage: from selected, reduces life, no self-damage */
    g.mode = MODE_CMDR; g.selected = 0;
    assert(!game_adjust(&g, 0, 5, 0));
    game_adjust(&g, 3, 21, 0);
    assert(g.p[3].cmdr[0] == 21 && g.p[3].life == 19 && game_player_out(&g, 3));
    game_adjust(&g, 3, -30, 0);                          /* clamps, refunds 21 */
    assert(g.p[3].cmdr[0] == 0 && g.p[3].life == 40);

    /* undo */
    history_clear(&h);
    g.mode = MODE_LIFE;
    history_push(&h, &g);
    game_adjust(&g, 0, -40, 0);
    assert(game_player_out(&g, 0));
    assert(history_pop(&h, &g) && g.p[0].life == 40);
    assert(!history_pop(&h, &g));
    for (int i = 0; i < UNDO_DEPTH + 10; i++) history_push(&h, &g);
    assert(h.count == UNDO_DEPTH);

    /* dice */
    for (int i = 0; i < 200; i++) {
        game_roll_die(&g);
        int v = 0;
        if (sscanf(g.rollText, "D20: %d", &v) == 1) assert(v >= 1 && v <= 20);
    }
    int w = game_high_roll(&g);
    assert(w >= 0 && w < 4 && g.selected == w && strstr(g.rollText, "starts"));

    /* save / load round trip + rejection of junk */
    assert(game_save(&g, "/tmp/lt3d.bin"));
    static Game g2;
    assert(game_load(&g2, "/tmp/lt3d.bin") && g2.p[1].life == g.p[1].life);
    FILE *f = fopen("/tmp/lt3d_bad.bin", "wb"); fputs("garbage", f); fclose(f);
    assert(!game_load(&g2, "/tmp/lt3d_bad.bin"));

    puts("all game tests passed");
    return 0;
}
