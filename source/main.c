// BENTO: a small desktop for the 3DS (see bento.h for the shape of it).
// Buttons: D-pad/A/B = arrows/Enter/Back to the focused window, L/R = previous/next window, circle pad = move it,
// SELECT = maximize, X = close, Y = keyboard on/off, START = the menu.
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include "bento.h"
#define BETALINE_IMPL
#include "betaline.h"

enum { P_MENU, P_DESK, P_KEYS, P_COUNT, P_MUSIC = P_COUNT };   // P_COUNT: the ones with a taskbar button
static const char *PANELS[] = { "MENU", "DESK", "KEYS", "MUSIC" };
static int panel = P_MENU, panel_before_menu = P_DESK;
static C3D_RenderTarget *top, *bot;
static bool quit_now;
static FILE *logfile;

bool bento_trace;

void blog(const char *fmt, ...) {
	char line[256];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line, sizeof line, fmt, ap);
	va_end(ap);
	beta_log("%s", line);
	if (logfile) { fprintf(logfile, "%llu %s\n", (unsigned long long)osGetTime(), line); fflush(logfile); }
}

static void set_panel(int p) {
	if (p == P_MENU && panel != P_MENU) panel_before_menu = panel;
	panel = p;
}

int ui_panel(int p) { if (p >= 0 && p < P_COUNT) set_panel(p); return panel; }
void ui_desk(void) { set_panel(P_DESK); }

// ---- MENU: what BENTO's own tiles do (menu.c has them in this order, and starts the packages' ones itself)
static bool ended;   // the session is kept already

void ui_close_all(void) {   // unsaved work stays open (its window says so)
	for (int w = nwins - 1; w >= 0; w--) if (w < nwins) wm_try_close(wins[w]);
}

static void launch(int i) {
	static const char *NAMES[] = { "Files", "3DS apps", "Shell", "Notes", "Trash", "Packages", "Settings", "Tasks", "Exit" };
	blog("launch %s", NAMES[i]);
	switch (i) {
	case 0: files_open("sdmc:/"); break;
	case 1: files_open("sdmc:/3ds"); break;
	case 2: shell_open(NULL); return;                  // these three bring up the keyboard
	case 3: editor_open(BENTO_DIR "/notes.txt"); return;
	case 4: files_open(TRASH); break;
	case 5: shell_open("pkg"); return;
	case 6: settings_open(); break;
	case 7: tasks_open(); set_panel(P_DESK); return;   // its buttons are there
	case 8:   // Exit goes only when everything closed
		session_end();   // with the windows still there
		ui_close_all();
		if (!nwins) quit_now = ended = true;
		else set_panel(P_DESK);
		return;
	}
	set_panel(panel_before_menu);
}

void ui_want_keys(void) { set_panel(P_KEYS); }

// ---- launching a .3dsx: Luma3DS's homebrew loader (the "hb:ldr" port) is told the file and its argv, then BENTO
// restarts its own title, which the loader turns into that program, as the Homebrew Launcher does. Not in Azahar.
static char launch_path[256];
char self_path[256] = "sdmc:/3ds/bento.3dsx";   // ours, from argv[0] when the loader gives one
#define BOOT_3DSX "sdmc:/boot.3dsx"             // what the loader starts when nobody told it what: after a program ends, or at power-on

static Result hbldr_buf(Handle h, u32 cmd, const void *buf, u32 size) {
	u32 *c = getThreadCommandBuffer();
	c[0] = IPC_MakeHeader(cmd, 0, 2);
	c[1] = IPC_Desc_StaticBuffer(size, cmd == 2 ? 0 : 1);
	c[2] = (u32)buf;
	Result r = svcSendSyncRequest(h);
	return R_SUCCEEDED(r) ? (Result)c[1] : r;
}

