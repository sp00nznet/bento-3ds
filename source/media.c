// Archives and pictures, for the readers: bento.archive(path) lists the files in a zip/cbz/epub/rar/cbr/7z (libarchive),
// bento.unpack(path, name) gives one of them, bento.image(data, maxw, maxh) decodes a JPEG or PNG and shrinks it to fit
// maxw x maxh, as RGB565 pixels for w:blit. Each runs on a worker thread while the script yields (a comic page is
// megabytes of SD reading and decoding), so the desktop keeps drawing.
#include "bento.h"
#include <archive.h>
#include <archive_entry.h>
#include <png.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <turbojpeg.h>
#include "lauxlib.h"
#include "lua.h"

typedef struct Job {
	void (*fn)(struct Job *);
	char path[256], name[256], err[128];
	u8 *in;              // bento.image's data (a copy: the Lua string may go while we work)
	size_t inlen;
	int maxw, maxh;
	char *out;           // the result: bytes, or (archive) names joined by \n
	size_t outlen;
	int w, h;
	volatile bool done;
	Thread t;
} Job;

// ---- archives. ponytail: each call opens the archive again and walks to the file; zip seeks straight there, a
// solid rar/7z decompresses everything before it (keep comics as cbz, or non-solid cbr)
static struct archive *arc_open(Job *j) {
	struct archive *a = archive_read_new();
	archive_read_support_filter_all(a);
	archive_read_support_format_all(a);
	if (archive_read_open_filename(a, j->path, 64 * 1024) != ARCHIVE_OK) {
		snprintf(j->err, sizeof j->err, "%s", archive_error_string(a) ? archive_error_string(a) : "can't open it");
		archive_read_free(a);
		return NULL;
	}
	return a;
}

static void arc_list(Job *j) {
	struct archive *a = arc_open(j);
	if (!a) return;
	struct archive_entry *e;
	size_t cap = 4096;
	j->out = malloc(cap);
	j->outlen = 0;
	int r;
	while ((r = archive_read_next_header(a, &e)) == ARCHIVE_OK) {
		if (archive_entry_filetype(e) != AE_IFREG) continue;
		const char *n = archive_entry_pathname(e);
		size_t l = strlen(n);
		if (j->outlen + l + 2 > cap) j->out = realloc(j->out, cap = cap * 2 + l);
		memcpy(j->out + j->outlen, n, l);
		j->outlen += l;
		j->out[j->outlen++] = '\n';
	}
	if (r != ARCHIVE_EOF) { snprintf(j->err, sizeof j->err, "%s", archive_error_string(a)); free(j->out); j->out = NULL; }
	archive_read_free(a);
}

static void arc_unpack(Job *j) {
	struct archive *a = arc_open(j);
	if (!a) return;
	struct archive_entry *e;
	snprintf(j->err, sizeof j->err, "not in the archive: %.100s", j->name);
	while (archive_read_next_header(a, &e) == ARCHIVE_OK) {
		if (strcmp(archive_entry_pathname(e), j->name)) continue;
		la_int64_t size = archive_entry_size(e);
		if (size < 0 || size > 32 << 20) { snprintf(j->err, sizeof j->err, "too big"); break; }
		j->out = malloc(size + 1);
		la_ssize_t got = archive_read_data(a, j->out, size);
		if (got != size) { snprintf(j->err, sizeof j->err, "%s", archive_error_string(a) ? archive_error_string(a) : "short read"); free(j->out); j->out = NULL; }
		else j->outlen = size;
		break;
	}
	archive_read_free(a);
}

