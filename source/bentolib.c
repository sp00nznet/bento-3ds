// The parts of the bento table that make apps: windows (bento.window) and TCP connections (bento.tcp).
// Anything that waits (a key, a connection, data) yields the script's coroutine and is picked up again next frame,
// so the desktop never stops.
#include "bento.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <mbedtls/base64.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/des.h>
#include <mbedtls/entropy.h>
#include <mbedtls/error.h>
#include <mbedtls/net_sockets.h>
#include <mbedtls/sha256.h>
#include <mbedtls/ssl.h>
#include "lauxlib.h"
#include "lua.h"

// ---------------------------------------------------------------- windows
// A window shows lines (wrapped), one of which may be selected, a status line, and optionally an input prompt.
// Keys queue up for the script: "up", "enter", "a", "^c"... and "line" (with its text) when Enter ends a prompt.
#define K_LINE 0x200
#define LW_MAX 2000
typedef struct { char *s; int c; } Line;   // c: its place in the palette, so a new theme reaches it
typedef struct {
	Win *win;
	bool open, alive;    // the window is up / the Lua object exists: freed when both are false
	Line *ln;
	int n, cap, top, sel;
	bool follow;         // keep the newest line in view (chat)
	char status[128];
	int keys[32], kh, kt;
	char *lines[8];      // texts for queued K_LINE events
	int nlines;
	bool prompting;
	char prompt[48], in[256];
	int len, cur;
	bool canvas, dirty, ptr;   // pixels instead of lines (w:canvas); a crosshair at px, py
	C3D_Tex tex;
	int cw, ch, px, py;
} LW;

static void lw_free(LW *w) {
	if (w->canvas) C3D_TexDelete(&w->tex);
	for (int i = 0; i < w->n; i++) free(w->ln[i].s);
	for (int i = 0; i < w->nlines; i++) free(w->lines[i]);
	free(w->ln);
	free(w);
}

static void push_key(LW *w, int k) {
	int nt = (w->kt + 1) % 32;
	if (nt != w->kh) { w->keys[w->kt] = k; w->kt = nt; }   // full: the key is dropped
}

static void lw_key(Win *win, int k) {
	LW *w = win->st;
	if (!w->prompting || k == K_UP || k == K_DOWN) { push_key(w, k); return; }
	switch (k) {
	case K_ENTER:
		if (w->nlines < 8) { w->lines[w->nlines++] = strdup(w->in); push_key(w, K_LINE); }
		w->len = w->cur = 0; w->in[0] = 0;
		break;
	case K_ESC: w->len = w->cur = 0; w->in[0] = 0; push_key(w, K_ESC); break;
	default:
		if (!line_key(w->in, sizeof w->in, &w->cur, k) && k < ' ') push_key(w, k);   // Ctrl+letter still reaches the script
		w->len = strlen(w->in);
	}
}

static const char *u8skip(const char *s, int n) {   // n characters on (UTF-8)
	while (*s && n > 0) { s++; while ((*s & 0xC0) == 0x80) s++; n--; }
	return s;
}
static int rows_of(const char *s, int cols) {
	int n = 0;
	for (; *s; s++) n += (*s & 0xC0) != 0x80;
	return n ? (n + cols - 1) / cols : 1;
}

static void canvas_draw(Win *win, LW *w) {
	int vw = win->w - 2, vh = w->status[0] ? 1 + (wrows(win) - 1) * wch(win) : win->h - 14;   // what fits above the status line
	if (vw > w->cw) vw = w->cw;
	if (vh > w->ch) vh = w->ch;
	if (vw <= 0 || vh <= 0) return;
	if (w->dirty) { C3D_TexFlush(&w->tex); w->dirty = false; }
	Tex3DS_SubTexture sub = { vw, vh, 0.0f, 1.0f, vw / (float)w->tex.width, 1.0f - vh / (float)w->tex.height };
	C2D_Image img = { &w->tex, &sub };
	C2D_DrawImageAt(img, win->x + 1, win->y + 13, 0.5f, NULL, 1.0f, 1.0f);
	if (w->ptr && w->px >= 0 && w->py >= 0 && w->px < vw && w->py < vh) {   // the pointer: a crosshair, dark-edged
		float x = win->x + 1 + w->px, y = win->y + 13 + w->py;
		C2D_DrawRectSolid(x - 5, y - 1, 0.5f, 11, 3, C_EDGE);
		C2D_DrawRectSolid(x - 1, y - 5, 0.5f, 3, 11, C_EDGE);
		C2D_DrawRectSolid(x - 4, y, 0.5f, 9, 1, C_SEL);
		C2D_DrawRectSolid(x, y - 4, 0.5f, 1, 9, C_SEL);
	}
}

