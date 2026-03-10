/**
 * raw.c - Raw RGB565 encoder for Kawaii Cam
 * 
 * Simple passthrough - just copies the raw RGB565 frame.
 * No compression, no external libraries needed.
 */

#include "jpeg.h"  // Keep original header name for compatibility
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

bool jpeg_init(void) {
    // No initialization needed for raw encoding
    printf("[RAW] Raw encoder initialized (no JPEG)\n");
    return true;
}

void jpeg_deinit(void) {
    // Nothing to clean up
}

void rgb565_to_rgb888(const u16 *rgb565, u8 *rgb888, u32 width, u32 height) {
    // Not needed for raw encoding - but keep for compatibility
    (void)rgb565;
    (void)rgb888;
    (void)width;
    (void)height;
}

size_t encode_jpeg_rgb888(const u8 *rgb888, u8 *jpeg_dest, size_t dest_size,
                          u32 width, u32 height, int quality) {
    // Not needed for raw encoding - but keep for compatibility
    (void)rgb888;
    (void)jpeg_dest;
    (void)dest_size;
    (void)width;
    (void)height;
    (void)quality;
    return 0;
}

/**
 * Encode raw RGB565 frame - just memcpy!
 * This is the main function used by main.c
 */
size_t encode_jpeg(const u16 *rgb565, u8 *raw_dest, size_t dest_size,
                   u32 width, u32 height, int quality) {
    // Quality parameter ignored for raw encoding
    (void)quality;
    
    size_t raw_size = width * height * 2;  // RGB565 = 2 bytes per pixel
    
    if (dest_size < raw_size) {
        printf("[RAW] Buffer too small! Need %zu, have %zu\n", raw_size, dest_size);
        return 0;
    }
    
    // Just copy the raw data - no encoding needed!
    memcpy(raw_dest, rgb565, raw_size);
    
    return raw_size;
}