// ---- pictures: decoded as RGB, then shrunk by averaging boxes of pixels into RGB565
static void shrink(Job *j, const u8 *rgb, int sw, int sh) {
	double s = 1.0;   // never enlarged
	if (sw > j->maxw) s = (double)j->maxw / sw;
	if (sh * s > j->maxh) s = (double)j->maxh / sh;
	int dw = sw * s + 0.5, dh = sh * s + 0.5;
	if (dw < 1) dw = 1;
	if (dh < 1) dh = 1;
	u16 *o = malloc((size_t)dw * dh * 2);
	for (int y = 0; y < dh; y++) {
		int y0 = (long long)y * sh / dh, y1 = (long long)(y + 1) * sh / dh;
		if (y1 <= y0) y1 = y0 + 1;
		for (int x = 0; x < dw; x++) {
			int x0 = (long long)x * sw / dw, x1 = (long long)(x + 1) * sw / dw;
			if (x1 <= x0) x1 = x0 + 1;
			u32 r = 0, g = 0, b = 0, n = (x1 - x0) * (y1 - y0);
			for (int yy = y0; yy < y1; yy++) {
				const u8 *p = rgb + ((size_t)yy * sw + x0) * 3;
				for (int xx = x0; xx < x1; xx++, p += 3) { r += p[0]; g += p[1]; b += p[2]; }
			}
			r /= n; g /= n; b /= n;
			o[(size_t)y * dw + x] = (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;   // little-endian in memory, as w:blit wants
		}
	}
	j->out = (char *)o;
	j->outlen = (size_t)dw * dh * 2;
	j->w = dw;
	j->h = dh;
}

static void jpeg(Job *j) {
	tjhandle t = tj3Init(TJINIT_DECOMPRESS);
	if (!t || tj3DecompressHeader(t, j->in, j->inlen)) { snprintf(j->err, sizeof j->err, "bad JPEG: %s", tj3GetErrorStr(t)); tj3Destroy(t); return; }
	int sw = tj3Get(t, TJPARAM_JPEGWIDTH), sh = tj3Get(t, TJPARAM_JPEGHEIGHT), nsf;
	double s = 1.0;   // the size it will end up (as shrink works it out)
	if (sw > j->maxw) s = (double)j->maxw / sw;
	if (sh * s > j->maxh) s = (double)j->maxh / sh;
	int tw = sw * s, th = sh * s;
	tjscalingfactor *sf = tj3GetScalingFactors(&nsf), best = { 1, 1 };
	for (int i = 0; i < nsf; i++)   // the smallest scale the decoder does that is still at least that big
		if (TJSCALED(sw, sf[i]) >= tw && TJSCALED(sh, sf[i]) >= th && sf[i].num * best.denom < best.num * sf[i].denom)
			best = sf[i];
	tj3SetScalingFactor(t, best);
	int w = TJSCALED(sw, best), h = TJSCALED(sh, best);
	u8 *rgb = malloc((size_t)w * h * 3);
	if (!rgb) snprintf(j->err, sizeof j->err, "no memory for %dx%d", w, h);
	else if (tj3Decompress8(t, j->in, j->inlen, rgb, 0, TJPF_RGB)) snprintf(j->err, sizeof j->err, "bad JPEG: %s", tj3GetErrorStr(t));
	else shrink(j, rgb, w, h);
	free(rgb);
	tj3Destroy(t);
}

static void png(Job *j) {
	png_image im;
	memset(&im, 0, sizeof im);
	im.version = PNG_IMAGE_VERSION;
	if (!png_image_begin_read_from_memory(&im, j->in, j->inlen)) { snprintf(j->err, sizeof j->err, "bad PNG: %s", im.message); return; }
	im.format = PNG_FORMAT_RGB;
	u8 *rgb = malloc(PNG_IMAGE_SIZE(im));
	png_color white = { 255, 255, 255 };   // transparency goes on white, like paper
	if (!rgb) { snprintf(j->err, sizeof j->err, "no memory for %ux%u", im.width, im.height); png_image_free(&im); }
	else if (!png_image_finish_read(&im, &white, rgb, 0, NULL)) snprintf(j->err, sizeof j->err, "bad PNG: %s", im.message);
	else shrink(j, rgb, im.width, im.height);
	free(rgb);
}

static void image(Job *j) {
	if (j->inlen > 3 && j->in[0] == 0xff && j->in[1] == 0xd8) jpeg(j);
	else if (j->inlen > 8 && !memcmp(j->in, "\x89PNG", 4)) png(j);
	else snprintf(j->err, sizeof j->err, "not a JPEG or PNG");
}

u16 *media_picture(const char *path, int maxw, int maxh, int *w, int *h, char *err, size_t n) {   // malloc'd; NULL: err
	Job j = { .maxw = maxw, .maxh = maxh };
	FILE *f = fopen(path, "rb");
	if (f) {
		fseek(f, 0, SEEK_END);
		j.inlen = ftell(f);
		rewind(f);
		if ((j.in = malloc(j.inlen + 1)) && fread(j.in, 1, j.inlen, f) == j.inlen) image(&j);
		else snprintf(j.err, sizeof j.err, "%s", j.in ? "can't read it" : "too big to read");
		fclose(f);
	} else snprintf(j.err, sizeof j.err, "it isn't there any more");
	free(j.in);
	*w = j.w;
	*h = j.h;
	snprintf(err, n, "%s", j.err);
	return (u16 *)j.out;
}

// ---- running a job while the script yields
static void job_fn(void *a) { Job *j = a; j->fn(j); j->done = true; }

static int job_k(lua_State *L, int status, lua_KContext ctx) {
	(void)status;
	Job *j = (Job *)ctx;
	if (!j->done && !shell_stopping(L) && lua_isyieldable(L)) return lua_yieldk(L, 0, ctx, job_k);
	threadJoin(j->t, U64_MAX);   // Ctrl+C waits for the page to finish (well under a second)
	threadFree(j->t);
	int n = 1;
	if (!j->out) { luaL_pushfail(L); lua_pushstring(L, j->err); n = 2; }
	else if (j->fn == arc_list) {
		lua_newtable(L);
		int i = 1;
		for (char *p = j->out, *e; p < j->out + j->outlen; p = e + 1) { e = memchr(p, '\n', j->out + j->outlen - p); lua_pushlstring(L, p, e - p); lua_rawseti(L, -2, i++); }
	} else if (j->fn == image) { lua_pushinteger(L, j->w); lua_pushinteger(L, j->h); lua_pushlstring(L, j->out, j->outlen); n = 3; }
	else lua_pushlstring(L, j->out, j->outlen);
	free(j->out);
	free(j->in);
	free(j);
	if (shell_stopping(L)) return luaL_error(L, "interrupted");
	return n;
}

static int run(lua_State *L, Job *j) {
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	j->t = threadCreate(job_fn, j, 64 * 1024, prio + 1, -2, false);
	if (!j->t) { free(j->in); free(j); luaL_pushfail(L); lua_pushstring(L, "can't start a thread"); return 2; }
	return job_k(L, LUA_OK, (lua_KContext)j);
}

static int l_archive(lua_State *L) {
	Job *j = calloc(1, sizeof *j);
	j->fn = arc_list;
	snprintf(j->path, sizeof j->path, "%s", luaL_checkstring(L, 1));
	return run(L, j);
}

static int l_unpack(lua_State *L) {
	Job *j = calloc(1, sizeof *j);
	j->fn = arc_unpack;
	snprintf(j->path, sizeof j->path, "%s", luaL_checkstring(L, 1));
	snprintf(j->name, sizeof j->name, "%s", luaL_checkstring(L, 2));
	return run(L, j);
}

static int l_image(lua_State *L) {
	size_t len;
	const char *d = luaL_checklstring(L, 1, &len);
	Job *j = calloc(1, sizeof *j);
	j->fn = image;
	j->maxw = luaL_optinteger(L, 2, 4096);
	j->maxh = luaL_optinteger(L, 3, 4096);
	if (j->maxw < 1) j->maxw = 1;
	if (j->maxh < 1) j->maxh = 1;
	j->in = malloc(len);
	if (!j->in) { free(j); luaL_pushfail(L); lua_pushstring(L, "no memory"); return 2; }
	memcpy(j->in, d, len);
	j->inlen = len;
	return run(L, j);
}

void media_open(lua_State *L) {   // onto the bento table on top of the stack
	static const luaL_Reg F[] = { { "archive", l_archive }, { "unpack", l_unpack }, { "image", l_image }, { NULL, NULL } };
	luaL_setfuncs(L, F, 0);
}
