/* PS5 configuration for the headers only: the few functions the port uses are in sdl/sdl_ps5.cpp */
#ifndef SDL_config_h_
#define SDL_config_h_
#include <SDL2/SDL_platform.h>
#include <stddef.h>
#include <stdint.h>
#define HAVE_LIBC 1
#define STDC_HEADERS 1
#define HAVE_STDINT_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1
#define HAVE_STDIO_H 1
#define HAVE_MATH_H 1
#define SDL_DISABLE_IMMINTRIN_H 1
#endif
