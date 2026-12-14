/* Z-Pong - game simulation. GPL v2. */
#include "game.h"

#include <math.h>
#include <string.h>

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static float frand(Game *g, float lo, float hi)
{
    g->rng ^= g->rng << 13;
    g->rng ^= g->rng >> 17;
    g->rng ^= g->rng << 5;
    return lo + (hi - lo) * (float)(g->rng & 0xffffff) / (float)0x1000000;
}

/* What makes a level: how often the computer looks at the ball, how far off
   its guess is, how fast it moves, and how far from the middle of its paddle
   it dares to take the ball to send it back at an angle. */
static const float ai_react[LEVEL_COUNT] = { 0.34f, 0.20f, 0.08f };
static const float ai_error[LEVEL_COUNT] = { 50.0f, 28.0f, 10.0f };
static const float ai_speed[LEVEL_COUNT] = { 0.48f, 0.62f, 0.80f };
static const float ai_aim[LEVEL_COUNT] = { 15.0f, 30.0f, 44.0f };

static int ai_level(const Game *g)
{
    return g->mode == MODE_DEMO ? LEVEL_NORMAL : g->level;
}

/* A new ball is coming towards side s: pick how far off its guess will be. */
static void ai_new_guess(Game *g, int s)
{
    float e = ai_error[ai_level(g)], aim = ai_aim[ai_level(g)];
    g->pad[s].ai_err = frand(g, -e, e) + frand(g, -aim, aim);
    g->pad[s].ai_timer = frand(g, 0.0f, ai_react[ai_level(g)]);
}

static void start_serve(Game *g)
{
    g->phase = PH_SERVE;
    g->phase_t = 0.0f;
    g->bx = g->bz = 0.0f;
    g->vx = g->vz = 0.0f;
    g->speed = BALL_START_SPEED;
    g->rally = 0;
}

void game_reset(Game *g, int mode, int level, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->mode = mode;
    g->level = level;
    g->rng = seed ? seed : 0x2001u;
    g->winner = -1;
    g->serve_dir = frand(g, 0.0f, 1.0f) < 0.5f ? -1 : 1;
    start_serve(g);
}

/* Computer player: predict where the ball will cross its paddle line
   (including wall bounces), but only look every now and then and with an
   error, both depending on the level. */
static float ai_input(Game *g, int s, float dt)
{
    Paddle *p = &g->pad[s];
    int lv = ai_level(g);
    float dir = s ? 1.0f : -1.0f;
    bool incoming = g->phase == PH_PLAY && g->vx * dir > 0.0f;

    p->ai_timer -= dt;
    if (p->ai_timer <= 0.0f) {
        p->ai_timer = ai_react[lv];
        if (incoming) {
            float px = dir * (PAD_X - PAD_HX - BALL_R);
            float t = (px - g->bx) / g->vx;
            float lim = FIELD_HZ - BALL_R;
            float z = fmodf(g->bz + g->vz * t + lim, 4.0f * lim);
            if (z < 0.0f)
                z += 4.0f * lim;
            if (z > 2.0f * lim)
                z = 4.0f * lim - z;
            p->ai_target = z - lim + p->ai_err;
        } else {
            p->ai_target = 0.0f; /* stroll back to the middle */
        }
    }
    return clampf((p->ai_target - p->z) / 18.0f, -1.0f, 1.0f) * ai_speed[lv] *
           (incoming ? 1.0f : 0.5f);
}

static void move_paddle(Paddle *p, float in, float dt)
{
    float want = clampf(in, -1.0f, 1.0f) * PAD_SPEED;
    float accel = 7000.0f * dt;
    float lim = FIELD_HZ - PAD_HZ;

    p->vz += clampf(want - p->vz, -accel, accel);
    p->z += p->vz * dt;
    if (p->z < -lim) {
        p->z = -lim;
        p->vz = 0.0f;
    } else if (p->z > lim) {
        p->z = lim;
        p->vz = 0.0f;
    }
}

