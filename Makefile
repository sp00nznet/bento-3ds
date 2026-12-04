APP_TITLE       := BENTO
APP_DESCRIPTION := a small desktop for the 3DS
APP_AUTHOR      := sp00nznet
TARGET          := bento
SOURCES         := source third_party/lua
INCLUDES        := third_party/lua third_party/minimp3 third_party/stb
LIBS            := -lnfs -lcurl -larchive -lturbojpeg -lpng16 -lbz2 -llzma -llz4 -lzstd -lz -lmbedtls -lmbedx509 -lmbedcrypto -lcitro2d -lcitro3d -lctru -lm
LIBDIRS          = $(PORTLIBS) $(CTRULIB) $(TOPDIR)/third_party/out
include $(dir $(lastword $(MAKEFILE_LIST)))common.mk
CFLAGS          += -std=gnu11

# libnfs (third_party/libnfs-src, a submodule) built by third_party/libnfs-3ds (shelf-3ds's PULLDOWN build), staged
# into third_party/out so LIBDIRS finds it.
.PHONY: deps
deps:
	@$(MAKE) --no-print-directory -C third_party/libnfs-3ds
	@mkdir -p third_party/out/lib third_party/out/include
	@cp third_party/libnfs-3ds/libnfs.a third_party/out/lib/
	@cp -r third_party/libnfs-src/include/nfsc third_party/out/include/
