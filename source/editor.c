// Editor: a plain text editor in a window. Lines are malloc'd strings; tabs stay tabs and draw as 4-column stops.
// Ctrl+S saves (to <file>.tmp, then over the file). Closing with unsaved changes takes a second X. Long lines wrap
// (prose is a paragraph a line); Ctrl+W turns that off, to scroll sideways instead.
// Ctrl+K starts a selection that the arrows stretch; Ctrl+A C X V as everywhere; Ctrl+Z takes back what was done since
// the cursor last moved (or the last cut or paste), and a second one does it again.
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
	bool dirty, warned, crlf, nowrap;
	char path[256];
	char msg[64];
	bool sel;                // selecting, from (my, mx) to the cursor
	int my, mx;
	char *was;               // for Ctrl+Z: the whole text, and the cursor, before the last run of changes
	int wy, wx;
	bool run;                // typing on since then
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

// ---- pieces of the text: from line y0, byte x0 up to line y1, byte x1
static char *piece(Ed *e, int y0, int x0, int y1, int x1) {   // malloc'd, its lines joined by \n
	size_t n = 1;
	for (int y = y0; y <= y1; y++) n += strlen(e->ln[y]) + 1;
	char *b = malloc(n), *o = b;
	for (int y = y0; b && y <= y1; y++) {
		int a = y == y0 ? x0 : 0, z = y == y1 ? x1 : (int)strlen(e->ln[y]);
		memcpy(o, e->ln[y] + a, z - a);
		o += z - a;
		if (y < y1) *o++ = '\n';
	}
	if (b) *o = 0;
	return b;
}

static void take_out(Ed *e, int y0, int x0, int y1, int x1) {
	char *a = e->ln[y0];
	const char *z = e->ln[y1] + x1;
	char *j = malloc(x0 + strlen(z) + 1);
	memcpy(j, a, x0);
	strcpy(j + x0, z);
	for (int y = y0; y <= y1; y++) free(e->ln[y]);
	memmove(e->ln + y0 + 1, e->ln + y1 + 1, sizeof(char *) * (e->n - y1 - 1));
	e->n -= y1 - y0;
	e->ln[y0] = j;
	e->cy = y0;
	e->cx = x0;
}

static void put_in(Ed *e, const char *p) {   // at the cursor, which ends up after it
	char *rest = strdup(e->ln[e->cy] + e->cx);
	e->ln[e->cy][e->cx] = 0;
	for (;;) {
		int l = strcspn(p, "\n"), k = l && p[l - 1] == '\r' ? l - 1 : l;
		char *s = e->ln[e->cy] = realloc(e->ln[e->cy], e->cx + k + 1);
		memcpy(s + e->cx, p, k);
		s[e->cx += k] = 0;
		if (!p[l]) break;
		p += l + 1;
		insert_line(e, ++e->cy, strdup(""));
		e->cx = 0;
	}
	e->ln[e->cy] = realloc(e->ln[e->cy], e->cx + strlen(rest) + 1);
	strcpy(e->ln[e->cy] + e->cx, rest);
	free(rest);
}

static bool selected(Ed *e, int *y0, int *x0, int *y1, int *x1) {   // the ends in order; false: nothing is
	bool fwd = e->my < e->cy || (e->my == e->cy && e->mx < e->cx);
	*y0 = fwd ? e->my : e->cy; *x0 = fwd ? e->mx : e->cx;
	*y1 = fwd ? e->cy : e->my; *x1 = fwd ? e->cx : e->mx;
	return e->sel && (*y0 != *y1 || *x0 != *x1);
}

static void remember(Ed *e) {   // ponytail: one step, the whole text (1 MB at most); a list of changes if one isn't enough
	free(e->was);
	e->was = piece(e, 0, 0, e->n - 1, strlen(e->ln[e->n - 1]));
	e->wy = e->cy;
	e->wx = e->cx;
}

static bool drop_selected(Ed *e) {   // typed over, cut or deleted
	int y0, x0, y1, x1;
	bool some = selected(e, &y0, &x0, &y1, &x1);
	if (some) take_out(e, y0, x0, y1, x1);
	e->sel = false;
	return some;
}

static void undo(Ed *e) {
	char *b = e->was;
	int y = e->wy, x = e->wx;
	if (!b) { snprintf(e->msg, sizeof e->msg, "nothing to undo"); return; }
	e->was = NULL;
	remember(e);   // so another Ctrl+Z does it again
	take_out(e, 0, 0, e->n - 1, strlen(e->ln[e->n - 1]));
	put_in(e, b);
	free(b);
	e->cy = y;
	e->cx = x;
	e->sel = e->run = false;
	e->dirty = true;
	snprintf(e->msg, sizeof e->msg, "undone; Ctrl+Z again brings it back");
}

