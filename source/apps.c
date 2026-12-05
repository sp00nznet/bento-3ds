// The step-1 apps: Files (browse the SD card), Viewer (text, or hex for binaries) and About (the console).
#include "bento.h"
#include <dirent.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

static void human(char *o, size_t n, unsigned long long b) {
	const char *u = "BKMGT";
	double v = b;
	int i = 0;
	while (v >= 1024 && i < 4) { v /= 1024; i++; }
	snprintf(o, n, i == 0 ? "%.0f %c" : v < 10 ? "%.1f %cB" : "%.0f %cB", v, u[i]);
}

bool is_text(const char *path, long max) {
	FILE *f = fopen(path, "rb");
	if (!f) return false;
	char b[1024];
	size_t n = fread(b, 1, sizeof b, f);
	fseek(f, 0, SEEK_END);
	long size = ftell(f);
	fclose(f);
	return size <= max && !memchr(b, 0, n);
}

// ---------------------------------------------------------------- Files
#define MAX_ENT 2000   // ponytail: a fixed cap; a folder with more shows the first 2000 and says so
typedef struct { char name[256]; bool dir; } Ent;
typedef struct {
	char path[256];
	Ent *e;
	int n, sel, top;
	bool more;
	char info[48];      // the selected entry's size, read once per selection
	int info_for;
	char jump[16];      // type-to-jump prefix
	int arm;            // a .3dsx asked to launch once: index+1, so A again starts it
	u64 jump_t;
} Files;

static int ent_cmp(const void *a, const void *b) {
	const Ent *x = a, *y = b;
	if (x->dir != y->dir) return y->dir - x->dir;
	return strcasecmp(x->name, y->name);
}

static void join(char *out, size_t n, const char *dir, const char *name) {
	size_t l = strlen(dir);
	snprintf(out, n, l && dir[l - 1] == '/' ? "%s%s" : "%s/%s", dir, name);
}

static void files_load(Win *w, Files *f, const char *select) {
	f->n = f->sel = f->top = 0;
	f->more = false;
	f->info_for = -1;
	f->jump[0] = 0;
	DIR *d = opendir(f->path);
	if (d) {
		struct dirent *de;
		while ((de = readdir(d))) {
			if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
			if (f->n == MAX_ENT) { f->more = true; break; }
			snprintf(f->e[f->n].name, sizeof f->e[0].name, "%s", de->d_name);
			f->e[f->n++].dir = de->d_type == DT_DIR;
		}
		closedir(d);
	}
	qsort(f->e, f->n, sizeof(Ent), ent_cmp);
	if (select)
		for (int i = 0; i < f->n; i++) if (!strcmp(f->e[i].name, select)) f->sel = i;
	const char *base = strrchr(f->path, '/');
	wm_title(w, "Files - %s", base && base[1] ? base + 1 : f->path);
}

static void files_draw(Win *w) {
	Files *f = w->st;
	int rows = wrows(w) - 2;   // the path above, the info line below
	if (f->sel < f->top) f->top = f->sel;
	if (f->sel >= f->top + rows) f->top = f->sel - rows + 1;
	wtext(w, 0, 0, f->path, C_DIM);
	for (int r = 0; r < rows && f->top + r < f->n; r++) {
		int i = f->top + r;
		char line[260];
		snprintf(line, sizeof line, f->e[i].dir ? "%s/" : "%s", f->e[i].name);
		if (i == f->sel) wbar(w, r + 1, C_SEL);
		wtext(w, 1, r + 1, line, f->e[i].dir && i != f->sel ? C_DIR : C_INK);
	}
	if (!f->n) wtext(w, 1, 1, "(empty)", C_DIM);
	if (f->n && f->info_for != f->sel) {
		f->info_for = f->sel;
		struct stat st;
		char p[400];
		join(p, sizeof p, f->path, f->e[f->sel].name);
		if (f->e[f->sel].dir) snprintf(f->info, sizeof f->info, "folder");
		else if (!stat(p, &st)) human(f->info, sizeof f->info, st.st_size);
		else f->info[0] = 0;
	}
	char foot[96];
	snprintf(foot, sizeof foot, "%d of %d%s  %s", f->n ? f->sel + 1 : 0, f->n, f->more ? "+" : "", f->n ? f->info : "");
	wtext(w, 0, wrows(w) - 1, foot, C_DIM);
}

