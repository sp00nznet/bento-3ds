// stb_vorbis on its own: its names clash with minimp3 in music.c
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
