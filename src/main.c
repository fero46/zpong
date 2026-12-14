/*
 * Z-Pong 3D
 * Copyright (C) 2001-2026 Ferhat Ziba
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License version 2. See COPYING.
 *
 * Window, input, camera, effects and drawing. The rules of the game live in
 * game.c, the 3D maths in r3d.c.
 */
#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include <math.h>

#include "audio.h"
#include "game.h"
#include "r3d.h"
#include "text.h"

#define SIM_DT (1.0f / 120.0f)
#define FOV 42.0f
#define MAX_PARTICLES 320
#define TRAIL_LEN 22
#define STAR_COUNT 130
#define PI_F 3.14159265f

enum { ST_INTRO, ST_MENU, ST_PLAY };
enum { CAM_SIDE, CAM_CHASE, CAM_TOP, CAM_COUNT };
enum { ITEM_1P, ITEM_2P, ITEM_LEVEL, ITEM_CAMERA, ITEM_QUIT, ITEM_COUNT };

typedef struct {
    V3 p, v;
    float life, max_life, size;
    SDL_FColor c;
} Particle;

static struct {
    SDL_Window *win;
    SDL_Renderer *ren;
    SDL_Texture *tex_table, *tex_paddle, *tex_ball, *tex_intro;
    SDL_Texture *target; /* the 3D scene is drawn here, larger than the window, then scaled down */
    int target_w, target_h;
    int out_w, out_h;

    Game g;
    int state, mode;
    int level, cam_mode, menu_sel;
    bool paused, quit;

    Uint64 last_ns;
    float acc, time, state_t;

    V3 eye, tgt;
    bool cam_ready;
    float shake, pad_flash[2], goal_flash[2];
    Particle parts[MAX_PARTICLES];
    V3 trail[TRAIL_LEN];
    int trail_head;
    V3 stars[STAR_COUNT];
    float star_lum[STAR_COUNT];
    Uint32 fx_rng;

    /* developer options, see --help */
    const char *shot_path;
    int shot_frames, frame;
    bool autoplay, shot_gpu;
} A;

static const SDL_FColor COL_P[2] = { { 0.25f, 0.82f, 1.0f, 1.0f }, { 1.0f, 0.58f, 0.2f, 1.0f } };
static const SDL_FColor COL_BALL = { 0.95f, 0.16f, 0.12f, 1.0f };
static const SDL_FColor COL_TEXT = { 0.93f, 0.96f, 1.0f, 1.0f };
static const SDL_FColor COL_DIM = { 0.55f, 0.62f, 0.75f, 1.0f };
static const SDL_FColor COL_HOT = { 0.45f, 1.0f, 0.4f, 1.0f }; /* the green of the old font */

static const char *const LEVEL_NAME[LEVEL_COUNT] = { "EASY", "NORMAL", "HARD" };
static const char *const CAM_NAME[CAM_COUNT] = { "SIDE", "CHASE", "TOP" };

/* ------------------------------------------------------------------ helpers */

static float fx_rand(float lo, float hi)
{
    A.fx_rng = A.fx_rng * 1664525u + 1013904223u;
    return lo + (hi - lo) * (float)(A.fx_rng >> 8) / (float)0x1000000;
}

static SDL_FColor with_alpha(SDL_FColor c, float a)
{
    c.a = a;
    return c;
}

static SDL_FColor scaled(SDL_FColor c, float k)
{
    return rgba(c.r * k, c.g * k, c.b * k, c.a);
}

static SDL_Surface *load_png(const char *name)
{
    static const char *const dirs[] = { "assets/", "../assets/", "../share/zpong/assets/",
                                        "../Resources/assets/" };
    const char *base = SDL_GetBasePath();
    char path[1024];
    SDL_Surface *s;

    for (size_t i = 0; base && i < SDL_arraysize(dirs); i++) {
        SDL_snprintf(path, sizeof(path), "%s%s%s", base, dirs[i], name);
        if ((s = SDL_LoadPNG(path)) != NULL)
            return s;
    }
    SDL_snprintf(path, sizeof(path), "assets/%s", name);
    return SDL_LoadPNG(path);
}

static SDL_Texture *load_texture(const char *name, SDL_ScaleMode scale)
{
    SDL_Surface *s = load_png(name);
    SDL_Texture *t;

    if (!s) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot load assets/%s: %s", name, SDL_GetError());
        return NULL;
    }
    t = SDL_CreateTextureFromSurface(A.ren, s);
    SDL_DestroySurface(s);
    if (t)
        SDL_SetTextureScaleMode(t, scale);
    return t;
}

/* ------------------------------------------------------------------ effects */

static void spawn(V3 p, V3 v, float life, float size, SDL_FColor c)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        if (A.parts[i].life <= 0.0f) {
            A.parts[i] = (Particle){ p, v, life, life, size, c };
            return;
        }
    }
}

static void burst(V3 p, V3 dir, int count, float speed, SDL_FColor c)
{
    for (int i = 0; i < count; i++) {
        V3 v = v3(dir.x * speed * fx_rand(0.2f, 1.0f) + fx_rand(-1, 1) * speed * 0.45f,
                  fx_rand(0.1f, 1.0f) * speed * 0.8f,
                  dir.z * speed * fx_rand(0.2f, 1.0f) + fx_rand(-1, 1) * speed * 0.45f);

        spawn(p, v, fx_rand(0.35f, 0.9f), fx_rand(4.0f, 9.0f), c);
    }
}

