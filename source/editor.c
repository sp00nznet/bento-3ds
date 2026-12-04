// Editor: a plain text editor in a window. Lines are malloc'd strings; tabs stay tabs and draw as 4-column stops.
// Ctrl+S saves (to <file>.tmp, then over the file). Closing with unsaved changes takes a second X.
#include "bento.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define ED_MAX (1024 * 1024)
typedef struct {
	char **ln;
	int n, cap;
	int cy, cx, top, left;   // cursor (line, byte), scroll (line, column)
	bool dirty, warned, crlf;
	char path[256];
	char msg[64];
} Ed;

static void insert_line(Ed *e, int at, char *s) {
	if (e->n == e->cap) e->ln = realloc(e->ln, sizeof(char *) * (e->cap = e->cap ? e->cap * 2 : 64));
	memmove(e->ln + at + 1, e->ln + at, sizeof(char *) * (e->n - at));
	e->ln[at] = s;
	e->n++;
}

static void delete_line(Ed *e, int at) {
	free(e->ln[at]);
	memmove(e->ln + at, e->ln + at + 1, sizeof(char *) * (e->n - at - 1));
	e->n--;
}

static int vcol(const char *s, int cx) {   // the screen column of byte cx
	int c = 0;
	for (int i = 0; i < cx && s[i]; i++) c += s[i] == '\t' ? 4 - c % 4 : 1;
	return c;
}

static void set_title(Win *w, Ed *e) {
	const char *base = strrchr(e->path, '/');
	wm_title(w, "%s%s - Editor", e->dirty ? "*" : "", base ? base + 1 : e->path);
}

static bool save(Ed *e) {
	char tmp[264];
	snprintf(tmp, sizeof tmp, "%s.tmp", e->path);
	FILE *f = fopen(tmp, "wb");
	if (!f) { snprintf(e->msg, sizeof e->msg, "can't write here; file unchanged"); return false; }
	bool ok = true;
	for (int i = 0; i < e->n && ok; i++) {
		ok = fputs(e->ln[i], f) >= 0;
		if (i < e->n - 1 && ok) ok = fputs(e->crlf ? "\r\n" : "\n", f) >= 0;
	}
	if (fclose(f) != 0) ok = false;
	// FAT can't rename over a file: the old one goes first. A crash between the two leaves <file>.tmp, complete.
	if (!ok) { remove(tmp); snprintf(e->msg, sizeof e->msg, "save failed (card full?); file unchanged"); return false; }
	remove(e->path);
	if (rename(tmp, e->path) != 0) { snprintf(e->msg, sizeof e->msg, "saved only as %.40s", strrchr(tmp, '/') + 1); return false; }
	e->dirty = e->warned = false;
	snprintf(e->msg, sizeof e->msg, "saved, %d lines", e->n);
	blog("saved %s, %d lines", e->path, e->n);
	return true;
}

static void ed_draw(Win *w) {
	Ed *e = w->st;
	int rows = wrows(w) - 1, cols = wcols(w);
	if (e->cy < e->top) e->top = e->cy;
	if (e->cy >= e->top + rows) e->top = e->cy - rows + 1;
	int cc = vcol(e->ln[e->cy], e->cx);
	if (cc < e->left) e->left = cc;
	if (cc >= e->left + cols) e->left = cc - cols + 1;
	char out[200];
	for (int r = 0; r < rows && e->top + r < e->n; r++) {
		const char *s = e->ln[e->top + r];
		int col = 0, o = 0;
		for (; *s && col < e->left + cols && o < (int)sizeof out - 1; s++) {
			int n = *s == '\t' ? 4 - col % 4 : 1;
			for (int j = 0; j < n; j++, col++) if (col >= e->left && o < (int)sizeof out - 1) out[o++] = *s == '\t' ? ' ' : *s;
		}
		out[o] = 0;
		wtext(w, 0, r, out, C_INK);
	}
	if (w == wm_top() && osGetTime() / 500 % 2 == 0)   // the cursor: a bar before the character
		C2D_DrawRectSolid(w->x + 3 + (cc - e->left) * 5, w->y + 12 + 2 + (e->cy - e->top) * 10 - 1, 0.5f, 1, 10, C_TITLE);
	char foot[96];
	if (e->msg[0]) snprintf(foot, sizeof foot, "%s", e->msg);
	else snprintf(foot, sizeof foot, "%d:%d  Ctrl+S saves", e->cy + 1, cc + 1);
	wtext(w, 0, wrows(w) - 1, foot, C_DIM);
}