static void lw_draw(Win *win) {
	LW *w = win->st;
	int cols = wcols(win), rows = wrows(win);
	int bottom = rows - (w->status[0] ? 1 : 0) - (w->prompting ? 1 : 0);   // rows for the lines
	if (w->status[0]) wtext(win, 0, rows - 1, w->status, C_DIM);
	if (w->canvas) { canvas_draw(win, w); return; }
	if (w->prompting) {
		char in[320];
		snprintf(in, sizeof in, "%s%s", w->prompt, w->in);
		int pl = strlen(w->prompt), off = (int)strlen(in) > cols ? (int)strlen(in) - cols + 1 : 0;   // keep the end in view
		int r = rows - 1 - (w->status[0] ? 1 : 0);
		wtext(win, 0, r, in + off, C_INK);
		if (win == wm_top() && osGetTime() / 500 % 2 == 0)
			C2D_DrawRectSolid(win->x + 3 + (pl + w->cur - off) * wcw(win), win->y + 12 + 2 + r * wch(win) - 1, 0.5f, 1, wch(win), C_ALERT);
	}
	if (w->follow) {   // from the newest line up
		int row = bottom;
		for (int i = w->n - 1; i >= 0 && row > 0; i--) {
			int lr = rows_of(w->ln[i].s, cols);
			for (int r = lr - 1; r >= 0 && row > 0; r--) wtext(win, 0, --row, u8skip(w->ln[i].s, r * cols), pal[w->ln[i].c]);
		}
		return;
	}
	if (w->sel >= 0 && w->sel < w->top) w->top = w->sel;
	if (w->sel >= 0) {   // scroll until the selected line fits
		for (;;) {
			int used = 0;
			for (int i = w->top; i <= w->sel && i < w->n; i++) used += rows_of(w->ln[i].s, cols);
			if (used <= bottom || w->top >= w->sel) break;
			w->top++;
		}
	}
	int row = 0;
	for (int i = w->top; i < w->n && row < bottom; i++) {
		int lr = rows_of(w->ln[i].s, cols);
		for (int r = 0; r < lr && row < bottom; r++, row++) {
			if (i == w->sel) wbar(win, row, C_SEL);
			wtext(win, 0, row, u8skip(w->ln[i].s, r * cols), i == w->sel ? C_ONSEL : pal[w->ln[i].c]);
		}
	}
}

static void lw_close(Win *win) {
	LW *w = win->st;
	w->open = false;
	w->win = NULL;
	if (!w->alive) lw_free(w);
}

static const char *lw_button(Win *win, int i, bool tap) {   // Copy: the selected line, or all of them
	LW *w = win->st;
	if (w->canvas || i < 0 || i > w->prompting) return NULL;
	if (i == 1) { if (tap) lw_key(win, 'v' & 0x1f); return "Paste"; }
	if (!tap) return "Copy";
	int from = w->sel >= 0 ? w->sel : 0, to = w->sel >= 0 ? w->sel + 1 : w->n;
	size_t n = 0;
	for (int k = from; k < to; k++) n += strlen(w->ln[k].s) + 1;
	char *b = malloc(n + 1);
	n = 0;
	for (int k = from; b && k < to; k++) n += sprintf(b + n, "%s\n", w->ln[k].s);
	if (n) clip_set(b, n - 1);
	if (n && w->sel >= 0) notify(win->title, "copied: %.80s", b);
	else notify(win->title, n ? "copied all of it" : "nothing to copy");
	free(b);
	return "Copy";
}

static const App LUAWIN = { lw_draw, lw_key, lw_close, NULL, NULL, lw_button };

#define CHECK_W(L) LW *w = *(LW **)luaL_checkudata(L, 1, "bento.win")

static int color_arg(lua_State *L, int i) {
	static const struct { const char *n; int c; } C[] = { { "ink", PAL_INK }, { "dim", PAL_DIM }, { "title", PAL_ALERT },
		{ "link", PAL_DIR }, { "sel", PAL_SEL }, { "alert", PAL_ALERT } };
	const char *n = luaL_optstring(L, i, "ink");
	for (unsigned k = 0; k < sizeof C / sizeof *C; k++) if (!strcmp(C[k].n, n)) return C[k].c;
	return PAL_INK;
}

