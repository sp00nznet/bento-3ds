// File operations for Files, one at a time on their own thread: creating a file can stall for half a minute on a big
// slow card (the first hardware run), and a copy takes as long as it takes. The desktop goes on meanwhile.
// A copy is built as <name>.copying and renamed when whole, so a stopped or failed one leaves nothing half-made.
#include "bento.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define P 640
volatile u32 op_gen;
static volatile bool busy, stopping;
static volatile u32 done_kb;
static int kind;
static char from[P], to[P];           // the job, absolute paths; to is the wanted name (a taken one gets " (2)")
static char src[P], dst[P];           // the copy's place in the tree: grown and trimmed in place
static char result[96], made[P];

static const char *base(const char *p) { const char *s = strrchr(p, '/'); return s ? s + 1 : p; }
static bool exists(const char *p) { struct stat st; return !stat(p, &st); }

bool path_inside(const char *p, const char *dir) {   // strictly below dir; FAT doesn't mind case
	size_t n = strlen(dir);
	return !strncasecmp(p, dir, n) && p[n] == '/' && p[n + 1];
}

bool path_fixed(const char *p) {   // what Files won't move, rename or delete: the console or BENTO needs it there
	static const char *K[] = { "sdmc:/Nintendo 3DS", "sdmc:/luma", "sdmc:/boot.firm", "sdmc:/boot.3dsx" };
	for (unsigned i = 0; i < sizeof K / sizeof *K; i++) if (!strcasecmp(p, K[i])) return true;
	return !strcasecmp(p, TRASH) || path_inside(TRASH, p);
}

static bool copy_file(void) {
	static char buf[128 * 1024];
	int i = open(src, O_RDONLY), o = i < 0 ? -1 : open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0666);
	bool ok = i >= 0 && o >= 0;
	u32 part = 0;
	while (ok) {
		if (stopping) { errno = ECANCELED; ok = false; break; }
		int n = read(i, buf, sizeof buf), w = n > 0 ? write(o, buf, n) : 0;
		if (n <= 0) { ok = n == 0; break; }
		if (w != n) { if (w >= 0) errno = ENOSPC; ok = false; break; }
		part += n;
		done_kb += part / 1024;
		part %= 1024;
	}
	int e = errno;
	if (i >= 0) close(i);
	if (o >= 0 && close(o) && ok) { ok = false; e = errno; }
	errno = e;
	return ok;
}

static bool copy_tree(void) {   // src to dst, whatever it is
	struct stat st;
	if (stat(src, &st)) return false;
	if (!S_ISDIR(st.st_mode)) return copy_file();
	if (mkdir(dst, 0777)) return false;
	DIR *d = opendir(src);
	if (!d) return false;
	size_t ls = strlen(src), ld = strlen(dst);
	bool ok = true;
	struct dirent *e;
	while (ok && (e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (snprintf(src + ls, P - ls, "/%s", e->d_name) >= (int)(P - ls) || snprintf(dst + ld, P - ld, "/%s", e->d_name) >= (int)(P - ld)) { errno = ENAMETOOLONG; ok = false; }
		else ok = copy_tree();
		src[ls] = dst[ld] = 0;
	}
	int err = errno;
	closedir(d);
	errno = err;
	return ok;
}

static bool erase(const char *p) {   // a file, or a folder with everything in it (the system does the walking)
	struct stat st;
	if (stat(p, &st)) return false;
	if (!S_ISDIR(st.st_mode)) return !remove(p);
	u16 w[P];
	ssize_t n = utf8_to_utf16(w, (const u8 *)strchr(p, '/'), P - 1);
	if (n < 0 || n >= P) { errno = ENAMETOOLONG; return false; }
	w[n] = 0;
	FS_Archive sd;
	if (R_FAILED(FSUSER_OpenArchive(&sd, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, "")))) { errno = EIO; return false; }
	Result r = FSUSER_DeleteDirectoryRecursively(sd, fsMakePath(PATH_UTF16, w));
	FSUSER_CloseArchive(sd);
	if (R_FAILED(r)) errno = EIO;
	return R_SUCCEEDED(r);
}

