// The window manager: a back-to-front list, chrome drawing, the client text grid, and the DESK panel.
#include "bento.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

Win *wins[MAX_WIN];
int nwins;

#define TITLE_H 12
#define CW 5            // client text cell
#define CH 10
#define MIN_W 80
#define MIN_H 40

static void clamp(Win *w) {   // keep the title bar reachable
	if (w->w < MIN_W) w->w = MIN_W;
	if (w->h < MIN_H) w->h = MIN_H;
	if (w->w > 400) w->w = 400;
	if (w->h > 240 - DESK_Y) w->h = 240 - DESK_Y;
	if (w->x < 24 - w->w) w->x = 24 - w->w;
	if (w->x > 400 - 24) w->x = 400 - 24;
	if (w->y < DESK_Y) w->y = DESK_Y;
	if (w->y > 240 - TITLE_H) w->y = 240 - TITLE_H;
}

Win *wm_open(const App *app, void *st, const char *title, int w, int h) {
	if (nwins == MAX_WIN) {   // the oldest window that will go quietly
		int i = 0;
		while (i < nwins && wins[i]->app->closing && !wins[i]->app->closing(wins[i])) i++;
		wm_close(wins[i < nwins ? i : 0]);   // ponytail: 32 windows all with unsaved work: the oldest is lost
	}
	static int cascade;
	Win *n = calloc(1, sizeof *n);
	n->app = app; n->st = st;
	snprintf(n->title, sizeof n->title, "%s", title);
	n->w = w; n->h = h;
	n->x = 8 + cascade * 16; n->y = DESK_Y + 6 + cascade * 12;
	cascade = (cascade + 1) % 6;
	if (n->y + n->h > 240) n->y = 240 - n->h;   // a new window starts wholly on screen
	if (n->x + n->w > 400) n->x = 400 - n->w;
	clamp(n);
	wins[nwins++] = n;
	return n;
}

static int index_of(Win *w) {
	for (int i = 0; i < nwins; i++) if (wins[i] == w) return i;
	return -1;
}

void wm_close(Win *w) {
	int i = index_of(w);
	if (i < 0) return;
	memmove(wins + i, wins + i + 1, sizeof(Win *) * (nwins - i - 1));
	nwins--;
	if (w->app->close) w->app->close(w);
	free(w);
}

bool wm_try_close(Win *w) {
	if (!w) return false;
	if (w->app->closing && !w->app->closing(w)) { wm_focus(w); return false; }
	wm_close(w);
	return true;
}

void wm_focus(Win *w) {
	int i = index_of(w);
	if (i < 0) return;
	memmove(wins + i, wins + i + 1, sizeof(Win *) * (nwins - i - 1));
	wins[nwins - 1] = w;
}

Win *wm_top(void) { return nwins ? wins[nwins - 1] : NULL; }

void wm_cycle(int dir) {
	if (nwins < 2) return;
	if (dir > 0) wm_focus(wins[0]);   // bottom to top
	else {                            // top to bottom
		Win *t = wins[nwins - 1];
		memmove(wins + 1, wins, sizeof(Win *) * (nwins - 1));
		wins[0] = t;
	}
}

void wm_move(Win *w, int dx, int dy) { if (w && !w->max) { w->x += dx; w->y += dy; clamp(w); } }
void wm_resize(Win *w, int dw, int dh) { if (w && !w->max) { w->w += dw; w->h += dh; clamp(w); } }

void wm_place(Win *w, const Place *at) {
	w->x = at->x; w->y = at->y; w->w = at->w; w->h = at->h;
	clamp(w);
	if (at->max) wm_toggle_max(w);
	w->z = at->z;   // windows come back out of order (a package opens its own when it has loaded): slide it under the later ones
	for (int i = index_of(w); i > 0 && wins[i - 1]->z > w->z; i--) { wins[i] = wins[i - 1]; wins[i - 1] = w; }
}

void wm_cmd(Win *w, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	if (vsnprintf(w->cmd, sizeof w->cmd, fmt, ap) >= (int)sizeof w->cmd || strchr(w->cmd, '\n')) w->cmd[0] = 0;   // cut short, it would open something else
	va_end(ap);
}

void wm_toggle_max(Win *w) {
	if (!w) return;
	if (w->max) { w->x = w->rx; w->y = w->ry; w->w = w->rw; w->h = w->rh; }
	else { w->rx = w->x; w->ry = w->y; w->rw = w->w; w->rh = w->h; w->x = 0; w->y = DESK_Y; w->w = 400; w->h = 240 - DESK_Y; }
	w->max = !w->max;
}

