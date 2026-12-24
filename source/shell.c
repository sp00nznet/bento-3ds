// Shell: a Lua 5.4 prompt in a window, one lua_State per shell. "ls 3ds" style lines call the file commands
// (defined in data/prelude.lua); anything else is Lua ("2+2" prints 4). Each line runs as a coroutine that yields
// every few ms (a count hook), so a long or endless script never freezes the desktop; Ctrl+C stops it.
#include "bento.h"
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
#include "prelude_lua.h"   // data/prelude.lua: the built-in commands

#define OUT_MAX 300
typedef struct {
	lua_State *L, *co;      // co: the running line, anchored at registry ref co_ref
	int co_ref;
	Win *win;
	char *out[OUT_MAX];
	int nout, scroll;       // scroll: rows back from the newest
	char line[256];
	int len, cur;
	char *hist[32];
	int nhist, hpos;
	char cwd[256];          // each shell its own folder; the process's is set around each run
	u64 wake;               // bento.sleep
	u64 t0;                 // when the line started, for the log
	bool stop;
	char app[380];          // the package this line runs, as the Lua that runs it (for the session)
	bool shown;             // it has opened its window: the first one is the one the session keeps
	Place at;               // where the session had that one (at.z: it's from a session)
	char what[34];          // the running line's package or first word, for Tasks
	int said;               // where the last line's output starts in out, for Copy
	u64 ending;             // it was told to stop: when to stop waiting for that
	bool quiet;             // ... by Tasks: its windows go with it, and what it says about it needs no new one
} Sh;

#define SH(L) (*(Sh **)lua_getextraspace(L))
bool shell_stopping(lua_State *L) { return SH(L)->stop; }
void shell_window(lua_State *L, Win *w) {
	Sh *s = SH(L);
	w->owner = s;
	if (!s->app[0] || s->shown) return;
	s->shown = true;
	wm_cmd(w, "app %s", s->app);
	if (s->at.z) wm_place(w, &s->at);
}
static u64 slice_end;
static bool told;   // the interrupt was raised in this slice
int shells_busy;

static void put_line(Sh *s, const char *p, int n) {
	if (s->nout == OUT_MAX) { free(s->out[0]); memmove(s->out, s->out + 1, sizeof(char *) * (OUT_MAX - 1)); s->nout--; if (s->said) s->said--; }
	char *l = malloc(n + 1);
	int o = 0;
	for (int i = 0; i < n; i++) if (p[i] != '\r') l[o++] = p[i] == '\t' ? ' ' : p[i];
	l[o] = 0;
	s->out[s->nout++] = l;
	if (bento_trace) blog("| %s", l);
}

static void sh_print(Sh *s, const char *text) {
	for (;;) {
		const char *nl = strchr(text, '\n');
		put_line(s, text, nl ? nl - text : (int)strlen(text));
		if (!nl) break;
		text = nl + 1;
	}
	s->scroll = 0;
}

// ---- the bento table: what Lua can't do on its own here
static int l_print(lua_State *L) {
	int n = lua_gettop(L);
	luaL_Buffer b;
	luaL_buffinit(L, &b);
	for (int i = 1; i <= n; i++) {
		if (i > 1) luaL_addchar(&b, '\t');
		luaL_tolstring(L, i, NULL);
		luaL_addvalue(&b);
	}
	luaL_pushresult(&b);
	sh_print(SH(L), lua_tostring(L, -1));
	return 0;
}

static int fail(lua_State *L, const char *what) { luaL_pushfail(L); lua_pushfstring(L, "%s: %s", what, strerror(errno)); return 2; }

static int l_dir(lua_State *L) {
	const char *p = luaL_checkstring(L, 1);
	DIR *d = opendir(p);
	if (!d) return fail(L, p);
	lua_newtable(L);
	int i = 1;
	struct dirent *de;
	while ((de = readdir(d))) {
		if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
		lua_pushfstring(L, de->d_type == DT_DIR ? "%s/" : "%s", de->d_name);
		lua_rawseti(L, -2, i++);
	}
	closedir(d);
	return 1;
}

