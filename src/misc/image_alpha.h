#ifndef IMAGE_ALPHA_H
#define IMAGE_ALPHA_H

#include <CoreGraphics/CoreGraphics.h>

// A copy of a window capture with its translucent pixels made opaque, or NULL.
CGImageRef cgimage_restore_alpha(CGImageRef image) CF_RETURNS_RETAINED;

#endif
