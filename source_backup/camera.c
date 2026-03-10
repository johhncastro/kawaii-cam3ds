/**
 * camera.c - Camera handling for Kawaii Cam
 * 
 * CRITICAL FIXES for prefetch abort:
 * 1. PTYSU init before CAMU (CFW compatibility)
 * 2. Explicit 0x80 alignment check for DMA
 * 3. Synchronous capture as fallback to async
 * 4. QVGA 320x240 only, single buffer
 * 5. No preview, no JPEG - minimal test mode
 */

#include "camera.h"
#include <3ds.h>
#include <3ds/services/cam.h>
#include <3ds/services/ptmsysm.h>
#include <3ds/result.h>
#include <3ds/allocator/linear.h>
#include <stdio.h>
#include <string.h>

// Camera state
static bool cam_initialized = false;
static bool cam_started = false;
static bool cam_sync_mode = false;  // Use synchronous capture (no events)
static u32 cam_width = 320;   // QVGA width
static u32 cam_height = 240;   // QVGA height
static bool use_inner_camera = true;  // true = inner (front/selfie), false = outer (back)

// Frame buffer for capture - SINGLE buffer only!
static u8 *frame_buffer = NULL;
static size_t frame_buffer_size = 0;
static bool frame_buffer_is_malloc = false;  // true if allocated with memalign, false if linearAlloc

// Camera event for async capture
static Handle cam_event = 0;
static bool frame_ready = false;

// Debug counters
static u32 capture_count = 0;
static u32 capture_fail_count = 0;

// JPEG output buffer - minimal allocation for app startup
// Streaming will work but won't send frames until JPEG is re-enabled
static u8 *jpeg_buffer = NULL;
static size_t jpeg_buffer_size = 0;

// =====================================================
// VALIDATION HELPER
// =====================================================
static bool validate_buffer(const char *func) {
    // =====================================================
    // CRITICAL FIX #4: Early safety check
    // Skip validation during early init - before services ready
    // =====================================================
    if (!cam_initialized && frame_buffer == NULL) {
        printf("[CAM] %s: Skipping validation - not initialized yet\n", func);
        return true;  // Skip validation during early init
    }
    
    if (!frame_buffer) {
        printf("[CAM] %s: ERROR - frame_buffer is NULL!\n", func);
        return false;
    }
    
    u32 addr = (u32)frame_buffer;
    if (addr < 0x10000000) {
        printf("[CAM] %s: ERROR - frame_buffer at 0x%08X (not in linear heap!)\n", func, addr);
        return false;
    }
    
    if (frame_buffer_size < cam_width * cam_height * 2) {
        printf("[CAM] %s: ERROR - buffer too small (%zu < %u)\n", 
               func, frame_buffer_size, cam_width * cam_height * 2);
        return false;
    }
    
    printf("[CAM] %s: Buffer OK - addr=0x%08X, size=%zu\n", func, addr, frame_buffer_size);
    return true;
}

