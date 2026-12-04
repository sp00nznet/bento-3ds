// BETA LINE: a game's log on the SD card, which PULLDOWN uploads to the share the next time it runs.
// One header, C or C++. In exactly one source file:
//     #define BETALINE_IMPL
//     #include "betaline.h"
// then:
//     beta_init("ashcombe");          // once, after gfxInit; logs the header and catches crashes
//     beta_log("room %d", room);      // printf-style; each line gets ms since start
//     beta_frame();                   // once a frame: frame times every 60 s, flushes the file each second
//     beta_close();                   // on a clean exit
//
// Logs go to sdmc:/3ds/beta/logs/<game>/<YYYYMMDD-HHMMSS>.log. The build is whatever PULLDOWN wrote to
// sdmc:/3ds/<game>.ver when it downloaded the game ("dev" for a copy that didn't come from PULLDOWN).
// A crash (data abort, prefetch abort, undefined instruction) appends the registers and the last lines to
// the log, then panics so Luma still shows its own screen. symbolize.py turns the PC and LR into lines.
#pragma once
#include <3ds.h>

#ifdef __cplusplus
extern "C" {
#endif
void beta_init(const char *game);
void beta_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void beta_frame(void);
void beta_close(void);
void beta_flush(void);                                      // push the file to the card now
// A game's own state for the crash block: fn writes a short line (no newline) into buf, run from the crash handler.
void beta_set_note(void (*fn)(char *buf, unsigned n));
#ifdef __cplusplus
}
#endif

#ifdef BETALINE_IMPL
#include <malloc.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#define BETA_RING 32       // lines kept in RAM for the crash dump
#define BETA_LINE 160
#define BETA_KEEP_MB 4     // ponytail: one cap per log; a session that hits it stops logging, rotate if that bites

static FILE *beta_f;
static char beta_ring[BETA_RING][BETA_LINE];
static unsigned beta_n;
static u64 beta_t0, beta_last_flush, beta_last_report, beta_prev;
static u32 beta_frames, beta_dt_min = ~0u, beta_dt_max;
static u64 beta_dt_sum;
static long beta_bytes;
static u8 beta_stack[0x4000] __attribute__((aligned(8)));   // the crash handler's own stack
static void (*beta_note)(char *buf, unsigned n);
static char beta_note_buf[200];

void beta_set_note(void (*fn)(char *buf, unsigned n)) { beta_note = fn; }
void beta_flush(void) { if (beta_f) fflush(beta_f); }

static void beta_write(const char *line) {
	if (!beta_f || beta_bytes > BETA_KEEP_MB * 1024L * 1024L) return;
	beta_bytes += fprintf(beta_f, "%s\n", line);
}

void beta_log(const char *fmt, ...) {
	char *line = beta_ring[beta_n++ % BETA_RING];
	int at = snprintf(line, BETA_LINE, "%8llu ", (unsigned long long)(osGetTime() - beta_t0));
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(line + at, BETA_LINE - at, fmt, ap);
	va_end(ap);
	beta_write(line);
}

static const char *beta_exc_name(ERRF_ExceptionType t) {
	switch (t) {
	case ERRF_EXCEPTION_PREFETCH_ABORT: return "prefetch abort";
	case ERRF_EXCEPTION_DATA_ABORT: return "data abort";
	case ERRF_EXCEPTION_UNDEFINED: return "undefined instruction";
	case ERRF_EXCEPTION_VFP: return "VFP";
	default: return "exception";
	}
}

