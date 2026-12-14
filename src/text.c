/* Z-Pong - bitmap font. GPL v2. */
#include "text.h"

#define GRID 16
#define SPACE_ADVANCE 0.42f /* of a cell */
#define GLYPH_GAP 0.10f

static SDL_Renderer *ren;
static SDL_Texture *tex;
static float cell;
static float advance[128]; /* in cells, including the gap to the next glyph */
static float left[128];    /* empty columns in front of the glyph, in cells */

static int glyph(char ch)
{
    int c = (unsigned char)ch;

    if (c >= 'a' && c <= 'z')
        c -= 'a' - 'A';
    return c < 128 ? c : '?';
}

bool text_init(SDL_Renderer *renderer, SDL_Surface *sheet)
{
    SDL_Surface *s = SDL_ConvertSurface(sheet, SDL_PIXELFORMAT_RGBA32);
    int cw;

    if (!s)
        return false;
    ren = renderer;
    cw = s->w / GRID;
    cell = (float)cw;

    /* The sheet is monospaced; measure every glyph once so the text can be
       set proportionally. */
    for (int c = 0; c < 128; c++) {
        int ox = (c % GRID) * cw, oy = (c / GRID) * cw, lo = cw, hi = -1;

        for (int y = 0; y < cw; y++) {
            const Uint8 *row = (const Uint8 *)s->pixels + (oy + y) * s->pitch + ox * 4;

            for (int x = 0; x < cw; x++)
                if (row[x * 4 + 3] > 40) {
                    lo = SDL_min(lo, x);
                    hi = SDL_max(hi, x);
                }
        }
        left[c] = hi < 0 ? 0.0f : (float)lo / cell;
        advance[c] = hi < 0 ? SPACE_ADVANCE : (float)(hi - lo + 1) / cell + GLYPH_GAP;
    }
    advance[' '] = SPACE_ADVANCE;

    tex = SDL_CreateTextureFromSurface(ren, s);
    SDL_DestroySurface(s);
    if (!tex)
        return false;
    SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_NEAREST);
    SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_BLEND);
    return true;
}

void text_quit(void)
{
    SDL_DestroyTexture(tex);
    tex = NULL;
}

float text_width(const char *s, float scale)
{
    float w = 0.0f;

    for (; *s; s++)
        w += advance[glyph(*s)];
    return (w - (w > 0.0f ? GLYPH_GAP : 0.0f)) * cell * scale;
}

void text_draw(const char *s, float x, float y, float scale, SDL_FColor col, int align)
{
    if (!tex)
        return;
    if (align == ALIGN_CENTRE)
        x -= text_width(s, scale) * 0.5f;
    else if (align == ALIGN_RIGHT)
        x -= text_width(s, scale);

    SDL_SetTextureColorModFloat(tex, col.r, col.g, col.b);
    SDL_SetTextureAlphaModFloat(tex, col.a);
    for (; *s; s++) {
        int c = glyph(*s);

        if (c != ' ') {
            SDL_FRect src = { (float)(c % GRID) * cell, (float)(c / GRID) * cell, cell, cell };
            SDL_FRect dst = { x - left[c] * cell * scale, y, cell * scale, cell * scale };

            SDL_RenderTexture(ren, tex, &src, &dst);
        }
        x += advance[c] * cell * scale;
    }
}