static float ball_height(void)
{
    const Game *g = &A.g;

    if (g->phase == PH_SERVE) { /* the new ball drops in and bounces once */
        float t = g->phase_t / SERVE_TIME;
        return BALL_R + fabsf(cosf(t * PI_F * 1.5f)) * (1.0f - t) * 130.0f;
    }
    if (g->phase == PH_SCORED) { /* ... and falls off the end of the table */
        float over = fabsf(g->bx) - (FIELD_HX + 14.0f);
        return over > 0.0f ? BALL_R - over * over * 0.012f : BALL_R;
    }
    return BALL_R;
}

static V3 ball_pos(void)
{
    return v3(A.g.bx, ball_height(), A.g.bz);
}

/* Turn what the simulation reports into sparks, shakes and beeps. */
static void react(unsigned ev)
{
    bool loud = A.state == ST_PLAY;
    V3 b = ball_pos();

    for (int s = 0; s < 2; s++) {
        if (ev & (s ? EV_PADDLE1 : EV_PADDLE0)) {
            A.pad_flash[s] = 1.0f;
            A.shake = SDL_max(A.shake, 2.0f + A.g.speed / BALL_MAX_SPEED * 4.0f);
            burst(b, v3(s ? -1.0f : 1.0f, 0, 0), 14, 260.0f, COL_P[s]);
            if (loud)
                audio_beep(s ? 392.0f : 523.0f, s ? 410.0f : 545.0f, 0.09f, 0.5f, 0.0f);
        }
        if (ev & (s ? EV_SCORE1 : EV_SCORE0)) {
            int loser = 1 - s;

            A.goal_flash[loser] = 1.0f;
            A.shake = SDL_max(A.shake, 12.0f);
            burst(b, v3(loser ? -1.0f : 1.0f, 0, 0), 70, 420.0f, COL_P[s]);
            burst(b, v3(0, 0, 0), 30, 300.0f, COL_BALL);
            if (loud) {
                bool good = A.mode == MODE_2P || s == 0;
                audio_beep(good ? 440.0f : 330.0f, good ? 880.0f : 110.0f, 0.35f, 0.55f, 0.0f);
            }
        }
    }
    if (ev & EV_WALL) {
        burst(b, v3(0, 0, b.z > 0 ? -1.0f : 1.0f), 8, 180.0f, rgba(0.7f, 0.8f, 1.0f, 1.0f));
        if (loud)
            audio_beep(262.0f, 250.0f, 0.06f, 0.35f, 0.0f);
    }
    if ((ev & EV_SERVE) && loud)
        audio_beep(660.0f, 660.0f, 0.05f, 0.3f, 0.0f);
    if ((ev & EV_WIN) && loud) {
        static const float notes[4] = { 523.0f, 659.0f, 784.0f, 1047.0f };
        bool happy = A.mode == MODE_2P || A.g.winner == 0;

        for (int i = 0; i < 4; i++) {
            float f = happy ? notes[i] : notes[3 - i] * 0.5f;
            audio_beep(f, f, 0.22f, 0.5f, 0.4f + 0.13f * (float)i);
        }
    }
}

static void update_effects(float dt)
{
    for (int i = 0; i < MAX_PARTICLES; i++) {
        Particle *p = &A.parts[i];

        if (p->life <= 0.0f)
            continue;
        p->life -= dt;
        p->v.y -= 900.0f * dt;
        p->p = v3add(p->p, v3scale(p->v, dt));
        if (p->p.y < 2.0f && p->v.y < 0.0f && fabsf(p->p.x) < FIELD_HX && fabsf(p->p.z) < FIELD_HZ) {
            p->p.y = 2.0f; /* sparks bounce on the table */
            p->v.y *= -0.45f;
        }
    }
    A.shake *= expf(-dt * 9.0f);
    for (int s = 0; s < 2; s++) {
        A.pad_flash[s] *= expf(-dt * 7.0f);
        A.goal_flash[s] *= expf(-dt * 2.5f);
    }
}

/* ------------------------------------------------------------------- states */

static void enter_menu(void)
{
    A.state = ST_MENU;
    A.state_t = 0.0f;
    A.paused = false;
    game_reset(&A.g, MODE_DEMO, LEVEL_NORMAL, (Uint32)SDL_GetTicksNS() | 1u);
}

static void start_game(int mode)
{
    A.state = ST_PLAY;
    A.state_t = 0.0f;
    A.mode = mode;
    A.paused = false;
    A.acc = 0.0f;
    game_reset(&A.g, mode, A.level, (Uint32)SDL_GetTicksNS() | 1u);
    for (int i = 0; i < TRAIL_LEN; i++)
        A.trail[i] = ball_pos();
}

static void menu_change(int item, int step)
{
    if (item == ITEM_LEVEL)
        A.level = (A.level + LEVEL_COUNT + step) % LEVEL_COUNT;
    else if (item == ITEM_CAMERA)
        A.cam_mode = (A.cam_mode + CAM_COUNT + step) % CAM_COUNT;
    audio_beep(520.0f, 620.0f, 0.05f, 0.3f, 0.0f);
}

static void menu_activate(void)
{
    switch (A.menu_sel) {
    case ITEM_1P:
        audio_beep(660.0f, 990.0f, 0.12f, 0.4f, 0.0f);
        start_game(MODE_1P);
        break;
    case ITEM_2P:
        audio_beep(660.0f, 990.0f, 0.12f, 0.4f, 0.0f);
        start_game(MODE_2P);
        break;
    case ITEM_QUIT:
        A.quit = true;
        break;
    default:
        menu_change(A.menu_sel, 1);
        break;
    }
}

