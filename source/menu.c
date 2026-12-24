// MENU: the launcher on the bottom screen. The first page is BENTO's own tiles, the others the installed packages.
// An icon is 12 lines of 12 characters (apps/<name>/icon.txt, or one below), each a 2x2 block:
//   # ink   r red   b blue   y yellow   g green   w white   d grey   anything else: nothing
#include "bento.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PER 9
#define TILE_W 100
#define TILE_H 52
#define TAB_Y 197
#define TAB_W 62
typedef char Icon[12][13];
typedef struct { char name[33], what[24]; Icon icon; } Tile;

static const Icon FOLDER = { "............", ".####.......", "#yyyy######.", "#yyyyyyyyyy#", "############", "#yyyyyyyyyy#",
	"#yyyyyyyyyy#", "#yyyyyyyyyy#", "#yyyyyyyyyy#", "#yyyyyyyyyy#", "############", "............" };
static const Icon ANY = { "############", "#rrrrrrrrrr#", "############", "#wwwwwwwwww#", "#wddddddwww#", "#wwwwwwwwww#",
	"#wdddddddww#", "#wwwwwwwwww#", "#wddddwwwww#", "#wwwwwwwwww#", "############", "............" };
static const Tile SYS[PER] = {   // main.c's launch() goes by these places
	{ "Files", "the SD card", { "............", ".####.......", "#yyyy######.", "#yyyyyyyyyy#", "############", "#yyyyyyyyyy#",
		"#yyyyyyyyyy#", "#yyyyyyyyyy#", "#yyyyyyyyyy#", "#yyyyyyyyyy#", "############", "............" } },
	{ "3DS apps", "sdmc:/3ds", { "############", "#bbbbbbbbbb#", "#bbbbbbbbbb#", "#bbbbbbbbbb#", "#bbbbbbbbbb#", "############",
		"############", "#d#wwwwww#r#", "###wwwwww###", "#d#wwwwww#r#", "############", "............" } },
	{ "Shell", "Lua and files", { "############", "#g##########", "##g#########", "###g########", "##g#########", "#g##yyyy####",
		"############", "############", "############", "############", "############", "............" } },
	{ "Notes", "a scratch file", { ".########...", ".#wwwwww##..", ".#wwwwww###.", ".#wddddwww#.", ".#wwwwwwww#.", ".#wddddddw#.",
		".#wwwwwwww#.", ".#wddddddw#.", ".#wwwwwwww#.", ".#wdddwwww#.", ".#wwwwwwww#.", ".##########." } },
	{ "Trash", "what you deleted", { "....####....", "....#..#....", ".##########.", "............", ".##########.", ".#dd#dd#dd#.",
		".#dd#dd#dd#.", ".#dd#dd#dd#.", ".#dd#dd#dd#.", ".#dd#dd#dd#.", ".#dd#dd#dd#.", ".##########." } },
	{ "Packages", "get more apps", { "............", "....####....", "..##yyyy##..", "##yyyyyyyy##", "#y##yyyy##y#", "#yyy####yyy#",
		"#yyyy##yyyy#", "#yyyy##yyyy#", "#yyyy##yyyy#", "##yyy##yyy##", "..##y##y##..", "....####...." } },
	{ "Settings", "colors, wallpaper", { "............", "..yy........", "##yy########", "..yy........", "............", ".......rr...",
		"#######rr###", ".......rr...", "............", "....bb......", "####bb######", "....bb......" } },
	{ "Tasks", "what's running", { "############", "#rrrrrrrrrr#", "############", "#wwwwwwwwww#", "#wggwddddww#", "#wwwwwwwwww#",
		"#wggwdddwww#", "#wwwwwwwwww#", "#wyywddddww#", "#wwwwwwwwww#", "############", "............" } },
	{ "Exit", "back to HOME", { ".....rr.....", ".....rr.....", "..rr.rr.rr..", ".rr..rr..rr.", ".rr..rr..rr.", "rr...rr...rr",
		"rr........rr", "rr........rr", ".rr......rr.", ".rrr....rrr.", "..rrrrrrrr..", "....rrrr...." } },
};

static Tile *apps;
static int napps, loaded;
static bool stale = true;
int menu_page;

static int by_name(const void *a, const void *b) { return strcmp(((const Tile *)a)->name, ((const Tile *)b)->name); }

static void scan(void) {   // every folder in apps/ but a half-installed one (pkg builds it as <name>.new)
	u64 t0 = osGetTime();
	stale = false;
	napps = loaded = 0;
	DIR *d = opendir(BENTO_DIR "/apps");
	struct dirent *e;
	while (d && (e = readdir(d))) {
		size_t l = strlen(e->d_name);
		if (e->d_type != DT_DIR || e->d_name[0] == '.' || l >= sizeof apps->name || (l > 4 && !strcmp(e->d_name + l - 4, ".new"))) continue;
		apps = realloc(apps, sizeof(Tile) * (napps + 1));
		Tile *t = &apps[napps++];
		memset(t, 0, sizeof *t);
		strcpy(t->name, e->d_name);
		memcpy(t->icon, ANY, sizeof ANY);
	}
	if (d) closedir(d);
	qsort(apps, napps, sizeof(Tile), by_name);
	blog("menu: %d apps in %llu ms", napps, osGetTime() - t0);
}