static void ed_key(Win *w, int k) {
	Ed *e = w->st;
	char *s = e->ln[e->cy];
	int len = strlen(s);
	bool edit = true;
	e->msg[0] = 0;
	e->warned = false;
	if (k == ('s' & 0x1f)) { save(e); set_title(w, e); return; }
	switch (k) {
	case K_UP: if (e->cy > 0) e->cy--; edit = false; break;
	case K_DOWN: if (e->cy < e->n - 1) e->cy++; edit = false; break;
	case K_LEFT:
		if (e->cx > 0) e->cx--; else if (e->cy > 0) { e->cy--; e->cx = strlen(e->ln[e->cy]); }
		edit = false;
		break;
	case K_RIGHT:
		if (e->cx < len) e->cx++; else if (e->cy < e->n - 1) { e->cy++; e->cx = 0; }
		edit = false;
		break;
	case K_ENTER: {   // split, keeping the indent
		int ind = 0;
		while (ind < e->cx && (s[ind] == ' ' || s[ind] == '\t')) ind++;
		char *rest = malloc(ind + len - e->cx + 1);
		memcpy(rest, s, ind);
		strcpy(rest + ind, s + e->cx);
		s[e->cx] = 0;
		insert_line(e, e->cy + 1, rest);
		e->cy++; e->cx = ind;
		break;
	}
	case K_BACK:
		if (e->cx > 0) { memmove(s + e->cx - 1, s + e->cx, len - e->cx + 1); e->cx--; }
		else if (e->cy > 0) {   // join onto the line above
			char *up = e->ln[e->cy - 1];
			int ul = strlen(up);
			up = realloc(up, ul + len + 1);
			strcpy(up + ul, s);
			e->ln[e->cy - 1] = up;
			delete_line(e, e->cy);
			e->cy--; e->cx = ul;
		} else edit = false;
		break;
	default:
		if (k == K_TAB) k = '\t';
		if (k == '\t' || (k >= ' ' && k < 0x7f)) {
			s = realloc(s, len + 2);
			memmove(s + e->cx + 1, s + e->cx, len - e->cx + 1);
			s[e->cx++] = k;
			e->ln[e->cy] = s;
		} else edit = false;
	}
	int l = strlen(e->ln[e->cy]);
	if (e->cx > l) e->cx = l;
	if (edit && !e->dirty) { e->dirty = true; set_title(w, e); }
}

static bool ed_closing(Win *w) {
	Ed *e = w->st;
	if (!e->dirty || e->warned) return true;
	e->warned = true;
	snprintf(e->msg, sizeof e->msg, "unsaved! X again discards, Ctrl+S saves");
	return false;
}

static void ed_close(Win *w) {
	Ed *e = w->st;
	for (int i = 0; i < e->n; i++) free(e->ln[i]);
	free(e->ln);
	free(e);
}

static const App EDITOR = { ed_draw, ed_key, ed_close, ed_closing };

void editor_open(const char *path) {
	FILE *f = fopen(path, "rb");
	if (f) fclose(f);
	if (f && !is_text(path, ED_MAX)) { viewer_open(path); return; }
	Ed *e = calloc(1, sizeof *e);
	if (strchr(path, ':')) snprintf(e->path, sizeof e->path, "%s", path);
	else {   // relative to the shell's folder: kept absolute so saving goes to the same place later
		char cwd[200] = "sdmc:/";
		getcwd(cwd, sizeof cwd);
		size_t l = strlen(cwd);
		snprintf(e->path, sizeof e->path, l && cwd[l - 1] == '/' ? "%s%s" : "%s/%s", cwd, path);
	}
	if (f && (f = fopen(e->path, "rb"))) {
		fseek(f, 0, SEEK_END);
		long n = ftell(f);
		fseek(f, 0, SEEK_SET);
		char *buf = malloc(n + 1);
		n = fread(buf, 1, n, f);
		fclose(f);
		buf[n] = 0;
		e->crlf = strstr(buf, "\r\n") != NULL;
		char *p = buf;
		for (;;) {
			char *nl = strchr(p, '\n');
			int ll = nl ? nl - p : (int)strlen(p);
			if (ll && p[ll - 1] == '\r') ll--;
			char *s = malloc(ll + 1);
			memcpy(s, p, ll);
			s[ll] = 0;
			insert_line(e, e->n, s);
			if (!nl) break;
			p = nl + 1;
		}
		free(buf);
	} else {
		insert_line(e, 0, strdup(""));
		snprintf(e->msg, sizeof e->msg, "new file");
	}
	Win *w = wm_open(&EDITOR, e, "", 300, 180);
	set_title(w, e);
	ui_want_keys();
}
