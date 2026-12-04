#pragma once
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
// Presents the portable 178x128 packed, LSB-first monochrome framebuffer.
// LcdInit must have succeeded before calling. 0 means success, -1 means failure.
int studio_screen_present(const unsigned char *bytes, size_t size);
#ifdef __cplusplus
}
#endif
