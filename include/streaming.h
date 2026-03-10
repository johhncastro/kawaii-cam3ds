/**
 * streaming.h - MJPEG streaming server for Kawaii Cam
 * 
 * Handles continuous camera capture and MJPEG streaming to clients
 */

#pragma once

#include <3ds/types.h>
#include <stdbool.h>

// Streaming configuration
#define STREAM_FPS_TARGET 15
#define STREAM_QUALITY 70
#define STREAM_PORT 8080
#define MAX_CLIENTS 3

/**
 * Initialize streaming server
 * @return true on success
 */
bool streaming_init(void);

/**
 * Deinitialize streaming server
 */
void streaming_deinit(void);

/**
 * Start streaming server
 * @return true on success
 */
bool streaming_start(void);

/**
 * Stop streaming server
 */
void streaming_stop(void);

/**
 * Process streaming (call in main loop)
 */
void streaming_update(void);

/**
 * Provide the latest JPEG frame to the server
 * Call this after encoding a new frame
 * @param jpeg_data Pointer to JPEG data
 * @param jpeg_size Size of JPEG data
 */
void streaming_update_frame(const u8 *jpeg_data, size_t jpeg_size);

/**
 * Check if currently streaming
 * @return true if streaming active
 */
bool streaming_is_active(void);

/**
 * Get current frame rate
 * @return Current FPS
 */
float streaming_get_fps(void);

/**
 * Get number of connected clients
 * @return Number of clients
 */
int streaming_get_client_count(void);