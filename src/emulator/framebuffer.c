#include "framebuffer.h"

struct framebuffer {
  u32 width;
  u32 height;
  u32* pixels;
  size_t num_pixels;
  SDL_Window* window;
  SDL_Renderer* renderer;
  SDL_Texture* texture;
  bool dirty;
  uint64_t last_update;
};

framebuffer* framebuffer_create(u32 width, u32 height) {
  if (SDL_Init(SDL_INIT_VIDEO) != 0) {
    fprintf(stderr, "SDL_Init Error: %s\n", SDL_GetError());
    return NULL;
  }
  framebuffer* fb = malloc(sizeof(framebuffer));
  if (!fb) return NULL;
  fb->width = width;
  fb->height = height;
  fb->pixels = (u32*)calloc(width * height, sizeof(u32));
  if (!fb->pixels) {
    free(fb);
    return NULL;
  }
  fb->window = SDL_CreateWindow("FrameBuffer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, SDL_WINDOW_SHOWN);
  if (!fb->window) {
    fprintf(stderr, "SDL_CreateWindow Error: %s\n", SDL_GetError());
    free(fb->pixels);
    free(fb);
    return NULL;
  }
  fb->renderer = SDL_CreateRenderer(fb->window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!fb->renderer) {
    fprintf(stderr, "SDL_CreateRenderer Error: %s\n", SDL_GetError());
    SDL_DestroyWindow(fb->window);
    free(fb->pixels);
    free(fb);
    return NULL;
  }
  fb->texture = SDL_CreateTexture(fb->renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, width, height);
  if (!fb->texture) {
    fprintf(stderr, "SDL_CreateTexture Error: %s\n", SDL_GetError());
    SDL_DestroyRenderer(fb->renderer);
    SDL_DestroyWindow(fb->window);
    free(fb->pixels);
    free(fb);
    return NULL;
  }
  fb->num_pixels = width * height;
  fb->dirty = true;
  return fb;
}

static bool _read32(emulator* emu, u32 address, u32 *value, void* _fb) {
  framebuffer* fb = (framebuffer*)_fb;
  u32 pixel_address = address >> 2;
  if (pixel_address >= fb->num_pixels) {
    return false;
  }
  *value = fb->pixels[pixel_address];
  return true;
}

static bool _write32(emulator* emu, u32 address, u32 value, void* _fb) {
  framebuffer* fb = (framebuffer*)_fb;
  u32 pixel_address = address >> 2;
  if (pixel_address >= fb->num_pixels) {
    return false;
  }
  fb->pixels[pixel_address] = value;
  fb->dirty = true;
  return true;
}

bool framebuffer_install(framebuffer* fb, emulator* emu, u32 address) {
  if(!emulator_register_region_handler(emu, "FrameBuffer", address, fb->num_pixels * 4,
      _read32, _write32, fb, NULL)) {
    fprintf(stderr, "Failed to register framebuffer region\n");
    return false;
  }
  return true;
}

SDL_Window* framebuffer_get_window(framebuffer* fb) {
  return fb->window;
}

void framebuffer_update(framebuffer* fb) {
  if (!fb->dirty) return;
  uint64_t now = SDL_GetTicks64();
  if (now - fb->last_update < 16) {
    return; // Limit to ~60 FPS
  }
  fb->last_update = SDL_GetTicks64();
  SDL_UpdateTexture(fb->texture, NULL, fb->pixels, fb->width * sizeof(u32));
  SDL_RenderClear(fb->renderer);
  SDL_RenderCopy(fb->renderer, fb->texture, NULL, NULL);
  SDL_RenderPresent(fb->renderer);
  fb->dirty = false;
}

void framebuffer_free(framebuffer* fb) {
  SDL_Quit();
  if (!fb) return;
  if (fb->texture) SDL_DestroyTexture(fb->texture);
  if (fb->renderer) SDL_DestroyRenderer(fb->renderer);
  if (fb->window) SDL_DestroyWindow(fb->window);
  if (fb->pixels) free(fb->pixels);
  free(fb);
}
