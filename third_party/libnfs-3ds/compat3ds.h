/* What libnfs wants that newlib + libctru don't have. Pulled in by config.h. */
#ifndef LIBNFS_COMPAT3DS_H
#define LIBNFS_COMPAT3DS_H
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

#ifndef IPPORT_RESERVED
#define IPPORT_RESERVED 1024
#endif
#define IFNAMSIZ 16
#define NO_SRV_AUTOSCAN   /* scanning the LAN for servers needs SIOCGIFCONF; PULLDOWN takes an address */
#define getservbyport(a, b) NULL
#define major(a) 0
#define minor(a) 0

/* libctru has the AF_INET6 constant but no IPv6 types. libnfs only touches these on an AF_INET6
   address, which the 3DS never resolves; the layout matches the 0x1C sockaddr_storage. */
struct in6_addr {
	uint8_t s6_addr[16];
};
struct sockaddr_in6 {
	sa_family_t sin6_family;
	in_port_t sin6_port;
	uint32_t sin6_flowinfo;
	struct in6_addr sin6_addr;
	uint32_t sin6_scope_id;
};

/* libctru reports a non-blocking connect() that is still going as EAGAIN; libnfs waits only on EINPROGRESS. */
int nfs3ds_connect(int fd, const struct sockaddr *addr, socklen_t len);
#define connect nfs3ds_connect

struct iovec {
	void *iov_base;
	size_t iov_len;
};
ssize_t writev(int fd, const struct iovec *iov, int iovcnt);
ssize_t readv(int fd, const struct iovec *iov, int iovcnt);
#endif
