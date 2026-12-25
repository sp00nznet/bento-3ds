// bento.music: the music player as a service. A queue of songs (sdmc: paths, or http:// and nfs:// URLs) plays on
// its own thread through the DSP, so the music goes on after the window that started it closes. MP3 (minimp3) and
// Ogg Vorbis (stb_vorbis), both public domain. The DSP needs sdmc:/3ds/dspfirm.cdc, which DSP1 dumps once.
#include "bento.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "lauxlib.h"
#include "lua.h"
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_NO_STDIO
#include "minimp3_ex.h"
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"   // the code is in vorbis.c
#include "exit_pcm.h"
#include "start_pcm.h"

#define NBUF 3
#define FRAMES 4096   // per buffer: about 0.1 s at 44.1 kHz
enum { M_STOPPED, M_LOADING, M_PLAYING, M_PAUSED };
static const char *STATE[] = { "stopped", "loading", "playing", "paused" };

static LightLock lk;            // guards list and n (the thread copies a path out)
static char **list;
static int n;
static volatile int at, want = -1, state, seek = -1, from;   // want: the song to load next, -2 stops; seek, from: seconds
static volatile bool quit;
static volatile u64 played, len;   // frames
static char err[96];
static int hz, ch;
static Thread th;
static bool dsp, dsp_up;        // the DSP is on; the player runs too
static float vol = 2, glast = 1;   // vol: the gain the user picked (the 3DS speaker is quiet, podcasts quieter)
#define VOL_FILE BENTO_DIR "/volume"

static ndspWaveBuf wb[NBUF];
static bool inflight[NBUF];
static s16 *pcm;
static FILE *src;               // the song, read as it plays (any length)
static char *mem;               // an http:// song, fetched whole
static u64 bps, start;          // MP3: bytes a second and where the audio starts, for seeking by bytes
static mp3dec_ex_t mp3;
static bool is_mp3;
static stb_vorbis *ogg;

static bool dsp_start(void) {   // by the first sound: a chime or a song
	if (!dsp && (dsp = R_SUCCEEDED(ndspInit()))) ndspSetOutputMode(NDSP_OUTPUT_STEREO);
	return dsp;
}

// ---- the chimes, on channel 1: 22050 Hz mono, made for both speakers (PROVENANCE.md)
static ndspWaveBuf chime_wb;
static s16 *chime_pcm;          // the DSP reads linear memory only

bool chime(bool in) {
	const u8 *d = in ? start_pcm : exit_pcm;
	u32 size = in ? start_pcm_size : exit_pcm_size;
	if (!dsp_start()) return false;
	if (!chime_pcm && !(chime_pcm = linearAlloc(start_pcm_size > exit_pcm_size ? start_pcm_size : exit_pcm_size))) return false;
	ndspChnReset(1);   // cuts the one before
	ndspChnSetRate(1, 22050);
	ndspChnSetFormat(1, NDSP_FORMAT_MONO_PCM16);
	memcpy(chime_pcm, d, size);
	DSP_FlushDataCache(chime_pcm, size);
	memset(&chime_wb, 0, sizeof chime_wb);
	chime_wb.data_pcm16 = chime_pcm;
	chime_wb.nsamples = size / 2;
	ndspChnWaveBufAdd(1, &chime_wb);
	return true;
}

bool chime_over(void) { return chime_wb.status == NDSP_WBUF_DONE; }

static void unload(void) {
	ndspChnWaveBufClear(0);
	memset(inflight, 0, sizeof inflight);
	if (ogg) { stb_vorbis_close(ogg); ogg = NULL; }
	if (is_mp3) { mp3dec_ex_close(&mp3); is_mp3 = false; }
	if (src) { fclose(src); src = NULL; }
	free(mem);
	mem = NULL;
}

static size_t io_read(void *buf, size_t n, void *f) { return fread(buf, 1, n, f); }
static int io_seek(uint64_t pos, void *f) { return fseeko(f, pos, SEEK_SET); }
static mp3dec_io_t io = { io_read, NULL, io_seek, NULL };

