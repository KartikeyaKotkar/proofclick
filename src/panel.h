#pragma once
#include "ui.h"
#include <stdint.h>

enum { WIDTH = 360, HEIGHT = 322 };

bool wayland_open(void);
bool x11_open(void);
void wayland_draw(void);
void x11_draw(void);
void x11_raise(void);

void panel_draw(uint32_t *pixels, int scale);
void panel_key(unsigned key);
void panel_pointer(int x, int y, bool click);
void panel_close(void);
