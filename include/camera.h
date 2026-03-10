/**
 * camera.h - Camera interface for Kawaii Cam
 */

#pragma once

#include <3ds/types.h>
#include <stdbool.h>

/**
 * Initialize the camera system
 * @return true on success, false on failure
 */
bool camera_init(void);

/**
 * Deinitialize the camera system
 */
void camera_deinit(void);

/**
 * Start camera capture
 * @return true on success, false on failure
 */
bool camera_start(void);

/**
 * Stop camera capture
 */
void camera_stop(void);

/**
 * Capture a frame and encode it as JPEG
 * @param output_buffer Buffer to store JPEG data
 * @param output_size Size of output buffer
 * @return Size of encoded JPEG data, or 0 on failure
 */
size_t camera_capture_jpeg(u8 *output_buffer, size_t output_size);

/**
 * Get pointer to raw frame buffer (RGB565)
 * @return Pointer to frame buffer
 */
u16 *camera_get_frame_buffer(void);

/**
 * Get camera frame width
 * @return Width in pixels
 */
u32 camera_get_width(void);

/**
 * Get camera frame height
 * @return Height in pixels
 */
u32 camera_get_height(void);

/**
 * Get JPEG buffer for direct encoding
 * @return Pointer to JPEG buffer
 */
u8 *camera_get_jpeg_buffer(void);

/**
 * Get JPEG buffer size
 * @return Size of JPEG buffer
 */
size_t camera_get_jpeg_buffer_size(void);

/**
 * Toggle between inner (front) and outer (back) camera
 */
void camera_toggle(void);

/**
 * Check which camera is currently active
 * @return true if using inner (front/selfie) camera
 */
bool camera_is_using_inner(void);

/**
 * Check if camera is actively capturing frames
 * @return true if camera is started and capturing
 */
bool camera_is_active(void);

/**
 * Perform actual frame capture (wait for vsync)
 * @return true if frame captured
 */
bool camera_capture_frame(void);

/**
 * Draw camera preview to bottom screen
 * Should be called every frame in the main loop
 */
void camera_draw_preview(void);

/**
 * Get debug statistics
 * @param captures Pointer to store capture count
 * @param failures Pointer to store capture failure count
 * @param encode_fails Pointer to store encode failure count
 */
void camera_get_debug_stats(u32 *captures, u32 *failures, u32 *encode_fails);

/**
 * Reset debug statistics
 */
void camera_reset_debug_stats(void);
