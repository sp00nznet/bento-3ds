/* writev/readv over plain send/recv: libctru sockets have no scatter/gather. */
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <unistd.h>
#include "config.h"
#undef connect

ssize_t writev(int fd, const struct iovec *iov, int iovcnt) {
	size_t total = 0;
	for (int i = 0; i < iovcnt; i++) total += iov[i].iov_len;
	/* ponytail: one copy into one send, so a record goes out in one piece; fine for NFS-sized PDUs. */
	char *buf = malloc(total ? total : 1), *p = buf;
	if (!buf) return -1;
	for (int i = 0; i < iovcnt; i++) {
		memcpy(p, iov[i].iov_base, iov[i].iov_len);
		p += iov[i].iov_len;
	}
	ssize_t n = send(fd, buf, total, 0);
	free(buf);
	return n;
}

ssize_t readv(int fd, const struct iovec *iov, int iovcnt) {
	ssize_t total = 0;
	for (int i = 0; i < iovcnt; i++) {
		ssize_t n = recv(fd, iov[i].iov_base, iov[i].iov_len, 0);
		if (n < 0) return total ? total : -1;
		total += n;
		if ((size_t)n < iov[i].iov_len) break;
	}
	return total;
}

/* No users on the 3DS. AUTH_SYS sends these; a server with root_squash maps 0 to nobody, which can still
   read a world-readable share. Override per share with ?uid=1000&gid=1000 on the nfs:// address. */
uid_t getuid(void) { return 0; }
gid_t getgid(void) { return 0; }

/* Connect blocking, then hand libnfs back its non-blocking socket. Done non-blocking, the 3DS reports POLLOUT
   while the connect is still going and SO_ERROR comes back as the 3DS's own EINPROGRESS (-26, untranslated by
   libctru), which libnfs takes for a failure ("socket error ...(-26) while connecting"). */
int nfs3ds_connect(int fd, const struct sockaddr *addr, socklen_t len) {
	int fl = fcntl(fd, F_GETFL, 0);
	fcntl(fd, F_SETFL, fl & ~O_NONBLOCK);
	int r = connect(fd, addr, len);
	int e = errno;
	fcntl(fd, F_SETFL, fl);
	errno = e;
	return r;
}