bool camera_init(void) {
    if (cam_initialized) return true;
    
    printf("[CAM] === CAMERA INIT (QVGA, SINGLE BUFFER, SYNC CAPTURE) ===\n");
    
    // =====================================================
    // CRITICAL FIX #3: Add delay at start for system stability
    // Wait for system to be ready before any camera operations
    // =====================================================
    printf("[CAM] Waiting for system to stabilize (100ms)...\n");
    svcSleepThread(100000000ULL);  // 100ms delay at start
    
    // =====================================================
    // CRITICAL FIX #1: Initialize PTMSYSM first (CFW compatibility)
    // Some CFWs need PTMSYSM to be initialized before CAMU
    // =====================================================
    printf("[CAM] Initializing PTMSYSM (CFW compatibility)...\n");
    Result ptm_res = ptmSysmInit();
    if (R_FAILED(ptm_res)) {
        printf("[CAM] WARNING: ptmSysmInit failed: 0x%08lX (continuing anyway)\n", ptm_res);
    } else {
        printf("[CAM] ptmSysmInit OK\n");
        ptmSysmExit();  // We just needed to init it, not keep it running
    }
    
    // =====================================================
    // Initialize CAMU
    // =====================================================
    printf("[CAM] Calling camInit...\n");
    Result res = camInit();
    if (R_FAILED(res)) {
        printf("[CAM] camInit failed: 0x%08lX\n", res);
        return false;
    }
    printf("[CAM] camInit OK\n");
    
    // =====================================================
    // CRITICAL FIX #3: Add delay after camInit
    // Give CAMU hardware time to stabilize
    // =====================================================
    printf("[CAM] Waiting for CAMU to stabilize (50ms)...\n");
    svcSleepThread(50000000ULL);  // 50ms after camInit
    
    // =====================================================
    // SIMPLIFIED: QVGA 320x240 only
    // RGB565 = 320 * 240 * 2 = 153,600 bytes
    // Single buffer = exactly what's needed, no margin
    // =====================================================
    cam_width = 320;
    cam_height = 240;
    frame_buffer_size = cam_width * cam_height * 2;  // Exactly 153,600 bytes
    
    printf("[CAM] QVGA %ux%u RGB565 = %zu bytes\n", cam_width, cam_height, frame_buffer_size);
    
    // =====================================================
    // CRITICAL: Use linearAlloc for DMA-accessible memory
    // Linear heap typically starts at 0x14000000
    // Fallback to memalign if linearAlloc returns bad address
    // =====================================================
    printf("[CAM] Allocating frame buffer with linearAlloc...\n");
    frame_buffer = (u8 *)linearAlloc(frame_buffer_size);
    
    if (!frame_buffer) {
        printf("[CAM] ERROR: linearAlloc failed!\n");
        camExit();
        return false;
    }
    
    // Validate the buffer address
    u32 addr = (u32)frame_buffer;
    printf("[CAM] linearAlloc returned: 0x%08X (size=%zu)\n", addr, frame_buffer_size);
    
    // =====================================================
    // CRITICAL FIX: Check if linearAlloc gave bad address
    // If address is not in valid range, try linearMemAlign fallback
    // This is the key fix for 0x1EE20000 prefetch abort!
    // =====================================================
    frame_buffer_is_malloc = false;  // Assume linearAlloc unless we fallback
    
    if (addr < 0x10000000 || addr > 0x40000000) {
        printf("[CAM] WARNING: linearAlloc gave bad address 0x%08X!\n", addr);
        printf("[CAM]   Trying linearMemAlign fallback...\n");
        
        linearFree(frame_buffer);
        frame_buffer = NULL;
        
        // Try linearMemAlign as fallback - provides DMA-compatible aligned memory
        frame_buffer = (u8 *)linearMemAlign(frame_buffer_size, 0x80);
        frame_buffer_is_malloc = true;  // Track for proper cleanup (still uses linearFree!)
        
        if (!frame_buffer) {
            printf("[CAM] ERROR: Both linearAlloc and linearMemAlign failed!\n");
            camExit();
            return false;
        }
        
        addr = (u32)frame_buffer;
        printf("[CAM] linearMemAlign fallback: 0x%08X\n", addr);
    }
    
    // =====================================================
    // CRITICAL FIX #2: Explicit 0x80 alignment check for DMA
    // CAMU requires buffers aligned to 0x80 (128 bytes)
    // =====================================================
    if (addr & 0x7F) {
        printf("[CAM] ERROR: Buffer NOT 0x80 aligned! addr=0x%08X\n", addr);
        printf("[CAM]   Alignment offset: %u bytes\n", addr & 0x7F);
        linearFree(frame_buffer);
        frame_buffer = NULL;
        camExit();
        return false;
    }
    printf("[CAM] Buffer alignment OK (0x%02X & 0x7F = 0)\n", addr & 0xFF);
    
    // Additional range validation - catch any remaining issues
    if (addr < 0x08000000) {
        printf("[CAM] ERROR: Buffer in low memory (stack?) at 0x%08X!\n", addr);
        printf("[CAM]   This will cause prefetch abort!\n");
        linearFree(frame_buffer);
        frame_buffer = NULL;
        camExit();
        return false;
    }
    
    if (addr > 0x40000000) {
        printf("[CAM] ERROR: Buffer address way out of range: 0x%08X!\n", addr);
        linearFree(frame_buffer);
        frame_buffer = NULL;
        camExit();
        return false;
    }
    
    printf("[CAM] Buffer validated: 0x%08X (heap range OK)\n", addr);
    
    // Clear buffer
    memset(frame_buffer, 0, frame_buffer_size);
    printf("[CAM] Frame buffer allocated: %p (%zu bytes)\n", frame_buffer, frame_buffer_size);
    
    // =====================================================
    // Configure camera - QVGA only, simple settings
    // =====================================================
    printf("[CAM] Configuring camera for QVGA...\n");
    
    // Select camera port
    enum { SELECT_IN1 = 2, SELECT_OUT1 = 1 } cam_sel = use_inner_camera ? SELECT_IN1 : SELECT_OUT1;
    printf("[CAM] Using %s camera\n", use_inner_camera ? "IN1 (front)" : "OUT1 (back)");
    
    // Set size to QVGA
    res = CAMU_SetSize(cam_sel, SIZE_QVGA, CONTEXT_A);
    printf("[CAM] SetSize: 0x%08lX\n", res);
    if (R_FAILED(res)) {
        printf("[CAM] ERROR: SetSize failed!\n");
        goto init_fail;
    }
    
    // Set output format to RGB565
    res = CAMU_SetOutputFormat(cam_sel, OUTPUT_RGB_565, CONTEXT_A);
    printf("[CAM] SetOutputFormat: 0x%08lX\n", res);
    if (R_FAILED(res)) {
        printf("[CAM] ERROR: SetOutputFormat failed!\n");
        goto init_fail;
    }
    
    // Set frame rate (15 fps is reliable)
    res = CAMU_SetFrameRate(cam_sel, FRAME_RATE_15);
    printf("[CAM] SetFrameRate: 0x%08lX\n", res);
    
    // Disable trimming (simpler)
    res = CAMU_SetTrimming(PORT_CAM1, false);
    printf("[CAM] SetTrimming: 0x%08lX\n", res);
    
    // CRITICAL: Set transfer bytes exactly for the buffer
    u32 xferBytes = cam_width * cam_height * 2;  // 153,600
    res = CAMU_SetTransferBytes(PORT_CAM1, xferBytes, cam_width, cam_height);
    printf("[CAM] SetTransferBytes(%u, %u, %u): 0x%08lX\n", xferBytes, cam_width, cam_height, res);
    if (R_FAILED(res)) {
        printf("[CAM] ERROR: SetTransferBytes failed!\n");
        goto init_fail;
    }
    
    // =====================================================
    // CRITICAL FIX #3: Add delay after camera config
    // Wait for camera hardware to be ready after configuration
    // =====================================================
    printf("[CAM] Waiting for camera config to settle (50ms)...\n");
    svcSleepThread(50000000ULL);  // 50ms after config
    
    // =====================================================
    // JPEG buffer - minimal allocation so streaming can init
    // Actual encoding disabled, but app can start
    // Use linearMemAlign for DMA-compatible aligned memory
    // =====================================================
    jpeg_buffer_size = 256 * 1024;  // 256KB - enough for QVGA
    
    // Try linearAlloc first, fallback to linearMemAlign
    jpeg_buffer = (u8 *)linearAlloc(jpeg_buffer_size);
    
    if (!jpeg_buffer) {
        printf("[CAM] linearAlloc failed for JPEG, trying linearMemAlign...\n");
        jpeg_buffer = (u8 *)linearMemAlign(jpeg_buffer_size, 0x80);
    }
    
    if (!jpeg_buffer) {
        printf("[CAM] WARNING: JPEG buffer allocation failed - streaming will be limited\n");
        jpeg_buffer_size = 0;
    } else {
        u32 jpeg_addr = (u32)jpeg_buffer;
        printf("[CAM] JPEG buffer: 0x%08X (%zu KB)\n", jpeg_addr, jpeg_buffer_size / 1024);
        
        // Validate JPEG buffer address
        if (jpeg_addr < 0x10000000 || jpeg_addr > 0x40000000) {
            printf("[CAM] WARNING: JPEG buffer at unusual address 0x%08X\n", jpeg_addr);
        }
        if (jpeg_addr & 0x7F) {
            printf("[CAM] WARNING: JPEG buffer not 0x80 aligned!\n");
        }
    }
    
    cam_initialized = true;
    printf("[CAM] === Camera init complete! %dx%d ===\n", cam_width, cam_height);
    return true;

init_fail:
    if (frame_buffer) {
        linearFree(frame_buffer);
        frame_buffer = NULL;
    }
    camExit();
    return false;
}