static int l_cwd(lua_State *L) { char b[256]; lua_pushstring(L, getcwd(b, sizeof b) ? b : "sdmc:/"); return 1; }
static int l_chdir(lua_State *L) { const char *p = luaL_checkstring(L, 1); if (chdir(p)) return fail(L, p); lua_pushboolean(L, 1); return 1; }
static int l_mkdir(lua_State *L) { const char *p = luaL_checkstring(L, 1); if (mkdir(p, 0777)) return fail(L, p); lua_pushboolean(L, 1); return 1; }
static int l_rmdir(lua_State *L) { const char *p = luaL_checkstring(L, 1); if (rmdir(p)) return fail(L, p); lua_pushboolean(L, 1); return 1; }
static int l_isdir(lua_State *L) { struct stat st; lua_pushboolean(L, !stat(luaL_checkstring(L, 1), &st) && S_ISDIR(st.st_mode)); return 1; }
static int l_edit(lua_State *L) { editor_open(luaL_checkstring(L, 1)); return 0; }
static int l_view(lua_State *L) { viewer_open(luaL_checkstring(L, 1)); return 0; }
static int l_files(lua_State *L) { files_open(luaL_checkstring(L, 1)); return 0; }
static int l_open(lua_State *L) {
	char why[96];
	if (!file_open(luaL_checkstring(L, 1), why, sizeof why)) { lua_pushstring(L, why); return lua_error(L); }
	return 0;
}
static int l_keep(lua_State *L) {   // bento.keep, in prelude.lua
	Sh *s = SH(L);
	if (s->app[0] && snprintf(s->app, sizeof s->app, "%s", luaL_checkstring(L, 1)) >= (int)sizeof s->app) s->app[0] = 0;
	return 0;
}
static int l_self(lua_State *L) { lua_pushstring(L, self_path); return 1; }
static int l_rescan(lua_State *L) { (void)L; menu_rescan(); return 0; }
static int l_cols(lua_State *L) { lua_pushinteger(L, SH(L)->win ? wcols(SH(L)->win) : 56); return 1; }
static void clear(Sh *s) { while (s->nout) free(s->out[--s->nout]); s->said = s->scroll = 0; }
static int l_clear(lua_State *L) { clear(SH(L)); return 0; }
static int l_clip(lua_State *L) {   // bento.clip([text]): the clipboard, set first when given
	size_t n;
	const char *s = luaL_optlstring(L, 1, NULL, &n);
	if (s) clip_set(s, n);
	lua_pushstring(L, clip_get());
	return 1;
}
static int l_notify(lua_State *L) { notify(luaL_checkstring(L, 1), "%s", luaL_checkstring(L, 2)); return 0; }   // bento.notify, in prelude.lua
static int l_launch(lua_State *L) {
	char err[96];
	if (!ui_launch(luaL_checkstring(L, 1), lua_toboolean(L, 2), err, sizeof err)) { lua_pushstring(L, err); return lua_error(L); }   // no position: it's for people
	return 0;
}
static int l_start(lua_State *L) {
	if (!shell_start(luaL_checkstring(L, 1))) return luaL_error(L, "too many things running");
	return 0;
}
static int l_sleep(lua_State *L) { SH(L)->wake = osGetTime() + luaL_checkinteger(L, 1); return lua_yield(L, 0); }

// bento.get(url): the file at an http:// or nfs:// address, as a string (nil, error on failure). The transfer runs
// on its own thread while the script yields, so the desktop keeps drawing.
typedef struct {
	char url[512], err[128];
	char *buf;
	u32 len;
	volatile bool done;
	Thread t;
	char *method, *body, **hdr;   // bento.http
	size_t blen;
	int nh;
	long status;
} Job;

static void job_fn(void *a) {
	Job *j = a;
	u64 t0 = osGetTime();
	if (j->method) j->buf = net_request(j->method, j->url, j->hdr, j->nh, j->body, j->blen, &j->status, &j->len, j->err, sizeof j->err);
	else j->buf = net_get(j->url, &j->len, j->err, sizeof j->err);
	blog("get %.*s: %s in %llu ms", (int)strcspn(j->url, "?"), j->url, j->buf ? "ok" : j->err, osGetTime() - t0);   // no query: tokens
	j->done = true;
}