// Book mode: the window's rect becomes a 240x400 page (its client area exactly: the title bar is off the top) and it
// is drawn turned, filling the top screen. It counts as maximized, so moving and resizing leave it alone.
void wm_book(Win *w, int mode) {
	if (!w || mode == w->book) return;
	if (mode && !w->book) {
		if (w->max) wm_toggle_max(w);
		w->rx = w->x; w->ry = w->y; w->rw = w->w; w->rh = w->h;
		w->x = -1; w->y = -TITLE_H - 1; w->w = 242; w->h = 400 + TITLE_H + 4;
		w->max = true;
	} else if (!mode) { w->x = w->rx; w->y = w->ry; w->w = w->rw; w->h = w->rh; w->max = false; }
	w->book = mode;
}

void wm_tick(void) {   // over a copy: a tick may open windows
	Win *snap[MAX_WIN];
	int n = nwins;
	memcpy(snap, wins, sizeof(Win *) * n);
	for (int i = 0; i < n; i++) if (index_of(snap[i]) >= 0 && snap[i]->app->tick) snap[i]->app->tick(snap[i]);
}

void wm_key(int k) {
	Win *w = wm_top();
	if (!w || !w->app->key) return;
	if (w->book && k >= K_UP && k <= K_RIGHT) {   // the D-pad turned with the console: up, down, left, right as held
		static const int TURN[2][4] = { { K_LEFT, K_RIGHT, K_DOWN, K_UP }, { K_RIGHT, K_LEFT, K_UP, K_DOWN } };   // of up, down, left, right
		k = TURN[w->book - 1][k - K_UP];
	}
	w->app->key(w, k);
}

void wm_title(Win *w, const char *fmt, ...) {
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(w->title, sizeof w->title, fmt, ap);
	va_end(ap);
}

bool line_key(char *s, int size, int *cur, int k) {   // characters are UTF-8: whole ones go and are stepped over
	int n = strlen(s), c = *cur;
	#define CONT(i) ((s[i] & 0xC0) == 0x80)
	if (k == K_BACK && c) {
		do c--; while (c && CONT(c));
		memmove(s + c, s + *cur, n - *cur + 1);
	}
	else if (k == K_LEFT && c) do c--; while (c && CONT(c));
	else if (k == K_RIGHT && c < n) do c++; while (CONT(c));
	else if (k == K_TAB || (k >= ' ' && k < 0x7f)) {
		if (n >= size - 1) return true;
		memmove(s + c + 1, s + c, n - c + 1);
		s[c++] = k == K_TAB ? ' ' : k;
	}
	else if (k == ('v' & 0x1f)) {   // paste: in one line, and what fits
		const char *p = clip_get();
		int m = strlen(p), room = size - 1 - n;
		while (m && (p[m - 1] == '\n' || p[m - 1] == '\r')) m--;
		if (m > room) for (m = room; m && (p[m] & 0xC0) == 0x80; ) m--;
		memmove(s + c + m, s + c, n - c + 1);
		for (int i = 0; i < m; i++) s[c++] = (unsigned char)p[i] < ' ' ? ' ' : p[i];
	}
	else return k == K_BACK || k == K_LEFT || k == K_RIGHT;
	#undef CONT
	*cur = c;
	return true;
}

// ---- the clipboard
static char *clip;
u32 clip_gen;

const char *clip_get(void) { return clip ? clip : ""; }

void clip_set(const char *s, size_t n) {
	char *c = malloc(n + 1);
	if (!c) return;
	memcpy(c, s, n);
	c[n] = 0;
	free(clip);
	clip = c;
	clip_gen++;
}

// ---- the client text grid
int wcw(Win *w) { return w->big ? 6 : CW; }
int wch(Win *w) { return w->big ? 12 : CH; }
int wcols(Win *w) { return (w->w - 6) / wcw(w); }
int wrows(Win *w) { return (w->h - TITLE_H - 4) / wch(w); }

void wtext(Win *w, int col, int row, const char *s, u32 c) {
	if (row < 0 || row >= wrows(w) || col >= wcols(w)) return;
	font_textn(w->big ? &font_big : &font_small, w->x + 3 + col * wcw(w), w->y + TITLE_H + 2 + row * wch(w), s, c, wcols(w) - col);
}