static bool load(int i) {
	unload();
	char path[256];
	LightLock_Lock(&lk);
	snprintf(path, sizeof path, "%s", i < n ? list[i] : "");
	LightLock_Unlock(&lk);
	at = i; state = M_LOADING; played = len = 0; err[0] = 0;
	if (!(src = net_open(path, err, sizeof err, &mem))) return false;
	fseeko(src, 0, SEEK_END);
	u64 size = ftello(src);
	fseeko(src, 0, SEEK_SET);
	const char *ext = strrchr(path, '.');
	if (ext && !strcasecmp(ext, ".ogg")) {
		int e;
		ogg = stb_vorbis_open_file(src, 0, &e, NULL);
		if (!ogg) { snprintf(err, sizeof err, "not Ogg Vorbis (%d)", e); return false; }
		hz = stb_vorbis_get_info(ogg).sample_rate;
		ch = 2;   // stb mixes anything down (or up) to stereo
		len = stb_vorbis_stream_length_in_samples(ogg);
	} else {
		// no scan of the whole file (an hour's podcast is 60 MB): the length comes from the VBR/Info tag or the
		// bitrate, and seeks go by bytes. Exact for constant bitrate, close for variable.
		io.read_data = io.seek_data = src;
		is_mp3 = !mp3dec_ex_open_cb(&mp3, &io, MP3D_SEEK_TO_BYTE | MP3D_DO_NOT_SCAN);
		if (!is_mp3 || mp3.info.channels < 1 || !mp3.info.hz) { snprintf(err, sizeof err, "not an MP3"); return false; }
		hz = mp3.info.hz;
		ch = mp3.info.channels;
		start = mp3.start_offset;
		len = mp3.samples / ch;
		bps = len ? (size - start) * hz / len : (u64)mp3.info.bitrate_kbps * 125;
		if (!len && bps) len = (size - start) * hz / bps;
	}
	ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
	ndspChnSetRate(0, hz);
	ndspChnSetFormat(0, ch == 1 ? NDSP_FORMAT_MONO_PCM16 : NDSP_FORMAT_STEREO_PCM16);
	ndspChnSetPaused(0, false);
	blog("music: %s (%d Hz, %d ch, %llu s)", path, hz, ch, len / hz);
	state = M_PLAYING;
	return true;
}

// louder than the file, never clipped: the gain drops at once to fit a loud buffer and comes back slowly
// ponytail: a per-buffer limiter (0.1 s), ramped across the buffer; a real look-ahead one if it pumps
static void gain(s16 *p, int n) {
	int peak = 1;
	for (int i = 0; i < n; i++) { int a = p[i] < 0 ? -p[i] : p[i]; if (a > peak) peak = a; }
	float g = vol;
	if (g * peak > 32767) g = 32767.0f / peak;
	if (g > glast + 0.05f) g = glast + 0.05f;   // up by half a step a second at most
	for (int i = 0; i < n; i++) {
		int v = p[i] * (glast + (g - glast) * i / n);
		p[i] = v > 32767 ? 32767 : v < -32768 ? -32768 : v;
	}
	glast = g;
}

static int decode(s16 *out) {   // frames
	int got = ogg ? stb_vorbis_get_samples_short_interleaved(ogg, 2, out, FRAMES * 2)
		: (int)(mp3dec_ex_read(&mp3, out, FRAMES * ch) / ch);
	if (got > 0) gain(out, got * (ogg ? 2 : ch));
	return got;
}