static int vwidth(const char *s) { return vcol(s, strlen(s)); }
static int byte_at(const char *s, int col) {   // the byte at screen column col (or the end)
	int c = 0, i = 0;
	for (; s[i]; i++) { int n = s[i] == '\t' ? 4 - c % 4 : 1; if (c + n > col) break; c += n; }
	return i;
}
// ponytail: wraps at the column, not between words; a word boundary when it reads badly
static int nrows(const char *s, int cols) { return vwidth(s) / cols + 1; }   // +1: room for the cursor at the end

static void ed_draw(Win *w) {
	Ed *e = w->st;
	int rows = wrows(w) - 1, cols = wcols(w);
	int cc = vcol(e->ln[e->cy], e->cx), skip = 0, crow = 0, ccol;
	if (e->cy < e->top) e->top = e->cy;
	if (e->nowrap) {
		if (e->cy >= e->top + rows) e->top = e->cy - rows + 1;
		if (cc < e->left) e->left = cc;
		if (cc >= e->left + cols) e->left = cc - cols + 1;
	} else {
		e->left = 0;
		for (;;) {   // the cursor's row, counted from the top line; scroll down until it shows
			crow = cc / cols;
			for (int i = e->top; i < e->cy; i++) crow += nrows(e->ln[i], cols);
			if (crow < rows || e->top == e->cy) break;
			e->top++;
		}
		if (crow >= rows) skip = crow - rows + 1;   // one line longer than the window: start partway down it
	}
	char out[200];
	int r = 0, y0, x0, y1, x1;
	bool some = selected(e, &y0, &x0, &y1, &x1);
	for (int i = e->top; r < rows && i < e->n; i++) {
		const char *s = e->ln[i];
		int total = e->nowrap ? 1 : nrows(s, cols), a = 0, z = 0;   // a to z: its selected columns (one past the end: its line end)
		if (some && i >= y0 && i <= y1) { a = i == y0 ? vcol(s, x0) : 0; z = i == y1 ? vcol(s, x1) : vwidth(s) + 1; }
		for (int sub = i == e->top ? skip : 0; sub < total && r < rows; sub++) {
			int from = e->nowrap ? e->left : sub * cols, col = 0, o = 0;
			for (const char *p = s; *p && col < from + cols && o < (int)sizeof out - 1; p++) {
				int n = *p == '\t' ? 4 - col % 4 : 1;
				for (int j = 0; j < n; j++, col++) if (col >= from && col < from + cols && o < (int)sizeof out - 1) out[o++] = *p == '\t' ? ' ' : *p;
			}
			out[o] = 0;
			wtext(w, 0, r, out, C_INK);
			int c0 = a > from ? a - from : 0, c1 = z - from < cols ? z - from : cols;
			if (c1 > c0) {
				C2D_DrawRectSolid(w->x + 3 + c0 * 5, w->y + 13 + r * 10, 0.5f, (c1 - c0) * 5, 10, C_SEL);
				if (c0 < o) font_textn(&font_small, w->x + 3 + c0 * 5, w->y + 14 + r * 10, out + c0, C_ONSEL, c1 - c0);
			}
			r++;
		}
	}
	if (e->nowrap) { crow = e->cy - e->top; ccol = cc - e->left; }
	else { crow -= skip; ccol = cc % cols; }
	if (w == wm_top() && osGetTime() / 500 % 2 == 0)   // the cursor: a bar before the character
		C2D_DrawRectSolid(w->x + 3 + ccol * 5, w->y + 12 + 2 + crow * 10 - 1, 0.5f, 1, 10, C_ALERT);
	char foot[96];
	if (e->msg[0]) snprintf(foot, sizeof foot, "%s", e->msg);
	else if (e->sel) snprintf(foot, sizeof foot, "%d:%d  selecting: move, then Copy or Cut (Esc: no)", e->cy + 1, cc + 1);
	else snprintf(foot, sizeof foot, "%d:%d  Ctrl+S saves%s", e->cy + 1, cc + 1, e->nowrap ? "  Ctrl+W wraps" : "");
	wtext(w, 0, wrows(w) - 1, foot, C_DIM);
}

// ---- the buttons under DESK, and Ctrl+K A C X V S
enum { B_SELECT, B_ALL, B_COPY, B_CUT, B_PASTE, B_SAVE, B_COUNT };

