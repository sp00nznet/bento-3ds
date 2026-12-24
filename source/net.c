// Fetching a file off the network: http(s):// through libcurl, nfs:// through libnfs. Blocking; the shell runs it on a
// worker thread (bento.get). And downloads to the SD card, queued, on a thread of their own (bento.download).
#define _GNU_SOURCE   // fopencookie
#include "bento.h"
#include <fcntl.h>
#include <malloc.h>
#include <curl/curl.h>
#include <nfsc/libnfs.h>
#include <sys/stat.h>
#include "lauxlib.h"
#include "lua.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NET_MAX (32 * 1024 * 1024)   // a package file bigger than this is a mistake

void net_init(void) {
	sslcInit(0);   // mbedtls's random numbers come from the SSL service (sslcGenerateRandomData)
	u32 *buf = memalign(0x1000, 0x100000);   // ponytail: 1 MB for the socket service (libnfs), the usual homebrew size
	if (buf && R_FAILED(socInit(buf, 0x100000))) free(buf);
	curl_global_init(CURL_GLOBAL_DEFAULT);
}

// ---- http(s) through libcurl (mbedtls): redirects, gzip and the TLS that sites ask for now, which the system's
// HTTP service lacks. The certificate is not checked (there is no CA list on the SD card).
static CURL *easy(const char *url, char *errbuf) {
	CURL *c = curl_easy_init();
	curl_easy_setopt(c, CURLOPT_URL, url);
	curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
	curl_easy_setopt(c, CURLOPT_MAXREDIRS, 10L);
	curl_easy_setopt(c, CURLOPT_USERAGENT, "bento");
	curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");   // gzip: a feed is a fifth the size
	curl_easy_setopt(c, CURLOPT_SSL_VERIFYPEER, 0L);   // ponytail: no CA bundle; a cacert.pem on the SD card if it matters
	curl_easy_setopt(c, CURLOPT_SSL_VERIFYHOST, 0L);
	curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 20L);
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);   // stalled for 60 s: give up
	curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 60L);
	curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
	curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
	errbuf[0] = 0;
	return c;
}

static void curl_err(CURL *c, CURLcode r, const char *errbuf, char *err, size_t en) {
	long code = 0;
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
	if (r == CURLE_HTTP_RETURNED_ERROR) snprintf(err, en, "HTTP %ld", code);
	else if (r == CURLE_OPERATION_TIMEDOUT) snprintf(err, en, "timed out");
	else snprintf(err, en, "%s", errbuf[0] ? errbuf : curl_easy_strerror(r));
}

typedef struct { char *buf; u32 got, cap; } Mem;
static size_t mem_write(char *p, size_t sz, size_t nm, void *u) {
	Mem *m = u;
	size_t n = sz * nm;
	if (m->got + n + 1 > NET_MAX) return 0;
	if (m->got + n + 1 > m->cap) {
		while (m->got + n + 1 > m->cap) m->cap *= 2;
		m->buf = realloc(m->buf, m->cap);
	}
	memcpy(m->buf + m->got, p, n);
	m->got += n;
	return n;
}

static char *http_get(const char *url, u32 *len, char *err, size_t en) {
	char eb[CURL_ERROR_SIZE];
	Mem m = { malloc(64 * 1024), 0, 64 * 1024 };
	CURL *c = easy(url, eb);
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, mem_write);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &m);
	CURLcode r = curl_easy_perform(c);
	if (r == CURLE_WRITE_ERROR) snprintf(err, en, "too big (over %d MB)", NET_MAX >> 20);
	else if (r) curl_err(c, r, eb, err, en);
	curl_easy_cleanup(c);
	if (r) { free(m.buf); return NULL; }
	m.buf[m.got] = 0;
	*len = m.got;
	return m.buf;
}

// Any request (bento.http): the status and the body whatever the status, so an API's error message gets through.
char *net_request(const char *method, const char *url, char *const *hdr, int nh, const char *body, size_t blen,
                  long *status, u32 *len, char *err, size_t en) {
	char eb[CURL_ERROR_SIZE];
	Mem m = { malloc(64 * 1024), 0, 64 * 1024 };
	CURL *c = easy(url, eb);
	curl_easy_setopt(c, CURLOPT_FAILONERROR, 0L);
	curl_easy_setopt(c, CURLOPT_CUSTOMREQUEST, method);
	struct curl_slist *h = NULL;
	for (int i = 0; i < nh; i++) h = curl_slist_append(h, hdr[i]);
	curl_easy_setopt(c, CURLOPT_HTTPHEADER, h);
	if (body) {
		curl_easy_setopt(c, CURLOPT_POSTFIELDS, body);
		curl_easy_setopt(c, CURLOPT_POSTFIELDSIZE_LARGE, (curl_off_t)blen);
	}
	curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, mem_write);
	curl_easy_setopt(c, CURLOPT_WRITEDATA, &m);
	CURLcode r = curl_easy_perform(c);
	*status = 0;
	curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, status);
	if (r == CURLE_WRITE_ERROR) snprintf(err, en, "too big (over %d MB)", NET_MAX >> 20);
	else if (r) curl_err(c, r, eb, err, en);
	curl_easy_cleanup(c);
	curl_slist_free_all(h);
	if (r) { free(m.buf); return NULL; }
	m.buf[m.got] = 0;
	*len = m.got;
	return m.buf;
}

