/* Minimal SDL2 stub for offline core unit tests. */
#ifndef SB_TEST_SDL_STUB_H
#define SB_TEST_SDL_STUB_H
#include <stdint.h>
typedef uint32_t Uint32;
typedef enum { SDL_FALSE = 0, SDL_TRUE = 1 } SDL_bool;
typedef struct SDL_Window SDL_Window;
typedef struct { int unused; } SDL_KeyboardEvent;
typedef union { uint32_t type; } SDL_Event;
#endif