static void player(void *arg) {
	(void)arg;
	bool eof = false, warned = false;
	while (!quit) {
		int w = want;
		if (w == -2) { want = -1; unload(); state = M_STOPPED; }
		else if (w >= 0) {
			want = -1;
			eof = warned = false;
			if (!load(w)) {
				blog("music: %s", err);
				unload();
				if (w + 1 < n) want = w + 1;   // a broken file: on to the next
				else state = M_STOPPED;
			} else if (from > 0) seek = from;   // play(list, i, from): start partway in
			from = 0;
		}
		int s = seek;
		if (s >= 0 && (state == M_PLAYING || state == M_PAUSED)) {
			seek = -1;
			u64 f = (u64)s * hz;
			if (f > len) f = len;
			ndspChnWaveBufClear(0);
			memset(inflight, 0, sizeof inflight);
			if (ogg) stb_vorbis_seek(ogg, f); else mp3dec_ex_seek(&mp3, start + f * bps / hz);
			played = f;
			eof = false;
		}
		if (state == M_PLAYING) {
			int busy = 0, ran = 0;   // ran: buffers that finished playing just now
			for (int b = 0; b < NBUF; b++) {
				if (wb[b].status == NDSP_WBUF_QUEUED || wb[b].status == NDSP_WBUF_PLAYING) { busy++; continue; }
				if (inflight[b]) { played += wb[b].nsamples; inflight[b] = false; ran++; }
				if (eof) continue;
				int got = decode(wb[b].data_pcm16);
				if (got <= 0) { eof = true; continue; }
				wb[b].nsamples = got;
				DSP_FlushDataCache(wb[b].data_pcm16, got * ch * 2);
				ndspChnWaveBufAdd(0, &wb[b]);
				inflight[b] = true;
			}
			if (ran && !busy && !eof && !warned) { blog("music: underrun (decoding is too slow)"); warned = true; }
			if (eof && !busy && want == -1) { if (at + 1 < n) want = at + 1; else { unload(); state = M_STOPPED; } }   // the song ended
		}
		svcSleepThread(10 * 1000 * 1000);
	}
}

// ---- for main.c: the status bar line, the taskbar button and the music panel
static void song_name(char *name, size_t sz) {
	name[0] = 0;
	LightLock_Lock(&lk);
	if (at < n) {
		const char *p = strrchr(list[at], '/');
		snprintf(name, sz, "%s", p ? p + 1 : list[at]);
	}
	LightLock_Unlock(&lk);
	char *dot = strrchr(name, '.');
	if (dot) *dot = 0;
}

bool music_now(char *s, size_t sz) {
	if (!dsp_up || state == M_STOPPED) return false;
	char name[64];
	song_name(name, sizeof name);
	u32 p = hz ? played / hz : 0;
	if (state == M_LOADING) snprintf(s, sz, "... %s", name);
	else snprintf(s, sz, "%s %s %lu:%02lu", state == M_PAUSED ? "||" : ">", name, p / 60, p % 60);
	return true;
}

int music_info(char *name, size_t sz, float *pos, float *length, int *idx, int *cnt) {   // M_ state, 0 = stopped
	if (!dsp_up || state == M_STOPPED) return 0;
	song_name(name, sz);
	*pos = hz ? (float)played / hz : 0;
	*length = hz ? (float)len / hz : 0;
	*idx = at + 1;
	*cnt = n;
	return want >= 0 ? M_LOADING : state;
}

void music_seek(float s) { seek = s < 0 ? 0 : (int)s; }
void music_skip(int d) { int k = at + d; if (dsp_up && state != M_STOPPED && k >= 0 && k < n) want = k; }
void music_stop(void) { if (dsp_up) want = -2; }

float music_volume(float d) {   // change it by d (0: just ask); kept on the card
	if (d) {
		vol += d;
		if (vol < 0.25f) vol = 0.25f;
		if (vol > 4) vol = 4;
		FILE *f = fopen(VOL_FILE, "w");
		if (f) { fprintf(f, "%d\n", (int)(vol * 100 + 0.5f)); fclose(f); }
	}
	return vol;
}

void music_toggle(void) {
	if (state == M_PLAYING || state == M_PAUSED) { state = state == M_PLAYING ? M_PAUSED : M_PLAYING; ndspChnSetPaused(0, state == M_PAUSED); }
}

void music_exit(void) {
	if (dsp_up) {
		quit = true;
		threadJoin(th, U64_MAX);
		threadFree(th);
		unload();
	}
	if (dsp) ndspExit();
	linearFree(pcm);
	linearFree(chime_pcm);
	dsp = dsp_up = false;
}

