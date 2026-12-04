# libnfs (third_party/libnfs-src, tag libnfs-8.0.1, LGPL-2.1) as a static lib for the 3DS.
# Runs inside the devkitarm image; build.sh calls it before pulldown.
include $(DEVKITARM)/base_rules
SRC := ../libnfs-src
OBJS := $(addprefix $(SRC)/, lib/init.o lib/pdu.o lib/socket.o lib/nfs_v3.o lib/nfs_v4.o lib/libnfs.o \
	lib/libnfs-sync.o lib/libnfs-zdr.o mount/mount.o mount/libnfs-raw-mount.o portmap/portmap.o \
	portmap/libnfs-raw-portmap.o nfs/nfs.o nfs/libnfs-raw-nfs.o nfs/nfsacl.o nfs4/nfs4.o nfs4/libnfs-raw-nfs4.o) compat3ds.o
CFLAGS := -O2 -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -D__3DS__ -DHAVE_CONFIG_H -D_U_= \
	-I. -I$(DEVKITPRO)/libctru/include -I$(SRC)/include -I$(SRC)/include/nfsc -I$(SRC)/mount -I$(SRC)/nfs \
	-I$(SRC)/nfs4 -I$(SRC)/portmap -w
libnfs.a: $(OBJS)
	$(AR) rcs $@ $^
%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@
clean:
	rm -f $(OBJS) libnfs.a
