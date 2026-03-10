/**
 * streaming.c - MJPEG streaming server for Kawaii Cam
 * 
 * Handles continuous camera capture and MJPEG streaming to clients
 */

#include "streaming.h"
#include "camera.h"
#include "jpeg.h"
#include <3ds.h>
#include <3ds/gfx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>

#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

// Streaming state
static bool streaming_active = false;
static int server_fd = -1;
static struct sockaddr_in server_addr;
static float current_fps = 0;
static int client_count = 0;

// Client tracking
#define MAX_CLIENTS 3
typedef struct {
    int fd;
    bool active;
    bool is_streaming;  // true = MJPEG stream, false = HTML viewer
    u32 frame_count;
    u64 start_tick;
} client_info_t;

static client_info_t clients[MAX_CLIENTS];

// Buffers - use camera's buffer
static u8 *jpeg_buffer = NULL;
static size_t jpeg_buffer_size = 0;

// HTML viewer page
static const char *viewer_html = 
"<!DOCTYPE html>"
"<html>"
"<head><title>Kawaii Cam</title><meta charset=\"utf-8\"></head>"
"<body style='margin:0;background:#000;display:flex;justify-content:center;align-items:center;height:100vh;'>"
"<img src='/stream' style='max-width:100%;max-height:100%;'>"
"</body></html>";

bool streaming_init(void) {
    // Initialize JPEG encoder first
    if (!jpeg_init()) {
        return false;
    }
    
    // Initialize camera
    if (!camera_init()) {
        jpeg_deinit();
        return false;
    }
    
    // Use camera's JPEG buffer
    jpeg_buffer = camera_get_jpeg_buffer();
    jpeg_buffer_size = camera_get_jpeg_buffer_size();
    
    if (!jpeg_buffer) {
        camera_deinit();
        jpeg_deinit();
        return false;
    }
    
    return true;
}

void streaming_deinit(void) {
    streaming_stop();
    
    jpeg_deinit();
    camera_deinit();
}

static int set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

bool streaming_start(void) {
    if (streaming_active) return true;
    
    // Initialize client array
    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd = -1;
        clients[i].active = false;
        clients[i].is_streaming = false;
    }
    
    // Create socket
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        return false;
    }
    
    // Allow reuse
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    
    // Set non-blocking
    if (set_nonblocking(server_fd) < 0) {
        close(server_fd);
        server_fd = -1;
        return false;
    }
    
    // Bind to all interfaces
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(STREAM_PORT);
    
    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        close(server_fd);
        server_fd = -1;
        return false;
    }
    
    // Listen
    if (listen(server_fd, MAX_CLIENTS) < 0) {
        close(server_fd);
        server_fd = -1;
        return false;
    }
    
    // Start camera
    if (!camera_start()) {
        close(server_fd);
        server_fd = -1;
        return false;
    }
    
    streaming_active = true;
    return true;
}

void streaming_stop(void) {
    if (!streaming_active) return;
    
    streaming_active = false;
    
    // Close all clients
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].fd >= 0) {
            close(clients[i].fd);
            clients[i].fd = -1;
            clients[i].active = false;
        }
    }
    
    // Stop camera
    camera_stop();
    
    // Close server socket
    if (server_fd >= 0) {
        close(server_fd);
        server_fd = -1;
    }
}

static void send_response(int client_fd, const char *status, const char *content_type, 
                          const char *body, size_t body_len) {
    char header[512];
    int header_len = snprintf(header, sizeof(header),
        "HTTP/1.1 %s\r\n"
        "Content-Type: %s\r\n"
        "Content-Length: %zu\r\n"
        "Connection: close\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "\r\n",
        status, content_type, body_len);
    
    send(client_fd, header, header_len, 0);
    if (body && body_len > 0) {
        send(client_fd, body, body_len, 0);
    }
}

static void send_stream_header(int client_fd) {
    const char *header = 
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: keep-alive\r\n"
        "\r\n";
    send(client_fd, header, strlen(header), 0);
}

