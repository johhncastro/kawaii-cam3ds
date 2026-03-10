/**
 * streaming.c - Raw RGB565 streaming server for Kawaii Cam
 * 
 * Provides HTTP server to stream raw RGB565 frames from the camera.
 * Browser handles the RGB565 to RGBA conversion via JavaScript.
 */

#include "streaming.h"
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

// Buffers for current raw frame
static u8 *current_raw = NULL;
static size_t current_raw_size = 0;
static LightLock raw_lock;

// Frame dimensions
static int frame_width = 320;
static int frame_height = 240;

// Client tracking
#define MAX_CLIENTS 3

typedef struct {
    int fd;
    bool active;
    u32 frame_count;
    u64 start_tick;
} client_info_t;

static client_info_t clients[MAX_CLIENTS];

bool streaming_init(void) {
    printf("[STREAM] Initializing RAW RGB565 server on port %d...\n", STREAM_PORT);
    
    LightLock_Init(&raw_lock);
    
    // Initialize client array
    for (int i = 0; i < MAX_CLIENTS; i++) {
        clients[i].fd = -1;
        clients[i].active = false;
    }
    
    // Create socket
    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd < 0) {
        printf("[STREAM] Failed to create socket\n");
        return false;
    }
    
    // Allow reuse
    int opt = 1;
    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    
    // Bind to all interfaces
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(STREAM_PORT);
    
    if (bind(server_fd, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0) {
        printf("[STREAM] Failed to bind to port %d\n", STREAM_PORT);
        close(server_fd);
        server_fd = -1;
        return false;
    }
    
    // Listen
    if (listen(server_fd, MAX_CLIENTS) < 0) {
        printf("[STREAM] Failed to listen\n");
        close(server_fd);
        server_fd = -1;
        return false;
    }
    
    // Make non-blocking for accept
    int flags = fcntl(server_fd, F_GETFL, 0);
    fcntl(server_fd, F_SETFL, flags | O_NONBLOCK);
    
    streaming_active = true;
    printf("[STREAM] Server listening on port %d\n", STREAM_PORT);
    
    return true;
}

void streaming_deinit(void) {
    streaming_stop();
}

bool streaming_start(void) {
    // Already initialized by streaming_init
    return streaming_active;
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
    
    // Close server socket
    if (server_fd >= 0) {
        close(server_fd);
        server_fd = -1;
    }
    
    printf("[STREAM] Server stopped\n");
}

// Call this from main loop to provide the latest raw RGB565 frame
void streaming_update_frame(const u8 *raw_data, size_t raw_size) {
    LightLock_Lock(&raw_lock);
    current_raw = (u8*)raw_data;
    current_raw_size = raw_size;
    LightLock_Unlock(&raw_lock);
}

// HTML page served to browser with JS RGB565 decoder
static const char *viewer_html = 
"HTTP/1.1 200 OK\r\n"
"Content-Type: text/html\r\n"
"Connection: close\r\n"
"\r\n"
"<!DOCTYPE html>\n"
"<html>\n"
"<head>\n"
"<title>Kawaii Cam - RAW RGB565</title>\n"
"<meta charset=\"utf-8\">\n"
"<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n"
"<style>\n"
"body { margin: 0; background: #111; display: flex; flex-direction: column; align-items: center; height: 100vh; font-family: monospace; color: #0f0; }\n"
"h1 { margin: 10px 0; font-size: 16px; }\n"
"#canvas { border: 2px solid #0f0; image-rendering: pixelated; }\n"
"#status { margin: 10px; font-size: 12px; }\n"
"</style>\n"
"</head>\n"
"<body>\n"
"<h1>Kawaii Cam - RAW RGB565 Streaming</h1>\n"
"<canvas id=\"canvas\" width=\"320\" height=\"240\"></canvas>\n"
"<div id=\"status\">Connecting...</div>\n"
"<script>\n"
"const canvas = document.getElementById('canvas');\n"
"const ctx = canvas.getContext('2d');\n"
"const WIDTH = 320;\n"
"const HEIGHT = 240;\n"
"const FRAME_SIZE = WIDTH * HEIGHT * 2;\n"
"const status = document.getElementById('status');\n"
"\n"
"// RGB565 to RGBA conversion\n"
"function drawRGB565ToCanvas(data, width, height) {\n"
"    const imgData = ctx.createImageData(width, height);\n"
"    \n"
"    for (let i = 0; i < width * height; i++) {\n"
"        const rgb565 = (data[i*2+1] << 8) | data[i*2];\n"
"        \n"
"        // Extract RGB565 components\n"
"        const r = ((rgb565 >> 11) & 0x1F) << 3;\n"
"        const g = ((rgb565 >> 5) & 0x3F) << 2;\n"
"        const b = (rgb565 & 0x1F) << 3;\n"
"        \n"
"        imgData.data[i*4 + 0] = r;\n"
"        imgData.data[i*4 + 1] = g;\n"
"        imgData.data[i*4 + 2] = b;\n"
"        imgData.data[i*4 + 3] = 255; // Alpha\n"
"    }\n"
"    \n"
"    ctx.putImageData(imgData, 0, 0);\n"
"}\n"
"\n"
"async function fetchFrame() {\n"
"    try {\n"
"        const response = await fetch('/raw');\n"
"        if (!response.ok) {\n"
"            status.textContent = 'Error: ' + response.status;\n"
"            return false;\n"
"        }\n"
"        \n"
"        const buffer = await response.arrayBuffer();\n"
"        if (buffer.byteLength !== FRAME_SIZE) {\n"
"            status.textContent = 'Wrong size: ' + buffer.byteLength + ' (expected ' + FRAME_SIZE + ')';\n"
"            return false;\n"
"        }\n"
"        \n"
"        const data = new Uint8Array(buffer);\n"
"        drawRGB565ToCanvas(data, WIDTH, HEIGHT);\n"
"        return true;\n"
"    } catch (e) {\n"
"        status.textContent = 'Error: ' + e.message;\n"
"        return false;\n"
"    }\n"
"}\n"
"\n"
"let frameCount = 0;\n"
"let lastStatus = Date.now();\n"
"\n"
"async function streamLoop() {\n"
"    while (true) {\n"
"        const ok = await fetchFrame();\n"
"        frameCount++;\n"
"        \n"
"        if (Date.now() - lastStatus > 1000) {\n"
"            status.textContent = 'Streaming: ' + frameCount + ' frames' + (ok ? ' OK' : ' ERROR');\n"
"            frameCount = 0;\n"
"            lastStatus = Date.now();\n"
"        }\n"
"        \n"
"        // Poll at ~15 FPS\n"
"        await new Promise(r => setTimeout(r, 66));\n"
"    }\n"
"}\n"
"\n"
"streamLoop();\n"
"</script>\n"
"</body>\n"
"</html>";