static int get_k(lua_State *L, int status, lua_KContext ctx) {
	(void)status;
	Job *j = (Job *)ctx;
	if (!j->done && !SH(L)->stop && lua_isyieldable(L)) return lua_yieldk(L, 0, ctx, get_k);
	// ponytail: Ctrl+C waits for the transfer to give up (NFS times out at 5 s); a cancel flag if that's too slow
	threadJoin(j->t, U64_MAX);
	threadFree(j->t);
	int n = 1;
	if (j->buf && j->method) { lua_pushinteger(L, j->status); lua_pushlstring(L, j->buf, j->len); n = 2; }
	else if (j->buf) lua_pushlstring(L, j->buf, j->len);
	else { luaL_pushfail(L); lua_pushstring(L, j->err); n = 2; }
	free(j->buf);
	for (int i = 0; i < j->nh; i++) free(j->hdr[i]);
	free(j->hdr);
	free(j->method);
	free(j->body);
	free(j);
	if (SH(L)->stop) return luaL_error(L, "interrupted");
	return n;
}

static int start_job(lua_State *L, Job *j) {
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	j->t = threadCreate(job_fn, j, 64 * 1024, prio + 1, -2, false);   // below the desktop: it runs while we wait for vblank
	if (!j->t) { free(j); luaL_pushfail(L); lua_pushstring(L, "can't start a thread"); return 2; }
	return get_k(L, LUA_OK, (lua_KContext)j);
}

static int l_get(lua_State *L) {
	Job *j = calloc(1, sizeof *j);
	snprintf(j->url, sizeof j->url, "%s", luaL_checkstring(L, 1));
	return start_job(L, j);
}

// bento.http(method, url[, {header = value}[, body]]): status, body (any status; nil, error when there's no answer)
static int l_http(lua_State *L) {
	const char *method = luaL_checkstring(L, 1), *url = luaL_checkstring(L, 2);
	size_t blen = 0;
	const char *body = luaL_optlstring(L, 4, NULL, &blen);
	Job *j = calloc(1, sizeof *j);
	snprintf(j->url, sizeof j->url, "%s", url);
	j->method = strdup(method);
	if (body) { j->body = malloc(blen + 1); memcpy(j->body, body, blen); j->blen = blen; }
	if (lua_istable(L, 3)) {
		lua_pushnil(L);
		while (lua_next(L, 3)) {
			j->hdr = realloc(j->hdr, sizeof(char *) * (j->nh + 1));
			const char *k = luaL_checkstring(L, -2), *v = luaL_checkstring(L, -1);
			j->hdr[j->nh] = malloc(strlen(k) + strlen(v) + 3);
			sprintf(j->hdr[j->nh++], "%s: %s", k, v);
			lua_pop(L, 1);
		}
	}
	return start_job(L, j);
}

static const luaL_Reg BENTO_LIB[] = { { "get", l_get }, { "http", l_http }, { "dir", l_dir }, { "cwd", l_cwd }, { "chdir", l_chdir }, { "mkdir", l_mkdir },
	{ "rmdir", l_rmdir }, { "isdir", l_isdir }, { "edit", l_edit }, { "view", l_view }, { "files", l_files },
	{ "open", l_open }, { "self", l_self }, { "_keep", l_keep }, { "rescan", l_rescan }, { "cols", l_cols }, { "launch", l_launch }, { "start", l_start }, { "clear", l_clear }, { "clip", l_clip }, { "_notify", l_notify }, { "sleep", l_sleep }, { NULL, NULL } };

static const char *CMDS[] = { "ls", "cd", "pwd", "cat", "cp", "mv", "rm", "mkdir", "rmdir", "edit", "view", "files", "open",
	"run", "clear", "help", "pkg", "launch", "start", "boot", NULL };

