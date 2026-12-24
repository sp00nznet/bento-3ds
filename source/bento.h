// BENTO: a small desktop for the 3DS. Windows live on the top screen; the bottom screen is the taskbar plus
// one of MENU (launcher), DESK (the desktop in miniature: tap to focus, drag to move, drag a corner to resize)
// or KEYS (touch keyboard). Keys from buttons and the keyboard go to the focused window's app.
#pragma once
#include <3ds.h>
#include <citro2d.h>
#include <stdbool.h>
#include "font.h"

#define BENTO_VER "0.9.1"
#define BENTO_DIR "sdmc:/3ds/bento"
#define TRASH BENTO_DIR "/trash"

#define C_DESK      C2D_Color32(0x30, 0x3a, 0x40, 0xff)
#define C_DESK2     C2D_Color32(0x3a, 0x46, 0x4d, 0xff)
#define C_BAR       C2D_Color32(0x16, 0x1c, 0x20, 0xff)
#define C_BARTEXT   C2D_Color32(0xd8, 0xdc, 0xd0, 0xff)
#define C_WIN       C2D_Color32(0xec, 0xe8, 0xdc, 0xff)
#define C_INK       C2D_Color32(0x1e, 0x22, 0x24, 0xff)
#define C_DIM       C2D_Color32(0x86, 0x8c, 0x84, 0xff)
#define C_TITLE     C2D_Color32(0xc8, 0x55, 0x3d, 0xff)
#define C_TITLE_OFF C2D_Color32(0x6b, 0x77, 0x7d, 0xff)
#define C_SEL       C2D_Color32(0xf2, 0xb1, 0x34, 0xff)
#define C_DIR       C2D_Color32(0x2a, 0x5d, 0x8f, 0xff)
#define C_GREEN     C2D_Color32(0x4f, 0x8a, 0x4b, 0xff)
#define C_SHADOW    C2D_Color32(0x0c, 0x10, 0x12, 0x90)
#define C_WHITE     C2D_Color32(0xff, 0xff, 0xff, 0xff)

// keys sent to a window: printable ASCII, Ctrl+letter as 1..26, or one of these
enum { K_UP = 0x100, K_DOWN, K_LEFT, K_RIGHT, K_ENTER, K_BACK, K_ESC, K_TAB };

typedef struct Win Win;
typedef struct {
	void (*draw)(Win *w);       // the client area, through wtext/wbar
	void (*key)(Win *w, int k);
	void (*close)(Win *w);      // free w->st
	bool (*closing)(Win *w);    // optional: false keeps the window open (unsaved work)
	void (*tick)(Win *w);       // optional: once a frame, focused or not (a running script)
	const char *(*button)(Win *w, int i, bool tap);   // optional: the label of touch button i under DESK (NULL: no more), and its tap
} App;
struct Win {
	int x, y, w, h;             // outer rect on the top screen
	char title[48];
	const App *app;
	void *st;
	bool max;
	int rx, ry, rw, rh;         // the rect to restore from maximized
	int book;                   // 1, 2: a page held like a book (wm_book)
	bool big;                   // client text in the 6x10 font (cells 6x12)
	char cmd[400];              // what opens it again, for the session ("files sdmc:/music"); empty: it doesn't come back
	int z;                      // its place in the order while a session comes back (wm_place)
};
typedef struct { int x, y, w, h, max, z; } Place;

// wm.c
#define MAX_WIN 32
#define DESK_Y 12               // the status bar is above
extern Win *wins[MAX_WIN];      // back to front: the last is focused
extern int nwins;
Win *wm_open(const App *app, void *st, const char *title, int w, int h);
void wm_close(Win *w);
bool wm_try_close(Win *w);      // asks the app first; true if it closed
void wm_focus(Win *w);
Win *wm_top(void);
void wm_cycle(int dir);
void wm_move(Win *w, int dx, int dy);
void wm_resize(Win *w, int dw, int dh);
void wm_toggle_max(Win *w);
void wm_book(Win *w, int mode);   // 0: a window; 1/2: the whole top screen as a 240x400 page, turned for a console
                                  // held on its side with the top screen on the left (1) or the right (2)
void wm_key(int k);
void wm_tick(void);
void wm_draw(void);
int wcols(Win *w), wrows(Win *w), wcw(Win *w), wch(Win *w);   // the text grid, and its cell in pixels
void wtext(Win *w, int col, int row, const char *s, u32 c);
void wbar(Win *w, int row, u32 c);
void wm_title(Win *w, const char *fmt, ...);
void wm_cmd(Win *w, const char *fmt, ...);   // sets w->cmd
void wm_place(Win *w, const Place *at);      // where the session had it
bool line_key(char *s, int size, int *cur, int k);   // a key for a line being typed (Back, arrows, characters); false: not one
// the DESK panel on the bottom screen
void desk_draw(int y0);
void desk_touch(bool down, int x, int y);

