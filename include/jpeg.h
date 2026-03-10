/**
 * jpeg.h - JPEG encoding for Kawaii Cam
 * 
 * Uses libjpeg-turbo to encode camera frames to JPEG format
 */

#pragma once

#include <3ds/types.h>
#include <stddef.h>
#include <stdbool.h>

/**
 * Initialize JPEG encoder
 * @return true on success
 */
bool jpeg_init(void);

/**
 * Deinitialize JPEG encoder
 */
void jpeg_deinit(void);

/**
 * Convert RGB565 to RGB888
 * @param rgb565 Source buffer (16-bit per pixel)
 * @param rgb888 Destination buffer (24-bit per pixel)
 * @param width Image width
 * @param height Image height
 */
void rgb565_to_rgb888(const u16 *rgb565, u8 *rgb888, u32 width, u32 height);

/**
 * Encode RGB565 image to JPEG
 * @param rgb565 Source RGB565 buffer
 * @param jpeg_dest Destination buffer for JPEG data
 * @param dest_size Size of destination buffer
 * @param width Image width
 * @param height Image height
 * @param quality JPEG quality (1-100, 60-80 recommended for streaming)
 * @return Size of encoded JPEG, or 0 on failure
 */
size_t encode_jpeg(const u16 *rgb565, u8 *jpeg_dest, size_t dest_size, 
                   u32 width, u32 height, int quality);

/**
 * Encode RGB888 image to JPEG
 * @param rgb888 Source RGB888 buffer
 * @param jpeg_dest Destination buffer for JPEG data
 * @param dest_size Size of destination buffer
 * @param width Image width
 * @param height Image height
 * @param quality JPEG quality (1-100, 60-80 recommended)
 * @return Size of encoded JPEG, or 0 on failure
 */
size_t encode_jpeg_rgb888(const u8 *rgb888, u8 *jpeg_dest, size_t dest_size,
                          u32 width, u32 height, int quality);