static void load(Tile *t) {   // its line and its icon; one tile a frame, so a slow card doesn't hold up the desktop
	char p[128], line[64];
	snprintf(p, sizeof p, BENTO_DIR "/apps/%s/ABOUT", t->name);
	FILE *f = fopen(p, "r");
	if (f) {   // "plays MP3 and Ogg: music [folder...]": what's before the colon
		if (fgets(line, sizeof line, f)) snprintf(t->what, 19, "%.*s", (int)strcspn(line, ":;(\r\n"), line);
		fclose(f);
	}
	snprintf(p, sizeof p, BENTO_DIR "/apps/%s/icon.txt", t->name);
	if ((f = fopen(p, "r"))) {
		memset(t->icon, 0, sizeof t->icon);
		for (int r = 0; r < 12 && fgets(line, sizeof line, f); r++) snprintf(t->icon[r], 13, "%.*s", (int)strcspn(line, "\r\n"), line);
		fclose(f);
	}
}

void menu_rescan(void) { stale = true; }
const char *menu_app(int i) { if (stale) scan(); return i >= 0 && i < napps ? apps[i].name : NULL; }

static int pages(void) { return 1 + (napps ? (napps + PER - 1) / PER : 1); }

static void draw_icon(const Icon ic, float x, float y) {
	for (int r = 0; r < 12; r++)
		for (int c = 0; c < 12 && ic[r][c];) {   // one rect for each run of a color
			int n = 1;
			char k = ic[r][c];
			while (c + n < 12 && ic[r][c + n] == k) n++;
			u32 col = k == '#' ? C_INK : k == 'r' ? C_TITLE : k == 'b' ? C_DIR : k == 'y' ? C_SEL : k == 'g' ? C_GREEN : k == 'w' ? C_WHITE : k == 'd' ? C_DIM : 0;
			if (col) C2D_DrawRectSolid(x + c * 2, y + r * 2, 0.5f, n * 2, 2, col);
			c += n;
		}
}

static void tile_pos(int i, int *x, int *y) { *x = 7 + (i % 3) * (TILE_W + 4); *y = 26 + (i / 3) * (TILE_H + 4); }

static int page_tiles(const Tile **t) {   // the tiles showing: how many
	if (menu_page >= pages()) menu_page = pages() - 1;
	if (menu_page == 0) { *t = SYS; return PER; }
	int at = (menu_page - 1) * PER;
	*t = apps + at;
	return napps - at < PER ? napps - at : PER;
}

void menu_draw(void) {
	if (stale) scan();
	if (menu_page && loaded < napps) load(&apps[loaded++]);
	const Tile *t;
	int n = page_tiles(&t);
	for (int i = 0; i < n; i++) {
		int x, y;
		tile_pos(i, &x, &y);
		C2D_DrawRectSolid(x + 2, y + 2, 0.5f, TILE_W, TILE_H, C_SHADOW);
		C2D_DrawRectSolid(x, y, 0.5f, TILE_W, TILE_H, C_WIN);
		draw_icon(t[i].icon, x + 6, y + 7);
		font_textn(&font_big, x + 36, y + 14, t[i].name, C_INK, 10);
		font_text(&font_small, x + 6, y + 38, t[i].what, C_DIM);
	}
	if (menu_page && !napps) {
		draw_icon(FOLDER, 148, 70);
		font_text(&font_big, 76, 104, "No apps installed yet.", C_BARTEXT);
		font_text(&font_small, 92, 120, "Packages, on page one, gets some.", C_DIM);
	}
	for (int p = 0; p < pages(); p++) {   // ponytail: five tabs fit, so 36 apps; arrows when someone has more
		char l[16];
		if (p < 2) strcpy(l, p ? "Apps" : "BENTO"); else snprintf(l, sizeof l, "Apps %d", p);
		C2D_DrawRectSolid(7 + p * TAB_W, TAB_Y, 0.5f, TAB_W - 4, 18, p == menu_page ? C_SEL : C_TITLE_OFF);
		font_text(&font_small, 7 + p * TAB_W + (TAB_W - 4 - 5 * (int)strlen(l)) / 2, TAB_Y + 5, l, p == menu_page ? C_ONSEL : C_WHITE);
	}
}

int menu_tap(int x, int y) {   // one of BENTO's own tiles (its place), MENU_APP when it started an app, or MENU_NONE
	if (y >= TAB_Y - 1 && y < TAB_Y + 19 && x >= 7 && (x - 7) / TAB_W < pages()) { menu_page = (x - 7) / TAB_W; return MENU_NONE; }
	const Tile *t;
	int n = page_tiles(&t);
	for (int i = 0; i < n; i++) {
		int tx, ty;
		tile_pos(i, &tx, &ty);
		if (x < tx || x >= tx + TILE_W || y < ty || y >= ty + TILE_H) continue;
		if (menu_page == 0) return i;
		blog("launch %s", t[i].name);
		return shell_start(t[i].name) ? MENU_APP : MENU_FULL;
	}
	return MENU_NONE;
}
