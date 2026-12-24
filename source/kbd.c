// KEYS: the touch keyboard on the bottom screen (GIBSON POCKET's layout, minus its terminal keys).
// Every key goes to the focused window through wm_key.
#include "bento.h"
#include <stdio.h>
#include <string.h>

enum { T_CHAR, T_ESC, T_TAB, T_BKSP, T_ENTER, T_SHIFT, T_SPACE, T_CTRL, T_LEFT, T_UP, T_DOWN, T_RIGHT };

typedef struct {
	char label[8];
	char ch, sh;   // T_CHAR: the character, and with Shift
	int kind;
	short x, y, w, h;
} Key;

static Key keys[64];
static int nkeys, pressed = -1;
static u64 pressed_until;
static bool shift, ctrl;

static Key *add(const char *label, int kind, int w, int *x, int y) {
	Key *k = &keys[nkeys++];
	memset(k, 0, sizeof *k);
	snprintf(k->label, sizeof k->label, "%s", label);
	k->kind = kind; k->x = *x; k->y = y; k->w = w - 1; k->h = 28;
	*x += w;
	return k;
}

static void row_chars(const char *lo, const char *hi, int *x, int y) {
	for (int i = 0; lo[i]; i++) {
		char l[2] = { lo[i], 0 };
		Key *k = add(l, T_CHAR, 22, x, y);
		k->ch = lo[i]; k->sh = hi[i];
	}
}

void kbd_init(void) {
	int x = 3;
	row_chars("`1234567890-=", "~!@#$%^&*()_+", &x, 26); add("Bksp", T_BKSP, 30, &x, 26);
	x = 3; add("Tab", T_TAB, 30, &x, 56); row_chars("qwertyuiop[]", "QWERTYUIOP{}", &x, 56);
	{ Key *k = add("\\", T_CHAR, 22, &x, 56); k->ch = '\\'; k->sh = '|'; }
	x = 3; add("Esc", T_ESC, 36, &x, 86); row_chars("asdfghjkl;'", "ASDFGHJKL:\"", &x, 86); add("Enter", T_ENTER, 38, &x, 86);
	x = 3; add("Shift", T_SHIFT, 47, &x, 116); row_chars("zxcvbnm,./", "ZXCVBNM<>?", &x, 116); add("Shift", T_SHIFT, 47, &x, 116);
	x = 3; add("Ctrl", T_CTRL, 47, &x, 146); add("", T_SPACE, 176, &x, 146);
	add("\xe2\x86\x90", T_LEFT, 22, &x, 146); add("\xe2\x86\x91", T_UP, 22, &x, 146);
	add("\xe2\x86\x93", T_DOWN, 22, &x, 146); add("\xe2\x86\x92", T_RIGHT, 22, &x, 146);
}

static void fire(int i) {
	Key *k = &keys[i];
	pressed = i;
	pressed_until = osGetTime() + 80;
	static const int map[] = { 0, K_ESC, K_TAB, K_BACK, K_ENTER, 0, ' ', 0, K_LEFT, K_UP, K_DOWN, K_RIGHT };
	if (k->kind == T_SHIFT) { shift = !shift; return; }
	if (k->kind == T_CTRL) { ctrl = !ctrl; return; }
	int c = k->kind == T_CHAR ? (unsigned char)(shift ? k->sh : k->ch) : map[k->kind];
	if (ctrl && c >= 'a' && c <= 'z') c &= 0x1f;   // Ctrl+letter: 1..26
	else if (ctrl && c >= 'A' && c <= 'Z') c &= 0x1f;
	wm_key(c);
	shift = ctrl = false;   // one-shot latches
}

void kbd_touch(int x, int y) {
	for (int i = 0; i < nkeys; i++)
		if (x >= keys[i].x && x < keys[i].x + keys[i].w && y >= keys[i].y && y < keys[i].y + keys[i].h) { fire(i); return; }
}

bool kbd_press(const char *label) {
	if (strlen(label) == 1) {   // a character: the key that types it, with Shift if needed
		if (label[0] == ' ') label = "";
		else for (int i = 0; i < nkeys; i++)
			if (keys[i].kind == T_CHAR && (keys[i].ch == label[0] || keys[i].sh == label[0])) {
				shift = keys[i].ch != label[0];
				fire(i);
				return true;
			}
	}
	static const char *arrows[] = { "Left", "Up", "Down", "Right" };
	for (int a = 0; a < 4; a++)
		if (!strcmp(label, arrows[a]))
			for (int i = 0; i < nkeys; i++) if (keys[i].kind == T_LEFT + a) { fire(i); return true; }
	for (int i = 0; i < nkeys; i++)
		if (keys[i].kind != T_CHAR && !strcmp(keys[i].label, label)) { fire(i); return true; }
	return false;
}

void kbd_draw(void) {
	if (pressed >= 0 && osGetTime() >= pressed_until) pressed = -1;
	for (int i = 0; i < nkeys; i++) {
		Key *k = &keys[i];
		bool lit = i == pressed || (k->kind == T_SHIFT && shift) || (k->kind == T_CTRL && ctrl);
		C2D_DrawRectSolid(k->x, k->y, 0.5f, k->w, k->h, lit ? C_SEL : C_WIN);
		const char *l = k->label;
		char tmp[2] = { 0 };
		if (k->kind == T_CHAR && shift) { tmp[0] = k->sh; l = tmp; }
		int len = k->kind >= T_LEFT ? 1 : (int)strlen(l);
		font_text(&font_big, k->x + (k->w - len * 6) / 2, k->y + (k->h - 10) / 2, l, lit ? C_ONSEL : C_INK);
	}
}