static void ed_do(Win *w, int b) {
	Ed *e = w->st;
	int y0, x0, y1, x1;
	e->msg[0] = 0;
	e->warned = false;
	switch (b) {
	case B_SELECT: e->sel = !e->sel; e->my = e->cy; e->mx = e->cx; return;
	case B_ALL: e->sel = true; e->my = e->mx = 0; e->cy = e->n - 1; e->cx = strlen(e->ln[e->cy]); return;
	case B_SAVE: save(e); set_title(w, e); return;
	case B_COPY: case B_CUT: {
		bool some = selected(e, &y0, &x0, &y1, &x1);
		if (!some) { y0 = y1 = e->cy; x0 = 0; x1 = strlen(e->ln[y1]); }   // nothing selected: the cursor's line, and its end
		char *p = piece(e, y0, x0, y1, x1);
		if (!p) return;
		int n = strlen(p);
		if (!some) p[n] = '\n';   // piece leaves room
		clip_set(p, n + !some);
		if (!some) p[n] = 0;
		if (y0 == y1) snprintf(e->msg, sizeof e->msg, "%s: %.40s", b == B_CUT ? "cut" : "copied", p);
		else snprintf(e->msg, sizeof e->msg, "%s %d lines", b == B_CUT ? "cut" : "copied", y1 - y0 + 1);
		free(p);
		if (b == B_CUT) {
			remember(e);
			take_out(e, y0, x0, y1, x1);
			if (!some && e->n > 1) { delete_line(e, e->cy); if (e->cy == e->n) e->cy--; }
		}
		e->sel = false;
		if (b == B_COPY) return;
		break;
	}
	case B_PASTE:
		if (!clip_get()[0]) { snprintf(e->msg, sizeof e->msg, "nothing to paste: Copy or Cut first"); return; }
		remember(e);
		drop_selected(e);
		put_in(e, clip_get());
	}
	e->run = false;
	if (!e->dirty) { e->dirty = true; set_title(w, e); }
}

static const char *ed_button(Win *w, int i, bool tap) {
	static const char *L[] = { "Select", "All", "Copy", "Cut", "Paste", "Save" };
	if (i < 0 || i >= B_COUNT) return NULL;
	if (tap) ed_do(w, i);
	return L[i];
}

static void ed_key(Win *w, int k) {
	Ed *e = w->st;
	char *s = e->ln[e->cy];
	int len = strlen(s);
	bool edit = true;
	static const char CTRL[] = { 'k' & 31, 'a' & 31, 'c' & 31, 'x' & 31, 'v' & 31, 's' & 31 };   // the buttons' order
	for (int i = 0; i < B_COUNT; i++) if (k == CTRL[i]) { ed_do(w, i); return; }
	e->msg[0] = 0;
	e->warned = false;
	if (k == ('z' & 0x1f)) { undo(e); set_title(w, e); return; }
	if (k == K_ESC) { e->sel = false; return; }
	if (k == K_BACK || k == K_ENTER || k == K_TAB || (k >= ' ' && k < 0x7f)) {   // a change
		int y0, x0, y1, x1;
		bool some = selected(e, &y0, &x0, &y1, &x1);
		if (some || !e->run) remember(e);
		e->run = true;
		if (drop_selected(e)) {
			if (!e->dirty) { e->dirty = true; set_title(w, e); }
			if (k == K_BACK) return;
			s = e->ln[e->cy];
			len = strlen(s);
		}
	} else e->run = false;
	if (k == ('w' & 0x1f)) { e->nowrap = !e->nowrap; return; }
	switch (k) {
	case K_UP: case K_DOWN: {   // a screen row at a time when lines wrap, keeping the column
		int cols = wcols(w), cc = vcol(s, e->cx), up = k == K_UP;
		if (!e->nowrap && up && cc >= cols) e->cx = byte_at(s, cc - cols);
		else if (!e->nowrap && !up && cc / cols < vwidth(s) / cols) e->cx = byte_at(s, cc + cols);
		else if (up ? e->cy > 0 : e->cy < e->n - 1) {
			e->cy += up ? -1 : 1;
			const char *t = e->ln[e->cy];
			int col = e->nowrap ? cc : (up ? vwidth(t) / cols * cols : 0) + cc % cols;
			e->cx = byte_at(t, col);
		}
		edit = false;
		break;
	}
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
	free(e->was);
	free(e);
}

static const App EDITOR = { ed_draw, ed_key, ed_close, ed_closing, NULL, ed_button };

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
	wm_cmd(w, "edit %s", e->path);
	set_title(w, e);
	ui_want_keys();
}