static bool launch_check(const char *path, bool back, char *err, size_t n) {
	struct stat st;
	size_t l = strlen(path);
	if (l < 6 || strcasecmp(path + l - 5, ".3dsx") || stat(path, &st)) { snprintf(err, n, "not a .3dsx: %s", path); return false; }
	for (int i = nwins - 1; i >= 0; i--)   // unsaved work blocks it (and its window says so)
		if (wins[i]->app->closing && !wins[i]->app->closing(wins[i])) { snprintf(err, n, "save or close %.40s first", wins[i]->title); wm_focus(wins[i]); return false; }
	Handle h;
	if (R_FAILED(svcConnectToPort(&h, "hb:ldr"))) { snprintf(err, n, "launching needs Luma3DS's homebrew loader (not in an emulator)"); return false; }
	static u32 argv[0x400 / 4];   // the Homebrew Launcher's layout: argc, then the strings one after another
	memset(argv, 0, sizeof argv);
	argv[0] = back ? 2 : 1;   // back: our own path as argv[1], so a program that knows it can start BENTO again
	int l1 = snprintf((char *)&argv[1], sizeof argv - 4, "%s", path);
	if (back) snprintf((char *)&argv[1] + l1 + 1, sizeof argv - 5 - l1, "%s", self_path);
	const char *target = strncmp(path, "sdmc:", 5) ? path : path + 5;
	Result r = hbldr_buf(h, 2, target, strlen(target) + 1);
	if (R_SUCCEEDED(r)) r = hbldr_buf(h, 3, argv, sizeof argv);
	svcCloseHandle(h);
	if (R_FAILED(r)) { snprintf(err, n, "the loader said no (%08lx)", r); return false; }
	snprintf(launch_path, sizeof launch_path, "%s", path);   // the main loop closes up and goes
	blog("launch %s", path);
	if (back || !strcasecmp(self_path, BOOT_3DSX)) settings_leave();
	return true;
}

bool ui_launch(const char *path, bool back, char *err, size_t n) {
	if (launch_check(path, back, err, n)) return true;
	blog("launch refused: %s", err);
	return false;
}

// ---- the screens
static void status_bar(void) {
	C2D_DrawRectSolid(0, 0, 0.5f, 400, DESK_Y, C_BAR);
	font_text(&font_small, 4, 2, "BENTO", C_SEL);
	Win *w = wm_top();
	char m[64];
	bool music = music_now(m, sizeof m);   // the song shares the bar with the window's title
	if (w) font_textn(&font_small, 40, 2, w->title, C_BARTEXT, music ? 20 : 44);
	time_t t = time(NULL);
	struct tm *tm = gmtime(&t);   // the 3DS clock is local time already
	u8 batt = 0, charging = 0;
	PTMU_GetBatteryLevel(&batt);
	PTMU_GetBatteryChargeState(&charging);
	char s[48];
	if (set_h12) snprintf(s, sizeof s, "%d:%02d %s", (tm->tm_hour + 11) % 12 + 1, tm->tm_min, tm->tm_hour < 12 ? "am" : "pm");
	else snprintf(s, sizeof s, "%02d:%02d", tm->tm_hour, tm->tm_min);
	int x = 400 - 4 - 5 * (int)strlen(s);
	font_text(&font_small, x, 2, s, C_BARTEXT);
	x -= 31;   // battery: five cells
	C2D_DrawRectSolid(x, 3, 0.5f, 22, 7, C_DIM);
	C2D_DrawRectSolid(x + 22, 5, 0.5f, 2, 3, C_DIM);
	for (int i = 0; i < 5; i++) C2D_DrawRectSolid(x + 1 + i * 4, 4, 0.5f, 3, 5, i < batt ? (charging ? C_SEL : C_BARTEXT) : C_BAR);
	x -= 18;   // wifi: three bars
	int wifi = osGetWifiStrength();
	for (int i = 0; i < 3; i++) C2D_DrawRectSolid(x + i * 4, 9 - 2 * (i + 1), 0.5f, 3, 2 * (i + 1) + 1, i < wifi ? C_BARTEXT : C_DIM);
	if (music) font_textn(&font_small, 150, 2, m, C_SEL, (x - 152) / 5);
}