static int w_new(lua_State *L) {
	const char *title = luaL_optstring(L, 1, "App");
	int ww = luaL_optinteger(L, 2, 300), hh = luaL_optinteger(L, 3, 180);
	LW *w = calloc(1, sizeof *w);
	w->open = w->alive = true;
	w->sel = -1;
	w->win = wm_open(&LUAWIN, w, title, ww, hh);
	shell_window(L, w->win);
	*(LW **)lua_newuserdatauv(L, sizeof(LW *), 0) = w;
	luaL_setmetatable(L, "bento.win");
	return 1;
}

static int w_gc(lua_State *L) {
	LW *w = *(LW **)luaL_checkudata(L, 1, "bento.win");
	w->alive = false;
	if (!w->open) lw_free(w);
	else { snprintf(w->status, sizeof w->status, "(the program has ended; X closes)"); w->win->cmd[0] = 0; }
	return 0;
}

static int w_add(lua_State *L) {
	CHECK_W(L);
	const char *s = luaL_checkstring(L, 2);
	if (w->n == LW_MAX) { free(w->ln[0].s); memmove(w->ln, w->ln + 1, sizeof(Line) * (LW_MAX - 1)); w->n--; if (w->sel > 0) w->sel--; }
	if (w->n == w->cap) w->ln = realloc(w->ln, sizeof(Line) * (w->cap = w->cap ? w->cap * 2 : 64));
	char *c = strdup(s);
	for (char *p = c; *p; p++) if (*p == '\t' || *p == '\r' || *p == '\n') *p = ' ';
	w->ln[w->n].s = c;
	if (bento_trace) blog("+ %s", c);
	w->ln[w->n++].c = color_arg(L, 3);
	lua_pushinteger(L, w->n);
	return 1;
}

static int w_set(lua_State *L) {
	CHECK_W(L);
	int i = luaL_checkinteger(L, 2) - 1;
	luaL_argcheck(L, i >= 0 && i < w->n, 2, "no such line");
	free(w->ln[i].s);
	w->ln[i].s = strdup(luaL_checkstring(L, 3));
	w->ln[i].c = color_arg(L, 4);
	return 0;
}

static int w_clear(lua_State *L) {
	CHECK_W(L);
	for (int i = 0; i < w->n; i++) free(w->ln[i].s);
	w->n = w->top = 0;
	w->sel = -1;
	return 0;
}

static int w_count(lua_State *L) { CHECK_W(L); lua_pushinteger(L, w->n); return 1; }
static int w_focused(lua_State *L) { CHECK_W(L); lua_pushboolean(L, w->open && w->win == wm_top()); return 1; }
static int w_isopen(lua_State *L) { CHECK_W(L); lua_pushboolean(L, w->open); return 1; }
static int w_follow(lua_State *L) { CHECK_W(L); w->follow = lua_toboolean(L, 2); return 0; }
// w:font('big' | 'small'): the 6x10 font (cells 6x12) for reading, or the usual 5x8
static int w_font(lua_State *L) {
	CHECK_W(L);
	if (w->open) w->win->big = !strcmp(luaL_checkstring(L, 2), "big");
	return 0;
}
static int w_cols(lua_State *L) { CHECK_W(L); lua_pushinteger(L, w->open ? wcols(w->win) : 40); return 1; }
static int w_rows(lua_State *L) { CHECK_W(L); lua_pushinteger(L, w->open ? wrows(w->win) : 10); return 1; }

static int w_select(lua_State *L) {   // w:select(i) highlights line i (0: none); w:select() returns it
	CHECK_W(L);
	if (lua_gettop(L) >= 2) { int i = luaL_checkinteger(L, 2); w->sel = i >= 1 && i <= w->n ? i - 1 : -1; return 0; }
	lua_pushinteger(L, w->sel + 1);
	return 1;
}

static int w_top(lua_State *L) {   // w:top(i) scrolls line i to the top; w:top() returns it
	CHECK_W(L);
	if (lua_gettop(L) >= 2) { int i = luaL_checkinteger(L, 2) - 1; w->top = i < 0 ? 0 : i >= w->n ? (w->n ? w->n - 1 : 0) : i; return 0; }
	lua_pushinteger(L, w->top + 1);
	return 1;
}

static int w_title(lua_State *L) { CHECK_W(L); if (w->open) wm_title(w->win, "%s", luaL_checkstring(L, 2)); return 0; }
static int w_status(lua_State *L) {
	CHECK_W(L);
	snprintf(w->status, sizeof w->status, "%s", luaL_optstring(L, 2, ""));
	if (bento_trace && w->status[0]) blog("= %s", w->status);
	return 0;
}

