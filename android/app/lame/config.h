/* config.h do LAME 3.100 para o Android (clang do NDK), no lugar do configMS.h do MSVC. */
#ifndef WHYNOT_LAME_ANDROID_CONFIG_H
#define WHYNOT_LAME_ANDROID_CONFIG_H

#include <stdint.h>

#define STDC_HEADERS 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_LIMITS_H 1
#define HAVE_STDINT_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_STRCHR 1
#define HAVE_MEMCPY 1
#define PACKAGE "lame"
#define PROTOTYPES 1
#define USE_FAST_LOG 1
#define LAME_LIBRARY_BUILD 1

typedef long double ieee854_float80_t;
typedef double      ieee754_float64_t;
typedef float       ieee754_float32_t;

/* o SSE do quantize só no emulador (x86_64); no celular (arm64) fica o C puro */
#if defined(__x86_64__) || defined(__i386__)
 #define HAVE_XMMINTRIN_H 1
#endif

#endif
