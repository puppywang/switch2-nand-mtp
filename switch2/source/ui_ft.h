#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UI_W 1280
#define UI_H 720
#define UI_RGBA(r, g, b, a) ((uint32_t)(((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(r)))

bool ui_ft_init(void);
void ui_ft_exit(void);

void ui_ft_begin(void);
void ui_ft_end(void);

void ui_ft_clear(uint32_t color);
void ui_ft_rect(int x, int y, int w, int h, uint32_t color);
void ui_ft_border(int x, int y, int w, int h, int t, uint32_t color);
void ui_ft_text(int x, int y, int px, uint32_t color, const char* utf8);
int  ui_ft_text_width(int px, const char* utf8);

#ifdef __cplusplus
}
#endif