// "cp a.txt b" -> cp("a.txt","b"), when the first word is a command and the line doesn't look like Lua
static bool as_command(const char *line, luaL_Buffer *b) {
	char word[33];
	int n = 0;
	while (line[n] && line[n] != ' ' && n < 32) { word[n] = line[n]; n++; }
	word[n] = 0;
	if (strpbrk(line, "(=\"'{")) return false;
	bool known = false, app = false;
	for (int i = 0; CMDS[i]; i++) if (!strcmp(CMDS[i], word)) known = true;
	if (!known && word[0] && strspn(word, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == strlen(word)) {
		char p[96];   // an installed package: bento.app("todo", ...)
		struct stat st;
		snprintf(p, sizeof p, BENTO_DIR "/apps/%s/main.lua", word);
		app = known = !stat(p, &st);
	}
	if (!known) return false;
	if (app) { luaL_addstring(b, "bento.app([["); luaL_addstring(b, word); luaL_addstring(b, "]]"); }
	else { luaL_addstring(b, word); luaL_addchar(b, '('); }
	const char *p = line + n;
	for (bool first = !app;;) {
		while (*p == ' ') p++;
		if (!*p) break;
		if (!first) luaL_addchar(b, ',');
		first = false;
		luaL_addchar(b, '[');   // a long string: anything but "]]" goes through untouched
		luaL_addchar(b, '[');
		while (*p && *p != ' ') luaL_addchar(b, *p++);
		luaL_addstring(b, "]]");
	}
	luaL_addchar(b, ')');
	return true;
}

static void hook(lua_State *L, lua_Debug *ar) {
	(void)ar;
	bool over = osGetTime() >= slice_end && lua_isyieldable(L);
	if (SH(L)->stop && !(over && told)) { told = true; luaL_error(L, "interrupted"); }
	if (over) lua_yield(L, 0);   // also when the script caught the interrupt and went on: it mustn't hold up the desktop
}

static void let_go(Sh *s) {   // its windows stay up without it, unless Tasks stopped it
	for (int i = nwins - 1; i >= 0; i--) {
		if (wins[i]->owner != s) continue;
		wins[i]->owner = NULL;
		if (s->quiet) wm_close(wins[i]);
	}
}

static void finish(Sh *s) {
	let_go(s);
	s->ending = 0;
	if (s->win) s->quiet = false;
	blog("ran in %llu ms", osGetTime() - s->t0);
	shells_busy--;
	luaL_unref(s->L, LUA_REGISTRYINDEX, s->co_ref);
	s->co = NULL;
	s->stop = false;
	s->app[0] = 0;
	s->shown = false;
	lua_gc(s->L, LUA_GCCOLLECT);
}

static void run_line(Sh *s, const char *line) {
	lua_State *L = s->L;
	luaL_Buffer b;
	luaL_buffinit(L, &b);
	bool cmd = as_command(line, &b);
	luaL_pushresult(&b);
	if (!cmd && line[strspn(line, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")] == 0) {
		bool nil = lua_getglobal(L, line) == LUA_TNIL;   // one bare word that is nothing: say so, not "nil"
		lua_settop(L, 0);
		if (nil) {
			char m[96];
			snprintf(m, sizeof m, "%.40s: no such command (help lists them, pkg finds more)", line);
			sh_print(s, m);
			return;
		}
		luaL_buffinit(L, &b);   // the stack was cleared: start the (empty) buffer again
		luaL_pushresult(&b);
	}
	const char *code = cmd ? lua_tostring(L, -1) : line;
	const char *what = !strncmp(code, "bento.app(", 10) ? code + 10 + strspn(code + 10, "[\"") : line;
	snprintf(s->what, sizeof s->what, "%.*s", (int)strcspn(what, what == line ? " (=" : "]\""), what);
	if (what != line && snprintf(s->app, sizeof s->app, "%s", code) >= (int)sizeof s->app) s->app[0] = 0;   // cut short: not kept
	char *ret = malloc(strlen(line) + 8);
	sprintf(ret, "return %s", line);
	int st = cmd ? luaL_loadbuffer(L, code, strlen(code), "=shell")
		: luaL_loadbuffer(L, ret, strlen(ret), "=shell") == LUA_OK ? LUA_OK
		: (lua_pop(L, 1), luaL_loadbuffer(L, line, strlen(line), "=shell"));
	free(ret);
	if (st != LUA_OK) { sh_print(s, lua_tostring(L, -1)); lua_settop(L, 0); s->app[0] = 0; return; }
	s->co = lua_newthread(L);
	lua_pushvalue(L, -2);
	lua_xmove(L, s->co, 1);
	s->co_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_settop(L, 0);
	lua_sethook(s->co, hook, LUA_MASKCOUNT, 1000);
	shells_busy++;
	s->wake = 0;
	s->t0 = osGetTime();
	blog("run %.*s", (int)strcspn(line, " ,"), line);   // not what follows: it can be a password or a token
}

static bool sh_step(Sh *s) {   // runs a slice of the line; true when it has finished
	if (!s->co) return true;
	u64 now = osGetTime();
	if (s->ending && now >= s->ending) {
		if (s->stop) { blog("stop: dropped %s", s->what); sh_print(s, "stopped: it ignored the interrupt"); finish(s); return true; }
		s->stop = true;
		s->ending = now + 3000;
	}
	if (s->stop && now < s->wake) { sh_print(s, "interrupted"); finish(s); return true; }   // asleep: no hook will run
	if (now < s->wake) return false;
	told = false;
	static char here[sizeof s->cwd];
	if (strcmp(here, s->cwd)) chdir(s->cwd);   // only for another shell's folder: it asks the card, for longer than a slice
	slice_end = osGetTime() + 8;   // ponytail: 8 ms a frame for each running shell; a busy script makes the desktop ~half speed
	int nres = 0, st = lua_resume(s->co, s->L, 0, &nres);
	getcwd(s->cwd, sizeof s->cwd);
	strcpy(here, s->cwd);
	if (s->win) wm_cmd(s->win, "shell %s", s->cwd);
	u64 dt = osGetTime() - now;
	if (dt > 250 && st == LUA_YIELD) {   // one slice that ran long: a C call that blocked. Where the script is now
		lua_Debug ar;
		for (int lv = 0; lua_getstack(s->co, lv, &ar); lv++)
			if (lua_getinfo(s->co, "Sl", &ar) && ar.currentline > 0) { blog("slow: %llu ms, at %s:%d", dt, ar.short_src, ar.currentline); break; }
	}
	if (st == LUA_YIELD) { lua_pop(s->co, nres); return false; }
	if (st == LUA_OK && nres) {
		luaL_Buffer b;
		luaL_buffinit(s->co, &b);
		for (int i = 1; i <= nres; i++) {
			if (i > 1) luaL_addchar(&b, '\t');
			luaL_tolstring(s->co, i, NULL);
			luaL_addvalue(&b);
		}
		luaL_pushresult(&b);
		sh_print(s, lua_tostring(s->co, -1));
	} else if (st != LUA_OK) {
		sh_print(s, lua_isstring(s->co, -1) ? lua_tostring(s->co, -1) : "error");
	}
	finish(s);
	return true;
}

static void sh_tick(Win *w) { sh_step(w->st); }

static void prompt(Sh *s, char *o, size_t n) {
	size_t l = strlen(s->cwd);
	snprintf(o, n, "%s> ", l > 24 ? s->cwd + l - 24 : s->cwd);
}

static void sh_key(Win *w, int k) {
	Sh *s = w->st;
	if (k == 3) {   // Ctrl+C
		if (s->co && !s->stop) { s->stop = true; s->ending = osGetTime() + 3000; }
		else { s->len = s->cur = 0; s->line[0] = 0; sh_print(s, "^C"); }
		return;
	}
	int page = wrows(w) / 2;
	if (k == ('u' & 0x1f)) { s->scroll += page; return; }
	if (k == ('d' & 0x1f)) { s->scroll = s->scroll > page ? s->scroll - page : 0; return; }
	if (s->co) return;   // busy: typing waits
	switch (k) {
	case K_ENTER: {
		char p[300];
		prompt(s, p, sizeof p);
		strncat(p, s->line, sizeof p - strlen(p) - 1);
		sh_print(s, p);
		s->said = s->nout;
		if (s->len) {
			if (s->nhist == 32) { free(s->hist[0]); memmove(s->hist, s->hist + 1, sizeof(char *) * 31); s->nhist--; }
			s->hist[s->nhist++] = strdup(s->line);
			run_line(s, s->line);
		}
		s->hpos = s->nhist;
		s->len = s->cur = 0;
		s->line[0] = 0;
		break;
	}
	case K_ESC: s->len = s->cur = 0; s->line[0] = 0; break;
	case K_UP: case K_DOWN:
		s->hpos += k == K_UP ? -1 : 1;
		if (s->hpos < 0) s->hpos = 0;
		if (s->hpos >= s->nhist) { s->hpos = s->nhist; s->line[0] = 0; }
		else snprintf(s->line, sizeof s->line, "%s", s->hist[s->hpos]);
		s->len = s->cur = strlen(s->line);
		break;
	default:
		line_key(s->line, sizeof s->line, &s->cur, k);
		s->len = strlen(s->line);
	}
}

static void sh_draw(Win *w) {
	Sh *s = w->st;
	int rows = wrows(w), cols = wcols(w);
	// the input line, wrapped, at the bottom
	char in[300];
	if (s->co) snprintf(in, sizeof in, "running...  Ctrl+C stops");
	else { prompt(s, in, sizeof in); strncat(in, s->line, sizeof in - strlen(in) - 1); }
	int cur = s->co ? -1 : (int)(strlen(in) - s->len + s->cur);
	int in_rows = (int)strlen(in) / cols + 1;
	int row = rows - in_rows;
	for (int r = 0; r < in_rows; r++) wtext(w, 0, row + r, in + r * cols, s->co ? C_DIM : C_INK);
	if (cur >= 0 && w == wm_top() && osGetTime() / 500 % 2 == 0)
		C2D_DrawRectSolid(w->x + 3 + (cur % cols) * 5, w->y + 12 + 2 + (row + cur / cols) * 10 - 1, 0.5f, 1, 10, C_ALERT);
	// the output above it, newest at the bottom, wrapped; scroll skips rows from the bottom
	int skip = s->scroll;
	for (int i = s->nout - 1; i >= 0 && row > 0; i--) {
		int n = strlen(s->out[i]), lr = n / cols + (n % cols || !n ? 1 : 0);
		for (int r = lr - 1; r >= 0 && row > 0; r--) {
			if (skip) { skip--; continue; }
			wtext(w, 0, --row, s->out[i] + r * cols, C_INK);
		}
	}
	s->scroll -= skip;   // scrolled past the oldest line: settle there
	if (s->scroll) font_text(&font_small, w->x + w->w - 36, w->y + 14, "[back]", C_ALERT);
}

static void sh_close(Win *w) {
	Sh *s = w->st;
	let_go(s);
	if (s->co) shells_busy--;
	lua_close(s->L);
	for (int i = 0; i < s->nout; i++) free(s->out[i]);
	for (int i = 0; i < s->nhist; i++) free(s->hist[i]);
	free(s);
}

static const char *sh_button(Win *w, int i, bool tap) {
	static const char *L[] = { "Copy", "Paste", "Clear", "Stop" };
	Sh *s = w->st;
	if (i < 0 || i > (s->co ? 3 : 2)) return NULL;
	if (tap && i == 0) {   // what the last line said
		size_t n = 0;
		for (int k = s->said; k < s->nout; k++) n += strlen(s->out[k]) + 1;
		char *b = malloc(n + 1);
		n = 0;
		for (int k = s->said; b && k < s->nout; k++) n += sprintf(b + n, "%s\n", s->out[k]);
		if (n) { clip_set(b, n - 1); notify("Shell", "copied what %s said", s->what[0] ? s->what : "it"); }
		else notify("Shell", "it said nothing to copy");
		free(b);
	}
	else if (tap && i == 1) sh_key(w, 'v' & 0x1f);
	else if (tap && i == 2) clear(s);
	else if (tap) sh_key(w, 3);
	return L[i];
}

static const App SHELL = { sh_draw, sh_key, sh_close, NULL, sh_tick, sh_button };
bool shell_is(Win *w) { return w->app == &SHELL; }

static Sh *sh_new(void) {
	Sh *s = calloc(1, sizeof *s);
	s->L = luaL_newstate();
	SH(s->L) = s;   // threads copy the main state's extra space
	luaL_openlibs(s->L);
	lua_pushnil(s->L); lua_setglobal(s->L, "exit");
	lua_getglobal(s->L, "os");   // nothing in a window may end the whole desktop
	lua_pushnil(s->L); lua_setfield(s->L, -2, "exit");
	lua_pushnil(s->L); lua_setfield(s->L, -2, "execute");
	lua_settop(s->L, 0);
	lua_register(s->L, "print", l_print);
	luaL_newlib(s->L, BENTO_LIB);
	bentolib_open(s->L);
	lua_setglobal(s->L, "bento");
	lua_getglobal(s->L, "package");
	lua_pushstring(s->L, BENTO_DIR "/lib/?.lua;./?.lua");
	lua_setfield(s->L, -2, "path");
	lua_settop(s->L, 0);
	if (luaL_loadbuffer(s->L, (const char *)prelude_lua, prelude_lua_size, "=bento") || lua_pcall(s->L, 0, 0, 0))
		sh_print(s, lua_tostring(s->L, -1));
	lua_settop(s->L, 0);
	strcpy(s->cwd, "sdmc:/");   // sh_step goes there; a chdir here would move the shell that is starting this one
	return s;
}

static void type_line(Sh *s, const char *cmd) {   // as if typed and Enter pressed
	snprintf(s->line, sizeof s->line, "%s", cmd);
	s->len = s->cur = strlen(s->line);
	sh_key(s->win, K_ENTER);
}

void shell_open(const char *cmd) {
	Sh *s = sh_new();
	sh_print(s, "BENTO shell, " LUA_RELEASE ". Type help.");
	s->win = wm_open(&SHELL, s, "Shell", 300, 180);
	wm_cmd(s->win, "shell %s", s->cwd);
	ui_want_keys();
	if (cmd) type_line(s, cmd);
}

void shell_open_in(const char *dir) {
	shell_open(NULL);
	Sh *s = wm_top()->st;
	snprintf(s->cwd, sizeof s->cwd, "%s", dir);
	wm_cmd(s->win, "shell %s", s->cwd);
}

// ---- background tasks: a shell with no window (start, the Apps tile). One that prints anything, or fails, gets a
// Shell window when it ends, showing what it said; a quiet one just goes.
#define MAX_BG 8
static Sh *bg[MAX_BG];
static int nbg;

bool shell_start(const char *cmd) {
	if (nbg == MAX_BG) return false;
	Sh *s = sh_new();
	run_line(s, cmd);   // no window to type into: straight in, no echo, so only the task's own output counts
	bg[nbg++] = s;
	return true;
}

bool shell_restore(const char *app, const Place *at) {
	if (nbg == MAX_BG || strncmp(app, "bento.app(", 10)) return false;
	Sh *s = sh_new();
	s->at = *at;
	lua_getglobal(s->L, "bento");   // APP.restored: it's back, not asked for (music doesn't start playing)
	lua_pushboolean(s->L, 1);
	lua_setfield(s->L, -2, "restored");
	lua_settop(s->L, 0);
	run_line(s, app);
	bg[nbg++] = s;
	return true;
}

void shell_tick_bg(void) {
	for (int i = 0; i < nbg; i++) {
		Sh *s = bg[i];
		if (!sh_step(s)) continue;
		memmove(bg + i, bg + i + 1, sizeof(Sh *) * (--nbg - i));
		i--;
		if (s->nout && !s->quiet) { s->win = wm_open(&SHELL, s, "Shell", 300, 180); continue; }   // adopted: it said something
		lua_close(s->L);
		while (s->nout) free(s->out[--s->nout]);
		for (int k = 0; k < s->nhist; k++) free(s->hist[k]);
		free(s);
	}
}

// ---- for Tasks
static void task(Task *t, Sh *s) {
	t->sh = s;
	t->win = s->win;
	for (int i = 0; i < nwins && s->co; i++) if (wins[i]->owner == s) t->win = wins[i];   // the app's own, if it has one
	if (s->win) snprintf(t->name, sizeof t->name, s->co ? "Shell: %s" : "Shell", s->what);
	else snprintf(t->name, sizeof t->name, t->win ? "%s: %.28s" : "%s", s->what, t->win ? t->win->title : "");
	strcpy(t->state, s->ending ? "stopping" : s->co ? "running" : "idle");
	t->kb = lua_gc(s->L, LUA_GCCOUNT);
}

int shell_tasks(Task *t, int max) {
	int n = 0;
	for (int i = 0; i < nbg && n < max; i++) task(&t[n++], bg[i]);
	for (int i = 0; i < nwins && n < max; i++) if (shell_is(wins[i])) task(&t[n++], wins[i]->st);
	return n;
}

void shell_stop(void *sh) {   // closing its windows is how an app is asked to end: it keeps its places and says goodbye
	Sh *s = sh;
	if (!s->co || s->ending) return;
	bool any = false;
	for (int i = nwins - 1; i >= 0; i--) if (wins[i]->owner == s) { any = true; wm_close(wins[i]); }
	s->ending = osGetTime() + (any ? 3000 : 0);
	s->quiet = true;
}
