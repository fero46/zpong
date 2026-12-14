/* Z-Pong - checks on the simulation, no window needed.  make test */
#include <math.h>
#include <stdio.h>

#include "game.h"

static int failures;

#define CHECK(cond, ...) \
    do { \
        if (!(cond)) { \
            failures++; \
            printf("FAIL %s:%d: ", __FILE__, __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
        } \
    } while (0)

/* A stand-in human for side 0 who follows the ball at a fraction of the full
   paddle speed and takes it off-centre, a different amount every rally. */
static float follower(const Game *g, float skill)
{
    float aim = (float)((g->rally * 37 + g->pad[0].score * 11) % 71 - 35);
    float d = (g->bz + aim - g->pad[0].z) / 20.0f;

    return (d < -1.0f ? -1.0f : d > 1.0f ? 1.0f : d) * skill;
}

/* Plays whole games against the computer; returns the computer's share of
   all points. */
static float play_level(int level, int games, long *steps_out)
{
    const float dt = 1.0f / 120.0f;
    int cpu = 0, total = 0;
    long steps = 0;

    for (int n = 0; n < games; n++) {
        Game g;
        long guard = 0;

        game_reset(&g, MODE_1P, level, 1000u + (unsigned)n * 7919u);
        while (g.phase != PH_OVER && guard++ < 120L * 60 * 30) {
            float lim_ball = FIELD_HZ - BALL_R + 0.01f, lim_pad = FIELD_HZ - PAD_HZ + 0.01f;

            g.events = 0;
            game_step(&g, dt, follower(&g, 1.0f), 0.0f);
            steps++;
            if (g.phase == PH_PLAY) {
                CHECK(fabsf(g.bz) <= lim_ball, "ball left the table sideways: z=%f", g.bz);
                CHECK(fabsf(g.bx) <= FIELD_HX + BALL_R + 10.0f, "ball beyond the goal while in play: x=%f", g.bx);
                CHECK(fabsf(sqrtf(g.vx * g.vx + g.vz * g.vz) - g.speed) < 0.5f, "velocity does not match speed");
                CHECK(g.speed <= BALL_MAX_SPEED + 0.01f, "ball too fast: %f", g.speed);
                CHECK(fabsf(g.vx) > g.speed * 0.4f, "ball too steep to ever arrive: vx=%f", g.vx);
            }
            for (int s = 0; s < 2; s++)
                CHECK(fabsf(g.pad[s].z) <= lim_pad, "paddle %d out of bounds: %f", s, g.pad[s].z);
            CHECK(g.bx == g.bx && g.bz == g.bz, "NaN in ball position");
        }
        CHECK(g.phase == PH_OVER, "game %d at level %d never ended", n, level);
        CHECK(g.winner == 0 || g.winner == 1, "no winner");
        CHECK(g.pad[0].score == WIN_SCORE || g.pad[1].score == WIN_SCORE, "nobody reached %d", WIN_SCORE);
        CHECK(g.pad[0].score <= WIN_SCORE && g.pad[1].score <= WIN_SCORE, "score ran past %d", WIN_SCORE);
        cpu += g.pad[1].score;
        total += g.pad[0].score + g.pad[1].score;
    }
    *steps_out = steps;
    return (float)cpu / (float)total;
}

int main(void)
{
    static const char *const names[LEVEL_COUNT] = { "easy", "normal", "hard" };
    float share[LEVEL_COUNT];
    Game g;

    for (int lv = 0; lv < LEVEL_COUNT; lv++) {
        long steps;

        share[lv] = play_level(lv, 200, &steps);
        printf("%-6s computer takes %4.1f%% of the points against the test player (%.0f s per game)\n", names[lv],
               share[lv] * 100.0f, (double)steps / 120.0 / 200.0);
    }
    CHECK(share[0] < share[1] && share[1] < share[2], "levels are not ordered by strength");
    CHECK(share[0] < 0.5f, "easy should lose to the test player");
    CHECK(share[2] > 0.5f, "hard should beat the test player");

    /* The demo behind the menu must run forever without ending. */
    game_reset(&g, MODE_DEMO, LEVEL_NORMAL, 42u);
    for (long i = 0; i < 120L * 60 * 20; i++)
        game_step(&g, 1.0f / 120.0f, 0.0f, 0.0f);
    CHECK(g.phase != PH_OVER && g.winner < 0, "demo mode ended");

    /* Even a very long frame must not let the ball through a paddle. */
    game_reset(&g, MODE_2P, LEVEL_NORMAL, 7u);
    g.phase = PH_PLAY;
    g.bx = PAD_X - PAD_HX - BALL_R - 1.0f;
    g.bz = 0.0f;
    g.speed = BALL_MAX_SPEED;
    g.vx = BALL_MAX_SPEED;
    g.vz = 0.0f;
    game_step(&g, 1.0f / 120.0f, 0.0f, 0.0f);
    CHECK(g.vx < 0.0f && (g.events & EV_PADDLE1), "ball at top speed went through the paddle");

    printf(failures ? "%d check(s) failed\n" : "all checks passed\n", failures);
    return failures ? 1 : 0;
}