#define MUSIC_X 296   // the music button, at the taskbar's right end while a song is on

static void taskbar(void) {
	C2D_DrawRectSolid(0, 0, 0.5f, 320, 20, C_BAR);
	for (int i = 0; i < P_COUNT; i++) {
		C2D_DrawRectSolid(2 + i * 40, 2, 0.5f, 38, 16, panel == i ? C_SEL : C_TITLE_OFF);
		font_text(&font_small, 2 + i * 40 + 9, 6, PANELS[i], panel == i ? C_ONSEL : C_WHITE);
	}
	char m[64];
	bool music = music_now(m, sizeof m);
	if (music) {   // the music button: the MUSIC panel
		C2D_DrawRectSolid(MUSIC_X, 2, 0.5f, 318 - MUSIC_X, 16, panel == P_MUSIC ? C_SEL : C_TITLE_OFF);
		font_text(&font_small, MUSIC_X + 8, 6, "\xe2\x99\xaa", panel == P_MUSIC ? C_ONSEL : C_WHITE);
	}
	int x0 = 124, n = nwins, bw = n ? ((music ? MUSIC_X : 320) - x0 - 2) / n : 0;
	if (bw > 64) bw = 64;
	for (int i = 0; i < n; i++) {   // one button per window, oldest first
		Win *w = wins[i];
		bool f = i == n - 1;
		C2D_DrawRectSolid(x0 + i * bw, 2, 0.5f, bw - 2, 16, f ? C_TITLE : C_DESK);
		font_textn(&font_small, x0 + i * bw + 3, 6, w->title, C_WHITE, (bw - 6) / 5);
	}
}

static Win *taskbar_wins[MAX_WIN];   // the order at the last draw, so a tap hits what was shown

static void taskbar_tap(int x) {
	if (x < 122) { int p = x / 40; if (p < P_COUNT) set_panel(p == P_MENU && panel == P_MENU ? panel_before_menu : p); return; }
	char m[64];
	bool music = music_now(m, sizeof m);
	if (music && x >= MUSIC_X) { set_panel(panel == P_MUSIC ? P_DESK : P_MUSIC); return; }
	int n = nwins, bw = n ? ((music ? MUSIC_X : 320) - 124 - 2) / n : 0;
	if (bw > 64) bw = 64;
	int i = bw ? (x - 124) / bw : -1;
	if (i >= 0 && i < n) wm_focus(taskbar_wins[i]);
}

// ---- MUSIC: what's playing, a bar to tap or drag to a place in it, the buttons and the volume
#define BAR_X 12
#define BAR_W 296
#define BAR_Y 72
#define BTN_Y 108
#define VOL_Y 158
static const char *MBTN[] = { "|<", "-15", "||", "+30", ">|", "stop" };
static float seek_to = -1;   // the bar while it's being dragged: where the song goes when the stylus lifts

static void clock_str(char *s, size_t n, float t) {
	int x = t;
	if (x >= 3600) snprintf(s, n, "%d:%02d:%02d", x / 3600, x / 60 % 60, x % 60);
	else snprintf(s, n, "%d:%02d", x / 60, x % 60);
}

