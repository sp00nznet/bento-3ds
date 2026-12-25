// BENTO's coming and going: a bento box that fills on the startup chime's notes, the desktop opening on its last chord,
// and at Exit the same box emptying on the other chime's. Any button or a tap skips either. Without the chimes it's one
// still picture while BENTO loads, and nothing at Exit. The times are where the notes are in data/*.pcm, in ms.
#include "bento.h"
#include <string.h>

static const u16 IN[] = { 210, 530, 850, 1160, 1320 }, OUT[] = { 1320, 1220, 790, 430, 280 };   // the four dishes, then the name
#define OPEN 1750
static int going;   // 1: coming, -1: going, 0: neither
static bool loud;
static u64 t0;

void splash_start(bool in) {
	loud = set_chime && !(in && set_back) && chime(in);   // coming back from a program is no start
	going = in || loud ? in ? 1 : -1 : 0;
	t0 = osGetTime();
	blog("splash: %s, %s", in ? "in" : "out", loud ? "chime" : !set_chime ? "chimes are off" : in && set_back ? "back from a program" : "no sound");
}

bool splash_up(void) {   // is there one still? (its first picture is drawn whatever this says)
	u64 t = osGetTime() - t0;
	if (going > 0 && (!loud || t >= OPEN)) going = 0;
	if (going < 0 && (chime_over() || t > 4000)) { blog("splash: the chime %s", chime_over() ? "played out" : "hangs"); going = 0; }
	return going;
}

void splash_end(void) { going = 0; }

static float size(int i) {   // of part i now, 0 to 1: each takes 120 ms to come or go
	if (!loud) return 1;
	float s = ((float)(osGetTime() - t0) - (going > 0 ? IN : OUT)[i]) / 120;
	s = s < 0 ? 0 : s > 1 ? 1 : s;
	if (going < 0) s = 1 - s;
	return s * (2 - s);
}

static void dish(int i, float x, float y, float w, float h, u32 c) {   // grows from its middle
	float s = size(i);
	C2D_DrawRectSolid(x + w * (1 - s) / 2, y + h * (1 - s) / 2, 0.5f, w * s, h * s, c);
}

void splash_draw(C3D_RenderTarget *top, C3D_RenderTarget *bot) {
	C2D_TargetClear(top, C_BAR);
	C2D_SceneBegin(top);
	const float X = 134, Y = 50;   // the box: 132x92
	C2D_DrawRectSolid(X + 4, Y + 4, 0.5f, 132, 92, C_SHADOW);
	C2D_DrawRectSolid(X, Y, 0.5f, 132, 92, C_TITLE);
	C2D_DrawRectSolid(X + 4, Y + 4, 0.5f, 124, 84, C_EDGE);
	dish(0, X + 6, Y + 6, 62, 80, C_WIN);                                        // rice, and a plum
	C2D_DrawCircleSolid(X + 37, Y + 46, 0.5f, 9 * size(0), C_ALERT);
	dish(1, X + 72, Y + 6, 54, 38, C_SEL);                                       // egg
	dish(2, X + 72, Y + 48, 25, 38, C_GREEN);                                    // greens
	dish(3, X + 101, Y + 48, 25, 38, C2D_Color32(0xe8, 0x92, 0x6c, 0xff));       // salmon
	if (size(4) > 0.5f) {
		C2D_ViewTranslate(200 - 5 * 6 * 3 / 2, 160);
		C2D_ViewScale(3, 3);
		font_text(&font_big, 0, 0, "BENTO", C_SEL);
		C2D_ViewReset();
	}
	C2D_TargetClear(bot, C_BAR);
	C2D_SceneBegin(bot);
	if (going > 0) font_text(&font_small, 160 - 5 * (int)strlen(BENTO_VER) / 2.0f, 224, BENTO_VER, C_DIM);
}