void wbar(Win *w, int row, u32 c) {
	if (row < 0 || row >= wrows(w)) return;
	C2D_DrawRectSolid(w->x + 1, w->y + TITLE_H + 1 + row * wch(w), 0.5f, w->w - 2, wch(w), c);
}

static void draw_win(Win *w, bool focused) {
	int x = w->x, y = w->y;
	if (!w->max) C2D_DrawRectSolid(x + 3, y + 3, 0.5f, w->w, w->h, C_SHADOW);
	C2D_DrawRectSolid(x, y, 0.5f, w->w, w->h, C_EDGE);
	C2D_DrawRectSolid(x + 1, y + 1, 0.5f, w->w - 2, TITLE_H - 1, focused ? C_TITLE : C_TITLE_OFF);
	C2D_DrawRectSolid(x + 1, y + TITLE_H, 0.5f, w->w - 2, w->h - TITLE_H - 1, C_WIN);
	font_textn(&font_small, x + 4, y + 2, w->title, C_WHITE, (w->w - 8) / 5);
	if (w->app->draw) w->app->draw(w);
}

static void draw_book(Win *w) {   // (x, y) on the page lands at (400 - y, x) on the screen, or (y, 240 - x)
	C2D_ViewReset();
	if (w->book == 1) { C2D_ViewTranslate(400, 0); C2D_ViewRotate(C3D_Angle(0.25f)); }
	else { C2D_ViewTranslate(0, 240); C2D_ViewRotate(C3D_Angle(-0.25f)); }
	C2D_DrawRectSolid(0, 0, 0.5f, 240, 400, C_WIN);
	if (w->app->draw) w->app->draw(w);
	C2D_ViewReset();
}

void wm_draw(void) {
	Win *t = wm_top();
	if (t && t->book) { draw_book(t); return; }
	desk_back();
	for (int i = 0; i < nwins; i++) if (!wins[i]->book) draw_win(wins[i], i == nwins - 1);   // a page shows only on top
}

// ---- DESK: the top screen at 4/5 scale under the taskbar; drag a window to move it, its corner to resize
#define S 0.8f
static int desk_y0 = 24;
static Win *grab;
static bool grab_resize;
static float last_x, last_y;   // float: a 1-pixel stylus step is 1.25 top-screen pixels
static u64 last_tap;
static Win *last_tap_win;

void desk_draw(int y0) {
	desk_y0 = y0;
	C2D_DrawRectSolid(0, y0, 0.5f, 320, (240 - DESK_Y) * S, C_DESK);
	for (int i = 0; i < nwins; i++) {
		Win *w = wins[i];
		float x = w->x * S, y = y0 + (w->y - DESK_Y) * S, ww = w->w * S, hh = w->h * S;
		C2D_DrawRectSolid(x, y, 0.5f, ww, hh, C_EDGE);
		C2D_DrawRectSolid(x + 1, y + 1, 0.5f, ww - 2, 10, i == nwins - 1 ? C_TITLE : C_TITLE_OFF);
		C2D_DrawRectSolid(x + 1, y + 11, 0.5f, ww - 2, hh - 12, C_WIN);
		C2D_DrawRectSolid(x + ww - 7, y + hh - 7, 0.5f, 6, 6, C_DIM);   // the resize grip
		if (ww > 12) font_textn(&font_small, x + 3, y + 2, w->title, C_WHITE, (int)(ww - 6) / 5);
	}
}

void desk_touch(bool down, int x, int y) {
	if (down) {
		grab = NULL;
		for (int i = nwins - 1; i >= 0 && !grab; i--) {
			Win *w = wins[i];
			float wx = w->x * S, wy = desk_y0 + (w->y - DESK_Y) * S, ww = w->w * S, hh = w->h * S;
			if (x >= wx && x < wx + ww && y >= wy && y < wy + hh) {
				grab = w;
				grab_resize = x >= wx + ww - 10 && y >= wy + hh - 10;
				wm_focus(w);
				u64 now = osGetTime();   // double tap on the title: maximize
				if (y < wy + 12 && w == last_tap_win && now - last_tap < 350) { wm_toggle_max(w); grab = NULL; }
				last_tap = now; last_tap_win = w;
			}
		}
		last_x = x; last_y = y;
		return;
	}
	if (!grab) return;
	int dx = (int)((x - last_x) / S), dy = (int)((y - last_y) / S);   // whole top-screen pixels; the remainder waits
	if (!dx && !dy) return;
	if (grab_resize) wm_resize(grab, dx, dy); else wm_move(grab, dx, dy);
	last_x += dx * S; last_y += dy * S;
}