static void on_key(const SDL_KeyboardEvent *k)
{
    SDL_Scancode sc = k->scancode;
    bool confirm = sc == SDL_SCANCODE_SPACE || sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER;

    if (sc == SDL_SCANCODE_F11 || (sc == SDL_SCANCODE_RETURN && (k->mod & SDL_KMOD_ALT)) ||
        (sc == SDL_SCANCODE_F && A.state != ST_INTRO)) {
        if (!k->repeat)
            SDL_SetWindowFullscreen(A.win, !(SDL_GetWindowFlags(A.win) & SDL_WINDOW_FULLSCREEN));
        return;
    }
    if (sc == SDL_SCANCODE_M && !k->repeat) {
        audio_set_muted(!audio_muted());
        return;
    }

    switch (A.state) {
    case ST_INTRO:
        if (!k->repeat) {
            if (sc == SDL_SCANCODE_ESCAPE)
                A.quit = true;
            else
                enter_menu();
        }
        break;

    case ST_MENU:
        if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_W) {
            A.menu_sel = (A.menu_sel + ITEM_COUNT - 1) % ITEM_COUNT;
            audio_beep(440.0f, 440.0f, 0.04f, 0.25f, 0.0f);
        } else if (sc == SDL_SCANCODE_DOWN || sc == SDL_SCANCODE_S) {
            A.menu_sel = (A.menu_sel + 1) % ITEM_COUNT;
            audio_beep(440.0f, 440.0f, 0.04f, 0.25f, 0.0f);
        } else if (sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_A) {
            if (A.menu_sel == ITEM_LEVEL || A.menu_sel == ITEM_CAMERA)
                menu_change(A.menu_sel, -1);
        } else if (sc == SDL_SCANCODE_RIGHT || sc == SDL_SCANCODE_D) {
            if (A.menu_sel == ITEM_LEVEL || A.menu_sel == ITEM_CAMERA)
                menu_change(A.menu_sel, 1);
        } else if (confirm && !k->repeat) {
            menu_activate();
        } else if (sc == SDL_SCANCODE_ESCAPE && !k->repeat) {
            A.quit = true;
        }
        break;

    case ST_PLAY:
        if (k->repeat)
            break;
        if (sc == SDL_SCANCODE_ESCAPE) {
            enter_menu();
        } else if (sc == SDL_SCANCODE_C) {
            A.cam_mode = (A.cam_mode + 1) % CAM_COUNT;
        } else if (A.g.phase == PH_OVER) {
            if (confirm)
                start_game(A.mode);
        } else if (sc == SDL_SCANCODE_P || (A.paused && confirm)) {
            A.paused = !A.paused;
        }
        break;
    }
}

/* Hold-to-move input. In a one player game both key sets steer the paddle. */
static void read_input(float *in0, float *in1)
{
    const bool *k = SDL_GetKeyboardState(NULL);
    float wasd = (float)((k[SDL_SCANCODE_S] || k[SDL_SCANCODE_D]) - (k[SDL_SCANCODE_W] || k[SDL_SCANCODE_A]));
    float arrows = (float)((k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_RIGHT]) -
                           (k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_LEFT]));

    if (A.autoplay) { /* stand-in player for screenshots and tests */
        *in0 = SDL_clamp((A.g.bz - A.g.pad[0].z) / 20.0f, -1.0f, 1.0f);
        *in1 = SDL_clamp((A.g.bz - A.g.pad[1].z) / 20.0f, -1.0f, 1.0f);
    } else if (A.mode == MODE_2P) {
        *in0 = wasd;
        *in1 = arrows;
    } else {
        *in0 = SDL_clamp(wasd + arrows, -1.0f, 1.0f);
        *in1 = 0.0f;
    }
}

/* ------------------------------------------------------------------- camera */

static void camera_goal(V3 *eye, V3 *tgt)
{
    float aspect = A.out_h > 0 ? (float)A.out_w / (float)A.out_h : 4.0f / 3.0f;
    /* The views are set up for 4:3: step back in narrower windows, come a
       little closer in wide ones. */
    float fit = SDL_max(0.8f, (4.0f / 3.0f) / aspect);

    if (A.state != ST_PLAY) { /* slow fly-around behind the menu */
        float a = A.time * 0.16f;

        *eye = v3(sinf(a) * 760.0f, 400.0f + sinf(a * 0.7f) * 60.0f, cosf(a) * 760.0f);
        *tgt = v3(0, -40.0f, 0);
    } else if (A.cam_mode == CAM_CHASE) {
        float pz = A.g.pad[0].z;

        *eye = v3(-850.0f, 330.0f, pz * 0.3f);
        *tgt = v3(40.0f, -30.0f, pz * 0.2f);
    } else if (A.cam_mode == CAM_TOP) {
        *eye = v3(0, 950.0f, 60.0f);
        *tgt = v3(0, 0, 14.0f);
    } else {
        *eye = v3(0, 640.0f, 700.0f);
        *tgt = v3(0, 0, 40.0f);
    }
    *eye = v3add(*tgt, v3scale(v3sub(*eye, *tgt), fit));
}

static void update_camera(float dt)
{
    V3 eye, tgt;
    float k = 1.0f - expf(-dt * (A.state == ST_PLAY ? 3.5f : 8.0f));

    camera_goal(&eye, &tgt);
    if (!A.cam_ready) {
        A.eye = eye;
        A.tgt = tgt;
        A.cam_ready = true;
    } else {
        A.eye = v3lerp(A.eye, eye, k);
        A.tgt = v3lerp(A.tgt, tgt, k);
    }
}