static void music_panel(void) {
	char name[64], a[24], b[24];
	float pos, len;
	int idx, cnt, st = music_info(name, sizeof name, &pos, &len, &idx, &cnt);
	if (!st) {
		font_text(&font_big, BAR_X, 40, "Nothing playing.", C_WHITE);
		font_text(&font_small, BAR_X, 58, "Music and Deadzone play here.", C_DIM);
		return;
	}
	font_textn(&font_big, BAR_X, 32, name, C_WHITE, BAR_W / 6);
	snprintf(a, sizeof a, "%d of %d", idx, cnt);
	font_text(&font_small, BAR_X, 48, st == 1 ? "loading..." : a, C_DIM);
	float at = seek_to >= 0 ? seek_to : pos, f = len > 0 ? at / len : 0;
	if (f > 1) f = 1;
	C2D_DrawRectSolid(BAR_X, BAR_Y, 0.5f, BAR_W, 10, C_BAR);
	C2D_DrawRectSolid(BAR_X, BAR_Y, 0.5f, BAR_W * f, 10, C_SEL);
	C2D_DrawRectSolid(BAR_X + BAR_W * f - 2, BAR_Y - 4, 0.5f, 4, 18, C_WHITE);
	clock_str(a, sizeof a, at);
	clock_str(b, sizeof b, len);
	font_text(&font_small, BAR_X, BAR_Y + 16, a, C_BARTEXT);
	font_text(&font_small, BAR_X + BAR_W - 5 * strlen(b), BAR_Y + 16, b, C_BARTEXT);
	for (int i = 0; i < 6; i++) {
		int x = BAR_X + i * 50;
		const char *l = i == 2 && st == 3 ? ">" : MBTN[i];
		C2D_DrawRectSolid(x, BTN_Y, 0.5f, 46, 34, i == 2 ? C_SEL : C_WIN);
		font_text(&font_big, x + 23 - 3 * strlen(l), BTN_Y + 12, l, i == 2 ? C_ONSEL : C_INK);
	}
	C2D_DrawRectSolid(BAR_X, VOL_Y, 0.5f, 46, 28, C_WIN);
	C2D_DrawRectSolid(BAR_X + BAR_W - 46, VOL_Y, 0.5f, 46, 28, C_WIN);
	font_text(&font_big, BAR_X + 20, VOL_Y + 9, "-", C_INK);
	font_text(&font_big, BAR_X + BAR_W - 26, VOL_Y + 9, "+", C_INK);
	snprintf(a, sizeof a, "volume %d%%", (int)(music_volume(0) * 100 + 0.5f));
	font_text(&font_big, BAR_X + BAR_W / 2 - 3 * strlen(a), VOL_Y + 9, a, C_WHITE);
}

static void music_touch(bool down, bool held, int x, int y) {   // every frame on this panel, touched or not
	char name[8];
	float pos, len;
	int idx, cnt, st = music_info(name, sizeof name, &pos, &len, &idx, &cnt);
	if (!held) { if (seek_to >= 0 && st) music_seek(seek_to); seek_to = -1; return; }
	if (st && len > 0 && (seek_to >= 0 || (down && y >= BAR_Y - 12 && y < BAR_Y + 24))) {
		float f = (x - BAR_X) / (float)BAR_W;
		seek_to = (f < 0 ? 0 : f > 1 ? 1 : f) * len;
		return;
	}
	if (!down || !st) return;
	if (y >= BTN_Y && y < BTN_Y + 34 && x >= BAR_X && x < BAR_X + 300) switch ((x - BAR_X) / 50) {
		case 0: if (pos > 3) music_seek(0); else music_skip(-1); break;   // back to the start, then the song before
		case 1: music_seek(pos - 15); break;
		case 2: music_toggle(); break;
		case 3: music_seek(pos + 30); break;
		case 4: music_skip(1); break;
		case 5: music_stop(); break;
	}
	if (y >= VOL_Y && y < VOL_Y + 28 && x < BAR_X + 46) music_volume(-0.25f);
	if (y >= VOL_Y && y < VOL_Y + 28 && x >= BAR_X + BAR_W - 46) music_volume(0.25f);
}

#define ACT_Y 208    // the focused window's buttons under DESK
static int act_w(Win *w) {   // how wide they are: up to six share the screen; 0: it has none
	int n = 0;
	while (w && w->app->button && n < 6 && w->app->button(w, n, false)) n++;
	return n ? n < 3 ? 106 : 320 / n : 0;
}
static bool apps_full, splashing;

