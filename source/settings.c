// Settings: the colors, the wallpaper, the brightness, the clock, and what starts with BENTO. Kept in
// BENTO_DIR/settings as key=value lines; the file never changes size and is written in place (as the session is: making
// files is what stalls on a slow card), a second after the last change.
#include "bento.h"
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define SET BENTO_DIR "/settings"
#define SIZE 4096
#define WALLS BENTO_DIR "/wallpaper"

// ---- the colors, in bento.h's order. Text keeps 4.5:1 or better against what it's on (grey 3:1).
u32 pal[PAL_N];
static const struct { const char *name; u32 c[PAL_N]; } THEMES[] = {
	//          desk      dots      bars      bar text  window    ink       grey      title     title off highlight on it     link      alert     edge
	{ "Bento",  { 0x303a40, 0x3a464d, 0x161c20, 0xd8dcd0, 0xece8dc, 0x1e2224, 0x7a8078, 0xc0503a, 0x667278, 0xf2b134, 0x1e2224, 0x2a5d8f, 0xb0412b, 0x1e2224 } },
	{ "Night",  { 0x14171a, 0x1f2428, 0x0a0c0e, 0xc9cdc4, 0x23282c, 0xe4e6de, 0x929a92, 0xb5482f, 0x566168, 0xf2b134, 0x1e2224, 0x86b8e2, 0xf08a6c, 0x08090a } },
	{ "Matcha", { 0x2e4034, 0x3a5042, 0x17211b, 0xdbe2d2, 0xeef0e0, 0x1f2620, 0x6f7c6c, 0x4c7a3f, 0x647566, 0xd9c24a, 0x1f2620, 0x2b6470, 0xb2452c, 0x1f2620 } },
	{ "Tide",   { 0x1f3a52, 0x2b4a66, 0x0f1d2a, 0xd4e0e8, 0xe9eef0, 0x1a242c, 0x6a7882, 0x1f6f9c, 0x5b6f79, 0xf4b860, 0x1a242c, 0x1f5f96, 0xb8432f, 0x1a242c } },
};
#define NTHEMES ((int)(sizeof THEMES / sizeof *THEMES))

static int theme, bright;             // bright: 1 to 5, or 0: as the console has it
static char wall[128] = "dots";       // "dots", "plain", or a picture in WALLS
static char starts[1300] = " ";       // the apps that start with BENTO: " irc music "
bool set_h12, set_keep = true, set_chime = true, set_back;
static bool leaving;
static u64 changed;                   // when, if it isn't on the card yet

static void paint(void) {
	for (int i = 0; i < PAL_N; i++) { u32 c = THEMES[theme].c[i]; pal[i] = C2D_Color32(c >> 16, c >> 8 & 0xff, c & 0xff, 0xff); }
}

// ---- brightness: gsp::Lcd's five steps. What the console had goes back when BENTO ends.
static bool lcd;
static u32 lcd_was;

static bool brightness(int v) {
	if (!lcd) {
		if (!v) return true;
		Result r = gspLcdInit();
		if (R_SUCCEEDED(r)) r = GSPLCD_GetBrightness(GSPLCD_SCREEN_TOP, &lcd_was);
		if (R_FAILED(r)) { blog("brightness: %08lx", r); gspLcdExit(); return false; }
		lcd = true;
	}
	Result r = GSPLCD_SetBrightness(GSPLCD_SCREEN_BOTH, v ? v : lcd_was);
	if (R_FAILED(r)) blog("brightness %d: %08lx", v, r);
	return R_SUCCEEDED(r);
}

// ---- the wallpaper: read and shrunk on a thread, then drawn to fill the desktop with its middle kept
#define TEX 512
static struct { char path[256], err[96]; u16 *px; int w, h; volatile bool done; Thread t; } job;
static C3D_Tex pic;
static bool pic_made, pic_on;
static int pic_w, pic_h;
static char pic_err[96];

static bool drawn(void) { return !strcmp(wall, "dots") || !strcmp(wall, "plain"); }
static void job_fn(void *a) { (void)a; job.px = media_picture(job.path, TEX, TEX, &job.w, &job.h, job.err, sizeof job.err); job.done = true; }

static void wall_load(void) {   // the picture wall names; while one is loading, settings_tick comes back for it
	pic_err[0] = 0;
	if (job.t || drawn()) return;
	snprintf(job.path, sizeof job.path, WALLS "/%s", wall);
	job.px = NULL;
	job.err[0] = 0;
	job.done = false;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	job.t = threadCreate(job_fn, NULL, 64 * 1024, prio + 1, -2, false);
}

