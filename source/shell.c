// Shell: a Lua 5.4 prompt in a window, one lua_State per shell. "ls 3ds" style lines call the file commands
// (defined in PRELUDE below); anything else is Lua ("2+2" prints 4). Each line runs as a coroutine that yields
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
	bool stop;
} Sh;

#define SH(L) (*(Sh **)lua_getextraspace(L))
static u64 slice_end;

static void put_line(Sh *s, const char *p, int n) {
	if (s->nout == OUT_MAX) { free(s->out[0]); memmove(s->out, s->out + 1, sizeof(char *) * (OUT_MAX - 1)); s->nout--; }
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
static int l_cols(lua_State *L) { lua_pushinteger(L, wcols(SH(L)->win)); return 1; }
static int l_clear(lua_State *L) { Sh *s = SH(L); while (s->nout) free(s->out[--s->nout]); return 0; }
static int l_sleep(lua_State *L) { SH(L)->wake = osGetTime() + luaL_checkinteger(L, 1); return lua_yield(L, 0); }

static const luaL_Reg BENTO_LIB[] = { { "dir", l_dir }, { "cwd", l_cwd }, { "chdir", l_chdir }, { "mkdir", l_mkdir },
	{ "rmdir", l_rmdir }, { "isdir", l_isdir }, { "edit", l_edit }, { "view", l_view }, { "files", l_files },
	{ "cols", l_cols }, { "clear", l_clear }, { "sleep", l_sleep }, { NULL, NULL } };

static const char PRELUDE[] =
	"local B = bento\n"
	"local function try(v, e, ...) if not v then error(e, 0) end return v, e, ... end   -- assert, minus the position\n"
	"function B.abs(p)   -- absolute, with . and .. folded\n"
	"  p = p or '.'\n"
	"  if not p:find(':') and p:sub(1, 1) ~= '/' then local c = B.cwd(); p = c .. (c:sub(-1) == '/' and '' or '/') .. p end\n"
	"  if not p:find(':') then p = 'sdmc:' .. p end   -- a bare /path (the 3DS cwd can come back as just /)\n"
	"  local dev, rest = p:match('^([^:]+:)(.*)$')\n"
	"  local t = {}\n"
	"  for seg in rest:gmatch('[^/]+') do\n"
	"    if seg == '..' then t[#t] = nil elseif seg ~= '.' then t[#t + 1] = seg end\n"
	"  end\n"
	"  return dev .. '/' .. table.concat(t, '/')\n"
	"end\n"
	"local abs = B.abs\n"
	"local function into(a, b) b = abs(b) if B.isdir(b) then return b .. '/' .. a:match('[^/]*$') end return b end\n"
	"function ls(p)\n"
	"  local t = try(B.dir(abs(p)))\n"
	"  table.sort(t, function(a, b)\n"
	"    local da, db = a:sub(-1) == '/', b:sub(-1) == '/'\n"
	"    if da ~= db then return da end\n"
	"    return a:lower() < b:lower()\n"
	"  end)\n"
	"  local w = 1\n"
	"  for _, n in ipairs(t) do w = math.max(w, #n + 2) end\n"
	"  local per, row = math.max(1, B.cols() // w), {}\n"
	"  for i, n in ipairs(t) do\n"
	"    row[#row + 1] = n .. string.rep(' ', w - #n)\n"
	"    if #row == per or i == #t then print(table.concat(row)) row = {} end\n"
	"  end\n"
	"end\n"
	"function cd(p) try(B.chdir(abs(p or 'sdmc:/'))) end\n"
	"function pwd() print(B.cwd()) end\n"
	"function cat(p) local f = try(io.open(abs(p), 'rb')) for l in f:lines() do print(l) end f:close() end\n"
	"function cp(a, b)\n"
	"  local i = try(io.open(abs(a), 'rb'))\n"
	"  local o = try(io.open(into(a, b), 'wb'))\n"
	"  while true do local s = i:read(65536) if not s then break end try(o:write(s)) end\n"
	"  i:close() try(o:close())\n"
	"end\n"
	"function mv(a, b) try(os.rename(abs(a), into(a, b))) end\n"
	"function rm(p) try(os.remove(abs(p))) end\n"
	"function mkdir(p) try(B.mkdir(abs(p))) end\n"
	"function rmdir(p) try(B.rmdir(abs(p))) end\n"
	"function edit(p) B.edit(abs(p)) end\n"
	"function view(p) B.view(abs(p)) end\n"
	"function files(p) B.files(abs(p)) end\n"
	"function run(p) return dofile(abs(p)) end\n"
	"function clear() B.clear() end\n"
	"sleep = B.sleep\n"
	"function help() print([[\n"
	"files:  ls [dir]  cd [dir]  pwd  cat f  cp a b  mv a b  rm f  mkdir d  rmdir d\n"
	"apps:   edit f  view f  files [dir]  run f.lua\n"
	"shell:  clear  help  sleep(ms)   Up/Down history, Ctrl+C stops, Ctrl+U/D scroll\n"
	"Anything else is Lua 5.4: 2^10, os.date(), for i=1,3 do print(i) end]]) end\n";

static const char *CMDS[] = { "ls", "cd", "pwd", "cat", "cp", "mv", "rm", "mkdir", "rmdir", "edit", "view", "files",
	"run", "clear", "help", NULL };

// "cp a.txt b" -> cp("a.txt","b"), when the first word is a command and the line doesn't look like Lua
static bool as_command(const char *line, luaL_Buffer *b) {
	char word[16];
	int n = 0;
	while (line[n] && line[n] != ' ' && n < 15) { word[n] = line[n]; n++; }
	word[n] = 0;
	if (strpbrk(line, "(=\"'{")) return false;
	bool known = false;
	for (int i = 0; CMDS[i]; i++) if (!strcmp(CMDS[i], word)) known = true;
	if (!known) return false;
	luaL_addstring(b, word);
	luaL_addchar(b, '(');
	const char *p = line + n;
	for (bool first = true;;) {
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
	if (SH(L)->stop) luaL_error(L, "interrupted");
	if (osGetTime() >= slice_end && lua_isyieldable(L)) lua_yield(L, 0);
}

static void finish(Sh *s) {
	luaL_unref(s->L, LUA_REGISTRYINDEX, s->co_ref);
	s->co = NULL;
	s->stop = false;
	lua_gc(s->L, LUA_GCCOLLECT);
}

static void run_line(Sh *s, const char *line) {
	lua_State *L = s->L;
	luaL_Buffer b;
	luaL_buffinit(L, &b);
	bool cmd = as_command(line, &b);
	luaL_pushresult(&b);
	const char *code = cmd ? lua_tostring(L, -1) : line;
	char *ret = malloc(strlen(line) + 8);
	sprintf(ret, "return %s", line);
	int st = cmd ? luaL_loadbuffer(L, code, strlen(code), "=shell")
		: luaL_loadbuffer(L, ret, strlen(ret), "=shell") == LUA_OK ? LUA_OK
		: (lua_pop(L, 1), luaL_loadbuffer(L, line, strlen(line), "=shell"));
	free(ret);
	if (st != LUA_OK) { sh_print(s, lua_tostring(L, -1)); lua_settop(L, 0); return; }
	s->co = lua_newthread(L);
	lua_pushvalue(L, -2);
	lua_xmove(L, s->co, 1);
	s->co_ref = luaL_ref(L, LUA_REGISTRYINDEX);
	lua_settop(L, 0);
	lua_sethook(s->co, hook, LUA_MASKCOUNT, 1000);
	s->wake = 0;
}

static void sh_tick(Win *w) {
	Sh *s = w->st;
	if (!s->co) return;
	u64 now = osGetTime();
	if (s->stop && now < s->wake) { sh_print(s, "interrupted"); finish(s); return; }   // asleep: no hook will run
	if (now < s->wake) return;
	slice_end = now + 8;   // ponytail: 8 ms a frame for each running shell; a busy script makes the desktop ~half speed
	chdir(s->cwd);
	int nres = 0, st = lua_resume(s->co, s->L, 0, &nres);
	getcwd(s->cwd, sizeof s->cwd);
	if (st == LUA_YIELD) { lua_pop(s->co, nres); return; }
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
}

static void prompt(Sh *s, char *o, size_t n) {
	size_t l = strlen(s->cwd);
	snprintf(o, n, "%s> ", l > 24 ? s->cwd + l - 24 : s->cwd);
}

static void sh_key(Win *w, int k) {
	Sh *s = w->st;
	if (k == 3) {   // Ctrl+C
		if (s->co) s->stop = true;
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
	case K_BACK: if (s->cur) { memmove(s->line + s->cur - 1, s->line + s->cur, s->len - s->cur + 1); s->cur--; s->len--; } break;
	case K_LEFT: if (s->cur) s->cur--; break;
	case K_RIGHT: if (s->cur < s->len) s->cur++; break;
	case K_ESC: s->len = s->cur = 0; s->line[0] = 0; break;
	case K_UP: case K_DOWN:
		s->hpos += k == K_UP ? -1 : 1;
		if (s->hpos < 0) s->hpos = 0;
		if (s->hpos >= s->nhist) { s->hpos = s->nhist; s->line[0] = 0; }
		else snprintf(s->line, sizeof s->line, "%s", s->hist[s->hpos]);
		s->len = s->cur = strlen(s->line);
		break;
	default:
		if (k == K_TAB) k = ' ';
		if (k >= ' ' && k < 0x7f && s->len < (int)sizeof s->line - 1) {
			memmove(s->line + s->cur + 1, s->line + s->cur, s->len - s->cur + 1);
			s->line[s->cur++] = k;
			s->len++;
		}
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
		C2D_DrawRectSolid(w->x + 3 + (cur % cols) * 5, w->y + 12 + 2 + (row + cur / cols) * 10 - 1, 0.5f, 1, 10, C_TITLE);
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
	if (s->scroll) font_text(&font_small, w->x + w->w - 36, w->y + 14, "[back]", C_TITLE);
}

static void sh_close(Win *w) {
	Sh *s = w->st;
	lua_close(s->L);
	for (int i = 0; i < s->nout; i++) free(s->out[i]);
	for (int i = 0; i < s->nhist; i++) free(s->hist[i]);
	free(s);
}

static const App SHELL = { sh_draw, sh_key, sh_close, NULL, sh_tick };

void shell_open(void) {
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
	lua_setglobal(s->L, "bento");
	lua_getglobal(s->L, "package");
	lua_pushstring(s->L, BENTO_DIR "/lib/?.lua;./?.lua");
	lua_setfield(s->L, -2, "path");
	lua_settop(s->L, 0);
	if (luaL_dostring(s->L, PRELUDE)) sh_print(s, lua_tostring(s->L, -1));
	lua_settop(s->L, 0);
	chdir("sdmc:/");   // launched without a path (Azahar), the cwd is a bare "/"
	if (!getcwd(s->cwd, sizeof s->cwd)) strcpy(s->cwd, "sdmc:/");
	sh_print(s, "BENTO shell, " LUA_RELEASE ". Type help.");
	s->win = wm_open(&SHELL, s, "Shell", 300, 180);
	ui_want_keys();
}
