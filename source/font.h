// From gibson-pocket-3ds (font_textn added). The X11 misc-fixed bitmap fonts (5x8 and 6x10, public domain), parsed from their BDF files at startup
// into one 512x512 glyph atlas each, drawn through citro2d with a color tint.
#pragma once
#include <citro2d.h>
#include <stdint.h>

typedef struct {
	int cw, ch, ascent;
	C3D_Tex tex;
	int n;
	uint32_t *cp;              // sorted codepoints
	Tex3DS_SubTexture *sub;    // one per codepoint
	int fallback;              // index of '?'
} Font;

extern Font font_small, font_big;   // 5x8, 6x10
void font_init(void);
void font_glyph(Font *f, uint32_t cp, float x, float y, u32 color);
// draws a UTF-8 string; returns the x after it
float font_text(Font *f, float x, float y, const char *s, u32 color);
// the same, at most max characters
float font_textn(Font *f, float x, float y, const char *s, u32 color, int max);
