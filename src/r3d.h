/* Z-Pong - a tiny 3D pipeline on top of SDL_Renderer. GPL v2.

   Everything is projected on the CPU and handed to SDL_RenderGeometry as
   coloured/textured triangles, so it runs wherever SDL3 has a 2D renderer
   (Metal, Direct3D, Vulkan, OpenGL, WebGL, software) without any shaders.
   There is no depth buffer: the scene is drawn back to front, and every solid
   is convex with its back faces culled. */
#ifndef ZPONG_R3D_H
#define ZPONG_R3D_H

#include <SDL3/SDL.h>

typedef struct { float x, y, z; } V3;

static inline V3 v3(float x, float y, float z) { V3 v = { x, y, z }; return v; }
static inline V3 v3add(V3 a, V3 b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline V3 v3sub(V3 a, V3 b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline V3 v3scale(V3 a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline float v3dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline V3 v3lerp(V3 a, V3 b, float t) { return v3add(a, v3scale(v3sub(b, a), t)); }
V3 v3norm(V3 a);
V3 v3cross(V3 a, V3 b);

static inline SDL_FColor rgba(float r, float g, float b, float a)
{
    SDL_FColor c = { r, g, b, a };
    return c;
}

/* A vertex in world space. */
typedef struct {
    V3 p;
    SDL_FColor c;
    float u, v;
} RVert;

/* Start a frame: w/h is the size of the current render target in pixels. */
void r3d_begin(SDL_Renderer *ren, V3 eye, V3 target, float fov_deg, float w, float h);
/* Send what has been batched so far to SDL. */
void r3d_flush(void);
/* Texture (or NULL) and blend mode for the triangles that follow. */
void r3d_state(SDL_Texture *tex, SDL_BlendMode blend);

V3 r3d_eye(void);
/* World -> screen. False if the point is behind the camera. */
bool r3d_project(V3 p, float *sx, float *sy, float *depth);

/* Cut all following triangles (not glows) to a convex quad given by four
   world-space corners; NULL switches clipping off again. Used to keep
   reflections and shadows on the table top. */
void r3d_clip_quad(const V3 *corners);

void r3d_tri(const RVert *a, const RVert *b, const RVert *c);
void r3d_quad(const RVert *a, const RVert *b, const RVert *c, const RVert *d);
/* Flat one-colour quad given by its four corners. */
void r3d_quad_flat(V3 a, V3 b, V3 c, V3 d, SDL_FColor col);

/* Lit solids. ysign = -1 draws the shape mirrored at the table surface
   (y = 0), which is how the fake reflections are made. */
void r3d_box(V3 centre, V3 half, SDL_FColor col, float ysign, bool textured);
void r3d_sphere(V3 centre, float radius, SDL_FColor col, float ysign);

/* Soft ellipse lying flat at height centre.y (shadows, light pools). */
void r3d_disc(V3 centre, float rx, float rz, SDL_FColor mid, SDL_FColor edge);
/* Camera-facing soft blob, radius in world units (glows, sparks). */
void r3d_glow(V3 centre, float radius, SDL_FColor mid);

#endif
