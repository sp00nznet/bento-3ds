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
#include "lauxlib.h"
#include "lua.h"

// ---------------------------------------------------------------- windows
// A window shows lines (wrapped), one of which may be selected, a status line, and optionally an input prompt.
// Keys queue up for the script: "up", "enter", "a", "^c"... and "line" (with its text) when Enter ends a prompt.
#define K_LINE 0x200
#define LW_MAX 2000
typedef struct { char *s; u32 c; } Line;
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
} LW;

static void lw_free(LW *w) {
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
	case K_BACK: if (w->cur) { memmove(w->in + w->cur - 1, w->in + w->cur, w->len - w->cur + 1); w->cur--; w->len--; } break;
	case K_LEFT: if (w->cur) w->cur--; break;
	case K_RIGHT: if (w->cur < w->len) w->cur++; break;
	default:
		if (k == K_TAB) k = ' ';
		if (k >= ' ' && k < 0x7f && w->len < (int)sizeof w->in - 1) {
			memmove(w->in + w->cur + 1, w->in + w->cur, w->len - w->cur + 1);
			w->in[w->cur++] = k;
			w->len++;
		} else if (k < ' ') push_key(w, k);   // Ctrl+letter still reaches the script
	}
}

static int rows_of(const char *s, int cols) { int n = strlen(s); return n ? (n + cols - 1) / cols : 1; }

static void lw_draw(Win *win) {
	LW *w = win->st;
	int cols = wcols(win), rows = wrows(win);
	int bottom = rows - (w->status[0] ? 1 : 0) - (w->prompting ? 1 : 0);   // rows for the lines
	if (w->status[0]) wtext(win, 0, rows - 1, w->status, C_DIM);
	if (w->prompting) {
		char in[320];
		snprintf(in, sizeof in, "%s%s", w->prompt, w->in);
		int pl = strlen(w->prompt), off = (int)strlen(in) > cols ? (int)strlen(in) - cols + 1 : 0;   // keep the end in view
		int r = rows - 1 - (w->status[0] ? 1 : 0);
		wtext(win, 0, r, in + off, C_INK);
		if (win == wm_top() && osGetTime() / 500 % 2 == 0)
			C2D_DrawRectSolid(win->x + 3 + (pl + w->cur - off) * 5, win->y + 12 + 2 + r * 10 - 1, 0.5f, 1, 10, C_TITLE);
	}
	if (w->follow) {   // from the newest line up
		int row = bottom;
		for (int i = w->n - 1; i >= 0 && row > 0; i--) {
			int lr = rows_of(w->ln[i].s, cols);
			for (int r = lr - 1; r >= 0 && row > 0; r--) wtext(win, 0, --row, w->ln[i].s + r * cols, w->ln[i].c);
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
			wtext(win, 0, row, w->ln[i].s + r * cols, i == w->sel ? C_INK : w->ln[i].c);
		}
	}
}

static void lw_close(Win *win) {
	LW *w = win->st;
	w->open = false;
	w->win = NULL;
	if (!w->alive) lw_free(w);
}

static const App LUAWIN = { lw_draw, lw_key, lw_close, NULL, NULL };

#define CHECK_W(L) LW *w = *(LW **)luaL_checkudata(L, 1, "bento.win")

static u32 color_arg(lua_State *L, int i) {
	const struct { const char *n; u32 c; } C[] = { { "ink", C_INK }, { "dim", C_DIM }, { "title", C_TITLE },
		{ "link", C_DIR }, { "sel", C_SEL }, { "alert", C_TITLE } };
	const char *n = luaL_optstring(L, i, "ink");
	for (unsigned k = 0; k < sizeof C / sizeof *C; k++) if (!strcmp(C[k].n, n)) return C[k].c;
	return C_INK;
}

static int w_new(lua_State *L) {
	const char *title = luaL_optstring(L, 1, "App");
	int ww = luaL_optinteger(L, 2, 300), hh = luaL_optinteger(L, 3, 180);
	LW *w = calloc(1, sizeof *w);
	w->open = w->alive = true;
	w->sel = -1;
	w->win = wm_open(&LUAWIN, w, title, ww, hh);
	*(LW **)lua_newuserdatauv(L, sizeof(LW *), 0) = w;
	luaL_setmetatable(L, "bento.win");
	return 1;
}

