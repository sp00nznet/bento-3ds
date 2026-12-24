// Tasks: what's running, how much memory it holds, and a way to stop it. And the notices any app can put up.
#include "bento.h"
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------------------------------------------------------------- notices: under the status bar, on the right
#define SHOWN 300   // frames: not time, so a closed lid or a book page doesn't use one up unseen
static struct { char from[24], text[128]; int left; } note[3];   // oldest first

void notify(const char *from, const char *fmt, ...) {
	char t[sizeof note->text];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(t, sizeof t, fmt, ap);
	va_end(ap);
	for (char *p = t; *p; p++) if ((unsigned char)*p < ' ') *p = ' ';
	if (bento_trace) blog("notice: %s: %s", from, t);   // only for the tests: it can be somebody's message
	int i = 0;
	while (i < 3 && note[i].left && (strcmp(note[i].from, from) || strcmp(note[i].text, t))) i++;   // the same again only stays longer
	if (i == 3) { memmove(note, note + 1, sizeof *note * 2); i = 2; }
	snprintf(note[i].from, sizeof note[i].from, "%s", from);
	strcpy(note[i].text, t);
	note[i].left = SHOWN;
}

void notices_draw(void) {
	const int cols = 40, w = cols * 5 + 12;
	int y = DESK_Y + 4;
	for (int i = 0; i < 3 && note[i].left; i++) {
		int n = 0;
		const char *p = note[i].text;
		while (*p && n < cols) { p++; while ((*p & 0xC0) == 0x80) p++; n++; }   // where the second line starts
		int h = *p ? 38 : 28;
		C2D_DrawRectSolid(400 - w - 2, y + 2, 0.5f, w, h, C_SHADOW);
		C2D_DrawRectSolid(400 - w - 4, y, 0.5f, w, h, C_BAR);
		C2D_DrawRectSolid(400 - w - 4, y, 0.5f, 3, h, C_SEL);
		font_text(&font_small, 400 - w + 4, y + 4, note[i].from, C_SEL);
		font_textn(&font_small, 400 - w + 4, y + 15, note[i].text, C_WHITE, cols);
		if (*p) font_textn(&font_small, 400 - w + 4, y + 25, p, C_WHITE, cols);
		y += h + 4;
	}
	int k = 0;
	for (int i = 0; i < 3; i++) {   // the ones that are left move up
		if (!note[i].left || !--note[i].left) continue;
		if (k != i) { note[k] = note[i]; note[i].left = 0; }
		k++;
	}
}

// ---------------------------------------------------------------- Tasks
enum { T_MUSIC = 1, T_FILES };   // what runs without an app of its own
typedef struct { void *id; Task t; } Row;   // id: what the selection sticks to when the list changes
typedef struct { Row r[MAX_WIN + 12]; int n, sel, top; void *id; char say[64]; } Tasks;

static int by_place(const void *a, const void *b) { return (*(Win **)a > *(Win **)b) - (*(Win **)a < *(Win **)b); }

static Row *add(Tasks *t, void *id) {
	Row *r = &t->r[t->n < MAX_WIN + 11 ? t->n++ : t->n];
	memset(r, 0, sizeof *r);
	r->id = id;
	return r;
}

static void list(Win *me, Tasks *t) {
	t->n = 0;
	char s[96];
	if (music_now(s, sizeof s)) { Row *r = add(t, (void *)T_MUSIC); snprintf(r->t.name, sizeof r->t.name, "Song: %.40s", s); strcpy(r->t.state, "playing"); }
	if (op_busy(s, sizeof s)) { Row *r = add(t, (void *)T_FILES); snprintf(r->t.name, sizeof r->t.name, "%.47s", s); strcpy(r->t.state, "running"); }
	Task tk[MAX_WIN + 8];
	int n = shell_tasks(tk, MAX_WIN + 8);
	for (int i = 0; i < n; i++) add(t, tk[i].sh)->t = tk[i];
	Win *w[MAX_WIN];   // then the windows with no program of their own, in an order that focusing doesn't change
	memcpy(w, wins, sizeof w);
	n = nwins;
	qsort(w, n, sizeof *w, by_place);
	for (int i = 0; i < n; i++) {
		if (w[i] == me || w[i]->owner || shell_is(w[i])) continue;
		Row *r = add(t, w[i]);
		r->t.win = w[i];
		snprintf(r->t.name, sizeof r->t.name, "%s", w[i]->title);
	}
	for (int i = 0; i < t->n; i++) if (t->r[i].id == t->id) t->sel = i;
	if (t->sel >= t->n) t->sel = t->n - 1;
	if (t->sel < 0) t->sel = 0;
	t->id = t->n ? t->r[t->sel].id : NULL;
}

