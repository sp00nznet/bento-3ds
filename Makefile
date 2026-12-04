APP_TITLE       := BENTO
APP_DESCRIPTION := a small desktop for the 3DS
APP_AUTHOR      := sp00nznet
TARGET          := bento
include $(dir $(lastword $(MAKEFILE_LIST)))common.mk
CFLAGS          += -std=gnu11
