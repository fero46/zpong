/* Z-Pong - game simulation (no rendering, no SDL video). GPL v2. */
#ifndef ZPONG_GAME_H
#define ZPONG_GAME_H

#include <stdbool.h>
#include <stdint.h>

/* The table keeps the 640x480 proportions of the 2001 original.
   World axes: x = along the table (player 1 at -x, player 2 at +x),
               z = across the table, y = up. */
#define FIELD_HX 320.0f
#define FIELD_HZ 240.0f
#define PAD_X 290.0f /* paddle centre distance from the middle */
#define PAD_HX 10.0f
#define PAD_HY 16.0f
#define PAD_HZ 50.0f
#define BALL_R 13.0f
#define WIN_SCORE 7

#define PAD_SPEED 540.0f
#define BALL_START_SPEED 430.0f
#define BALL_MAX_SPEED 1250.0f
#define SERVE_TIME 1.0f
#define SCORED_TIME 1.3f

enum { MODE_DEMO, MODE_1P, MODE_2P };
enum { LEVEL_EASY, LEVEL_NORMAL, LEVEL_HARD, LEVEL_COUNT };
enum { PH_SERVE, PH_PLAY, PH_SCORED, PH_OVER };

/* Things that happened during a step; the front end turns them into
   sound and particles. */
enum {
    EV_PADDLE0 = 1 << 0,
    EV_PADDLE1 = 1 << 1,
    EV_WALL = 1 << 2,
    EV_SCORE0 = 1 << 3, /* player 1 scored */
    EV_SCORE1 = 1 << 4, /* player 2 scored */
    EV_SERVE = 1 << 5,
    EV_WIN = 1 << 6
};

typedef struct {
    float z, vz;
    int score;
    float ai_target, ai_timer, ai_err;
} Paddle;

typedef struct {
    int mode, level, phase;
    float phase_t;
    Paddle pad[2];
    float bx, bz, vx, vz, speed;
    int serve_dir; /* -1 towards player 1, +1 towards player 2 */
    int winner;    /* -1 while nobody has won */
    int rally;
    unsigned events;
    uint32_t rng;
} Game;

void game_reset(Game *g, int mode, int level, uint32_t seed);

/* Advance by dt seconds. in0/in1 are the human inputs in -1..1 (-1 = towards
   -z); they are ignored for paddles the computer controls. */
void game_step(Game *g, float dt, float in0, float in1);

#endif