// ---- Lua: bento.music.play(list[, i[, from seconds]]) status() pause([on]) stop() skip(n) seek(seconds) volume([%])
static int m_play(lua_State *L) {
	luaL_checktype(L, 1, LUA_TTABLE);
	int k = luaL_optinteger(L, 2, 1) - 1, cnt = luaL_len(L, 1);
	luaL_argcheck(L, k >= 0 && k < cnt, 2, "no such song");
	if (!dsp_up) {
		if (!dsp_start()) { luaL_pushfail(L); lua_pushstring(L, "no sound firmware: run DSP1 once (it saves sdmc:/3ds/dspfirm.cdc)"); return 2; }
		FILE *f = fopen(VOL_FILE, "r");
		int pc;
		if (f) { if (fscanf(f, "%d", &pc) == 1 && pc >= 25 && pc <= 400) vol = pc / 100.0f; fclose(f); }
		pcm = linearAlloc(NBUF * FRAMES * 2 * sizeof(s16));
		for (int b = 0; b < NBUF; b++) wb[b].data_pcm16 = pcm + b * FRAMES * 2;
		LightLock_Init(&lk);
		s32 prio = 0x30;
		svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
		quit = false;
		th = threadCreate(player, NULL, 128 * 1024, prio - 1, -2, false);   // above the UI: sound must not stutter
		dsp_up = true;
	}
	char **nl = malloc(sizeof(char *) * cnt);
	for (int i = 0; i < cnt; i++) { lua_geti(L, 1, i + 1); nl[i] = strdup(luaL_checkstring(L, -1)); lua_pop(L, 1); }
	LightLock_Lock(&lk);
	for (int i = 0; i < n; i++) free(list[i]);
	free(list);
	list = nl; n = cnt;
	LightLock_Unlock(&lk);
	seek = -1;
	from = luaL_optinteger(L, 3, 0);   // before want: the player reads it once the song is loaded
	want = k;
	lua_pushboolean(L, 1);
	return 1;
}

static int m_status(lua_State *L) {
	lua_newtable(L);
	lua_pushstring(L, dsp_up && want >= 0 ? "loading" : STATE[state]);
	lua_setfield(L, -2, "state");
	if (dsp_up) {
		LightLock_Lock(&lk);
		if (at < n) { lua_pushstring(L, list[at]); lua_setfield(L, -2, "path"); }
		LightLock_Unlock(&lk);
	}
	lua_pushinteger(L, at + 1); lua_setfield(L, -2, "index");
	lua_pushinteger(L, n); lua_setfield(L, -2, "count");
	lua_pushnumber(L, hz ? (double)played / hz : 0); lua_setfield(L, -2, "pos");
	lua_pushnumber(L, hz ? (double)len / hz : 0); lua_setfield(L, -2, "len");
	if (err[0]) { lua_pushstring(L, err); lua_setfield(L, -2, "err"); }
	return 1;
}

static int m_pause(lua_State *L) {
	if (lua_isnone(L, 1) || lua_toboolean(L, 1) != (state == M_PAUSED)) music_toggle();
	return 0;
}
static int m_stop(lua_State *L) { (void)L; music_stop(); return 0; }
static int m_skip(lua_State *L) { music_skip(luaL_checkinteger(L, 1)); return 0; }
static int m_seek(lua_State *L) { music_seek(luaL_checknumber(L, 1)); return 0; }
static int m_volume(lua_State *L) {   // volume([percent]): the gain, 25 to 400
	if (!lua_isnoneornil(L, 1)) music_volume(luaL_checknumber(L, 1) / 100 - vol);
	lua_pushinteger(L, (int)(vol * 100 + 0.5f));
	return 1;
}

void music_open(lua_State *L) {   // bento.music, with the bento table on top of the stack
	static const luaL_Reg F[] = { { "play", m_play }, { "status", m_status }, { "pause", m_pause }, { "stop", m_stop },
		{ "skip", m_skip }, { "seek", m_seek }, { "volume", m_volume }, { NULL, NULL } };
	lua_newtable(L);
	luaL_setfuncs(L, F, 0);
	lua_setfield(L, -2, "music");
}