// kbd.c
void kbd_init(void);
void kbd_draw(void);
void kbd_touch(int x, int y);
bool kbd_press(const char *label);   // as a tap: "a", "A", "Enter", "Bksp", "Up", "Ctrl"...

// apps.c
void files_open(const char *path);
void viewer_open(const char *path);
void about_open(void);
bool file_open(const char *path, char *why, size_t n);   // in the app its kind of file belongs to; false: that isn't installed

// ops.c: file operations on their own thread, one at a time
enum { OP_COPY, OP_MOVE, OP_TRASH, OP_RENAME, OP_MKDIR, OP_ERASE };
extern volatile u32 op_gen;                 // goes up when one ends
bool op_start(int kind, const char *from, const char *to, char *err, size_t n);
bool op_busy(char *s, size_t n);            // s (or NULL): how far it is
const char *op_result(const char **path);   // how the last one went, and what it made ("": nothing)
void op_stop(void);
void op_exit(void);
bool path_inside(const char *p, const char *dir);
bool path_fixed(const char *p);

// menu.c
enum { MENU_NONE = -1, MENU_APP = -2, MENU_FULL = -3 };
extern int menu_page;
void menu_draw(void);
int menu_tap(int x, int y);
void menu_rescan(void);                     // packages came or went

// session.c
bool session_start(bool skip);
void session_tick(void);
void session_end(void);
bool is_text(const char *path, long max);   // readable, no NUL in its first KB, at most max bytes

// shell.c, editor.c
extern int shells_busy;                     // lines running right now, across every shell
void shell_open(const char *cmd);          // cmd: a first line to run, or NULL
void shell_open_in(const char *dir);
bool shell_start(const char *cmd);         // the same line with no window: a background task
bool shell_restore(const char *app, const Place *at);   // a package from the session (its Win.cmd, after "app ")
void shell_tick_bg(void);                  // once a frame, from main
void editor_open(const char *path);         // a text file, new or not; anything else goes to the Viewer

// bentolib.c, shell.c (Lua side)
struct lua_State;
void bentolib_open(struct lua_State *L);    // adds window, tcp to the bento table on top of the stack
bool shell_stopping(struct lua_State *L);   // Ctrl+C was pressed in this script's shell
void shell_window(struct lua_State *L, Win *w);   // this script opened w: what the session keeps of it

// music.c
void music_open(struct lua_State *L);       // bento.music, onto the bento table on top of the stack
bool music_now(char *s, size_t n);          // what's playing, for the status bar; false when nothing is
void music_toggle(void);                    // pause / go on
int music_info(char *name, size_t n, float *pos, float *len, int *idx, int *cnt);   // 0 stopped, 1 loading, 2 playing, 3 paused
void music_seek(float seconds);
void music_skip(int d);                     // d songs on (or back)
void music_stop(void);
float music_volume(float d);                // the gain (1 = as the file is), changed by d and saved
void music_exit(void);
void media_open(struct lua_State *L);       // bento.archive, bento.unpack, bento.image

// net.c
void net_init(void);
void net_exit(void);                       // stops the downloads
void net_open_lua(struct lua_State *L);    // bento.download, downloads, cancel
char *net_get(const char *url, u32 *len, char *err, size_t errn);   // http:// or nfs://; malloc'd, NUL-terminated
#include <stdio.h>
char *net_request(const char *method, const char *url, char *const *hdr, int nh, const char *body, size_t blen,
                  long *status, u32 *len, char *err, size_t errn);   // any request; the body whatever the status
FILE *net_open(const char *url, char *err, size_t errn, char **mem);   // a path or URL to read; free *mem after fclose

// main.c
void blog(const char *fmt, ...);            // log.txt (and BETA LINE)
extern bool bento_trace;                    // the autopilot is on: shells copy their output to log.txt
bool ui_launch(const char *path, bool back, char *err, size_t n);   // a .3dsx, through Luma's loader; BENTO ends this frame;
                                                                  // back: BENTO's path goes as argv[1], for programs that return to it
void ui_want_keys(void);                    // show the keyboard: a typing app just opened
int ui_panel(int p);                        // which panel is on the bottom screen; p >= 0 changes it
void ui_desk(void);
extern char self_path[256];                 // BENTO's own .3dsx
