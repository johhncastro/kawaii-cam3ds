/**
 * jpeg.c - JPEG encoding implementation for Kawaii Cam
 * 
 * Uses libjpeg-turbo for hardware-accelerated JPEG encoding
 */

#include "jpeg.h"
#include <3ds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#include <jpeglib.h>
#include <setjmp.h>

// Error handling for libjpeg
struct jpeg_error_mgr jerr;

bool jpeg_init(void) {
    // libjpeg doesn't need explicit initialization
    return true;
}

void jpeg_deinit(void) {
    // Nothing to clean up
}

void rgb565_to_rgb888(const u16 *rgb565, u8 *rgb888, u32 width, u32 height) {
    // Debug: Check first few pixels for validity
    printf("[JPEG] RGB565 conversion: width=%lu, height=%lu\n", (unsigned long)width, (unsigned long)height);
    printf("[JPEG] First pixel: 0x%04X\n", rgb565[0]);
    printf("[JPEG] Sample pixels: %04X %04X %04X %04X\n",
           rgb565[0], rgb565[1], rgb565[width/2], rgb565[width*height/2]);
    
    for (u32 y = 0; y < height; y++) {
        for (u32 x = 0; x < width; x++) {
            u32 idx = y * width + x;
            u16 pixel = rgb565[idx];
            
            // Extract RGB565 components
            u8 r5 = (pixel >> 11) & 0x1F;  // 5 bits
            u8 g6 = (pixel >> 5) & 0x3F;   // 6 bits
            u8 b5 = pixel & 0x1F;          // 5 bits
            
            // Convert to 8-bit (scale up)
            rgb888[idx * 3 + 0] = (r5 << 3) | (r5 >> 2);  // R
            rgb888[idx * 3 + 1] = (g6 << 2) | (g6 >> 4);  // G
            rgb888[idx * 3 + 2] = (b5 << 3) | (b5 >> 2);  // B
        }
    }
    
    // Debug: Check first few converted RGB values
    printf("[JPEG] First RGB: %d,%d,%d\n", rgb888[0], rgb888[1], rgb888[2]);
}

size_t encode_jpeg_rgb888(const u8 *rgb888, u8 *jpeg_dest, size_t dest_size,
                          u32 width, u32 height, int quality) {
    struct jpeg_compress_struct cinfo;
    struct jpeg_error_mgr jerr;
    JSAMPROW row_pointer[1];
    int row_stride;
    
    // Destination manager for memory output
    unsigned char *outbuffer = NULL;
    unsigned long outsize = 0;
    
    // Initialize JPEG compression object
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);
    
    // Set up memory destination
    jpeg_mem_dest(&cinfo, &outbuffer, &outsize);
    
    // Set image parameters
    cinfo.image_width = width;
    cinfo.image_height = height;
    cinfo.input_components = 3;  // RGB
    cinfo.in_color_space = JCS_RGB;
    
    // Set defaults and quality
    jpeg_set_defaults(&cinfo);
    jpeg_set_quality(&cinfo, quality, TRUE);
    
    // Start compression
    jpeg_start_compress(&cinfo, TRUE);
    
    // Write scanlines
    row_stride = width * 3;
    while (cinfo.next_scanline < cinfo.image_height) {
        row_pointer[0] = (JSAMPROW)&rgb888[cinfo.next_scanline * row_stride];
        jpeg_write_scanlines(&cinfo, row_pointer, 1);
    }
    
    // Finish compression
    jpeg_finish_compress(&cinfo);
    
    // Copy to destination buffer
    if (outsize > 0 && outsize <= dest_size) {
        memcpy(jpeg_dest, outbuffer, outsize);
    }
    
    // Clean up
    jpeg_destroy_compress(&cinfo);
    if (outbuffer) free(outbuffer);
    
    return (outsize <= dest_size) ? outsize : 0;
}

size_t encode_jpeg(const u16 *rgb565, u8 *jpeg_dest, size_t dest_size,
                   u32 width, u32 height, int quality) {
    // Allocate temporary RGB888 buffer
    size_t rgb_size = width * height * 3;
    u8 *rgb888 = (u8 *)linearAlloc(rgb_size);
    if (!rgb888) {
        return 0;
    }
    
    // Convert to RGB888
    rgb565_to_rgb888(rgb565, rgb888, width, height);
    
    // Encode to JPEG
    size_t jpeg_size = encode_jpeg_rgb888(rgb888, jpeg_dest, dest_size, 
                                          width, height, quality);
    
    // Free temporary buffer
    linearFree(rgb888);
    
    return jpeg_size;
}