static void beta_on_crash(ERRF_ExceptionInfo *e, CpuRegisters *r) {
	if (beta_f) {
		// ponytail: stdio from the handler, which is what most homebrew does; the heap may be the thing that broke,
		// in which case the log just ends here and Luma's screen is the record.
		fprintf(beta_f, "CRASH %s  pc %08lx  lr %08lx  sp %08lx  far %08lx  fsr %08lx  cpsr %08lx\n",
			beta_exc_name(e->type), r->pc, r->lr, r->sp, e->far, e->fsr, r->cpsr);
		for (int i = 0; i < 13; i++) fprintf(beta_f, "  r%-2d %08lx%s", i, r->r[i], i % 4 == 3 ? "\n" : "");
		if (beta_note) {
			beta_note_buf[0] = 0;
			beta_note(beta_note_buf, sizeof beta_note_buf);
			fprintf(beta_f, "\nNOTE %s", beta_note_buf);
		}
		fprintf(beta_f, "\nLAST LINES\n");
		for (unsigned i = beta_n > BETA_RING ? beta_n - BETA_RING : 0; i < beta_n; i++)
			fprintf(beta_f, "%s\n", beta_ring[i % BETA_RING]);
		fclose(beta_f);
		beta_f = NULL;
	}
	svcBreak(USERBREAK_PANIC);
}

void beta_init(const char *game) {
	beta_t0 = beta_prev = beta_last_flush = beta_last_report = osGetTime();
	char path[160], ver[64] = "dev";
	snprintf(path, sizeof path, "sdmc:/3ds/%s.ver", game);
	FILE *v = fopen(path, "r");
	if (v) {
		if (!fgets(ver, sizeof ver, v)) strcpy(ver, "dev");
		ver[strcspn(ver, "\r\n")] = 0;
		fclose(v);
	}
	mkdir("sdmc:/3ds", 0777);
	mkdir("sdmc:/3ds/beta", 0777);
	mkdir("sdmc:/3ds/beta/logs", 0777);
	snprintf(path, sizeof path, "sdmc:/3ds/beta/logs/%s", game);
	mkdir(path, 0777);
	time_t now = time(NULL);
	struct tm *tm = gmtime(&now);   // the 3DS clock has no zone; gmtime gives it back as set
	size_t at = strlen(path);
	strftime(path + at, sizeof path - at, "/%Y%m%d-%H%M%S.log", tm);
	beta_f = fopen(path, "w");
	if (!beta_f) return;

	u8 model = 0xff;
	if (R_SUCCEEDED(cfguInit())) {
		CFGU_GetSystemModel(&model);
		cfguExit();
	}
	static const char *models[] = {"3DS", "3DS XL", "New 3DS", "2DS", "New 3DS XL", "New 2DS XL"};
	char t[32];
	strftime(t, sizeof t, "%Y-%m-%d %H:%M:%S", tm);
	beta_bytes += fprintf(beta_f, "BETALINE 1\ngame %s\nbuild %s\nmodel %s\nstarted %s\nlinear free %lu KB\n\n", game, ver,
		model < 6 ? models[model] : "unknown", t, (unsigned long)(linearSpaceFree() / 1024));
	fflush(beta_f);
	threadOnException(beta_on_crash, beta_stack + sizeof beta_stack, WRITE_DATA_TO_HANDLER_STACK);
}

void beta_frame(void) {
	u64 now = osGetTime();
	u32 dt = (u32)(now - beta_prev);
	beta_prev = now;
	beta_frames++;
	beta_dt_sum += dt;
	if (dt < beta_dt_min) beta_dt_min = dt;
	if (dt > beta_dt_max) beta_dt_max = dt;
	if (now - beta_last_report >= 60000) {
		beta_log("frames %lu  ms min %lu avg %lu max %lu  linear free %lu KB", (unsigned long)beta_frames,
			(unsigned long)beta_dt_min, (unsigned long)(beta_dt_sum / beta_frames), (unsigned long)beta_dt_max,
			(unsigned long)(linearSpaceFree() / 1024));
		beta_frames = 0, beta_dt_sum = 0, beta_dt_min = ~0u, beta_dt_max = 0;
		beta_last_report = now;
	}
	if (beta_f && now - beta_last_flush >= 1000) {
		fflush(beta_f);
		beta_last_flush = now;
	}
}

void beta_close(void) {
	if (!beta_f) return;
	beta_log("clean exit");
	fclose(beta_f);
	beta_f = NULL;
	threadOnException(NULL, RUN_HANDLER_ON_FAULTING_STACK, WRITE_DATA_TO_HANDLER_STACK);
}
#endif