static void send_stream_header(int client_fd) {
    // For raw streaming, we send individual frames on request
    // The browser will poll /raw for each frame
    const char *header = 
        "HTTP/1.1 200 OK\r\n"
        "Access-Control-Allow-Origin: *\r\n"
        "Connection: close\r\n"
        "\r\n";
    send(client_fd, header, strlen(header), 0);
}

static bool send_raw_frame(int client_fd, const u8 *raw_data, size_t raw_size) {
    if (raw_size == 0 || raw_data == NULL) return false;
    
    // Validate expected frame size
    size_t expected = frame_width * frame_height * 2;
    if (raw_size != expected) {
        printf("[STREAM] Invalid frame size: %zu (expected %zu)\n", raw_size, expected);
        return false;
    }
    
    // Send raw RGB565 data directly
    ssize_t sent = send(client_fd, raw_data, raw_size, 0);
    if (sent < 0) return false;
    
    return true;
}

static void handle_stream_client(int client_idx) {
    client_info_t *client = &clients[client_idx];
    
    // Get current frame
    LightLock_Lock(&raw_lock);
    const u8 *raw = current_raw;
    size_t raw_size = current_raw_size;
    LightLock_Unlock(&raw_lock);
    
    if (raw_size > 0 && send_raw_frame(client->fd, raw, raw_size)) {
        client->frame_count++;
        
        // Update FPS
        u64 now = osGetTime();
        u64 elapsed = (now - client->start_tick) / 1000;
        if (elapsed >= 1000) {
            float fps = (float)client->frame_count / (elapsed / 1000.0f);
            printf("[STREAM] Client %d: %.1f fps\n", client_idx, fps);
            client->frame_count = 0;
            client->start_tick = now;
        }
    }
}

static void handle_new_client(void) {
    struct sockaddr_in client_addr;
    socklen_t addr_len = sizeof(client_addr);
    
    int client_fd = accept(server_fd, (struct sockaddr *)&client_addr, &addr_len);
    if (client_fd < 0) {
        return;  // No pending connection
    }
    
    printf("[STREAM] Client connected from %s:%d\n", 
           inet_ntoa(client_addr.sin_addr), ntohs(client_addr.sin_port));
    
    // Find empty slot
    int slot = -1;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!clients[i].active) {
            slot = i;
            break;
        }
    }
    
    if (slot < 0) {
        const char *busy = "HTTP/1.1 503 Service Unavailable\r\n\r\n";
        send(client_fd, busy, strlen(busy), 0);
        close(client_fd);
        return;
    }
    
    // Read HTTP request
    char buffer[512];
    ssize_t bytes_read = recv(client_fd, buffer, sizeof(buffer) - 1, 0);
    
    if (bytes_read <= 0) {
        close(client_fd);
        return;
    }
    
    buffer[bytes_read] = '\0';
    
    clients[slot].fd = client_fd;
    clients[slot].active = true;
    clients[slot].frame_count = 0;
    clients[slot].start_tick = osGetTime();
    
    // Parse request - support both / and /index for HTML page
    if (strstr(buffer, "GET / ") || strstr(buffer, "GET /index")) {
        send(client_fd, viewer_html, strlen(viewer_html), 0);
        close(client_fd);
        clients[slot].fd = -1;
        clients[slot].active = false;
    }
    // Serve raw RGB565 frame
    else if (strstr(buffer, "GET /raw")) {
        send_stream_header(client_fd);
        handle_stream_client(slot);
        close(client_fd);
        clients[slot].fd = -1;
        clients[slot].active = false;
    }
    else {
        const char *not_found = "HTTP/1.1 404 Not Found\r\n\r\n";
        send(client_fd, not_found, strlen(not_found), 0);
        close(client_fd);
        clients[slot].fd = -1;
        clients[slot].active = false;
    }
}

void streaming_update(void) {
    if (!streaming_active || server_fd < 0) return;
    
    // Accept new connections
    handle_new_client();
}

bool streaming_is_active(void) {
    return streaming_active;
}

float streaming_get_fps(void) {
    return 0.0f;  // Not implemented in simplified version
}

int streaming_get_client_count(void) {
    int count = 0;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clients[i].active) count++;
    }
    return count;
}
