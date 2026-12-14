/* Z-Pong - CPU 3D pipeline on SDL_RenderGeometry. GPL v2. */
#include "r3d.h"

#include <math.h>

#define MAX_VERTS 6144
#define NEAR_PLANE 4.0f
#define PI_F 3.14159265f

static struct {
    SDL_Renderer *ren;
    V3 eye, right, up, fwd;
    float focal, cx, cy;
    SDL_Texture *tex;
    SDL_BlendMode blend;
    SDL_Vertex verts[MAX_VERTS];
    int count;
    V3 light; /* direction towards the light */
    bool clip;
    float clip_a[4], clip_b[4], clip_c[4]; /* inside where a*x + b*y + c >= 0 */
} R;

V3 v3norm(V3 a)
{
    float len = sqrtf(v3dot(a, a));
    return len > 1e-6f ? v3scale(a, 1.0f / len) : v3(0, 1, 0);
}

V3 v3cross(V3 a, V3 b)
{
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}

void r3d_begin(SDL_Renderer *ren, V3 eye, V3 target, float fov_deg, float w, float h)
{
    R.ren = ren;
    R.eye = eye;
    R.fwd = v3norm(v3sub(target, eye));
    R.right = v3norm(v3cross(R.fwd, v3(0, 1, 0)));
    R.up = v3cross(R.right, R.fwd);
    R.focal = (h * 0.5f) / tanf(fov_deg * PI_F / 360.0f);
    R.cx = w * 0.5f;
    R.cy = h * 0.5f;
    R.tex = NULL;
    R.blend = SDL_BLENDMODE_NONE;
    R.count = 0;
    R.light = v3norm(v3(-0.35f, 1.0f, 0.55f));
    R.clip = false;
}

void r3d_flush(void)
{
    if (R.count > 0) {
        if (R.tex)
            SDL_SetTextureBlendMode(R.tex, R.blend);
        else
            SDL_SetRenderDrawBlendMode(R.ren, R.blend);
        SDL_RenderGeometry(R.ren, R.tex, R.verts, R.count, NULL, 0);
        R.count = 0;
    }
}

void r3d_state(SDL_Texture *tex, SDL_BlendMode blend)
{
    if (tex != R.tex || blend != R.blend) {
        r3d_flush();
        R.tex = tex;
        R.blend = blend;
    }
}

V3 r3d_eye(void)
{
    return R.eye;
}

bool r3d_project(V3 p, float *sx, float *sy, float *depth)
{
    V3 rel = v3sub(p, R.eye);
    float z = v3dot(rel, R.fwd);
    float k;

    if (z < NEAR_PLANE)
        return false;
    k = R.focal / z;
    *sx = R.cx + v3dot(rel, R.right) * k;
    *sy = R.cy - v3dot(rel, R.up) * k;
    if (depth)
        *depth = z;
    return true;
}

static void push_screen(float x, float y, SDL_FColor c, float u, float v)
{
    SDL_Vertex *o = &R.verts[R.count++];

    o->position.x = x;
    o->position.y = y;
    o->color = c;
    o->tex_coord.x = u;
    o->tex_coord.y = v;
}

void r3d_clip_quad(const V3 *corners)
{
    float x[4], y[4], mx = 0.0f, my = 0.0f;

    R.clip = false;
    if (!corners)
        return;
    for (int i = 0; i < 4; i++) {
        if (!r3d_project(corners[i], &x[i], &y[i], NULL))
            return;
        mx += x[i] * 0.25f;
        my += y[i] * 0.25f;
    }
    for (int i = 0; i < 4; i++) {
        int j = (i + 1) % 4;
        float a = y[i] - y[j], b = x[j] - x[i], c = -(a * x[i] + b * y[i]);

        if (a * mx + b * my + c < 0.0f) { /* make the middle of the quad the inside */
            a = -a;
            b = -b;
            c = -c;
        }
        R.clip_a[i] = a;
        R.clip_b[i] = b;
        R.clip_c[i] = c;
    }
    R.clip = true;
}

