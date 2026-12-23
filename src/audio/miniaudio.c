/* miniaudio's implementation (CMakeLists.txt), with stb_vorbis's, which miniaudio decodes Ogg Vorbis
 * with: every sound in assets/audio is Vorbis. Encoding, FLAC and MP3 are left out (the build sets
 * MA_NO_* for this file and for everything that includes the header). */
#define STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "extras/stb_vorbis.c"