// ponytail: one mount per file; keep the context per folder if installs get slow
static char *nfs_get(const char *url, u32 *len, char *err, size_t en) {
	struct nfs_context *c = nfs_init_context();
	if (!c) { snprintf(err, en, "no NFS context"); return NULL; }
	nfs_set_timeout(c, 5000);
	char *buf = NULL;
	struct nfs_url *u = nfs_parse_url_full(c, url);
	struct nfsfh *fh = NULL;
	struct nfs_stat_64 st;
	if (!u) snprintf(err, en, "%s", nfs_get_error(c));
	else if (nfs_mount(c, u->server, u->path)) snprintf(err, en, "mount %s: %s", u->path, nfs_get_error(c));
	else if (nfs_open(c, u->file, O_RDONLY, &fh)) snprintf(err, en, "%s", nfs_get_error(c));
	else if (nfs_fstat64(c, fh, &st) || st.nfs_size > NET_MAX) snprintf(err, en, "can't size it");
	else {
		buf = malloc(st.nfs_size + 1);
		u32 got = 0;
		while (got < st.nfs_size) {
			int n = nfs_read(c, fh, buf + got, st.nfs_size - got > 65536 ? 65536 : st.nfs_size - got);
			if (n <= 0) break;
			got += n;
		}
		if (got != st.nfs_size) { snprintf(err, en, "read failed: %s", nfs_get_error(c)); free(buf); buf = NULL; }
		else { buf[got] = 0; *len = got; }
	}
	if (fh) nfs_close(c, fh);
	if (u) nfs_destroy_url(u);
	nfs_destroy_context(c);
	return buf;
}

// ---- an nfs:// file as a FILE*, read as it's needed (music streams a podcast this way)
typedef struct { struct nfs_context *c; struct nfsfh *fh; } NfsF;

static ssize_t nf_read(void *p, char *buf, size_t n) { NfsF *f = p; int r = nfs_read(f->c, f->fh, buf, n); return r < 0 ? -1 : r; }
static int nf_seek(void *p, _off64_t *off, int whence) {
	NfsF *f = p;
	uint64_t cur;
	if (nfs_lseek(f->c, f->fh, *off, whence, &cur)) return -1;
	*off = cur;
	return 0;
}
static int nf_close(void *p) { NfsF *f = p; nfs_close(f->c, f->fh); nfs_destroy_context(f->c); free(f); return 0; }

static FILE *nfs_open_file(const char *url, char *err, size_t en) {
	NfsF *f = calloc(1, sizeof *f);
	f->c = nfs_init_context();
	if (!f->c) { free(f); snprintf(err, en, "no NFS context"); return NULL; }
	nfs_set_timeout(f->c, 5000);
	struct nfs_url *u = nfs_parse_url_full(f->c, url);
	if (!u) snprintf(err, en, "%s", nfs_get_error(f->c));
	else if (nfs_mount(f->c, u->server, u->path)) snprintf(err, en, "mount %s: %s", u->path, nfs_get_error(f->c));
	else if (nfs_open(f->c, u->file, O_RDONLY, &f->fh)) snprintf(err, en, "%s", nfs_get_error(f->c));
	if (u) nfs_destroy_url(u);
	FILE *fp = NULL;
	if (f->fh) fp = fopencookie(f, "rb", (cookie_io_functions_t){ nf_read, NULL, nf_seek, nf_close });
	if (fp) { setvbuf(fp, NULL, _IOFBF, 64 * 1024); return fp; }
	if (f->fh) nfs_close(f->c, f->fh);
	nfs_destroy_context(f->c);
	free(f);
	return NULL;
}