/* Sutherland-Hodgman: cut a screen-space polygon along one edge of the clip quad. */
static int clip_edge(const SDL_Vertex *in, int n, SDL_Vertex *out, int e)
{
    int m = 0;

    for (int i = 0; i < n; i++) {
        const SDL_Vertex *p = &in[i], *q = &in[(i + 1) % n];
        float dp = R.clip_a[e] * p->position.x + R.clip_b[e] * p->position.y + R.clip_c[e];
        float dq = R.clip_a[e] * q->position.x + R.clip_b[e] * q->position.y + R.clip_c[e];

        if (dp >= 0.0f)
            out[m++] = *p;
        if ((dp >= 0.0f) != (dq >= 0.0f)) {
            float t = dp / (dp - dq);
            SDL_Vertex *o = &out[m++];

            o->position.x = p->position.x + (q->position.x - p->position.x) * t;
            o->position.y = p->position.y + (q->position.y - p->position.y) * t;
            o->color.r = p->color.r + (q->color.r - p->color.r) * t;
            o->color.g = p->color.g + (q->color.g - p->color.g) * t;
            o->color.b = p->color.b + (q->color.b - p->color.b) * t;
            o->color.a = p->color.a + (q->color.a - p->color.a) * t;
            o->tex_coord.x = p->tex_coord.x + (q->tex_coord.x - p->tex_coord.x) * t;
            o->tex_coord.y = p->tex_coord.y + (q->tex_coord.y - p->tex_coord.y) * t;
        }
    }
    return m;
}

void r3d_tri(const RVert *a, const RVert *b, const RVert *c)
{
    const RVert *in[3] = { a, b, c };
    SDL_Vertex poly[2][8];
    int n = 3, cur = 0;

    /* The camera always stays outside the scene, so triangles that reach
       behind it are simply dropped instead of clipped. */
    for (int i = 0; i < 3; i++) {
        SDL_Vertex *o = &poly[0][i];

        if (!r3d_project(in[i]->p, &o->position.x, &o->position.y, NULL))
            return;
        o->color = in[i]->c;
        o->tex_coord.x = in[i]->u;
        o->tex_coord.y = in[i]->v;
    }
    if (R.clip) {
        for (int e = 0; e < 4 && n >= 3; e++) {
            n = clip_edge(poly[cur], n, poly[1 - cur], e);
            cur = 1 - cur;
        }
        if (n < 3)
            return;
    }
    if (R.count + (n - 2) * 3 > MAX_VERTS)
        r3d_flush();
    for (int i = 1; i + 1 < n; i++) {
        R.verts[R.count++] = poly[cur][0];
        R.verts[R.count++] = poly[cur][i];
        R.verts[R.count++] = poly[cur][i + 1];
    }
}

void r3d_quad(const RVert *a, const RVert *b, const RVert *c, const RVert *d)
{
    r3d_tri(a, b, c);
    r3d_tri(a, c, d);
}

void r3d_quad_flat(V3 a, V3 b, V3 c, V3 d, SDL_FColor col)
{
    RVert v[4] = { { a, col, 0, 0 }, { b, col, 0, 0 }, { c, col, 0, 0 }, { d, col, 0, 0 } };

    r3d_quad(&v[0], &v[1], &v[2], &v[3]);
}

static float diffuse(V3 n)
{
    float d = v3dot(n, R.light);
    return 0.38f + 0.62f * (d > 0.0f ? d : 0.0f);
}

static SDL_FColor shade(SDL_FColor c, float k, float spec)
{
    return rgba(SDL_min(c.r * k + spec, 1.0f), SDL_min(c.g * k + spec, 1.0f),
                SDL_min(c.b * k + spec, 1.0f), c.a);
}