static void wall_done(void) {
	threadJoin(job.t, U64_MAX);
	threadFree(job.t);
	job.t = NULL;
	const char *name = strrchr(job.path, '/') + 1;
	if (strcmp(name, wall)) wall_load();   // another was picked meanwhile
	else if (!job.px || (!pic_made && !(pic_made = C3D_TexInit(&pic, TEX, TEX, GPU_RGB565)))) {
		pic_on = false;   // the dots, until another is picked
		snprintf(pic_err, sizeof pic_err, "%s", job.px ? "no memory for it" : job.err);
		blog("wallpaper: %s", pic_err);
	} else {
		for (int y = 0; y < job.h; y++) for (int x = 0; x < job.w; x++) ((u16 *)pic.data)[tiled(x, y, TEX)] = job.px[y * job.w + x];
		C3D_TexFlush(&pic);
		C3D_TexSetFilter(&pic, GPU_LINEAR, GPU_LINEAR);
		pic_w = job.w;
		pic_h = job.h;
		pic_on = true;
		blog("wallpaper %s: %dx%d", name, pic_w, pic_h);
	}
	free(job.px);
	job.px = NULL;
}

void desk_back(void) {   // the desktop behind the windows
	C2D_DrawRectSolid(0, DESK_Y, 0.5f, 400, 240 - DESK_Y, C_DESK);
	if (pic_on && !drawn()) {
		float s = fmaxf(400.0f / pic_w, (240.0f - DESK_Y) / pic_h), w = 400 / s, h = (240 - DESK_Y) / s;
		float x = (pic_w - w) / 2, y = (pic_h - h) / 2;
		Tex3DS_SubTexture sub = { w, h, x / TEX, 1 - y / TEX, (x + w) / TEX, 1 - (y + h) / TEX };
		C2D_Image img = { &pic, &sub };
		C2D_DrawParams at = { { 0, DESK_Y, 400, 240 - DESK_Y }, { 0, 0 }, 0.5f, 0 };
		C2D_DrawImage(img, &at, NULL);
		return;
	}
	if (strcmp(wall, "plain"))
		for (int y = DESK_Y + 8; y < 240; y += 16)   // a quiet dot grid
			for (int x = 8; x < 400; x += 16) C2D_DrawRectSolid(x, y, 0.5f, 1, 1, C_DESK2);
	font_text(&font_big, 400 - 6 * 5 - 6, 240 - 14, "BENTO", C_DESK2);
}

// ---- the file
static bool starting(const char *name) { char k[40]; snprintf(k, sizeof k, " %.33s ", name); return strstr(starts, k); }

static void save(void) {
	static char b[SIZE + 1];
	memset(b, '\n', SIZE);
	int n = snprintf(b, SIZE, "theme=%s\nwallpaper=%s\nbrightness=%d\nclock=%d\nchimes=%s\nback=%s\nwindows=%s\nstart=%s",
		THEMES[theme].name, wall, bright, set_h12 ? 12 : 24, set_chime ? "yes" : "no", leaving ? "yes" : "no", set_keep ? "yes" : "no", starts);
	b[n] = '\n';
	changed = 0;
	FILE *f = fopen(SET, "r+b");
	if (!f) f = fopen(SET, "wb");
	bool ok = f && fwrite(b, 1, SIZE, f) == SIZE;
	if (f && fclose(f)) ok = false;
	blog("settings: %s", ok ? "kept" : "can't write");
}

void settings_load(void) {   // before anything is drawn
	char l[1400];
	FILE *f = fopen(SET, "r");
	while (f && fgets(l, sizeof l, f)) {
		l[strcspn(l, "\r\n")] = 0;
		char *v = strchr(l, '=');
		if (!v) continue;
		*v++ = 0;
		if (!strcmp(l, "theme")) { for (int i = 0; i < NTHEMES; i++) if (!strcasecmp(v, THEMES[i].name)) theme = i; }
		else if (!strcmp(l, "wallpaper") && *v && !strpbrk(v, "/\\:")) snprintf(wall, sizeof wall, "%s", v);
		else if (!strcmp(l, "brightness")) bright = *v >= '1' && *v <= '5' ? *v - '0' : 0;
		else if (!strcmp(l, "clock")) set_h12 = !strcmp(v, "12");
		else if (!strcmp(l, "chimes")) set_chime = strcmp(v, "no");
		else if (!strcmp(l, "back")) set_back = !strcmp(v, "yes");
		else if (!strcmp(l, "windows")) set_keep = strcmp(v, "no");
		else if (!strcmp(l, "start")) snprintf(starts, sizeof starts, " %s", v + strspn(v, " "));
	}
	if (f) fclose(f);
	if (starts[strlen(starts) - 1] != ' ') strncat(starts, " ", sizeof starts - strlen(starts) - 1);   // edited by hand
	if (set_back) changed = osGetTime();   // for this start only
	paint();
	if (bright) brightness(bright);
	wall_load();
}