static bool free_name(char *p) {   // "a.txt" taken: "a (2).txt"
	if (!exists(p)) return true;
	char stem[P], ext[64] = "";
	snprintf(stem, sizeof stem, "%s", p);
	struct stat st;
	char *dot = strrchr(base(stem), '.');
	if (dot && dot != base(stem) && strlen(dot) < sizeof ext && !stat(p, &st) && !S_ISDIR(st.st_mode)) { strcpy(ext, dot); *dot = 0; }
	for (int i = 2; i < 1000; i++)
		if (snprintf(p, P, "%s (%d)%s", stem, i, ext) < P && !exists(p)) return true;
	errno = EEXIST;
	return false;
}

static void op_fn(void *a) {
	(void)a;
	static const char *DID[] = { "copied", "moved", "to the Trash:", "renamed to", "made", "erased" };
	static const char *CANT[] = { "copy", "move", "delete", "rename", "make it", "erase" };
	u64 t0 = osGetTime();
	bool ok;
	errno = 0;
	switch (kind) {
	case OP_COPY: {
		char tmp[P];
		ok = free_name(to);
		if (ok && snprintf(tmp, P, "%s.copying", to) >= P) { errno = ENAMETOOLONG; ok = false; }
		if (!ok) break;
		if (exists(tmp)) erase(tmp);   // ours, from a run that never finished
		strcpy(src, from);
		strcpy(dst, tmp);
		ok = copy_tree() && !rename(tmp, to);
		if (!ok) { int e = errno; erase(tmp); errno = e; }
		break;
	}
	case OP_TRASH: mkdir(TRASH, 0777);   // and on into the move
	// fall through
	case OP_MOVE: ok = free_name(to) && !rename(from, to); break;
	case OP_RENAME:
		if (exists(to) && strcasecmp(from, to)) { errno = EEXIST; ok = false; }   // only its case changed: that's itself
		else ok = !rename(from, to);
		break;
	case OP_MKDIR: ok = !mkdir(to, 0777); break;
	default: ok = erase(from); if (!strcmp(from, TRASH)) mkdir(TRASH, 0777);
	}
	int e = errno;
	const char *name = base(kind == OP_ERASE ? from : to);
	if (ok) snprintf(result, sizeof result, "%s %.60s", DID[kind], !strcmp(from, TRASH) ? "everything in the Trash" : name);
	else if (e == ECANCELED) snprintf(result, sizeof result, "stopped; nothing was copied");
	else snprintf(result, sizeof result, "can't %s: %s", CANT[kind], strerror(e));
	snprintf(made, sizeof made, "%s", ok && kind != OP_ERASE && kind != OP_TRASH ? to : "");
	blog("op: %s (%s) in %llu ms", result, kind == OP_MKDIR ? to : from, osGetTime() - t0);
	op_gen++;
	busy = false;
}

bool op_start(int k, const char *a, const char *b, char *err, size_t n) {
	if (busy) { snprintf(err, n, "one thing at a time"); return false; }
	if (k == OP_ERASE ? strcmp(a, TRASH) && !path_inside(a, TRASH) : k != OP_COPY && k != OP_MKDIR && path_fixed(a)) { snprintf(err, n, "the console needs that where it is"); return false; }   // and only the Trash is ever erased
	if (k != OP_ERASE && k != OP_MKDIR && path_inside(b, a)) { snprintf(err, n, "a folder can't go inside itself"); return false; }
	if (strlen(a) >= P || strlen(b) >= P) { snprintf(err, n, "that path is too long"); return false; }
	kind = k;
	strcpy(from, a);
	strcpy(to, b);
	done_kb = 0;
	stopping = false;
	busy = true;
	s32 prio = 0x30;
	svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
	if (!threadCreate(op_fn, NULL, 32 * 1024, prio + 1, -2, true)) { busy = false; snprintf(err, n, "can't start a thread"); return false; }
	return true;
}

bool op_busy(char *s, size_t n) {
	if (!busy) return false;
	if (s) {
		if (kind == OP_COPY) snprintf(s, n, "%s %.24s  %.1f MB", stopping ? "stopping" : "copying", base(from), done_kb / 1024.0);
		else snprintf(s, n, "working...");
	}
	return true;
}

const char *op_result(const char **path) { *path = made; return result; }
void op_stop(void) { stopping = true; }
void op_exit(void) { stopping = true; while (busy) svcSleepThread(10000000); }