static void files_key(Win *w, int k) {
	Files *f = w->st;
	int page = wrows(w) - 3;
	if (k != K_ENTER) f->arm = 0;
	switch (k) {
	case K_UP: if (f->sel > 0) f->sel--; break;
	case K_DOWN: if (f->sel < f->n - 1) f->sel++; break;
	case K_LEFT: f->sel -= page; if (f->sel < 0) f->sel = 0; break;
	case K_RIGHT: f->sel += page; if (f->sel > f->n - 1) f->sel = f->n > 0 ? f->n - 1 : 0; break;
	case K_ENTER: {
		if (!f->n) break;
		char p[400];
		join(p, sizeof p, f->path, f->e[f->sel].name);
		size_t pl = strlen(p);
		if (!f->e[f->sel].dir && pl > 5 && !strcasecmp(p + pl - 5, ".3dsx")) {   // launching closes BENTO: ask once
			if (f->arm != f->sel + 1) { f->arm = f->sel + 1; snprintf(f->info, sizeof f->info, "A again starts it; BENTO closes"); f->info_for = f->sel; break; }
			char err[96];
			if (!ui_launch(p, false, err, sizeof err)) { snprintf(f->info, sizeof f->info, "%.47s", err); f->info_for = f->sel; }
			f->arm = 0;
			break;
		}
		if (!f->e[f->sel].dir) { editor_open(p); break; }
		if (strlen(p) >= sizeof f->path) break;
		strcpy(f->path, p);
		files_load(w, f, NULL);
		break;
	}
	case K_BACK: {   // up a folder, landing on the one we came from
		char *s = strrchr(f->path, '/');
		if (!s || s == strchr(f->path, '/')) {   // at sdmc:/ or sdmc:/x
			if (s && s[1]) { char from[256]; snprintf(from, sizeof from, "%s", s + 1); s[1] = 0; files_load(w, f, from); }
			break;
		}
		char from[256];
		snprintf(from, sizeof from, "%s", s + 1);
		*s = 0;
		files_load(w, f, from);
		break;
	}
	default:
		if (k >= ' ' && k < 0x7f) {   // type a name to jump to it
			u64 now = osGetTime();
			size_t l = now - f->jump_t > 1000 ? 0 : strlen(f->jump);
			f->jump_t = now;
			if (l < sizeof f->jump - 1) { f->jump[l] = k; f->jump[l + 1] = 0; }
			for (int i = 0; i < f->n; i++) if (!strncasecmp(f->e[i].name, f->jump, strlen(f->jump))) { f->sel = i; break; }
		}
	}
}

static void files_close(Win *w) { Files *f = w->st; free(f->e); free(f); }
static const App FILES = { files_draw, files_key, files_close };

void files_open(const char *path) {
	Files *f = calloc(1, sizeof *f);
	f->e = malloc(sizeof(Ent) * MAX_ENT);
	snprintf(f->path, sizeof f->path, "%s", path);
	Win *w = wm_open(&FILES, f, "Files", 250, 170);
	files_load(w, f, NULL);
}

// ---------------------------------------------------------------- Viewer
#define VIEW_MAX (512 * 1024)
typedef struct {
	char *buf;
	int *line, n;   // line starts in buf (text), or 8-byte rows (hex)
	int len, top, left;
	bool hex, cut;
} View;

static void viewer_draw(Win *w) {
	View *v = w->st;
	int rows = wrows(w) - 1, cols = wcols(w);
	if (v->top > v->n - rows) v->top = v->n - rows;
	if (v->top < 0) v->top = 0;
	char out[160];
	for (int r = 0; r < rows && v->top + r < v->n; r++) {
		int i = v->top + r;
		if (v->hex) {
			const u8 *b = (const u8 *)v->buf + i * 8;
			int k = v->len - i * 8 < 8 ? v->len - i * 8 : 8, o = snprintf(out, sizeof out, "%06x ", i * 8);
			for (int j = 0; j < 8; j++) o += j < k ? sprintf(out + o, " %02x", b[j]) : sprintf(out + o, "   ");
			o += sprintf(out + o, "  ");
			for (int j = 0; j < k; j++) out[o++] = b[j] >= 0x20 && b[j] < 0x7f ? b[j] : '.';
			out[o] = 0;
			wtext(w, 0, r, out, C_INK);
			continue;
		}
		int col = 0, o = 0;   // expand tabs, skip the first `left` columns
		for (const char *p = v->buf + v->line[i]; *p && *p != '\n' && o < (int)sizeof out - 1 && col < v->left + cols; p++) {
			int n = *p == '\t' ? 4 - col % 4 : 1;
			for (int j = 0; j < n; j++, col++)
				if (col >= v->left && o < (int)sizeof out - 1) out[o++] = *p == '\t' || *p == '\r' ? ' ' : *p;
		}
		out[o] = 0;
		wtext(w, 0, r, out, C_INK);
	}
	char foot[80];
	snprintf(foot, sizeof foot, "%s %d-%d of %d%s%s", v->hex ? "rows" : "lines", v->n ? v->top + 1 : 0,
		v->top + rows < v->n ? v->top + rows : v->n, v->n, v->cut ? " (first 512 KB)" : "", v->left ? "  >>" : "");
	wtext(w, 0, wrows(w) - 1, foot, C_DIM);
}