FILE *net_open(const char *url, char *err, size_t en, char **mem) {
	*mem = NULL;
	if (!strncmp(url, "nfs://", 6)) return nfs_open_file(url, err, en);
	if (strstr(url, "://")) {   // ponytail: http(s) is fetched whole (32 MB); download it first, or stream with Range requests if that matters
		u32 len;
		if (!(*mem = net_get(url, &len, err, en))) return NULL;
		return fmemopen(*mem, len, "rb");
	}
	FILE *f = fopen(url, "rb");
	if (!f) { snprintf(err, en, "can't open %.80s", url); return NULL; }
	setvbuf(f, NULL, _IOFBF, 64 * 1024);   // the SD card likes big reads
	return f;
}

char *net_get(const char *url, u32 *len, char *err, size_t en) {
	if (!strncmp(url, "http://", 7) || !strncmp(url, "https://", 8)) return http_get(url, len, err, en);
	if (!strncmp(url, "nfs://", 6)) return nfs_get(url, len, err, en);
	snprintf(err, en, "not http:// or nfs://: %s", url);
	return NULL;
}

// ---- downloads: a queue, one at a time, into NAME.part, renamed when it's whole. A .part left over is picked up
// where it stopped (a Range request). They go on while apps come and go.
enum { D_WAIT, D_GET, D_DONE, D_FAIL };
static const char *DSTATE[] = { "waiting", "getting", "done", "failed" };
typedef struct { char *url, *path; FILE *f; volatile u64 got, size; volatile int state; volatile bool stop; char err[100]; bool told; } Dl;
static Dl **dls;   // ponytail: never freed (one per episode fetched); prune finished ones if sessions get that long
static int ndl;
static LightLock dlk;
static Thread dlt;
static volatile bool dl_quit;

static size_t dl_write(char *p, size_t sz, size_t nm, void *u) {
	Dl *d = u;
	size_t n = fwrite(p, sz, nm, d->f);
	d->got += n * sz;
	return n * sz;
}
static int dl_progress(void *u, curl_off_t total, curl_off_t now, curl_off_t ut, curl_off_t un) {
	(void)ut; (void)un;
	Dl *d = u;
	if (total > 0) d->size = d->got - now + total;   // what this request brings, after what was there
	return d->stop || dl_quit;
}

static void dl_fetch(Dl *d) {
	char part[300], eb[CURL_ERROR_SIZE];
	snprintf(part, sizeof part, "%s.part", d->path);
	for (int tries = 0; tries < 2; tries++) {
		struct stat st;
		u64 have = stat(part, &st) ? 0 : st.st_size;
		if (!(d->f = fopen(part, have ? "ab" : "wb"))) { snprintf(d->err, sizeof d->err, "can't write %.80s", part); d->state = D_FAIL; return; }
		setvbuf(d->f, NULL, _IOFBF, 64 * 1024);   // the SD card likes big writes
		d->got = have;
		d->size = 0;
		CURL *c = easy(d->url, eb);
		curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, dl_write);
		curl_easy_setopt(c, CURLOPT_WRITEDATA, d);
		curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, dl_progress);
		curl_easy_setopt(c, CURLOPT_XFERINFODATA, d);
		curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
		curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 20L);   // stalled: fail, and A goes on from the .part
		if (have) curl_easy_setopt(c, CURLOPT_RESUME_FROM_LARGE, (curl_off_t)have);
		CURLcode r = curl_easy_perform(c);
		long code = 0;
		curl_easy_getinfo(c, CURLINFO_RESPONSE_CODE, &code);
		fclose(d->f);
		if (r == CURLE_RANGE_ERROR && have) { curl_easy_cleanup(c); remove(part); continue; }   // the server won't resume: from the start
		if (r == CURLE_HTTP_RETURNED_ERROR && code == 416 && have) r = CURLE_OK;   // the .part was already whole
		if (r) {
			if (d->stop || dl_quit) snprintf(d->err, sizeof d->err, "stopped");
			else curl_err(c, r, eb, d->err, sizeof d->err);
			curl_easy_cleanup(c);
			if (d->stop) remove(part);   // cancelled: nothing to come back to
			d->state = D_FAIL;   // otherwise the .part stays, to go on from
			blog("download %s: %s", d->path, d->err);
			return;
		}
		curl_easy_cleanup(c);
		remove(d->path);
		if (rename(part, d->path)) { snprintf(d->err, sizeof d->err, "can't rename %.80s", part); d->state = D_FAIL; return; }
		d->size = d->got;
		d->state = D_DONE;
		blog("download %s: %llu bytes", d->path, d->got);
		return;
	}
}