/* ------------------------------------------------------------------- update */

static void update(float dt)
{
    A.time += dt;
    A.state_t += dt;

    if (A.state == ST_INTRO) {
        if (A.state_t > 4.5f)
            enter_menu();
        return;
    }

    if (!A.paused) {
        A.acc += dt;
        while (A.acc >= SIM_DT) {
            float in0, in1;

            A.acc -= SIM_DT;
            read_input(&in0, &in1);
            A.g.events = 0;
            game_step(&A.g, SIM_DT, in0, in1);
            if (A.g.events)
                react(A.g.events);
            A.trail_head = (A.trail_head + 1) % TRAIL_LEN;
            A.trail[A.trail_head] = ball_pos();
        }
        update_effects(dt);
    }
    update_camera(dt);
}

/* ------------------------------------------------------------- 3D rendering */

static void draw_backdrop(void)
{
    const SDL_FColor top = { 0.012f, 0.014f, 0.045f, 1.0f }, bottom = { 0.075f, 0.035f, 0.13f, 1.0f };
    const float w = (float)A.target_w, h = (float)A.target_h;
    const SDL_Vertex v[4] = { { { 0, 0 }, top, { 0, 0 } }, { { w, 0 }, top, { 0, 0 } },
                              { { w, h }, bottom, { 0, 0 } }, { { 0, h }, bottom, { 0, 0 } } };
    const int idx[6] = { 0, 1, 2, 0, 2, 3 };

    SDL_SetRenderDrawBlendMode(A.ren, SDL_BLENDMODE_NONE);
    SDL_RenderGeometry(A.ren, NULL, v, 4, idx, 6);

    /* Stars sit at a fixed distance around the camera, so they turn with it
       but never come closer. */
    r3d_state(NULL, SDL_BLENDMODE_ADD);
    for (int i = 0; i < STAR_COUNT; i++) {
        float tw = 0.75f + 0.25f * sinf(A.time * 2.0f + (float)i);
        float l = A.star_lum[i] * tw;

        r3d_glow(v3add(r3d_eye(), v3scale(A.stars[i], 4000.0f)), 7.0f + 12.0f * A.star_lum[i],
                 rgba(0.8f * l, 0.88f * l, 1.0f * l, 1.0f));
    }
}

static void draw_table(void)
{
    enum { NX = 16, NZ = 12 };
    const float hx = FIELD_HX, hz = FIELD_HZ, rim = 14.0f;

    /* slab */
    r3d_state(NULL, SDL_BLENDMODE_NONE);
    r3d_box(v3(0, -10.0f, 0), v3(hx + rim, 10.0f, hz + rim), rgba(0.13f, 0.15f, 0.26f, 1.0f), 1.0f, false);
    r3d_quad_flat(v3(-hx, 0, -hz), v3(hx, 0, -hz), v3(hx, 0, hz), v3(-hx, 0, hz),
                  rgba(0.025f, 0.035f, 0.085f, 1.0f));

    /* The 640x480 background picture of the original game is the table top.
       It is split into a grid because SDL interpolates texture coordinates
       without perspective correction. */
    r3d_state(A.tex_table, SDL_BLENDMODE_ADD);
    for (int j = 0; j < NZ; j++) {
        for (int i = 0; i < NX; i++) {
            RVert v[4];

            for (int c = 0; c < 4; c++) {
                float u = (float)(i + (c == 1 || c == 2)) / NX, w = (float)(j + (c >= 2)) / NZ;

                v[c].p = v3(-hx + u * 2.0f * hx, 0, -hz + w * 2.0f * hz);
                v[c].c = rgba(1, 1, 1, 1);
                v[c].u = u;
                v[c].v = w;
            }
            r3d_quad(&v[0], &v[1], &v[2], &v[3]);
        }
    }

    /* markings */
    r3d_state(NULL, SDL_BLENDMODE_ADD);
    for (int i = 0; i < 12; i++) {
        float z0 = -hz + 2.0f * hz * ((float)i + 0.25f) / 12.0f, z1 = z0 + hz / 12.0f;

        r3d_quad_flat(v3(-2, 0, z0), v3(2, 0, z0), v3(2, 0, z1), v3(-2, 0, z1), rgba(0.22f, 0.27f, 0.4f, 1.0f));
    }
    for (int s = 0; s < 2; s++) {
        float dir = s ? 1.0f : -1.0f, x0 = dir * (hx - 46.0f), x1 = dir * hx;
        float k = 0.10f + 0.9f * A.goal_flash[s];
        RVert v[4] = { { v3(x0, 0, -hz), rgba(0, 0, 0, 1), 0, 0 },
                       { v3(x1, 0, -hz), scaled(COL_P[s], k), 0, 0 },
                       { v3(x1, 0, hz), scaled(COL_P[s], k), 0, 0 },
                       { v3(x0, 0, hz), rgba(0, 0, 0, 1), 0, 0 } };

        r3d_quad(&v[0], &v[1], &v[2], &v[3]); /* each player's goal zone glows in their colour */
        r3d_quad_flat(v3(x1 - dir * 3.0f, 0, -hz), v3(x1, 0, -hz), v3(x1, 0, hz), v3(x1 - dir * 3.0f, 0, hz),
                      scaled(COL_P[s], 0.55f + 0.45f * A.goal_flash[s]));
    }
}

static SDL_FColor paddle_tint(int s, float alpha)
{
    float f = 1.0f + A.pad_flash[s] * 0.8f;

    return rgba((0.55f + 0.45f * COL_P[s].r) * f, (0.55f + 0.45f * COL_P[s].g) * f,
                (0.55f + 0.45f * COL_P[s].b) * f, alpha);
}