static int w_prompt(lua_State *L) {   // w:prompt("> ") shows an input line; w:prompt(nil) hides it
	CHECK_W(L);
	w->prompting = !lua_isnoneornil(L, 2);
	if (w->prompting) {
		snprintf(w->prompt, sizeof w->prompt, "%s", luaL_checkstring(L, 2));
		snprintf(w->in, sizeof w->in, "%s", luaL_optstring(L, 3, ""));
		w->len = w->cur = strlen(w->in);
		if (w->open) { wm_focus(w->win); ui_want_keys(); }
	}
	return 0;
}

static int key_name(lua_State *L, LW *w, int k) {
	static const char *N[] = { "up", "down", "left", "right", "enter", "back", "esc", "tab" };
	if (k == K_LINE) {
		lua_pushstring(L, "line");
		lua_pushstring(L, w->lines[0]);
		free(w->lines[0]);
		memmove(w->lines, w->lines + 1, sizeof(char *) * --w->nlines);
		return 2;
	}
	if (k >= K_UP && k <= K_TAB) lua_pushstring(L, N[k - K_UP]);
	else if (k >= 1 && k <= 26) lua_pushfstring(L, "^%c", 'a' + k - 1);
	else { char c[2] = { (char)k, 0 }; lua_pushstring(L, c); }
	return 1;
}

// w:wait([ms]): the next key ("line" brings its text too); nil after ms with none; nil, "closed" once the window is shut
static int wait_k(lua_State *L, int status, lua_KContext ctx) {
	(void)status; (void)ctx;
	LW *w = *(LW **)luaL_checkudata(L, 1, "bento.win");
	if (shell_stopping(L)) return luaL_error(L, "interrupted");
	if (w->kh != w->kt) { int k = w->keys[w->kh]; w->kh = (w->kh + 1) % 32; return key_name(L, w, k); }
	if (!w->open) { lua_pushnil(L); lua_pushstring(L, "closed"); return 2; }
	lua_Integer until = lua_tointeger(L, 2);
	if (until && (lua_Integer)osGetTime() >= until) { lua_pushnil(L); return 1; }
	if (!lua_isyieldable(L)) { svcSleepThread(16000000); return wait_k(L, 0, 0); }
	return lua_yieldk(L, 0, 0, wait_k);
}

static int w_wait(lua_State *L) {
	CHECK_W(L);
	(void)w;
	lua_Integer ms = luaL_optinteger(L, 2, -1);
	lua_settop(L, 1);
	lua_pushinteger(L, ms < 0 ? 0 : (lua_Integer)osGetTime() + (ms ? ms : 1));   // slot 2: the deadline (0 = none)
	return wait_k(L, 0, 0);
}

static int w_close(lua_State *L) { CHECK_W(L); if (w->open) wm_close(w->win); return 0; }

// ---- pixels: w:canvas(width, height) turns the window into an RGB565 picture (lines no longer show);
// w:blit(x, y, w, h, data) writes w*h little-endian RGB565 pixels at x, y (clipped); w:fill(x, y, w, h, rgb565);
// w:pointer(x, y) shows a crosshair, w:pointer() hides it. canvas returns the size it got.
static int pow2(int v, int lo) { int p = lo; while (p < v) p <<= 1; return p; }

static int w_canvas(lua_State *L) {
	CHECK_W(L);
	if (!lua_toboolean(L, 2)) {   // w:canvas(false): back to lines
		if (w->canvas) C3D_TexDelete(&w->tex);
		w->canvas = false;
		return 0;
	}
	int cw = luaL_checkinteger(L, 2), ch = luaL_checkinteger(L, 3);
	if (cw < 8) cw = 8; else if (cw > 512) cw = 512;
	if (ch < 8) ch = 8; else if (ch > 512) ch = 512;
	if (w->canvas) C3D_TexDelete(&w->tex);
	if (!C3D_TexInit(&w->tex, pow2(cw, 64), pow2(ch, 64), GPU_RGB565)) { w->canvas = false; return luaL_error(L, "no memory for a canvas"); }
	C3D_TexSetFilter(&w->tex, GPU_NEAREST, GPU_NEAREST);
	memset(w->tex.data, 0, w->tex.size);
	w->canvas = w->dirty = true;
	w->cw = cw;
	w->ch = ch;
	lua_pushinteger(L, cw);
	lua_pushinteger(L, ch);
	return 2;
}

