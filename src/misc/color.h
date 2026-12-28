#ifndef COLOR_H
#define COLOR_H

#include <stdint.h>

// RGBA values shared by color parsing and window-manager state.
struct rgba_color
{
    uint32_t p;
    float r;
    float g;
    float b;
    float a;
};

static inline struct rgba_color rgba_color_from_hex(uint32_t color)
{
    struct rgba_color result;
    result.p = color;
    result.r = ((color >> 0x10) & 0xff) / 255.0f;
    result.g = ((color >> 0x08) & 0xff) / 255.0f;
    result.b = ((color >> 0x00) & 0xff) / 255.0f;
    result.a = ((color >> 0x18) & 0xff) / 255.0f;
    return result;
}

#endif