static void draw_paddle(int s, float ysign, float alpha)
{
    r3d_state(A.tex_paddle, alpha < 1.0f ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    r3d_box(v3(s ? PAD_X : -PAD_X, PAD_HY, A.g.pad[s].z), v3(PAD_HX, PAD_HY, PAD_HZ), paddle_tint(s, alpha),
            ysign, true);
}

static bool ball_visible(void)
{
    return A.g.phase != PH_OVER;
}

static bool ball_over_table(void)
{
    return ball_visible() && fabsf(A.g.bx) < FIELD_HX && fabsf(A.g.bz) < FIELD_HZ;
}

static void draw_ball(float ysign, float alpha)
{
    r3d_state(NULL, alpha < 1.0f ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_NONE);
    r3d_sphere(ball_pos(), BALL_R, with_alpha(COL_BALL, alpha), ysign);
}

static void draw_scene(void)
{
    const float hz = FIELD_HZ, hx = FIELD_HX;
    V3 shake = v3(fx_rand(-1, 1) * A.shake, fx_rand(-1, 1) * A.shake, fx_rand(-1, 1) * A.shake);
    V3 b = ball_pos();
    float lift = SDL_clamp((b.y - BALL_R) / 130.0f, 0.0f, 1.0f);
    const V3 top[4] = { { -hx, 0, -hz }, { hx, 0, -hz }, { hx, 0, hz }, { -hx, 0, hz } };
    int order[3] = { 0, 1, 2 }; /* paddle 1, paddle 2, ball */
    float dist[3];
    V3 eye;

    r3d_begin(A.ren, v3add(A.eye, shake), v3add(A.tgt, shake), FOV, (float)A.target_w, (float)A.target_h);
    eye = r3d_eye();
    draw_backdrop();
    draw_table();

    /* Reflections on the glossy table: the same solids, mirrored and faint.
       They and the shadows must not spill over the edge of the table. */
    r3d_clip_quad(top);
    draw_paddle(0, -1.0f, 0.22f);
    draw_paddle(1, -1.0f, 0.22f);
    if (ball_over_table())
        draw_ball(-1.0f, 0.3f);

    /* shadows and coloured light pools on the table */
    r3d_state(NULL, SDL_BLENDMODE_BLEND);
    for (int s = 0; s < 2; s++)
        r3d_disc(v3(s ? PAD_X : -PAD_X, 0, A.g.pad[s].z), 30.0f, PAD_HZ + 22.0f, rgba(0, 0, 0, 0.55f),
                 rgba(0, 0, 0, 0));
    if (ball_over_table())
        r3d_disc(v3(b.x, 0, b.z), BALL_R * (1.5f + lift), BALL_R * (1.5f + lift),
                 rgba(0, 0, 0, 0.6f * (1.0f - 0.6f * lift)), rgba(0, 0, 0, 0));
    r3d_state(NULL, SDL_BLENDMODE_ADD);
    for (int s = 0; s < 2; s++)
        r3d_disc(v3(s ? PAD_X : -PAD_X, 0, A.g.pad[s].z), 70.0f, PAD_HZ + 60.0f,
                 scaled(COL_P[s], 0.16f + 0.5f * A.pad_flash[s]), rgba(0, 0, 0, 1));
    if (ball_over_table())
        r3d_disc(v3(b.x, 0, b.z), 75.0f, 75.0f, scaled(COL_BALL, 0.30f * (1.0f - lift)), rgba(0, 0, 0, 1));
    r3d_clip_quad(NULL);

    /* Side rails. They are low enough never to hide anything from the
       cameras used here, so they can go before the moving objects. */
    r3d_state(NULL, SDL_BLENDMODE_NONE);
    for (int s = -1; s <= 1; s += 2)
        r3d_box(v3(0, 5.0f, (float)s * (hz + 7.0f)), v3(hx + 14.0f, 5.0f, 7.0f), rgba(0.30f, 0.34f, 0.52f, 1.0f),
                1.0f, false);

    /* the three moving solids, farthest first */
    dist[0] = v3dot(v3sub(v3(-PAD_X, PAD_HY, A.g.pad[0].z), eye), v3sub(v3(-PAD_X, PAD_HY, A.g.pad[0].z), eye));
    dist[1] = v3dot(v3sub(v3(PAD_X, PAD_HY, A.g.pad[1].z), eye), v3sub(v3(PAD_X, PAD_HY, A.g.pad[1].z), eye));
    dist[2] = v3dot(v3sub(b, eye), v3sub(b, eye));
    for (int i = 0; i < 2; i++)
        for (int j = i + 1; j < 3; j++)
            if (dist[order[j]] > dist[order[i]]) {
                int t = order[i];
                order[i] = order[j];
                order[j] = t;
            }
    for (int i = 0; i < 3; i++) {
        if (order[i] < 2)
            draw_paddle(order[i], 1.0f, 1.0f);
        else if (ball_visible())
            draw_ball(1.0f, 1.0f);
    }

    /* light: trail, glows, sparks */
    r3d_state(NULL, SDL_BLENDMODE_ADD);
    if (ball_visible()) {
        if (A.g.phase == PH_PLAY) {
            for (int i = 1; i < TRAIL_LEN; i++) {
                float f = 1.0f - (float)i / TRAIL_LEN;

                r3d_glow(A.trail[(A.trail_head - i + TRAIL_LEN) % TRAIL_LEN], BALL_R * (0.5f + 0.9f * f),
                         scaled(rgba(1.0f, 0.35f, 0.15f, 1.0f), 0.20f * f * f));
            }
        }
        r3d_glow(b, BALL_R * 3.2f, scaled(rgba(1.0f, 0.3f, 0.2f, 1.0f), 0.35f));
    }
    for (int s = 0; s < 2; s++)
        if (A.pad_flash[s] > 0.02f)
            r3d_glow(v3(s ? PAD_X : -PAD_X, PAD_HY, A.g.pad[s].z), 110.0f, scaled(COL_P[s], 0.5f * A.pad_flash[s]));
    for (int i = 0; i < MAX_PARTICLES; i++) {
        const Particle *p = &A.parts[i];

        if (p->life > 0.0f) {
            float f = p->life / p->max_life;
            r3d_glow(p->p, p->size * (0.5f + 0.5f * f), scaled(p->c, f));
        }
    }
    r3d_flush();
}

/* ---------------------------------------------------------------------- HUD */

static void label(const char *s, float x, float y, float scale, SDL_FColor col, int align)
{
    float o = SDL_max(1.0f, scale * 2.0f);

    text_draw(s, x + o, y + o, scale, rgba(0, 0, 0, 0.7f * col.a), align);
    text_draw(s, x, y, scale, col, align);
}

static void dim_screen(float alpha)
{
    SDL_SetRenderDrawBlendMode(A.ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColorFloat(A.ren, 0.0f, 0.0f, 0.03f, alpha);
    SDL_RenderFillRect(A.ren, NULL);
}

static const char *player_name(int s)
{
    if (A.mode == MODE_2P)
        return s ? "PLAYER 2" : "PLAYER 1";
    return s ? "COMPUTER" : "PLAYER";
}

static void draw_intro(float ui)
{
    float w = (float)A.out_w, h = (float)A.out_h, fade = SDL_min(A.state_t / 1.2f, 1.0f);

    /* not quite black: the old logo picture has a 1/255 background */
    SDL_SetRenderDrawColorFloat(A.ren, fade / 255.0f, fade / 255.0f, fade / 255.0f, 1);
    SDL_RenderClear(A.ren);
    if (A.tex_intro) {
        float tw, th;
        SDL_FRect dst;

        SDL_GetTextureSize(A.tex_intro, &tw, &th);
        dst = (SDL_FRect){ (w - tw * ui) * 0.5f, h * 0.44f - th * ui * 0.5f, tw * ui, th * ui };
        SDL_SetTextureColorModFloat(A.tex_intro, fade, fade, fade);
        SDL_RenderTexture(A.ren, A.tex_intro, NULL, &dst);
    }
    label("PRESENTS  ZPONG 3D", w * 0.5f, h * 0.70f, 0.6f * ui, with_alpha(COL_HOT, fade), ALIGN_CENTRE);
    if (A.state_t > 1.5f && fmodf(A.state_t, 1.0f) < 0.6f)
        label("PRESS SPACE", w * 0.5f, h * 0.84f, 0.45f * ui, COL_DIM, ALIGN_CENTRE);
}

static void draw_menu(float ui)
{
    float w = (float)A.out_w, h = (float)A.out_h, y = h * 0.34f, step = 42.0f * ui;
    char line[64];

    dim_screen(0.45f);
    label("ZPONG 3D", w * 0.5f, h * 0.10f, 1.9f * ui, COL_TEXT, ALIGN_CENTRE);
    for (int i = 0; i < ITEM_COUNT; i++) {
        bool sel = i == A.menu_sel;
        float tw;

        switch (i) {
        case ITEM_1P: SDL_strlcpy(line, "ONE PLAYER", sizeof(line)); break;
        case ITEM_2P: SDL_strlcpy(line, "TWO PLAYERS", sizeof(line)); break;
        case ITEM_LEVEL: SDL_snprintf(line, sizeof(line), "LEVEL: %s", LEVEL_NAME[A.level]); break;
        case ITEM_CAMERA: SDL_snprintf(line, sizeof(line), "CAMERA: %s", CAM_NAME[A.cam_mode]); break;
        default: SDL_strlcpy(line, "QUIT", sizeof(line)); break;
        }
        tw = text_width(line, 0.9f * ui);
        label(line, w * 0.5f, y, 0.9f * ui, sel ? COL_HOT : COL_TEXT, ALIGN_CENTRE);
        if (sel && A.tex_ball) { /* like in 2001, the ball is the menu cursor */
            float size = 30.0f * ui * 0.8f, bob = sinf(A.time * 6.0f) * 3.0f * ui;
            SDL_FRect dst = { w * 0.5f - tw * 0.5f - size - 14.0f * ui + bob, y + (0.9f * 32.0f * ui - size) * 0.5f,
                              size, size };

            SDL_RenderTexture(A.ren, A.tex_ball, NULL, &dst);
        }
        y += step;
    }
    label("ARROWS: CHOOSE   SPACE: OK   F: FULLSCREEN   M: SOUND", w * 0.5f, h * 0.885f, 0.36f * ui, COL_DIM,
          ALIGN_CENTRE);
    label("PLAYER 1: W / S     PLAYER 2: UP / DOWN", w * 0.5f, h * 0.935f, 0.36f * ui, COL_DIM, ALIGN_CENTRE);
}

static void draw_play_hud(float ui)
{
    float w = (float)A.out_w, h = (float)A.out_h, cx = w * 0.5f, top = 12.0f * ui;
    char num[16];

    label(":", cx, top, 1.4f * ui, COL_DIM, ALIGN_CENTRE);
    SDL_snprintf(num, sizeof(num), "%d", A.g.pad[0].score);
    label(num, cx - 34.0f * ui, top, 1.4f * ui, COL_P[0], ALIGN_RIGHT);
    SDL_snprintf(num, sizeof(num), "%d", A.g.pad[1].score);
    label(num, cx + 34.0f * ui, top, 1.4f * ui, COL_P[1], ALIGN_LEFT);
    label(player_name(0), cx - 110.0f * ui, top + 14.0f * ui, 0.45f * ui, COL_P[0], ALIGN_RIGHT);
    label(player_name(1), cx + 110.0f * ui, top + 14.0f * ui, 0.45f * ui, COL_P[1], ALIGN_LEFT);

    if (A.g.phase == PH_OVER) {
        char msg[48];

        dim_screen(0.5f);
        SDL_snprintf(msg, sizeof(msg), "%s WINS!", player_name(A.g.winner));
        label(msg, cx, h * 0.36f, 1.3f * ui, COL_P[A.g.winner], ALIGN_CENTRE);
        label("SPACE: PLAY AGAIN     ESC: MENU", cx, h * 0.56f, 0.5f * ui, COL_TEXT, ALIGN_CENTRE);
    } else if (A.paused) {
        dim_screen(0.5f);
        label("PAUSED", cx, h * 0.38f, 1.4f * ui, COL_TEXT, ALIGN_CENTRE);
        label("P: GO ON     ESC: MENU", cx, h * 0.56f, 0.5f * ui, COL_DIM, ALIGN_CENTRE);
    } else if (A.state_t < 5.0f) {
        float a = SDL_min(1.0f, 5.0f - A.state_t);

        label(A.mode == MODE_2P ? "W / S   AND   UP / DOWN" : "MOVE: ARROWS OR W / S", cx, h - 44.0f * ui,
              0.4f * ui, with_alpha(COL_DIM, a), ALIGN_CENTRE);
        label("C: CAMERA   P: PAUSE   ESC: MENU", cx, h - 26.0f * ui, 0.4f * ui, with_alpha(COL_DIM, a),
              ALIGN_CENTRE);
    }
}

/* ------------------------------------------------------------------- render */

static bool prepare_target(void)
{
    int w, h, ss;

    if (!SDL_GetRenderOutputSize(A.ren, &w, &h) || w <= 0 || h <= 0)
        return false;
    A.out_w = w;
    A.out_h = h;
    /* SDL_Renderer has no multisampling, so smooth the edges by drawing the
       scene at twice the size - unless the display is dense enough already. */
    ss = h <= 1300 ? 2 : 1;
    if (!A.target || A.target_w != w * ss || A.target_h != h * ss) {
        SDL_DestroyTexture(A.target);
        A.target = SDL_CreateTexture(A.ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, w * ss, h * ss);
        if (!A.target)
            return false;
        SDL_SetTextureScaleMode(A.target, SDL_SCALEMODE_LINEAR);
        SDL_SetTextureBlendMode(A.target, SDL_BLENDMODE_NONE);
        A.target_w = w * ss;
        A.target_h = h * ss;
    }
    return true;
}

static void render(void)
{
    float ui;

    if (!prepare_target())
        return;
    ui = (float)A.out_h / 480.0f;
    if ((float)A.out_w / 640.0f < ui)
        ui = (float)A.out_w / 640.0f;

    if (A.state == ST_INTRO) {
        draw_intro(ui);
    } else {
        SDL_SetRenderTarget(A.ren, A.target);
        draw_scene();
        SDL_SetRenderTarget(A.ren, NULL);
        SDL_RenderTexture(A.ren, A.target, NULL, NULL);
        if (A.state == ST_MENU)
            draw_menu(ui);
        else
            draw_play_hud(ui);
    }
}

/* ---------------------------------------------------------------- SDL hooks */

static void usage(void)
{
    SDL_Log("zpong [--fullscreen] [--mute]\n"
            "developer options:\n"
            "  --shot FILE.png   draw without a window and save one frame\n"
            "  --frames N        ... after N frames (default 120)\n"
            "  --state S         intro | menu | play | pause | over\n"
            "  --cam N           0 side, 1 chase, 2 top\n"
            "  --size WxH        frame size for --shot\n"
            "  --gpu             with --shot: use the real (hidden) window and renderer\n"
            "  --autoplay        let a simple bot hold the paddles");
}

SDL_AppResult SDL_AppInit(void **appstate, int argc, char **argv)
{
    const char *state = "intro";
    int w = 1024, h = 768;
    bool fullscreen = false, mute = false;
    SDL_Surface *font;
    Uint32 seed = 0x5eed1234u;

    (void)appstate;
    A.shot_frames = 120;
    A.level = LEVEL_NORMAL;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *next = i + 1 < argc ? argv[i + 1] : NULL;

        if (!SDL_strcmp(a, "--fullscreen")) {
            fullscreen = true;
        } else if (!SDL_strcmp(a, "--mute")) {
            mute = true;
        } else if (!SDL_strcmp(a, "--autoplay")) {
            A.autoplay = true;
        } else if (!SDL_strcmp(a, "--gpu")) {
            A.shot_gpu = true;
        } else if (!SDL_strcmp(a, "--shot") && next) {
            A.shot_path = next;
            i++;
        } else if (!SDL_strcmp(a, "--frames") && next) {
            A.shot_frames = SDL_atoi(next);
            i++;
        } else if (!SDL_strcmp(a, "--state") && next) {
            state = next;
            i++;
        } else if (!SDL_strcmp(a, "--cam") && next) {
            A.cam_mode = SDL_clamp(SDL_atoi(next), 0, CAM_COUNT - 1);
            i++;
        } else if (!SDL_strcmp(a, "--size") && next) {
            if (SDL_sscanf(next, "%dx%d", &w, &h) != 2 || w < 64 || h < 64) {
                usage();
                return SDL_APP_FAILURE;
            }
            i++;
        } else {
            usage();
            return !SDL_strcmp(a, "--help") ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
        }
    }

    SDL_SetAppMetadata("Z-Pong 3D", "2.0", "com.zsystem.zpong");
    if (A.shot_path && !A.shot_gpu) /* no window, no GPU: works in CI and over ssh */
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "SDL_Init: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    A.win = SDL_CreateWindow("Z-Pong 3D", w, h,
                             SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                 (fullscreen ? SDL_WINDOW_FULLSCREEN : 0) | (A.shot_path ? SDL_WINDOW_HIDDEN : 0));
    if (A.win)
        A.ren = SDL_CreateRenderer(A.win, A.shot_path && !A.shot_gpu ? SDL_SOFTWARE_RENDERER : NULL);
    if (!A.ren) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot open the window: %s", SDL_GetError());
        return SDL_APP_FAILURE;
    }
    SDL_SetWindowMinimumSize(A.win, 320, 240);
    SDL_SetRenderVSync(A.ren, 1);

    A.tex_table = load_texture("table.png", SDL_SCALEMODE_LINEAR);
    A.tex_paddle = load_texture("paddle.png", SDL_SCALEMODE_LINEAR);
    A.tex_ball = load_texture("ball.png", SDL_SCALEMODE_LINEAR);
    A.tex_intro = load_texture("intro.png", SDL_SCALEMODE_LINEAR);
    font = load_png("font.png");
    if (!A.tex_table || !A.tex_paddle || !font || !text_init(A.ren, font)) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "The assets folder must sit next to the program. (%s)",
                     SDL_GetError());
        SDL_DestroySurface(font);
        return SDL_APP_FAILURE;
    }
    SDL_DestroySurface(font);

    if (!A.shot_path)
        audio_init();
    audio_set_muted(mute);

    A.fx_rng = seed;
    for (int i = 0; i < STAR_COUNT; i++) {
        float y = fx_rand(-0.9f, 0.9f), a = fx_rand(0.0f, 2.0f * PI_F), r = sqrtf(1.0f - y * y);

        A.stars[i] = v3(cosf(a) * r, y, sinf(a) * r);
        A.star_lum[i] = fx_rand(0.15f, 1.0f) * fx_rand(0.3f, 1.0f);
    }

    A.state = ST_INTRO;
    game_reset(&A.g, MODE_DEMO, LEVEL_NORMAL, seed);
    if (!SDL_strcmp(state, "menu")) {
        enter_menu();
    } else if (!SDL_strcmp(state, "play") || !SDL_strcmp(state, "pause") || !SDL_strcmp(state, "over")) {
        start_game(MODE_1P);
        if (A.shot_path)
            game_reset(&A.g, MODE_1P, A.level, seed); /* same picture every time */
        A.paused = !SDL_strcmp(state, "pause");
        if (!SDL_strcmp(state, "over")) {
            A.g.pad[0].score = WIN_SCORE;
            A.g.pad[1].score = 4;
            A.g.winner = 0;
            A.g.phase = PH_OVER;
        }
    } else if (SDL_strcmp(state, "intro")) {
        usage();
        return SDL_APP_FAILURE;
    }
    A.last_ns = SDL_GetTicksNS();
    return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void *appstate, SDL_Event *e)
{
    (void)appstate;
    switch (e->type) {
    case SDL_EVENT_QUIT:
        return SDL_APP_SUCCESS;
    case SDL_EVENT_KEY_DOWN:
        on_key(&e->key);
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (A.state == ST_PLAY && A.g.phase != PH_OVER && !A.autoplay)
            A.paused = true;
        break;
    default:
        break;
    }
    return A.quit ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void *appstate)
{
    Uint64 now = SDL_GetTicksNS();
    float dt = (float)(now - A.last_ns) * 1e-9f;

    (void)appstate;
    A.last_ns = now;
    if (A.shot_path)
        dt = 1.0f / 60.0f;
    else if (dt > 0.1f)
        dt = 0.1f; /* after a hitch, slow down instead of jumping */

    update(dt);
    render();

    if (A.shot_path && ++A.frame >= A.shot_frames) {
        SDL_Surface *s = SDL_RenderReadPixels(A.ren, NULL);
        bool ok = s && SDL_SavePNG(s, A.shot_path);

        SDL_DestroySurface(s);
        if (!ok)
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Cannot save %s: %s", A.shot_path, SDL_GetError());
        return ok ? SDL_APP_SUCCESS : SDL_APP_FAILURE;
    }
    SDL_RenderPresent(A.ren);
    return A.quit ? SDL_APP_SUCCESS : SDL_APP_CONTINUE;
}

void SDL_AppQuit(void *appstate, SDL_AppResult result)
{
    (void)appstate;
    (void)result;
    audio_quit();
    text_quit();
    SDL_DestroyTexture(A.target);
    SDL_DestroyTexture(A.tex_table);
    SDL_DestroyTexture(A.tex_paddle);
    SDL_DestroyTexture(A.tex_ball);
    SDL_DestroyTexture(A.tex_intro);
    SDL_DestroyRenderer(A.ren);
    SDL_DestroyWindow(A.win);
}