static int w_blit(lua_State *L) {
	CHECK_W(L);
	int x = luaL_checkinteger(L, 2), y = luaL_checkinteger(L, 3), bw = luaL_checkinteger(L, 4), bh = luaL_checkinteger(L, 5);
	size_t len;
	const u8 *d = (const u8 *)luaL_checklstring(L, 6, &len);
	luaL_argcheck(L, w->canvas, 1, "no canvas");
	luaL_argcheck(L, bw >= 0 && bh >= 0 && len >= (size_t)bw * bh * 2, 6, "too short for w*h pixels");
	u16 *t = (u16 *)w->tex.data;
	int tw = w->tex.width;
	for (int r = 0; r < bh; r++) {
		int ty = y + r;
		if (ty < 0 || ty >= w->ch) continue;
		const u8 *row = d + (size_t)r * bw * 2;
		for (int c = 0; c < bw; c++) {
			int tx = x + c;
			if (tx >= 0 && tx < w->cw) t[tiled(tx, ty, tw)] = row[c * 2] | row[c * 2 + 1] << 8;
		}
	}
	w->dirty = true;
	return 0;
}

static int w_fill(lua_State *L) {
	CHECK_W(L);
	int x = luaL_checkinteger(L, 2), y = luaL_checkinteger(L, 3), bw = luaL_checkinteger(L, 4), bh = luaL_checkinteger(L, 5);
	u16 col = (u16)luaL_checkinteger(L, 6);
	luaL_argcheck(L, w->canvas, 1, "no canvas");
	u16 *t = (u16 *)w->tex.data;
	for (int ty = y < 0 ? 0 : y; ty < y + bh && ty < w->ch; ty++)
		for (int tx = x < 0 ? 0 : x; tx < x + bw && tx < w->cw; tx++) t[tiled(tx, ty, w->tex.width)] = col;
	w->dirty = true;
	return 0;
}

// w:book('left' | 'right' | false): the window becomes a 240x400 page filling the top screen, turned for a console held
// on its side (the top screen on the left or the right), with the D-pad turned to match; false makes it a window again.
static int w_book(lua_State *L) {
	CHECK_W(L);
	const char *m = lua_toboolean(L, 2) ? luaL_checkstring(L, 2) : "";
	luaL_argcheck(L, !*m || !strcmp(m, "left") || !strcmp(m, "right"), 2, "'left', 'right' or false");
	if (w->open) wm_book(w->win, !*m ? 0 : !strcmp(m, "left") ? 1 : 2);
	lua_pushinteger(L, 240);
	lua_pushinteger(L, 400);
	return 2;
}

static int w_pointer(lua_State *L) {
	CHECK_W(L);
	w->ptr = !lua_isnoneornil(L, 2);
	if (w->ptr) { w->px = luaL_checkinteger(L, 2); w->py = luaL_checkinteger(L, 3); }
	return 0;
}

// bento.vncauth(password, challenge): VNC's DES answer to a 16-byte challenge (the password's bits reversed as key)
static int l_base64(lua_State *L) {   // bento.base64(s): s in base64 (GitHub wants a file's content so)
	size_t n, out;
	const char *s = luaL_checklstring(L, 1, &n);
	size_t cap = 4 * ((n + 2) / 3) + 1;
	unsigned char *b = malloc(cap);
	mbedtls_base64_encode(b, cap, &out, (const unsigned char *)s, n);
	lua_pushlstring(L, (char *)b, out);
	free(b);
	return 1;
}

static int l_vncauth(lua_State *L) {
	size_t pl, cl;
	const char *pw = luaL_checklstring(L, 1, &pl);
	const unsigned char *ch = (const unsigned char *)luaL_checklstring(L, 2, &cl);
	luaL_argcheck(L, cl == 16, 2, "the challenge is 16 bytes");
	unsigned char key[8] = { 0 }, out[16];
	for (size_t i = 0; i < 8 && i < pl; i++) {
		unsigned char b = pw[i], r = 0;
		for (int k = 0; k < 8; k++) if (b & (1 << k)) r |= 0x80 >> k;
		key[i] = r;
	}
	mbedtls_des_context des;
	mbedtls_des_init(&des);
	mbedtls_des_setkey_enc(&des, key);
	mbedtls_des_crypt_ecb(&des, ch, out);
	mbedtls_des_crypt_ecb(&des, ch + 8, out + 8);
	mbedtls_des_free(&des);
	lua_pushlstring(L, (const char *)out, 16);
	return 1;
}