static void viewer_key(Win *w, int k) {
	View *v = w->st;
	int page = wrows(w) - 2;
	if (k == K_UP) v->top--;
	else if (k == K_DOWN) v->top++;
	else if (k == K_LEFT) v->top -= page;
	else if (k == K_RIGHT) v->top += page;
	else if (k == K_TAB && !v->hex) v->left += 8;   // sideways: Tab and Backspace
	else if (k == K_BACK && v->left) v->left -= 8;
	if (v->top < 0) v->top = 0;
	if (v->top > v->n - 1) v->top = v->n - 1;
}

static void viewer_close(Win *w) { View *v = w->st; free(v->buf); free(v->line); free(v); }
static const App VIEWER = { viewer_draw, viewer_key, viewer_close };

void viewer_open(const char *path) {
	View *v = calloc(1, sizeof *v);
	v->buf = malloc(VIEW_MAX + 1);
	FILE *f = fopen(path, "rb");
	if (f) {
		v->len = fread(v->buf, 1, VIEW_MAX, f);
		v->cut = fgetc(f) != EOF;
		fclose(f);
	}
	v->buf[v->len] = 0;
	v->hex = memchr(v->buf, 0, v->len < 1024 ? v->len : 1024) != NULL;
	if (v->hex) v->n = (v->len + 7) / 8;
	else {
		int cap = 1024;
		v->line = malloc(sizeof(int) * cap);
		v->line[v->n++] = 0;
		for (int i = 0; i < v->len; i++)
			if (v->buf[i] == '\n' && i + 1 < v->len) {
				if (v->n == cap) v->line = realloc(v->line, sizeof(int) * (cap *= 2));
				v->line[v->n++] = i + 1;
			}
	}
	const char *base = strrchr(path, '/');
	Win *w = wm_open(&VIEWER, v, "", 300, 180);
	wm_title(w, "%s - %s", f ? "View" : "Can't open", base ? base + 1 : path);
}

// ---------------------------------------------------------------- About
static char sd_line[64];

static void about_draw(Win *w) {
	static const char *MODELS[] = { "Old 3DS", "Old 3DS XL", "New 3DS", "Old 2DS", "New 3DS XL", "New 2DS XL" };
	u8 model = 0xff, batt = 0, charging = 0;
	CFGU_GetSystemModel(&model);
	PTMU_GetBatteryLevel(&batt);
	PTMU_GetBatteryChargeState(&charging);
	u32 k = osGetKernelVersion();
	u64 up = svcGetSystemTick() / SYSCLOCK_ARM11;
	char l[96], a[16], b[16];
	int r = 0;
	wtext(w, 0, r++, "BENTO " BENTO_VER, C_TITLE);
	wtext(w, 0, r++, "a small desktop for the 3DS", C_DIM);
	r++;
	snprintf(l, sizeof l, "console   %s", model < 6 ? MODELS[model] : "unknown"); wtext(w, 0, r++, l, C_INK);
	snprintf(l, sizeof l, "kernel    %lu.%lu-%lu", GET_VERSION_MAJOR(k), GET_VERSION_MINOR(k), GET_VERSION_REVISION(k)); wtext(w, 0, r++, l, C_INK);
	extern u32 __ctru_heap_size;   // a .3dsx takes the whole region at start: what counts is the heap's use
	human(a, sizeof a, mallinfo().uordblks);
	human(b, sizeof b, __ctru_heap_size);
	snprintf(l, sizeof l, "memory    %s of %s used", a, b); wtext(w, 0, r++, l, C_INK);
	wtext(w, 0, r++, sd_line, C_INK);
	snprintf(l, sizeof l, "battery   %d/5%s", batt, charging ? ", charging" : ""); wtext(w, 0, r++, l, C_INK);
	snprintf(l, sizeof l, "wifi      %d/3", osGetWifiStrength()); wtext(w, 0, r++, l, C_INK);
	snprintf(l, sizeof l, "up        %lluh %02llum %02llus", up / 3600, up / 60 % 60, up % 60); wtext(w, 0, r++, l, C_INK);
}

static const App ABOUT = { about_draw, NULL, NULL };

void about_open(void) {
	FS_ArchiveResource res;
	if (R_SUCCEEDED(FSUSER_GetSdmcArchiveResource(&res))) {
		char a[16], b[16];
		human(a, sizeof a, (u64)res.freeClusters * res.clusterSize);
		human(b, sizeof b, (u64)res.totalClusters * res.clusterSize);
		snprintf(sd_line, sizeof sd_line, "sd card   %s free of %s", a, b);
	} else snprintf(sd_line, sizeof sd_line, "sd card   not readable");
	for (int i = 0; i < nwins; i++) if (wins[i]->app == &ABOUT) { wm_focus(wins[i]); return; }
	wm_open(&ABOUT, NULL, "About BENTO", 220, 130);
}