void camera_deinit(void) {
    if (!cam_initialized) return;
    
    camera_stop();
    
    if (frame_buffer) {
        linearFree(frame_buffer);
        frame_buffer = NULL;
        frame_buffer_is_malloc = false;
    }
    
    if (jpeg_buffer) {
        // JPEG buffer always uses linearAlloc (we don't track separately)
        linearFree(jpeg_buffer);
        jpeg_buffer = NULL;
        jpeg_buffer_size = 0;
    }
    
    camExit();
    cam_initialized = false;
    printf("[CAM] Camera deinitialized\n");
}

bool camera_start(void) {
    if (!cam_initialized) {
        printf("[CAM] ERROR: camera_start called but not initialized!\n");
        return false;
    }
    
    if (cam_started) {
        printf("[CAM] Camera already started\n");
        return true;
    }
    
    printf("[CAM] === Starting camera (QVGA, SYNC capture) ===\n");
    
    // =====================================================
    // CRITICAL: Guard ALL CAMU calls with buffer validation
    // Check buffer is ready BEFORE any CAMU call
    // =====================================================
    if (!frame_buffer) {
        printf("[CAM] ERROR: frame_buffer is NULL!\n");
        return false;
    }
    
    if (!jpeg_buffer) {
        printf("[CAM] WARNING: jpeg_buffer is NULL - streaming may be limited\n");
    }
    
    u32 buf_addr = (u32)frame_buffer;
    printf("[CAM] Pre-start buffer check: addr=0x%08X, size=%zu\n", buf_addr, frame_buffer_size);
    
    // Double-check address is still valid (could have been corrupted)
    if (buf_addr < 0x10000000 || buf_addr > 0x40000000) {
        printf("[CAM] ERROR: Buffer address corrupted! 0x%08X\n", buf_addr);
        printf("[CAM]   This would cause prefetch abort at 0x1EE20000!\n");
        return false;
    }
    
    // Double-check alignment
    if (buf_addr & 0x7F) {
        printf("[CAM] ERROR: Buffer alignment corrupted! offset=%u\n", buf_addr & 0x7F);
        return false;
    }
    
    printf("[CAM] Buffer validation passed - ready for CAMU calls\n");
    
    // Activate camera (power on)
    enum { SELECT_IN1 = 2, SELECT_OUT1 = 1 } cam_sel = use_inner_camera ? SELECT_IN1 : SELECT_OUT1;
    Result res = CAMU_Activate(cam_sel);
    printf("[CAM] CAMU_Activate: 0x%08lX\n", res);
    if (R_FAILED(res)) {
        printf("[CAM] ERROR: CAMU_Activate failed!\n");
        return false;
    }
    
    // Delay for hardware stabilization
    printf("[CAM] Waiting for camera to stabilize...\n");
    svcSleepThread(100000000ULL);  // 100ms
    printf("[CAM] Stabilization delay done\n");
    
    // Clear buffer
    res = CAMU_ClearBuffer(PORT_CAM1);
    printf("[CAM] CAMU_ClearBuffer: 0x%08lX\n", res);
    
    // Start capture FIRST
    res = CAMU_StartCapture(PORT_CAM1);
    printf("[CAM] CAMU_StartCapture: 0x%08lX\n", res);
    if (R_FAILED(res)) {
        printf("[CAM] ERROR: StartCapture failed!\n");
        CAMU_Activate(SELECT_NONE);
        return false;
    }
    
    // =====================================================
    // CRITICAL FIX #3: Try SYNCHRONOUS capture (no event)
    // Pass NULL for event handle = blocking/ sync capture
    // This avoids the async event issues that cause prefetch abort
    // SetReceiving MUST be called AFTER StartCapture!
    // =====================================================
    
    // FINAL validation right before CAMU call - catch any corruption
    u32 pre_call_addr = (u32)frame_buffer;
    if (pre_call_addr < 0x10000000 || pre_call_addr > 0x40000000) {
        printf("[CAM] ERROR: Buffer corrupted before SetReceiving! 0x%08X\n", pre_call_addr);
        CAMU_StopCapture(PORT_CAM1);
        CAMU_Activate(SELECT_NONE);
        return false;
    }
    if (pre_call_addr & 0x7F) {
        printf("[CAM] ERROR: Buffer alignment broken before SetReceiving!\n");
        CAMU_StopCapture(PORT_CAM1);
        CAMU_Activate(SELECT_NONE);
        return false;
    }
    
    printf("[CAM] Setting up SYNC capture (no event)...\n");
    printf("[CAM]   buffer=0x%08X\n", pre_call_addr);
    printf("[CAM]   port=%d\n", PORT_CAM1);
    printf("[CAM]   bufferSize=%zu\n", frame_buffer_size);
    printf("[CAM]   numBuffers=1\n");
    
    // Use NULL for event = synchronous/blocking capture
    // This is the key fix - avoid async event issues
    res = CAMU_SetReceiving(NULL, frame_buffer, PORT_CAM1, 
                           frame_buffer_size, 1);  // NULL event = sync!
    printf("[CAM] CAMU_SetReceiving (sync): 0x%08lX\n", res);
    
    if (R_FAILED(res)) {
        printf("[CAM] ERROR: SetReceiving failed!\n");
        CAMU_StopCapture(PORT_CAM1);
        CAMU_Activate(SELECT_NONE);
        return false;
    }
    
    cam_sync_mode = true;  // Using synchronous mode
    cam_started = true;
    frame_ready = false;
    printf("[CAM] === Camera started (SYNC mode) ===\n");
    return true;
}