// Validate JPEG data has proper markers
static bool validate_jpeg(const u8 *jpeg_data, size_t jpeg_size) {
    if (jpeg_size < 2) return false;
    
    // Check SOI marker (Start of Image): 0xFF 0xD8
    if (jpeg_data[0] != 0xFF || jpeg_data[1] != 0xD8) {
        return false;
    }
    
    // Check EOI marker (End of Image): 0xFF 0xD9
    if (jpeg_data[jpeg_size - 2] != 0xFF || jpeg_data[jpeg_size - 1] != 0xD9) {
        return false;
    }
    
    return true;
}

static bool send_jpeg_frame(int client_fd, const u8 *jpeg_data, size_t jpeg_size) {
    if (jpeg_size == 0) {
        printf("[STREAM] JPEG size is 0, skipping frame\n");
        return false;
    }
    
    // Validate JPEG has proper markers
    if (!validate_jpeg(jpeg_data, jpeg_size)) {
        printf("[STREAM] Invalid JPEG: size=%zu, magic=%02X%02X, end=%02X%02X\n",
               jpeg_size, jpeg_data[0], jpeg_data[1],
               jpeg_data[jpeg_size - 2], jpeg_data[jpeg_size - 1]);
        return false;
    }
    
    // Debug: log valid JPEG
    printf("[STREAM] JPEG: %zu bytes, valid=yes\n", jpeg_size);
    
    char header[256];
    int header_len = snprintf(header, sizeof(header),
        "--frame\r\n"
        "Content-Type: image/jpeg\r\n"
        "Content-Length: %zu\r\n"
        "\r\n",
        jpeg_size);
    
    ssize_t sent_header = send(client_fd, header, header_len, 0);
    if (sent_header < 0) {
        printf("[STREAM] Failed to send header\n");
        return false;
    }
    
    ssize_t sent_data = send(client_fd, jpeg_data, jpeg_size, 0);
    if (sent_data < 0) {
        printf("[STREAM] Failed to send JPEG data\n");
        return false;
    }
    
    if (send(client_fd, "\r\n", 2, 0) < 0) return false;
    
    // Debug: log sent bytes
    printf("[STREAM] Sent %zd/%zu bytes to client\n", sent_data, jpeg_size);
    
    return true;
}