static void render(void) {
	C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
	if (splashing) { splash_draw(top, bot); C3D_FrameEnd(0); return; }
	C2D_TargetClear(top, C_DESK);
	C2D_SceneBegin(top);
	wm_draw();
	if (!(wm_top() && wm_top()->book)) { status_bar(); notices_draw(); }   // a page has the whole screen
	C2D_TargetClear(bot, C_DESK);
	C2D_SceneBegin(bot);
	memcpy(taskbar_wins, wins, sizeof wins);
	taskbar();
	const char *hint = "";
	if (panel == P_MENU) {
		menu_draw();
		hint = apps_full ? "too many apps are running: close one first." : "tap to open.  START closes the menu.";
	} else if (panel == P_MUSIC) {
		music_panel();
		hint = "tap or drag the bar to jump.";
	} else if (panel == P_DESK) {
		desk_draw(24);
		hint = nwins ? "drag to move, corner to resize, double-tap a title" : "no windows. START for the menu.";
	} else {
		kbd_draw();
		hint = "keys go to the focused window.  Y hides.";
	}
	Win *t = wm_top();
	int aw = panel == P_DESK ? act_w(t) : 0;
	if (aw) {   // the focused window's buttons, where the hints are otherwise
		const char *l;
		for (int i = 0; (l = t->app->button(t, i, false)); i++) {
			C2D_DrawRectSolid(1 + i * aw, ACT_Y, 0.5f, aw - 2, 240 - ACT_Y - 1, C_WIN);
			font_text(&font_big, 1 + i * aw + (aw - 2 - 6 * (int)strlen(l)) / 2, ACT_Y + 11, l, C_INK);
		}
	} else {
		C2D_DrawRectSolid(0, 240 - 22, 0.5f, 320, 22, C_BAR);
		font_text(&font_small, 4, 240 - 20, hint, C_BARTEXT);
		font_text(&font_small, 4, 240 - 10, "L/R window  \xe2\x97\x8b move  SEL max  X close  Y keys", C_DIM);
	}
	C3D_FrameEnd(0);
}

// ---- "shot <name>": both screens out of the framebuffers into BENTO_DIR/shots/<name>.bmp (400x480, top over
// bottom), from GIBSON POCKET. Rendered twice so both buffers hold the frame.
static void dump_shot(const char *name) {
	render();
	render();
	gspWaitForVBlank();
	mkdir(BENTO_DIR "/shots", 0777);
	char path[160];
	snprintf(path, sizeof path, BENTO_DIR "/shots/%s.bmp", name);
	FILE *f = fopen(path, "wb");
	if (!f) return;
	const int W = 400, H = 480, row = W * 3;
	u8 hdr[54] = { 'B', 'M' };
	u32 size = 54 + row * H;
	memcpy(hdr + 2, &size, 4);
	hdr[10] = 54; hdr[14] = 40;
	memcpy(hdr + 18, &W, 4);
	int negh = -H;   // top-down rows
	memcpy(hdr + 22, &negh, 4);
	hdr[26] = 1; hdr[28] = 24;
	fwrite(hdr, 1, 54, f);
	u8 *line = malloc(row);
	u8 *top_fb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL), *bot_fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
	for (int y = 0; y < H; y++) {
		memset(line, 0, row);
		bool is_top = y < 240;
		int sy = is_top ? y : y - 240, w = is_top ? 400 : 320, ox = is_top ? 0 : 40;
		u8 *fb = is_top ? top_fb : bot_fb;
		for (int x = 0; x < w; x++) memcpy(line + (ox + x) * 3, fb + (x * 240 + (239 - sy)) * 3, 3);   // 240-tall columns, BGR
		fwrite(line, 1, row, f);
	}
	free(line);
	fclose(f);
}