void settings_autostart(void) {   // what the session brought back already isn't started twice
	char b[sizeof starts];
	strcpy(b, starts);
	for (char *p = strtok(b, " "); p; p = strtok(NULL, " ")) {
		char m[96];
		struct stat st;
		snprintf(m, sizeof m, BENTO_DIR "/apps/%.33s/main.lua", p);
		if (session_has(p) || stat(m, &st)) continue;
		blog("start with BENTO: %s", p);
		if (!shell_start(p)) notify("Settings", "too many apps: %s didn't start", p);
	}
}

void settings_tick(void) {   // once a frame
	if (job.t && job.done) wall_done();
	if (changed && osGetTime() - changed > 1000) save();
}

// ponytail: a console turned off inside that program starts BENTO without its chime once
void settings_leave(void) { leaving = true; changed = 1; }

void settings_exit(void) {
	if (changed) save();
	if (job.t) { threadJoin(job.t, U64_MAX); threadFree(job.t); }
	if (lcd) { brightness(0); gspLcdExit(); }
}

// ---- the window
enum { R_THEME, R_WALL, R_BRIGHT, R_CLOCK, R_CHIME, R_KEEP, R_BOOT, R_ABOUT, R_FIXED };   // then the installed apps
static const char *ROWS[] = { "Colors", "Wallpaper", "Brightness", "Clock", "Chimes", "Windows come back", "Power on into BENTO", "About this console" };
static const char *HINTS[] = { "Left and Right change it", "yours go in 3ds/bento/wallpaper (JPEG, PNG)", "Left and Right change it", "Left and Right change it",
	"a tune when BENTO starts, and one at Exit", "holding L while BENTO starts skips it once", "A changes it, and says what it did", "A opens it" };
typedef struct {
	int sel, top;
	char (*walls)[128];
	int nwalls;
	bool boot, was_top, no_lcd, no_dsp;
} Set;

static int by_name(const void *a, const void *b) { return strcasecmp(a, b); }

static void look(Set *s) {   // at the card: the pictures, and whether BENTO is boot.3dsx
	struct stat st;
	s->boot = !stat(BENTO_DIR "/boot", &st);
	s->nwalls = 0;
	DIR *d = opendir(WALLS);
	struct dirent *e;
	while (d && (e = readdir(d))) {
		const char *dot = strrchr(e->d_name, '.');
		if (e->d_name[0] == '.' || !dot || strlen(e->d_name) >= sizeof *s->walls || (strcasecmp(dot, ".jpg") && strcasecmp(dot, ".jpeg") && strcasecmp(dot, ".png"))) continue;
		s->walls = realloc(s->walls, sizeof *s->walls * (s->nwalls + 1));
		strcpy(s->walls[s->nwalls++], e->d_name);
	}
	if (d) closedir(d);
	if (s->nwalls) qsort(s->walls, s->nwalls, sizeof *s->walls, by_name);
}

static int napps(void) { int n = 0; while (menu_app(n)) n++; return n; }

