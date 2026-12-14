/* Z-Pong - bitmap font (the original 16x16 glyph sheet from 2001). GPL v2. */
#ifndef ZPONG_TEXT_H
#define ZPONG_TEXT_H

#include <SDL3/SDL.h>

enum { ALIGN_LEFT, ALIGN_CENTRE, ALIGN_RIGHT };

/* Takes the font sheet (white glyphs with alpha); does not keep the surface. */
bool text_init(SDL_Renderer *ren, SDL_Surface *sheet);
void text_quit(void);

/* The sheet only has capitals, digits and  ! " ' ( ) , . / : ?  -
   lower case is drawn as capitals. */
float text_width(const char *s, float scale);
void text_draw(const char *s, float x, float y, float scale, SDL_FColor col, int align);

#endif