static const luaL_Reg WIN_METHODS[] = { { "add", w_add }, { "set", w_set }, { "clear", w_clear }, { "count", w_count },
	{ "isopen", w_isopen }, { "focused", w_focused }, { "follow", w_follow }, { "cols", w_cols }, { "rows", w_rows }, { "select", w_select },
	{ "top", w_top }, { "title", w_title }, { "status", w_status }, { "prompt", w_prompt }, { "wait", w_wait },
	{ "close", w_close }, { "canvas", w_canvas }, { "blit", w_blit }, { "fill", w_fill }, { "pointer", w_pointer }, { "book", w_book }, { "font", w_font },
	{ NULL, NULL } };

// ---------------------------------------------------------------- TCP and TLS
// bento.tcp(host, port) connects (on a thread: name lookup and connect block); c:send(s), c:recv([ms]) and c:close().
// recv returns what has arrived, waiting for something; recv(ms) gives up after ms with ""; nil, "closed" at the end.
// bento.tls(host, port) is the same, encrypted. It does not check the certificate against any authority: the app
// gets c:fingerprint() (SHA-256 of the server's certificate) to remember and compare, trust on first use.
typedef struct {
	int fd;
	char host[128], err[192], fp[65];
	int port;
	volatile bool done;
	Thread t;
	lua_Integer deadline;
	size_t sent;
	bool tls, tls_up;   // wanted / contexts live (to free)
	mbedtls_ssl_context ssl;
	mbedtls_ssl_config conf;
	mbedtls_ctr_drbg_context drbg;
	mbedtls_entropy_context ent;
} Tcp;

static int bio_send(void *ctx, const unsigned char *b, size_t n) {
	int r = send(((Tcp *)ctx)->fd, b, n, 0);
	if (r >= 0) return r;
	return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
}

static int bio_recv(void *ctx, unsigned char *b, size_t n) {
	int r = recv(((Tcp *)ctx)->fd, b, n, 0);
	if (r >= 0) return r;
	return errno == EAGAIN || errno == EWOULDBLOCK ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_RECV_FAILED;
}

static void tls_free(Tcp *c) {
	if (!c->tls_up) return;
	mbedtls_ssl_free(&c->ssl);
	mbedtls_ssl_config_free(&c->conf);
	mbedtls_ctr_drbg_free(&c->drbg);
	mbedtls_entropy_free(&c->ent);
	c->tls_up = false;
}

static bool tls_handshake(Tcp *c) {   // on the connect thread, the socket already non-blocking
	mbedtls_ssl_init(&c->ssl);
	mbedtls_ssl_config_init(&c->conf);
	mbedtls_ctr_drbg_init(&c->drbg);
	mbedtls_entropy_init(&c->ent);
	c->tls_up = true;
	int r = mbedtls_ctr_drbg_seed(&c->drbg, mbedtls_entropy_func, &c->ent, (const unsigned char *)"bento", 5);
	if (!r) r = mbedtls_ssl_config_defaults(&c->conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT);
	if (!r) {
		mbedtls_ssl_conf_authmode(&c->conf, MBEDTLS_SSL_VERIFY_NONE);   // see c:fingerprint()
		mbedtls_ssl_conf_rng(&c->conf, mbedtls_ctr_drbg_random, &c->drbg);
		r = mbedtls_ssl_setup(&c->ssl, &c->conf);
	}
	if (!r) r = mbedtls_ssl_set_hostname(&c->ssl, c->host);
	if (!r) {
		mbedtls_ssl_set_bio(&c->ssl, c, bio_send, bio_recv, NULL);
		u64 until = osGetTime() + 15000;
		while ((r = mbedtls_ssl_handshake(&c->ssl)) == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) {
			if (osGetTime() > until) { snprintf(c->err, sizeof c->err, "%s: TLS handshake timed out", c->host); return false; }
			fd_set fs;
			FD_ZERO(&fs);
			FD_SET(c->fd, &fs);
			struct timeval tv = { 0, 100000 };
			select(c->fd + 1, r == MBEDTLS_ERR_SSL_WANT_READ ? &fs : NULL, r == MBEDTLS_ERR_SSL_WANT_WRITE ? &fs : NULL, NULL, &tv);
		}
	}
	if (r) {
		char e[100];
		mbedtls_strerror(r, e, sizeof e);
		snprintf(c->err, sizeof c->err, "%s: TLS: %s", c->host, e);
		return false;
	}
	const mbedtls_x509_crt *crt = mbedtls_ssl_get_peer_cert(&c->ssl);
	if (crt) {
		unsigned char h[32];
		mbedtls_sha256_ret(crt->raw.p, crt->raw.len, h, 0);
		for (int i = 0; i < 32; i++) sprintf(c->fp + i * 2, "%02x", h[i]);
	}
	return true;
}