static void handle_stream_client(int client_idx) {
    client_info_t *client = &clients[client_idx];
    
    // DEBUG: Log we're processing this client
    // printf("[STREAM] handle_stream_client idx=%d fd=%d active=%d\n", 
    //        client_idx, client->fd, client->active);
    
    // Check if client socket is still valid by doing a quick peek
    // This helps detect disconnected clients
    char peek_buf;
    ssize_t peek_result = recv(client->fd, &peek_buf, 1, MSG_PEEK | MSG_DONTWAIT);
    if (peek_result == 0 || (peek_result < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
        // Client disconnected
        close(client->fd);
        client->fd = -1;
        client->active = false;
        if (client->is_streaming) client_count--;
        return;
    }
    
    // Capture and encode frame
    printf("[STREAM] Capturing frame...\n");
    size_t jpeg_size = camera_capture_jpeg(jpeg_buffer, jpeg_buffer_size);
    
    // Debug: log frame capture info
    printf("[STREAM] Frame: %ldx%ld, fmt=RGB565, jpeg_size=%zu\n",
           (unsigned long)camera_get_width(), (unsigned long)camera_get_height(), jpeg_size);
    
    if (jpeg_size > 0) {
        if (!send_jpeg_frame(client->fd, jpeg_buffer, jpeg_size)) {
            // Send failed, close client
            close(client->fd);
            client->fd = -1;
            client->active = false;
            if (client->is_streaming) client_count--;
            return;
        }
        client->frame_count++;
        
        // Update FPS every second using osGetTime
        u64 current_time = osGetTime();
        u64 elapsed = (current_time - client->start_tick) / 1000;  // Convert ms to seconds
        if (elapsed >= 1) {
            current_fps = (float)client->frame_count / elapsed;
            client->frame_count = 0;
            client->start_tick = current_time;
        }
    }
    
    // Small delay to limit frame rate
    svcSleepThread(1000000000ULL / STREAM_FPS_TARGET);
}

static void handle_new_client(void) {
    struct sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);
    
    int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &addr_len);
    if (client_fd < 0) {
        // No pending connection (non-blocking)
        return;
    }
    
    printf("DEBUG: Client connected (fd=%d)\n", client_fd);
    
    // DEBUG: Log new connection
    printf("[STREAM] New connection from %s:%d (fd=%d)\n", 
           inet_ntoa(client_addr.sin_addr), ntohs(client_addr.sin_port), client_fd);
    gfxFlushBuffers();
    gfxSwapBuffers();
    
    // Find empty slot
    int slot = -1;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) {
            slot = i;
            break;
        }
    }
    
    if (slot < 0) {
        // No slots available - send 503 and close
        const char *busy = "HTTP/1.1 503 Service Unavailable\r\n\r\n";
        send(client_fd, busy, strlen(busy), 0);
        close(client_fd);
        printf("[STREAM] No slots available, rejected client\n");
        return;
    }
    
    // CRITICAL FIX: Remove non-blocking mode for client sockets
    // This prevents recv() from returning immediately with EAGAIN
    int flags = fcntl(client_fd, F_GETFL, 0);
    if (flags >= 0) {
        fcntl(client_fd, F_SETFL, flags & ~O_NONBLOCK);
    }
    
    // Read request (with timeout using select)
    char buffer[1024];
    ssize_t bytes_read = recv(client_fd, buffer, sizeof(buffer) - 1, 0);
    
    // DEBUG: Log recv result
    printf("[STREAM] recv() returned %d (errno=%d)\n", (int)bytes_read, (int)errno);
    gfxFlushBuffers();
    gfxSwapBuffers();
    
    if (bytes_read <= 0) {
        // This is where the connection gets closed immediately
        printf("[STREAM] Client recv failed/closed, closing fd=%d\n", client_fd);
        gfxFlushBuffers();
        gfxSwapBuffers();
        close(client_fd);
        return;
    }
    
    buffer[bytes_read] = '\0';
    
    // Parse request
    clients[slot].fd = client_fd;
    clients[slot].active = true;
    clients[slot].frame_count = 0;
    clients[slot].start_tick = osGetTime();
    
    // Check what they're asking for
    if (strstr(buffer, "GET / ") || strstr(buffer, "GET /index")) {
        // Serve HTML viewer
        clients[slot].is_streaming = false;
        send_response(client_fd, "200 OK", "text/html", viewer_html, strlen(viewer_html));
        close(client_fd);
        clients[slot].fd = -1;
        clients[slot].active = false;
    }
    else if (strstr(buffer, "GET /stream")) {
        // Serve MJPEG stream
        clients[slot].is_streaming = true;
        send_stream_header(client_fd);
        client_count++;
    }
    else {
        // 404
        const char *not_found = "HTTP/1.1 404 Not Found\r\n\r\n";
        send(client_fd, not_found, strlen(not_found), 0);
        close(client_fd);
        clients[slot].fd = -1;
        clients[slot].active = false;
    }
}

void streaming_update(void) {
    if (!streaming_active || server_fd < 0) return;
    
    // Try to accept a new connection (non-blocking, so no problem if none pending)
    // handle_new_client will do the accept and handle everything
    handle_new_client();
    
    // Handle existing streaming clients
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active && clients[i].is_streaming && clients[i].fd >= 0) {
            handle_stream_client(i);
        }
    }
}

bool streaming_is_active(void) {
    return streaming_active;
}

float streaming_get_fps(void) {
    return current_fps;
}

int streaming_get_client_count(void) {
    return client_count;
}