static int w_gc(lua_State *L) {
	LW *w = *(LW **)luaL_checkudata(L, 1, "bento.win");
	w->alive = false;
	if (!w->open) lw_free(w);
	else snprintf(w->status, sizeof w->status, "(the program has ended; X closes)");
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
static int w_isopen(lua_State *L) { CHECK_W(L); lua_pushboolean(L, w->open); return 1; }
static int w_follow(lua_State *L) { CHECK_W(L); w->follow = lua_toboolean(L, 2); return 0; }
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
static int w_status(lua_State *L) { CHECK_W(L); snprintf(w->status, sizeof w->status, "%s", luaL_optstring(L, 2, "")); return 0; }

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

static const luaL_Reg WIN_METHODS[] = { { "add", w_add }, { "set", w_set }, { "clear", w_clear }, { "count", w_count },
	{ "isopen", w_isopen }, { "follow", w_follow }, { "cols", w_cols }, { "rows", w_rows }, { "select", w_select },
	{ "top", w_top }, { "title", w_title }, { "status", w_status }, { "prompt", w_prompt }, { "wait", w_wait },
	{ "close", w_close }, { NULL, NULL } };

// ---------------------------------------------------------------- TCP
// bento.tcp(host, port) connects (on a thread: name lookup and connect block); c:send(s), c:recv([ms]) and c:close().
// recv returns what has arrived, waiting for something; recv(ms) gives up after ms with ""; nil, "closed" at the end.
typedef struct {
	int fd;
	char host[128], err[192];
	int port;
	volatile bool done;
	Thread t;
	lua_Integer deadline;
	size_t sent;
} Tcp;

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

static int tcp_new(lua_State *L) {
	const char *host = luaL_checkstring(L, 1);
	int port = luaL_checkinteger(L, 2);
	Tcp *c = lua_newuserdatauv(L, sizeof(Tcp), 0);
	memset(c, 0, sizeof *c);
	c->fd = -1;
	snprintf(c->host, sizeof c->host, "%s", host);
	c->port = port;
	luaL_setmetatable(L, "bento.tcp");
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	c->t = threadCreate(connect_fn, c, 32 * 1024, prio + 1, -2, false);
	if (!c->t) { luaL_pushfail(L); lua_pushstring(L, "can't start a thread"); return 2; }
	return tcp_connect_k(L, 0, 0);
}

static int recv_k(lua_State *L, int status, lua_KContext ctx) {
	(void)status; (void)ctx;
	CHECK_C(L);
	if (shell_stopping(L)) return luaL_error(L, "interrupted");
	if (c->fd < 0) { lua_pushnil(L); lua_pushstring(L, "closed"); return 2; }
	char buf[4096];
	int n = recv(c->fd, buf, sizeof buf, 0);
	if (n > 0) { lua_pushlstring(L, buf, n); return 1; }
	if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK)) { close(c->fd); c->fd = -1; lua_pushnil(L); lua_pushstring(L, "closed"); return 2; }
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
		int n = send(c->fd, s + c->sent, len - c->sent, 0);
		if (n > 0) { c->sent += n; continue; }
		if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			if (!lua_isyieldable(L)) { svcSleepThread(16000000); continue; }
			return lua_yieldk(L, 0, 0, send_k);
		}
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
	if (c->fd >= 0) close(c->fd);
	c->fd = -1;
	return 0;
}

static const luaL_Reg TCP_METHODS[] = { { "send", tcp_send }, { "recv", tcp_recv }, { "close", tcp_close }, { NULL, NULL } };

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
	luaL_getmetatable(L, "bento.win");   // so the prelude can add Lua methods (w:input)
	lua_getfield(L, -1, "__index");
	lua_setfield(L, -3, "_win");
	lua_pop(L, 1);
}
