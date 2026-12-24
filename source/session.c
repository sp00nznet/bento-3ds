// The session: the open windows, their places and order, kept in BENTO_DIR/session so they come back after a restart
// or a program. Line 1 is "ok" or "try", line 2 the panel and the menu page, then a window a line, back to front:
//   x y w h maximized command        (the command is Win.cmd: what opens it again)
// "try" is written before the windows are brought back and "ok" once BENTO has lasted 10 s with them, so windows that
// bring BENTO down don't do it at every start (which would be every power-on, with BENTO as boot.3dsx).
// The file never changes size: it's written in place, since making files is what stalls on a slow card.
#include "bento.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define SES BENTO_DIR "/session"
#define SIZE 16384           // 32 windows of 360 characters fit
#define TRUST 10000          // ms
static char kept[SIZE], now[SIZE], seen[SIZE];   // on the card, this moment's, and when it last changed
static u64 seen_t, t0;
static bool trusted;
bool session_bad;

static void write_out(const char *state) {
	static char block[SIZE + 8];
	memset(block, '\n', SIZE);
	memcpy(block, state, strlen(state));
	size_t n = strlen(state) + 1;
	memcpy(block + n, now, strnlen(now, SIZE - n));
	u64 t = osGetTime();
	FILE *f = fopen(SES, "r+b");
	if (!f) f = fopen(SES, "wb");
	bool ok = f && fwrite(block, 1, SIZE, f) == SIZE;
	if (f && fclose(f)) ok = false;
	strcpy(kept, now);
	t = osGetTime() - t;
	if (!ok || t > 100) blog("session: %s in %llu ms", ok ? "kept" : "can't write", t);
}

static void look(void) {   // this moment's session, into now
	int n = snprintf(now, SIZE, "%d %d\n", ui_panel(-1), menu_page);
	for (int i = 0; i < nwins && n < SIZE - 400; i++) {
		Win *w = wins[i];
		if (!w->cmd[0]) continue;
		bool m = w->max;   // book mode counts as maximized; its app turns the page again itself
		n += snprintf(now + n, SIZE - n, "%d %d %d %d %d %s\n", m ? w->rx : w->x, m ? w->ry : w->y, m ? w->rw : w->w, m ? w->rh : w->h, m && !w->book, w->cmd);
	}
}

void session_tick(void) {   // once a frame
	static int frame;
	if (++frame % 30) return;
	u64 t = osGetTime();
	look();
	if (strcmp(now, seen)) { strcpy(seen, now); seen_t = t; }
	bool trust = !trusted && t - t0 > TRUST;
	if (trust) trusted = true;
	if (trust || (strcmp(now, kept) && t - seen_t > 3000)) write_out(trusted ? "ok" : "try");
}

bool session_has(const char *app) {   // as a tile starts it, or as bento.keep wrote it
	char a[64], b[64];
	snprintf(a, sizeof a, " app bento.app([[%s]]", app);
	snprintf(b, sizeof b, " app bento.app(\"%s\"", app);
	return strstr(now, a) || strstr(now, b);
}

void session_end(void) { look(); write_out("ok"); }

static bool there(const char *p) { struct stat st; size_t l = strlen(p); return (l && p[l - 1] == '/') || !stat(p, &st); }

static bool reopen(char *cmd, const Place *at) {   // false: nothing to open (its file is gone)
	char *a = strchr(cmd, ' ');
	if (a) *a++ = 0; else a = "";
	int before = nwins;
	if (!strcmp(cmd, "app")) return shell_restore(a, at);   // its window opens when the program gets that far
	if (!strcmp(cmd, "about")) about_open();
	else if (!strcmp(cmd, "tasks")) tasks_open();
	else if (!strcmp(cmd, "settings")) settings_open();
	else if (!there(a)) return false;
	else if (!strcmp(cmd, "files")) files_open(a);
	else if (!strcmp(cmd, "edit")) editor_open(a);
	else if (!strcmp(cmd, "view")) viewer_open(a);
	else if (!strcmp(cmd, "shell")) shell_open_in(a);
	if (nwins > before) wm_place(wm_top(), at);
	return nwins > before;
}

bool session_start(bool skip) {   // false: there's none to bring back (the first start, or it isn't safe)
	t0 = osGetTime();
	static char buf[SIZE + 1];
	FILE *f = fopen(SES, "rb");
	size_t n = f ? fread(buf, 1, SIZE, f) : 0;
	if (f) fclose(f);
	bool ok = !strncmp(buf, "ok\n", 3);
	if (!n || !ok || skip) {
		if (n) blog("session: not opened again (%s)", skip ? "L held" : "BENTO didn't last with it");
		session_bad = n && !ok;
		if (n && !skip) shell_start("print('Your windows were left closed: last time BENTO went down\\nwithin 10 seconds of opening them.')");
		trusted = true;
		return false;
	}
	snprintf(now, SIZE, "%s", set_keep ? buf + 3 : "");   // the same windows, on trial (or only what starts with BENTO)
	write_out("try");
	if (!set_keep) return false;
	char *p = buf + 3, *e;
	int panel = strtol(p, &e, 10), opened = 0, gone = 0;
	menu_page = strtol(e, &e, 10);
	if (menu_page < 0) menu_page = 0;
	for (int z = 1; (p = strchr(e, '\n')) && p[1] && p[1] != '\n'; z++) {
		Place at = { .z = z };
		at.x = strtol(p + 1, &e, 10); at.y = strtol(e, &e, 10); at.w = strtol(e, &e, 10); at.h = strtol(e, &e, 10); at.max = strtol(e, &e, 10);
		if (*e != ' ') break;   // not ours
		char *end = strchr(++e, '\n');
		if (!end) break;
		*end = 0;
		if (reopen(e, &at)) opened++; else gone++;
		*end = '\n';
		e = end;
	}
	ui_panel(panel);
	blog("session: %d windows back, %d gone, in %llu ms", opened, gone, osGetTime() - t0);
	return true;
}