static void connect_fn(void *a) {
	Tcp *c = a;
	struct addrinfo hints = { 0 }, *res = NULL;
	hints.ai_family = AF_INET;
	hints.ai_socktype = SOCK_STREAM;
	char port[8];
	snprintf(port, sizeof port, "%d", c->port);
	if (getaddrinfo(c->host, port, &hints, &res) || !res) { snprintf(c->err, sizeof c->err, "can't find %s", c->host); c->done = true; return; }
	int fd = socket(AF_INET, SOCK_STREAM, 0);
	if (fd < 0) { snprintf(c->err, sizeof c->err, "no socket"); freeaddrinfo(res); c->done = true; return; }
	fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);   // connect with an 8 s limit, then stay non-blocking
	int r = connect(fd, res->ai_addr, res->ai_addrlen);
	freeaddrinfo(res);
	if (r < 0 && (errno == EINPROGRESS || errno == EAGAIN || errno == EWOULDBLOCK)) {   // the 3DS says EAGAIN
		fd_set wr;
		FD_ZERO(&wr);
		FD_SET(fd, &wr);
		struct timeval tv = { 8, 0 };
		int soerr = 0;
		socklen_t sl = sizeof soerr;
		if (select(fd + 1, NULL, &wr, NULL, &tv) <= 0) { r = -1; errno = ETIMEDOUT; }
		else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &sl) == 0 && soerr) { r = -1; errno = soerr; }
		else r = 0;
	}
	if (r < 0) { snprintf(c->err, sizeof c->err, "%s:%d: %s", c->host, c->port, strerror(errno)); close(fd); fd = -1; }
	c->fd = fd;
	if (fd >= 0 && c->tls && !tls_handshake(c)) { tls_free(c); close(fd); c->fd = -1; }
	c->done = true;
}

#define CHECK_C(L) Tcp *c = (Tcp *)luaL_checkudata(L, 1, "bento.tcp")

static int tcp_connect_k(lua_State *L, int status, lua_KContext ctx) {
	(void)status; (void)ctx;
	Tcp *c = (Tcp *)luaL_checkudata(L, -1, "bento.tcp");
	if (!c->done && !shell_stopping(L) && lua_isyieldable(L)) return lua_yieldk(L, 0, 0, tcp_connect_k);
	threadJoin(c->t, U64_MAX);   // ponytail: Ctrl+C waits out the connect (8 s at most)
	threadFree(c->t);
	c->t = NULL;
	if (shell_stopping(L)) return luaL_error(L, "interrupted");
	if (c->fd < 0) { luaL_pushfail(L); lua_pushstring(L, c->err); return 2; }
	return 1;   // the userdata, on top
}

static int tcp_open(lua_State *L, bool tls) {
	const char *host = luaL_checkstring(L, 1);
	int port = luaL_checkinteger(L, 2);
	Tcp *c = lua_newuserdatauv(L, sizeof(Tcp), 0);
	memset(c, 0, sizeof *c);
	c->fd = -1;
	snprintf(c->host, sizeof c->host, "%s", host);
	c->port = port;
	c->tls = tls;
	luaL_setmetatable(L, "bento.tcp");
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	c->t = threadCreate(connect_fn, c, 64 * 1024, prio + 1, -2, false);   // a TLS handshake wants the stack
	if (!c->t) { luaL_pushfail(L); lua_pushstring(L, "can't start a thread"); return 2; }
	return tcp_connect_k(L, 0, 0);
}

static int tcp_new(lua_State *L) { return tcp_open(L, false); }
static int tls_new(lua_State *L) { return tcp_open(L, true); }
static int tcp_fingerprint(lua_State *L) { CHECK_C(L); if (c->fp[0]) lua_pushstring(L, c->fp); else lua_pushnil(L); return 1; }