static void dl_thread(void *arg) {
	(void)arg;
	while (!dl_quit) {
		Dl *d = NULL;
		LightLock_Lock(&dlk);
		for (int i = 0; i < ndl && !d; i++) if (dls[i]->state == D_WAIT) d = dls[i];
		if (d) d->state = D_GET;
		LightLock_Unlock(&dlk);
		if (d) dl_fetch(d); else svcSleepThread(250 * 1000 * 1000);
	}
}

void net_exit(void) {
	if (!dlt) return;
	dl_quit = true;
	threadJoin(dlt, U64_MAX);   // the transfer stops at its next progress call
	threadFree(dlt);
}

// bento.download(url, path) queues a download to path (again, if it failed or was cancelled; nothing if it's queued).
// bento.downloads() lists them: { url, path, got, size, state = waiting|getting|done|failed, err }.
// bento.cancel(path) stops one and throws its .part away.
void net_watch(void) {   // the queue has run dry: what came since the last time it did
	int done = 0, failed = 0;
	const char *one = "";
	for (int i = 0; i < ndl; i++) if (dls[i]->state == D_WAIT || dls[i]->state == D_GET) return;
	for (int i = 0; i < ndl; i++) {
		Dl *d = dls[i];
		if (d->told) continue;
		d->told = true;
		if (d->state == D_DONE) { done++; one = strrchr(d->path, '/') ? strrchr(d->path, '/') + 1 : d->path; }
		else if (strcmp(d->err, "stopped")) failed++;
	}
	if (done == 1 && !failed) notify("Downloads", "here: %s", one);
	else if (done && !failed) notify("Downloads", "%d are here", done);
	else if (failed) notify("Downloads", done ? "%d failed, the rest are here" : "%d failed", failed);
}

static Dl *dl_find(const char *path) {
	for (int i = 0; i < ndl; i++) if (!strcmp(dls[i]->path, path)) return dls[i];
	return NULL;
}

static int l_download(lua_State *L) {
	const char *url = luaL_checkstring(L, 1), *path = luaL_checkstring(L, 2);
	if (!dlt) {
		LightLock_Init(&dlk);
		s32 prio = 0x30;
		svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
		dlt = threadCreate(dl_thread, NULL, 64 * 1024, prio + 1, -2, false);   // below the desktop, like bento.get
	}
	LightLock_Lock(&dlk);
	Dl *d = dl_find(path);
	if (!d) {
		d = calloc(1, sizeof *d);
		d->path = strdup(path);
		dls = realloc(dls, sizeof(Dl *) * (ndl + 1));
		dls[ndl++] = d;
	}
	if ((d->state != D_WAIT && d->state != D_GET) || !d->url) {
		free(d->url);
		d->url = strdup(url);
		d->err[0] = 0;
		d->stop = false;
		d->got = d->size = 0;
		d->told = false;
		d->state = D_WAIT;
	}
	LightLock_Unlock(&dlk);
	lua_pushboolean(L, 1);
	return 1;
}

static int l_downloads(lua_State *L) {
	lua_newtable(L);
	if (!dlt) return 1;
	LightLock_Lock(&dlk);
	for (int i = 0; i < ndl; i++) {
		Dl *d = dls[i];
		lua_newtable(L);
		lua_pushstring(L, d->url); lua_setfield(L, -2, "url");
		lua_pushstring(L, d->path); lua_setfield(L, -2, "path");
		lua_pushinteger(L, d->got); lua_setfield(L, -2, "got");
		lua_pushinteger(L, d->size); lua_setfield(L, -2, "size");
		lua_pushstring(L, DSTATE[d->state]); lua_setfield(L, -2, "state");
		if (d->err[0]) { lua_pushstring(L, d->err); lua_setfield(L, -2, "err"); }
		lua_rawseti(L, -2, i + 1);
	}
	LightLock_Unlock(&dlk);
	return 1;
}

static int l_cancel(lua_State *L) {
	const char *path = luaL_checkstring(L, 1);
	if (!dlt) return 0;
	LightLock_Lock(&dlk);
	Dl *d = dl_find(path);
	if (d && d->state == D_WAIT) { d->state = D_FAIL; snprintf(d->err, sizeof d->err, "stopped"); }
	else if (d && d->state == D_GET) d->stop = true;
	LightLock_Unlock(&dlk);
	char part[300];
	snprintf(part, sizeof part, "%s.part", path);
	if (d && d->state == D_FAIL) remove(part);   // a getting one removes its own when it stops
	return 0;
}

void net_open_lua(lua_State *L) {   // onto the bento table on top of the stack
	static const luaL_Reg F[] = { { "download", l_download }, { "downloads", l_downloads }, { "cancel", l_cancel }, { NULL, NULL } };
	luaL_setfuncs(L, F, 0);
}
