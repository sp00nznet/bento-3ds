// Fetching a file off the network: http:// through the system's HTTP service (PULLDOWN's http_get), nfs:// through
// libnfs. Blocking; the shell runs it on a worker thread (bento.get).
#define _GNU_SOURCE   // fopencookie
#include "bento.h"
#include <fcntl.h>
#include <malloc.h>
#include <nfsc/libnfs.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NET_MAX (32 * 1024 * 1024)   // a package file bigger than this is a mistake

void net_init(void) {
	httpcInit(0);
	sslcInit(0);   // mbedtls's random numbers come from the SSL service (sslcGenerateRandomData)
	u32 *buf = memalign(0x1000, 0x100000);   // ponytail: 1 MB for the socket service (libnfs), the usual homebrew size
	if (buf && R_FAILED(socInit(buf, 0x100000))) free(buf);
}

static char *http_get(const char *url, u32 *len, char *err, size_t en) {
	httpcContext ctx;
	u32 code = 0, size = 0, got = 0, cap = 64 * 1024;
	if (R_FAILED(httpcOpenContext(&ctx, HTTPC_METHOD_GET, url, 1))) { snprintf(err, en, "bad address"); return NULL; }
	httpcSetSSLOpt(&ctx, SSLCOPT_DisableVerify);
	httpcAddRequestHeaderField(&ctx, "User-Agent", "bento");
	if (R_FAILED(httpcBeginRequest(&ctx)) || R_FAILED(httpcGetResponseStatusCode(&ctx, &code)) || code != 200) {
		if (code) snprintf(err, en, "HTTP %lu", code); else snprintf(err, en, "no answer");
		httpcCloseContext(&ctx);
		return NULL;
	}
	httpcGetDownloadSizeState(&ctx, NULL, &size);
	if (size > NET_MAX) { snprintf(err, en, "too big (%lu bytes)", size); httpcCloseContext(&ctx); return NULL; }
	if (size) cap = size + 1;
	char *buf = malloc(cap);
	Result r;
	for (;;) {
		u32 chunk = 0;
		r = httpcDownloadData(&ctx, (u8 *)buf + got, cap - 1 - got, &chunk);
		got += chunk;
		if (r != (Result)HTTPC_RESULTCODE_DOWNLOADPENDING) break;
		if (got + 1 >= cap) {
			if (cap >= NET_MAX) break;
			buf = realloc(buf, cap *= 2);
		}
	}
	httpcCloseContext(&ctx);
	if (R_FAILED(r)) { free(buf); snprintf(err, en, "transfer failed (%08lx)", r); return NULL; }
	buf[got] = 0;
	*len = got;
	return buf;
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
	if (strstr(url, "://")) {   // ponytail: http(s) is fetched whole (32 MB); stream it with Range requests if podcasts want it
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