void r3d_box(V3 centre, V3 half, SDL_FColor col, float ysign, bool textured)
{
    /* For every face: the axis of its normal and the two axes spanning it.
       The second one is the long (z) axis wherever possible so that the tall
       paddle texture runs along the paddle. */
    static const int axes[3][3] = { { 0, 1, 2 }, { 1, 0, 2 }, { 2, 0, 1 } };
    static const float corner[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
    float h[3] = { half.x, half.y, half.z };

    for (int f = 0; f < 6; f++) {
        const int *ax = axes[f / 2];
        float s = (f & 1) ? -1.0f : 1.0f;
        float n[3] = { 0, 0, 0 }, face[3] = { 0, 0, 0 };
        V3 normal, mirrored, fc;
        SDL_FColor c;
        RVert v[4];

        n[ax[0]] = s;
        normal = v3(n[0], n[1], n[2]);
        mirrored = v3(n[0], n[1] * ysign, n[2]);
        face[ax[0]] = s * h[ax[0]];
        fc = v3(centre.x + face[0], (centre.y + face[1]) * ysign, centre.z + face[2]);
        if (v3dot(mirrored, v3sub(R.eye, fc)) <= 0.0f)
            continue; /* faces away from the camera */

        c = shade(col, diffuse(normal), 0.0f);
        for (int i = 0; i < 4; i++) {
            float o[3];

            o[ax[0]] = s * h[ax[0]];
            o[ax[1]] = corner[i][0] * h[ax[1]];
            o[ax[2]] = corner[i][1] * h[ax[2]];
            v[i].p = v3(centre.x + o[0], (centre.y + o[1]) * ysign, centre.z + o[2]);
            v[i].c = c;
            v[i].u = textured ? corner[i][0] * 0.5f + 0.5f : 0.0f;
            v[i].v = textured ? corner[i][1] * 0.5f + 0.5f : 0.0f;
        }
        r3d_quad(&v[0], &v[1], &v[2], &v[3]);
    }
}

void r3d_sphere(V3 centre, float radius, SDL_FColor col, float ysign)
{
    enum { RINGS = 14, SEGS = 24 };
    static V3 unit[RINGS + 1][SEGS + 1];
    static bool ready = false;
    SDL_FColor lit[RINGS + 1][SEGS + 1];
    V3 pos[RINGS + 1][SEGS + 1];
    V3 mc = v3(centre.x, centre.y * ysign, centre.z);
    V3 view;

    if (!ready) {
        for (int i = 0; i <= RINGS; i++) {
            float lat = PI_F * ((float)i / RINGS - 0.5f);
            for (int j = 0; j <= SEGS; j++) {
                float lon = 2.0f * PI_F * (float)j / SEGS;
                unit[i][j] = v3(cosf(lat) * cosf(lon), sinf(lat), cosf(lat) * sinf(lon));
            }
        }
        ready = true;
    }

    /* Light the real ball; its mirror image just shows the same colours. */
    view = v3norm(v3sub(v3(R.eye.x, R.eye.y * ysign, R.eye.z), centre));
    for (int i = 0; i <= RINGS; i++) {
        for (int j = 0; j <= SEGS; j++) {
            V3 n = unit[i][j];
            V3 half = v3norm(v3add(R.light, view));
            float sp = v3dot(n, half);

            sp = sp > 0.0f ? powf(sp, 40.0f) * 0.85f : 0.0f;
            lit[i][j] = shade(col, diffuse(n), sp);
            pos[i][j] = v3(mc.x + n.x * radius, mc.y + n.y * ysign * radius, mc.z + n.z * radius);
        }
    }

    for (int i = 0; i < RINGS; i++) {
        for (int j = 0; j < SEGS; j++) {
            V3 mid = v3scale(v3add(v3add(pos[i][j], pos[i + 1][j + 1]),
                                   v3add(pos[i + 1][j], pos[i][j + 1])), 0.25f);
            RVert v[4];

            if (v3dot(v3sub(mid, mc), v3sub(R.eye, mid)) <= 0.0f)
                continue;
            v[0] = (RVert){ pos[i][j], lit[i][j], 0, 0 };
            v[1] = (RVert){ pos[i][j + 1], lit[i][j + 1], 0, 0 };
            v[2] = (RVert){ pos[i + 1][j + 1], lit[i + 1][j + 1], 0, 0 };
            v[3] = (RVert){ pos[i + 1][j], lit[i + 1][j], 0, 0 };
            r3d_quad(&v[0], &v[1], &v[2], &v[3]);
        }
    }
}

void r3d_disc(V3 centre, float rx, float rz, SDL_FColor mid, SDL_FColor edge)
{
    enum { SEGS = 20 };
    RVert c = { centre, mid, 0, 0 };

    for (int i = 0; i < SEGS; i++) {
        float a0 = 2.0f * PI_F * (float)i / SEGS, a1 = 2.0f * PI_F * (float)(i + 1) / SEGS;
        RVert p0 = { v3(centre.x + cosf(a0) * rx, centre.y, centre.z + sinf(a0) * rz), edge, 0, 0 };
        RVert p1 = { v3(centre.x + cosf(a1) * rx, centre.y, centre.z + sinf(a1) * rz), edge, 0, 0 };

        r3d_tri(&c, &p0, &p1);
    }
}

void r3d_glow(V3 centre, float radius, SDL_FColor mid)
{
    enum { SEGS = 14 };
    SDL_FColor edge = rgba(mid.r, mid.g, mid.b, 0.0f);
    float sx, sy, depth, r;

    if (!r3d_project(centre, &sx, &sy, &depth))
        return;
    r = radius * R.focal / depth;
    if (R.count + SEGS * 3 > MAX_VERTS)
        r3d_flush();
    for (int i = 0; i < SEGS; i++) {
        float a0 = 2.0f * PI_F * (float)i / SEGS, a1 = 2.0f * PI_F * (float)(i + 1) / SEGS;

        push_screen(sx, sy, mid, 0, 0);
        push_screen(sx + cosf(a0) * r, sy + sinf(a0) * r, edge, 0, 0);
        push_screen(sx + cosf(a1) * r, sy + sinf(a1) * r, edge, 0, 0);
    }
}