static int recv_k(lua_State *L, int status, lua_KContext ctx) {
	(void)status; (void)ctx;
	CHECK_C(L);
	if (shell_stopping(L)) return luaL_error(L, "interrupted");
	if (c->fd < 0) { lua_pushnil(L); lua_pushstring(L, "closed"); return 2; }
	static char buf[16384];   // ponytail: shared; recv_k copies it out before anything else can run
	int n = c->tls_up ? mbedtls_ssl_read(&c->ssl, (unsigned char *)buf, sizeof buf) : recv(c->fd, buf, sizeof buf, 0);
	if (n > 0) { lua_pushlstring(L, buf, n); return 1; }
	bool again = c->tls_up ? n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE : n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK);
	if (!again) { tls_free(c); close(c->fd); c->fd = -1; lua_pushnil(L); lua_pushstring(L, "closed"); return 2; }
	if (c->deadline && (lua_Integer)osGetTime() >= c->deadline) { lua_pushliteral(L, ""); return 1; }
	if (!lua_isyieldable(L)) { svcSleepThread(16000000); return recv_k(L, 0, 0); }
	return lua_yieldk(L, 0, 0, recv_k);
}

static int tcp_recv(lua_State *L) {
	CHECK_C(L);
	lua_Integer ms = luaL_optinteger(L, 2, -1);
	c->deadline = ms < 0 ? 0 : (lua_Integer)osGetTime() + (ms ? ms : 1);
	lua_settop(L, 1);
	return recv_k(L, 0, 0);
}

static int send_k(lua_State *L, int status, lua_KContext ctx) {
	(void)status; (void)ctx;
	CHECK_C(L);
	size_t len;
	const char *s = luaL_checklstring(L, 2, &len);
	while (c->fd >= 0 && c->sent < len) {
		if (shell_stopping(L)) return luaL_error(L, "interrupted");
		int n = c->tls_up ? mbedtls_ssl_write(&c->ssl, (const unsigned char *)s + c->sent, len - c->sent) : send(c->fd, s + c->sent, len - c->sent, 0);
		if (n > 0) { c->sent += n; continue; }
		if (c->tls_up ? n == MBEDTLS_ERR_SSL_WANT_READ || n == MBEDTLS_ERR_SSL_WANT_WRITE : n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			if (!lua_isyieldable(L)) { svcSleepThread(16000000); continue; }
			return lua_yieldk(L, 0, 0, send_k);
		}
		tls_free(c);
		close(c->fd);
		c->fd = -1;
	}
	if (c->fd < 0) { luaL_pushfail(L); lua_pushstring(L, "closed"); return 2; }
	lua_pushboolean(L, 1);
	return 1;
}

static int tcp_send(lua_State *L) { CHECK_C(L); luaL_checkstring(L, 2); lua_settop(L, 2); c->sent = 0; return send_k(L, 0, 0); }

static int tcp_close(lua_State *L) {
	CHECK_C(L);
	if (c->t) { threadJoin(c->t, U64_MAX); threadFree(c->t); c->t = NULL; }   // a connect still running
	if (c->tls_up && c->fd >= 0) mbedtls_ssl_close_notify(&c->ssl);   // best effort; non-blocking
	tls_free(c);
	if (c->fd >= 0) close(c->fd);
	c->fd = -1;
	return 0;
}

static const luaL_Reg TCP_METHODS[] = { { "send", tcp_send }, { "recv", tcp_recv }, { "close", tcp_close },
	{ "fingerprint", tcp_fingerprint }, { NULL, NULL } };

static void methods(lua_State *L, const char *name, const luaL_Reg *m, lua_CFunction gc) {
	luaL_newmetatable(L, name);
	lua_newtable(L);
	luaL_setfuncs(L, m, 0);
	lua_setfield(L, -2, "__index");
	lua_pushcfunction(L, gc);
	lua_setfield(L, -2, "__gc");
	lua_pop(L, 1);
}

void bentolib_open(lua_State *L) {   // with the bento table on top of the stack
	methods(L, "bento.win", WIN_METHODS, w_gc);
	methods(L, "bento.tcp", TCP_METHODS, tcp_close);
	lua_pushcfunction(L, w_new);
	lua_setfield(L, -2, "window");
	lua_pushcfunction(L, tcp_new);
	lua_setfield(L, -2, "tcp");
	lua_pushcfunction(L, tls_new);
	lua_setfield(L, -2, "tls");
	lua_pushcfunction(L, l_vncauth);
	lua_setfield(L, -2, "vncauth");
	lua_pushcfunction(L, l_base64);
	lua_setfield(L, -2, "base64");
	music_open(L);
	media_open(L);
	net_open_lua(L);
	luaL_getmetatable(L, "bento.win");   // so the prelude can add Lua methods (w:input)
	lua_getfield(L, -1, "__index");
	lua_setfield(L, -3, "_win");
	lua_pop(L, 1);
}