static void set_draw(Win *w) {
	Set *s = w->st;
	int rows = wrows(w) - 1, n = R_FIXED + napps();
	if (s->sel >= n) s->sel = n - 1;
	#define ROW(i) ((i) + ((i) >= R_FIXED ? 2 : 0))   // a gap and a heading before the apps
	if (ROW(s->sel) < s->top) s->top = s->sel ? ROW(s->sel) : 0;
	if (ROW(s->sel) >= s->top + rows) s->top = ROW(s->sel) - rows + 1;
	if (s->sel < R_FIXED && rows >= R_FIXED) s->top = 0;
	for (int i = 0; i < n; i++) {
		int r = ROW(i) - s->top;
		if (r < 0 || r >= rows) continue;
		char v[140];
		switch (i) {
		case R_THEME: strcpy(v, THEMES[theme].name); break;
		case R_WALL: snprintf(v, sizeof v, "%s%s", wall, job.t ? " ..." : ""); break;
		case R_BRIGHT: if (bright) snprintf(v, sizeof v, "%d of 5", bright); else strcpy(v, "as the console has it"); break;
		case R_CLOCK: strcpy(v, set_h12 ? "12 hours" : "24 hours"); break;
		case R_CHIME: strcpy(v, set_chime ? "yes" : "no"); break;
		case R_KEEP: strcpy(v, set_keep ? "yes" : "no"); break;
		case R_BOOT: strcpy(v, s->boot ? "yes" : "no"); break;
		case R_ABOUT: v[0] = 0; break;
		default: strcpy(v, starting(menu_app(i - R_FIXED)) ? "yes" : "no");
		}
		u32 c = i == s->sel ? C_ONSEL : C_INK;
		if (i == s->sel) wbar(w, r, C_SEL);
		wtext(w, 1, r, i < R_FIXED ? ROWS[i] : menu_app(i - R_FIXED), c);
		wtext(w, 23, r, v, c);
	}
	if (R_FIXED + 1 >= s->top) wtext(w, 1, R_FIXED + 1 - s->top < rows ? R_FIXED + 1 - s->top : -1, n > R_FIXED ? "Start with BENTO:" : "No apps installed to start with BENTO.", C_DIM);
	const char *hint = s->sel < R_FIXED ? HINTS[s->sel] : "yes: it opens by itself when BENTO starts";
	bool bad = (s->sel == R_WALL && pic_err[0]) || (s->sel == R_BRIGHT && s->no_lcd) || (s->sel == R_CHIME && s->no_dsp);
	wtext(w, 1, rows, !bad ? hint : s->sel == R_WALL ? pic_err : s->sel == R_CHIME ? "no sound firmware: run DSP1 once" : "this console won't let BENTO change it", bad ? C_ALERT : C_DIM);
}

static void set_change(Set *s, int d) {   // d: 1 on, -1 back, 0 A
	int by = d ? d : 1;
	switch (s->sel) {
	case R_THEME: theme = (theme + by + NTHEMES) % NTHEMES; paint(); break;
	case R_WALL: {   // dots, plain, then the pictures
		int n = s->nwalls + 2, at = !strcmp(wall, "plain") ? 1 : 0;
		for (int i = 0; i < s->nwalls; i++) if (!strcmp(wall, s->walls[i])) at = i + 2;
		at = (at + by + n) % n;
		snprintf(wall, sizeof wall, "%s", at == 0 ? "dots" : at == 1 ? "plain" : s->walls[at - 2]);
		wall_load();
		break;
	}
	case R_BRIGHT: bright = (bright + by + 6) % 6; s->no_lcd = !brightness(bright); if (s->no_lcd) bright = 0; break;
	case R_CLOCK: set_h12 = !set_h12; break;
	case R_CHIME: set_chime = !set_chime; s->no_dsp = set_chime && !chime(true); break;   // on: this is it
	case R_KEEP: set_keep = !set_keep; break;
	case R_BOOT: if (!d) shell_open(s->boot ? "boot off" : "boot on"); return;
	case R_ABOUT: if (!d) about_open(); return;
	default: {
		const char *name = menu_app(s->sel - R_FIXED);
		if (!name) return;
		char k[40];
		snprintf(k, sizeof k, " %.33s ", name);
		char *p = strstr(starts, k);
		if (p) memmove(p + 1, p + strlen(k), strlen(p + strlen(k)) + 1);   // one of its spaces stays
		else if (strlen(starts) + strlen(k) < sizeof starts) strcat(starts, k + 1);
	}
	}
	blog("settings: %s, wallpaper %s, brightness %d, clock %d, chimes %d, windows %d, start%s", THEMES[theme].name, wall, bright, set_h12 ? 12 : 24, set_chime, set_keep, starts);
	changed = osGetTime();
}

static void set_key(Win *w, int k) {
	Set *s = w->st;
	int n = R_FIXED + napps();
	if (k == K_UP && s->sel) s->sel--;
	else if (k == K_DOWN && s->sel < n - 1) s->sel++;
	else if (k == K_LEFT) set_change(s, -1);
	else if (k == K_RIGHT) set_change(s, 1);
	else if (k == K_ENTER) set_change(s, 0);
}

static void set_tick(Win *w) {   // the card is looked at when the window comes to the front
	Set *s = w->st;
	bool top = w == wm_top();
	if (top && !s->was_top) look(s);
	s->was_top = top;
}

static void set_close(Win *w) { Set *s = w->st; free(s->walls); free(s); }
static const App SETTINGS = { set_draw, set_key, set_close, NULL, set_tick };

void settings_open(void) {
	for (int i = 0; i < nwins; i++) if (wins[i]->app == &SETTINGS) { wm_focus(wins[i]); return; }
	mkdir(WALLS, 0777);   // somewhere to put a picture
	wm_cmd(wm_open(&SETTINGS, calloc(1, sizeof(Set)), "Settings", 260, 200), "settings");
}