// ---- the autopilot: BENTO_DIR/auto.txt, one command a line, for driving it in Azahar
//   wait <ms> | button <A|B|X|Y|L|R|START|SELECT|UP|DOWN|LEFT|RIGHT> | tap <x> <y> | drag <x0> <y0> <x1> <y1>
//   type <text> | key <label> | panel <MENU|DESK|KEYS> | shot <name> | idle (until no shell is busy, 60 s at most) | quit
static char **auto_lines;
static int auto_n, auto_at;
static u64 auto_wait_until;
static u32 auto_down;
static int drag_f = -1, drag[4];
static bool auto_tap;
static int auto_tx, auto_ty;

static void auto_load(void) {
	FILE *f = fopen(BENTO_DIR "/auto.txt", "r");
	if (!f) return;
	char line[256];
	while (fgets(line, sizeof line, f)) {
		line[strcspn(line, "\r\n")] = 0;
		if (!line[0] || line[0] == '#') continue;
		auto_lines = realloc(auto_lines, sizeof(char *) * (auto_n + 1));
		auto_lines[auto_n++] = strdup(line);
	}
	fclose(f);
	blog("autopilot %d lines", auto_n);
	bento_trace = auto_n > 0;
}

static u32 button_bit(const char *s) {
	static const struct { const char *n; u32 k; } B[] = { { "A", KEY_A }, { "B", KEY_B }, { "X", KEY_X }, { "Y", KEY_Y },
		{ "L", KEY_L }, { "R", KEY_R }, { "START", KEY_START }, { "SELECT", KEY_SELECT }, { "UP", KEY_DUP },
		{ "DOWN", KEY_DDOWN }, { "LEFT", KEY_DLEFT }, { "RIGHT", KEY_DRIGHT } };
	for (unsigned i = 0; i < sizeof B / sizeof *B; i++) if (!strcasecmp(s, B[i].n)) return B[i].k;
	return 0;
}

static void auto_step(void) {
	if (auto_at >= auto_n || drag_f >= 0 || osGetTime() < auto_wait_until) return;
	if (splashing && strncmp(auto_lines[auto_at], "wait", 4) && strncmp(auto_lines[auto_at], "shot splash", 11)) return;   // the rest is for the desktop
	static u64 idle_until;
	if (!strncmp(auto_lines[auto_at], "idle", 4)) {
		if (!idle_until) idle_until = osGetTime() + 60000;
		if (shells_busy && osGetTime() < idle_until) return;
		blog("auto: idle%s", shells_busy ? " TIMEOUT" : "");
		idle_until = 0;
		auto_at++;
		return;
	}
	char *l = auto_lines[auto_at++], cmd[16] = "", arg[200] = "";
	sscanf(l, "%15s %199[^\n]", cmd, arg);
	blog("auto: %s", l);
	if (!strcmp(cmd, "wait")) auto_wait_until = osGetTime() + atoi(arg);
	else if (!strcmp(cmd, "button")) auto_down |= button_bit(arg);
	else if (!strcmp(cmd, "tap")) { auto_tap = true; sscanf(arg, "%d %d", &auto_tx, &auto_ty); }
	else if (!strcmp(cmd, "drag")) { sscanf(arg, "%d %d %d %d", &drag[0], &drag[1], &drag[2], &drag[3]); drag_f = 0; }
	else if (!strcmp(cmd, "type")) for (char *p = arg; *p; p++) { char c[2] = { *p, 0 }; kbd_press(c); }
	else if (!strcmp(cmd, "key")) kbd_press(arg);
	else if (!strcmp(cmd, "panel")) { for (int i = 0; i <= P_MUSIC; i++) if (!strcasecmp(arg, PANELS[i])) set_panel(i); }
	else if (!strcmp(cmd, "shot")) {
		dump_shot(arg);
		Win *w = wm_top();
		blog("shot %s (%d windows, top: %s at %d,%d %dx%d)", arg, nwins, w ? w->title : "-", w ? w->x : 0, w ? w->y : 0, w ? w->w : 0, w ? w->h : 0);
		auto_wait_until = osGetTime() + 300;
	}
	else if (!strcmp(cmd, "quit")) quit_now = true;
}