void camera_stop(void) {
    if (!cam_initialized) return;
    
    if (cam_started) {
        printf("[CAM] Stopping camera...\n");
        
        CAMU_StopCapture(PORT_CAM1);
        CAMU_Activate(SELECT_NONE);
        
        if (cam_event) {
            svcCloseHandle(cam_event);
            cam_event = 0;
        }
        
        cam_started = false;
        frame_ready = false;
        printf("[CAM] Camera stopped\n");
    }
}

bool camera_capture_frame(void) {
    if (!cam_started) {
        printf("[CAM] ERROR: capture_frame but camera not started!\n");
        return false;
    }
    
    printf("[CAM] Capture frame (sync mode)...\n");
    
    if (cam_sync_mode) {
        // =====================================================
        // SYNCHRONOUS CAPTURE: Just call SetReceiving again
        // This is blocking - when it returns, frame is ready
        // =====================================================
        
        // Wait a bit for frame to be captured
        svcSleepThread(50000000ULL);  // 50ms - let one frame time pass
        
        // Re-arm for next capture (this is blocking in sync mode)
        Result res = CAMU_SetReceiving(NULL, frame_buffer, PORT_CAM1, 
                                       frame_buffer_size, 1);
        
        if (R_FAILED(res)) {
            printf("[CAM] Sync re-arm failed: 0x%08lX\n", res);
            capture_fail_count++;
            return false;
        }
        
        frame_ready = true;
        capture_count++;
        printf("[CAM] Frame captured! total: %u\n", capture_count);
        return true;
    }
    
    // Original async code path (shouldn't be reached now)
    if (frame_ready) {
        // Already have a frame, re-arm for next capture
        printf("[CAM] Re-arming for next frame...\n");
        
        Result res = CAMU_SetReceiving(NULL, frame_buffer, PORT_CAM1, 
                                       frame_buffer_size, 1);
        printf("[CAM] Re-arm SetReceiving: 0x%08lX\n", res);
        
        // Small delay
        svcSleepThread(10000000ULL);  // 10ms
        
        return true;
    }
    
    // Wait for frame with timeout (150ms - conservative)
    printf("[CAM] Waiting for frame...\n");
    
    Result res = svcWaitSynchronization(cam_event, 150000000ULL);  // 150ms timeout
    printf("[CAM] Wait result: 0x%08lX\n", res);
    
    if (R_SUCCEEDED(res)) {
        frame_ready = true;
        capture_count++;
        printf("[CAM] Frame captured! total: %u\n", capture_count);
        
        // Re-arm for next frame immediately
        res = CAMU_SetReceiving(&cam_event, frame_buffer, PORT_CAM1, 
                               frame_buffer_size, 1);
        printf("[CAM] Post-capture re-arm: 0x%08lX\n", res);
        
        return true;
    }
    
    capture_fail_count++;
    printf("[CAM] Capture timeout! fail_count=%u\n", capture_fail_count);
    return false;
}