static void move_ball(Game *g, float dt)
{
    float lim = FIELD_HZ - BALL_R;

    g->bx += g->vx * dt;
    g->bz += g->vz * dt;

    if (g->bz < -lim && g->vz < 0.0f) {
        g->bz = -lim;
        g->vz = -g->vz;
        g->events |= EV_WALL;
    } else if (g->bz > lim && g->vz > 0.0f) {
        g->bz = lim;
        g->vz = -g->vz;
        g->events |= EV_WALL;
    }

    for (int s = 0; s < 2; s++) {
        Paddle *p = &g->pad[s];
        float dir = s ? 1.0f : -1.0f;
        float rel = g->bx * dir; /* distance from the middle towards side s */
        float front = PAD_X - PAD_HX;
        float reach = PAD_HZ + BALL_R * 0.7f;

        if (g->vx * dir <= 0.0f)
            continue;

        if (rel + BALL_R >= front && rel <= PAD_X + PAD_HX &&
            fabsf(g->bz - p->z) <= reach) {
            /* Where the ball meets the paddle decides the angle, and a moving
               paddle drags the ball along a little. */
            float off = clampf((g->bz - p->z) / reach, -1.0f, 1.0f);
            float ang = clampf(off * 0.87f + (p->vz / PAD_SPEED) * 0.22f, -1.05f, 1.05f);

            g->speed = fminf(g->speed * 1.08f, BALL_MAX_SPEED);
            g->bx = dir * (front - BALL_R);
            g->vx = -dir * cosf(ang) * g->speed;
            g->vz = sinf(ang) * g->speed;
            g->rally++;
            g->events |= s ? EV_PADDLE1 : EV_PADDLE0;
            ai_new_guess(g, 1 - s);
        } else if (rel > FIELD_HX + BALL_R) {
            int scorer = 1 - s;

            g->pad[scorer].score++;
            g->events |= scorer ? EV_SCORE1 : EV_SCORE0;
            g->serve_dir = scorer ? 1 : -1; /* like 2001: next ball goes to the scorer */
            g->phase = PH_SCORED;
            g->phase_t = 0.0f;
            if (g->pad[scorer].score >= WIN_SCORE) {
                if (g->mode == MODE_DEMO) {
                    g->pad[0].score = g->pad[1].score = 0;
                } else {
                    g->winner = scorer;
                    g->events |= EV_WIN;
                }
            }
        }
    }
}

void game_step(Game *g, float dt, float in0, float in1)
{
    float in[2] = { in0, in1 };

    if (g->mode == MODE_DEMO)
        in[0] = ai_input(g, 0, dt);
    if (g->mode != MODE_2P)
        in[1] = ai_input(g, 1, dt);

    if (g->phase != PH_OVER) {
        move_paddle(&g->pad[0], in[0], dt);
        move_paddle(&g->pad[1], in[1], dt);
    }

    g->phase_t += dt;
    switch (g->phase) {
    case PH_SERVE:
        if (g->phase_t >= SERVE_TIME) {
            float ang = frand(g, -0.45f, 0.45f);

            g->vx = (float)g->serve_dir * cosf(ang) * g->speed;
            g->vz = sinf(ang) * g->speed;
            g->phase = PH_PLAY;
            g->phase_t = 0.0f;
            g->events |= EV_SERVE;
            ai_new_guess(g, g->serve_dir > 0 ? 1 : 0);
        }
        break;
    case PH_PLAY:
        move_ball(g, dt);
        break;
    case PH_SCORED:
        g->bx += g->vx * dt; /* the ball flies on off the table */
        g->bz += g->vz * dt;
        if (g->phase_t >= SCORED_TIME) {
            if (g->winner >= 0) {
                g->phase = PH_OVER;
                g->phase_t = 0.0f;
            } else {
                start_serve(g);
            }
        }
        break;
    default:
        break;
    }
}