static void watch(void) {   // once a frame: what's worth a notice when nobody asked
	files_watch();
	net_watch();
	static int frame;
	static bool low;
	u8 batt = 5, charging = 0;
	if (frame++ % 120 || R_FAILED(PTMU_GetBatteryLevel(&batt)) || R_FAILED(PTMU_GetBatteryChargeState(&charging))) return;
	bool now = batt <= 1 && !charging;
	if (now && !low) notify("Battery", "nearly empty: save your work and plug it in");
	low = now;
}

int main(int argc, char **argv) {
	u64 t0 = osGetTime();
	if (argc > 0 && strstr(argv[0], ".3dsx")) snprintf(self_path, sizeof self_path, "%s", argv[0]);
	gfxInitDefault();
	osSetSpeedupEnable(true);
	cfguInit();
	ptmuInit();
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
	C2D_Init(8192);
	C2D_Prepare();
	C2D_SetTintMode(C2D_TintMult);   // the glyph atlas is white: multiply gives exactly the color
	top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
	bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
	u64 t_screens = osGetTime() - t0;
	beta_init("bento");
	mkdir("sdmc:/3ds", 0777);
	mkdir(BENTO_DIR, 0777);
	logfile = fopen(BENTO_DIR "/log.txt", "w");
	blog("BENTO " BENTO_VER);
	blog("start: screens %llu ms, logs %llu ms", t_screens, osGetTime() - t0);
	settings_load();
	font_init();
	kbd_init();
	splash_start(true);
	splashing = true;
	render();
	blog("start: fonts %llu ms", osGetTime() - t0);
	net_init();
	blog("start: net %llu ms", osGetTime() - t0);
	hidSetRepeatParameters(24, 4);   // frames: start after 0.4 s, then 15 a second
	auto_load();
	hidScanInput();
	bool skip = hidKeysHeld() & KEY_L;
	if (!session_start(skip)) files_open("sdmc:/");
	if (!skip && !session_bad) settings_autostart();
	blog("start: windows %llu ms", osGetTime() - t0);
	if (!strcasecmp(self_path, BOOT_3DSX)) shell_start("boot check");   // a newer BENTO in 3ds/ replaces this copy

	bool touching = false, on_desk = false;   // on_desk: this touch began on the desktop in miniature
	u64 last_frame = osGetTime();
	while (aptMainLoop() && !quit_now) {
		hidScanInput();
		if (splashing) {   // the windows open behind it
			if (hidKeysDown()) splash_end();
			touching = hidKeysHeld() & KEY_TOUCH;   // the tap that skips it isn't one on the desktop
			auto_step();
			wm_tick();
			shell_tick_bg();
			splashing = splash_up();
			render();
			last_frame = osGetTime();
			continue;
		}
		u32 adown = auto_down, down = hidKeysDown() | adown;
		auto_down = 0;
		circlePosition cp;
		hidCircleRead(&cp);

		// touch: the real stylus, or the autopilot's tap (one frame) and drag (15 frames)
		bool t_down = false, t_held = false;
		int tx = 0, ty = 0;
		if (hidKeysHeld() & KEY_TOUCH) {
			touchPosition t;
			hidTouchRead(&t);
			tx = t.px; ty = t.py; t_held = true; t_down = !touching;
		} else if (auto_tap) { tx = auto_tx; ty = auto_ty; t_held = t_down = true; auto_tap = false; }
		else if (drag_f >= 0) {
			float a = drag_f / 15.0f;
			tx = drag[0] + (drag[2] - drag[0]) * a; ty = drag[1] + (drag[3] - drag[1]) * a;
			t_held = true; t_down = drag_f == 0;
			if (++drag_f > 15) drag_f = -1;
		}
		if (t_held) {
			if (t_down && ty < 20) taskbar_tap(tx);
			else if (panel == P_DESK && t_down && ty >= ACT_Y && act_w(wm_top())) wm_top()->app->button(wm_top(), (tx - 1) / act_w(wm_top()), true);
			else if (panel == P_DESK && (t_down || (touching && on_desk))) { desk_touch(t_down, tx, ty); on_desk = true; }
			else if (panel == P_MENU && t_down) {
				int i = menu_tap(tx, ty);
				apps_full = i == MENU_FULL;
				if (i >= 0) launch(i); else if (i == MENU_APP) set_panel(panel_before_menu);
			}
			else if (panel == P_KEYS && t_down) kbd_touch(tx, ty);
		}
		if (panel == P_MUSIC && !(t_down && ty < 20)) music_touch(t_down, t_held, tx, ty);
		touching = t_held;
		if (!t_held) on_desk = false;
		static bool was_on;   // a song starting brings up the MUSIC panel (not over the keyboard)
		char mnow[8];
		bool on = music_now(mnow, sizeof mnow);
		if (on && !was_on && panel != P_KEYS) set_panel(P_MUSIC);
		was_on = on;

		static const struct { u32 key; int k; } BTN[] = { { KEY_DUP, K_UP }, { KEY_DDOWN, K_DOWN }, { KEY_DLEFT, K_LEFT },
			{ KEY_DRIGHT, K_RIGHT }, { KEY_A, K_ENTER }, { KEY_B, K_BACK } };
		u32 rep = hidKeysDownRepeat() | adown;   // held D-pad and B repeat, for the editor and shell
		for (unsigned i = 0; i < sizeof BTN / sizeof *BTN; i++) if (rep & BTN[i].key) wm_key(BTN[i].k);
		if (down & KEY_L) wm_cycle(-1);
		if (down & KEY_R) wm_cycle(1);
		if (down & KEY_X) wm_try_close(wm_top());
		if (down & KEY_SELECT) wm_toggle_max(wm_top());
		if (down & KEY_Y) set_panel(panel == P_KEYS ? P_DESK : P_KEYS);
		if (down & KEY_START) set_panel(panel == P_MENU ? panel_before_menu : P_MENU);
		if (abs(cp.dx) > 20 || abs(cp.dy) > 20) wm_move(wm_top(), cp.dx / 30, -cp.dy / 30);   // ponytail: fixed speed curve; tune on hardware

		auto_step();
		watch();
		wm_tick();
		shell_tick_bg();
		session_tick();
		settings_tick();
		if (launch_path[0]) { aptSetChainloaderToSelf(); break; }   // ponytail: untested until hardware (no hb:ldr in Azahar)
		render();
		beta_frame();
		u64 now = osGetTime();   // a stall: when and how long, with what was running
		if (now - last_frame > 250) blog("slow frame: %llu ms (%d running, top: %s)", now - last_frame, shells_busy, wm_top() ? wm_top()->title : "-");
		last_frame = now;
	}
	if (quit_now && ended) {   // Exit: not for HOME, the power button or a program, which won't wait
		music_stop();
		splash_start(false);
		while (aptMainLoop() && (splashing = splash_up())) {
			hidScanInput();
			if (hidKeysDown()) splash_end();
			auto_step();
			render();
		}
	}
	op_exit();
	if (!ended) session_end();   // HOME, the power button, or a program starting: the windows come back next time
	if (quit_now && !strcasecmp(self_path, BOOT_3DSX)) { blog("exit: to the HOME Menu"); aptClearChainloader(); }   // or the loader would start boot.3dsx again: us
	settings_exit();   // before the log closes: it may have something to say
	blog("quit");
	beta_close();
	if (logfile) fclose(logfile);
	logfile = NULL;
	while (nwins) wm_close(wins[0]);
	C2D_Fini();
	C3D_Fini();
	music_exit();
	net_exit();
	socExit();
	sslcExit();
	ptmuExit();
	cfguExit();
	gfxExit();
	return 0;
}
