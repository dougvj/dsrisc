#pragma once
#include "types.h"
#include "emulator.h"
#include <SDL2/SDL.h>

typedef struct framebuffer framebuffer;

framebuffer* framebuffer_create(u32 width, u32 height);
bool framebuffer_install(framebuffer* fb, emulator* emu, u32 address);
SDL_Window* framebuffer_get_window(framebuffer* fb);
void framebuffer_update(framebuffer* fb);
void framebuffer_free(framebuffer* fb);