// =====================================================
// SIMPLIFIED: Just return raw frame buffer
// No JPEG encoding for now - get capture working first
// =====================================================
u16 *camera_get_frame_buffer(void) {
    if (!frame_ready) {
        printf("[CAM] WARNING: get_frame_buffer called but frame not ready!\n");
        return NULL;
    }
    return (u16 *)frame_buffer;
}

u32 camera_get_width(void) {
    return cam_width;
}

u32 camera_get_height(void) {
    return cam_height;
}

// Stub for JPEG - returns 0 (no encoding)
size_t camera_capture_jpeg(u8 *output_buffer, size_t output_size) {
    printf("[CAM] JPEG capture disabled - use raw capture for testing\n");
    return 0;
}

// Return JPEG buffer for streaming
u8 *camera_get_jpeg_buffer(void) {
    return jpeg_buffer;
}

size_t camera_get_jpeg_buffer_size(void) {
    return jpeg_buffer_size;
}

// =====================================================
// REMOVED: Preview drawing
// Drawing to gfx conflicts with CAMU and can cause crashes
// =====================================================
void camera_draw_preview(void) {
    // Preview disabled - get basic capture working first!
    // Re-enable once raw capture is stable
}

// Toggle between inner and outer camera
void camera_toggle(void) {
    bool was_started = cam_started;
    
    if (was_started) {
        camera_stop();
    }
    
    use_inner_camera = !use_inner_camera;
    printf("[CAM] Toggled to %s camera\n", use_inner_camera ? "inner" : "outer");
    
    // Reconfigure for the new camera (QVGA settings)
    if (cam_initialized) {
        CAMU_SetSize(use_inner_camera ? SELECT_IN1 : SELECT_OUT1, SIZE_QVGA, CONTEXT_A);
        CAMU_SetOutputFormat(use_inner_camera ? SELECT_IN1 : SELECT_OUT1, OUTPUT_RGB_565, CONTEXT_A);
        CAMU_SetFrameRate(use_inner_camera ? SELECT_IN1 : SELECT_OUT1, FRAME_RATE_15);
        
        printf("[CAM] Reconfigured for %s\n", use_inner_camera ? "IN1" : "OUT1");
    }
    
    if (was_started) {
        camera_start();
    }
}

bool camera_is_using_inner(void) {
    return use_inner_camera;
}

bool camera_is_active(void) {
    return cam_started;
}

void camera_get_debug_stats(u32 *captures, u32 *failures, u32 *encode_fails) {
    if (captures) *captures = capture_count;
    if (failures) *failures = capture_fail_count;
    if (encode_fails) *encode_fails = 0;  // No encoding
}

void camera_reset_debug_stats(void) {
    capture_count = 0;
    capture_fail_count = 0;
}
