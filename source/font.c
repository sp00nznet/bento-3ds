#include "font.h"
#include <stdlib.h>
#include <string.h>
#include "font5x8_bdf.h"
#include "font6x10_bdf.h"

Font font_small, font_big;

static int cmp_u32(const void *a, const void *b) {
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
	return x < y ? -1 : x > y;
}

// offset of texel (x, y) in a 3DS tiled (8x8 Morton) RGBA8 texture
static inline u32 tiled(int x, int y, int w) {
	return (((y >> 3) * (w >> 3) + (x >> 3)) << 6) + ((x & 1) | ((y & 1) << 1) | ((x & 2) << 1) |
		((y & 2) << 2) | ((x & 4) << 2) | ((y & 4) << 3));
}

static const char *next_line(const char *p, const char *end) {
	while (p < end && *p != '\n') p++;
	return p < end ? p + 1 : end;
}

void blog(const char *fmt, ...);
static void load(Font *f, const u8 *bdf, u32 size) {
	u64 T = osGetTime();
	const char *p = (const char *)bdf, *end = p + size;
	int fbx = 0, fby = 0, fbw = 0, fbh = 0, count = 0;
	// pass 1: header and the glyph count
	for (const char *q = p; q < end; q = next_line(q, end)) {
		if (!strncmp(q, "FONTBOUNDINGBOX ", 16)) sscanf(q + 16, "%d %d %d %d", &fbw, &fbh, &fbx, &fby);
		else if (!strncmp(q, "ENCODING ", 9) && atoi(q + 9) >= 0) count++;
	}
	f->cw = fbw; f->ch = fbh; f->ascent = fbh + fby;
	int per_row = 512 / fbw, rows = 512 / fbh;
	if (count > per_row * rows) count = per_row * rows;
	typedef struct { uint32_t cp; const char *at; } Ent;
	Ent *ents = malloc(sizeof(Ent) * count);
	int n = 0;
	for (const char *q = p; q < end && n < count; q = next_line(q, end))
		if (!strncmp(q, "ENCODING ", 9) && atoi(q + 9) >= 0) { ents[n].cp = atoi(q + 9); ents[n].at = q; n++; }
	qsort(ents, n, sizeof(Ent), cmp_u32);   // cp is the first field
	f->n = n;
	f->cp = malloc(sizeof(uint32_t) * n);
	f->sub = malloc(sizeof(Tex3DS_SubTexture) * n);
	C3D_TexInit(&f->tex, 512, 512, GPU_RGBA8);
	C3D_TexSetFilter(&f->tex, GPU_NEAREST, GPU_NEAREST);
	u32 *px = (u32 *)f->tex.data;
	memset(px, 0, 512 * 512 * 4);
	f->fallback = 0;
	for (int i = 0; i < n; i++) {
		f->cp[i] = ents[i].cp;
		if (ents[i].cp == '?') f->fallback = i;
		int ox = (i % per_row) * fbw, oy = (i / per_row) * fbh;
		int bw = fbw, bh = fbh, bx = fbx, by = fby;
		const char *q = ents[i].at;
		for (; q < end && strncmp(q, "BITMAP", 6); q = next_line(q, end))
			if (!strncmp(q, "BBX ", 4)) {   // not sscanf: newlib's took most of a second a font
				char *e;
				bw = strtol(q + 4, &e, 10); bh = strtol(e, &e, 10); bx = strtol(e, &e, 10); by = strtol(e, &e, 10);
			}
		q = next_line(q, end);
		int top = f->ascent - (by + bh), left = bx - fbx;
		for (int r = 0; r < bh && q < end; r++, q = next_line(q, end)) {
			unsigned long bits = strtoul(q, NULL, 16);
			int nbits = ((bw + 7) / 8) * 8;
			for (int c = 0; c < bw; c++)
				if (bits & (1ul << (nbits - 1 - c))) {
					int x = left + c, y = top + r;
					if (x >= 0 && x < fbw && y >= 0 && y < fbh) px[tiled(ox + x, oy + y, 512)] = 0xFFFFFFFF;
				}
		}
		Tex3DS_SubTexture *s = &f->sub[i];
		s->width = fbw; s->height = fbh;
		s->left = ox / 512.0f; s->right = (ox + fbw) / 512.0f;
		s->top = 1.0f - oy / 512.0f; s->bottom = 1.0f - (oy + fbh) / 512.0f;
	}
	free(ents);
	C3D_TexFlush(&f->tex);
	blog("font: %d glyphs in %llu ms", n, osGetTime() - T);
}

void font_init(void) {
	load(&font_small, font5x8_bdf, font5x8_bdf_size);
	load(&font_big, font6x10_bdf, font6x10_bdf_size);
}

static int find(Font *f, uint32_t cp) {
	int lo = 0, hi = f->n - 1;
	while (lo <= hi) {
		int m = (lo + hi) / 2;
		if (f->cp[m] == cp) return m;
		if (f->cp[m] < cp) lo = m + 1; else hi = m - 1;
	}
	return -1;
}

void font_glyph(Font *f, uint32_t cp, float x, float y, u32 color) {
	if (cp == ' ' || cp == 0) return;
	int i = find(f, cp);
	if (i < 0) i = f->fallback;
	C2D_Image img = { &f->tex, &f->sub[i] };
	C2D_ImageTint t;
	C2D_PlainImageTint(&t, color, 1.0f);
	C2D_DrawImageAt(img, x, y, 0.5f, &t, 1.0f, 1.0f);
}

float font_text(Font *f, float x, float y, const char *s, u32 color) { return font_textn(f, x, y, s, color, 1 << 30); }

float font_textn(Font *f, float x, float y, const char *s, u32 color, int max) {
	const unsigned char *u = (const unsigned char *)s;
	while (*u && max-- > 0) {
		uint32_t cp = *u++;
		if (cp >= 0xC0) {   // minimal UTF-8
			int extra = cp >= 0xF0 ? 3 : cp >= 0xE0 ? 2 : 1;
			cp &= 0x3F >> extra;
			while (extra-- && (*u & 0xC0) == 0x80) cp = (cp << 6) | (*u++ & 0x3F);
		}
		font_glyph(f, cp, x, y, color);
		x += f->cw;
	}
	return x;
}