static void tasks_draw(Win *w) {
	Tasks *t = w->st;
	list(w, t);
	extern u32 __ctru_heap_size;
	char a[16], b[16], l[96];
	int rows = wrows(w) - 2, wide = wcols(w) - 20;   // the memory above, the hint below
	human(a, sizeof a, mallinfo().uordblks);
	human(b, sizeof b, __ctru_heap_size);
	snprintf(l, sizeof l, "memory %s of %s used", a, b);
	wtext(w, 1, 0, l, C_DIM);
	if (t->sel < t->top) t->top = t->sel;
	if (t->sel >= t->top + rows) t->top = t->sel - rows + 1;
	for (int r = 0; r < rows && t->top + r < t->n; r++) {
		Task *k = &t->r[t->top + r].t;
		bool on = t->top + r == t->sel;
		if (on) wbar(w, r + 1, C_SEL);
		u32 c = on ? C_ONSEL : C_INK;
		font_textn(&font_small, w->x + 8, w->y + 14 + (r + 1) * 10, k->name, c, wide - 1);
		wtext(w, wide + 1, r + 1, k->state, c);
		if (k->kb) { snprintf(l, sizeof l, "%6d KB", k->kb); wtext(w, wide + 10, r + 1, l, c); }
	}
	if (!t->n) wtext(w, 1, 1, "Nothing is running.", C_DIM);
	wtext(w, 1, wrows(w) - 1, t->say[0] ? t->say : "A shows it. Stop is under DESK, or Ctrl+D", t->say[0] ? C_ALERT : C_DIM);
}

static void show(Tasks *t) {
	Task *k = &t->r[t->sel].t;
	if (k->win) wm_focus(k->win);
	else snprintf(t->say, sizeof t->say, "it has no window");
}

static void stop(Tasks *t) {
	Row *r = &t->r[t->sel];
	blog("tasks: stop %s", r->t.name);
	if (r->id == (void *)T_MUSIC) music_stop();
	else if (r->id == (void *)T_FILES) op_stop();
	else if (r->t.sh && strcmp(r->t.state, "idle")) shell_stop(r->t.sh);   // the program; a Shell that ran it stays
	else wm_try_close(r->t.win);                                            // unsaved work: its window comes up and says so
}

static const char *tasks_button(Win *w, int i, bool tap) {
	static const char *L[] = { "Show", "Stop", "Close all" };
	Tasks *t = w->st;
	if (i < 0 || i > 2) return NULL;
	if (!tap) return L[i];
	t->say[0] = 0;
	list(w, t);   // as it is now: what was drawn may have ended
	if (i == 2) ui_close_all();
	else if (t->n && i) stop(t);
	else if (t->n) show(t);
	return L[i];
}

static void tasks_key(Win *w, int k) {
	Tasks *t = w->st;
	t->say[0] = 0;
	if (k == K_ENTER) tasks_button(w, 0, true);
	else if (k == ('d' & 0x1f)) tasks_button(w, 1, true);
	else if (t->n && ((k == K_UP && t->sel) || (k == K_DOWN && t->sel < t->n - 1))) t->id = t->r[t->sel += k == K_UP ? -1 : 1].id;
}

static void tasks_close(Win *w) { free(w->st); }
static const App TASKS = { tasks_draw, tasks_key, tasks_close, NULL, NULL, tasks_button };

void tasks_open(void) {
	for (int i = 0; i < nwins; i++) if (wins[i]->app == &TASKS) { wm_focus(wins[i]); return; }
	wm_cmd(wm_open(&TASKS, calloc(1, sizeof(Tasks)), "Tasks", 290, 160), "tasks");
}
