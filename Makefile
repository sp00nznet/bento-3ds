APP_TITLE       := BENTO
APP_DESCRIPTION := a small desktop for the 3DS
APP_AUTHOR      := sp00nznet
TARGET          := bento
SOURCES         := source third_party/lua
INCLUDES        := third_party/lua
include $(dir $(lastword $(MAKEFILE_LIST)))common.mk
CFLAGS          += -std=gnu11
