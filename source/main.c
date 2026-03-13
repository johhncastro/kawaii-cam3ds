/**
 * Kawaii Cam - 3DS Camera Streaming App (Fixed Capture + Raw RGB565)
 * 
 * Uses cam:s service instead of cam:u (camInit) which crashes on some CFW.
 * Streams live camera feed over HTTP as:
 *   /      → HTML page with JS canvas RGB565 decoder + FPS counter
 *   /raw   → Binary RGB565 stream (4-byte length prefix per frame)
 *   /stream → MJPEG/BMP fallback
 * 
 * Bottom screen shows local camera preview.
 * 
 * Controls:
 *   B     - Toggle inner/outer camera
 *   START - Exit
 */

#include <3ds.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>

/* libctru's cam.o exposes camHandle as a global BSS symbol */
extern Handle camHandle;

/* ─── Camera Config ─── */
#define CAM_WIDTH   320
#define CAM_HEIGHT  240
#define CAM_BPP     2                              /* RGB565 = 2 bytes/pixel */
#define CAM_BUF_SZ  (CAM_WIDTH * CAM_HEIGHT * CAM_BPP)  /* 153,600 bytes */

/* ─── Network Config ─── */
#define HTTP_PORT       8080
#define SOC_ALIGN       0x1000
#define SOC_BUFFERSIZE  0x100000   /* 1 MB for SOC service */
#define MAX_CLIENTS     4          /* max simultaneous viewers */

/* ─── Bottom Screen (for local preview) ─── */
#define BOT_FB_WIDTH  240
#define BOT_FB_HEIGHT 320

/* ─── BMP header for MJPEG fallback ─── */
#define BMP_HDR_SZ      54
#define BMP_ROW_BYTES   (CAM_WIDTH * 3)
#define BMP_ROW_PAD     ((4 - (BMP_ROW_BYTES % 4)) % 4)
#define BMP_PADDED_ROW  (BMP_ROW_BYTES + BMP_ROW_PAD)
#define BMP_DATA_SZ     (BMP_PADDED_ROW * CAM_HEIGHT)
#define BMP_FILE_SZ     (BMP_HDR_SZ + BMP_DATA_SZ)

/* Client types */
#define CLIENT_NONE   0
#define CLIENT_RAW    1
#define CLIENT_MJPEG  2

static bool usingInnerCam = true;
static u32 *SOC_buffer = NULL;
static int serverSock = -1;

static int  clientSocks[MAX_CLIENTS];
static int  clientType[MAX_CLIENTS];   /* CLIENT_NONE / CLIENT_RAW / CLIENT_MJPEG */

/* BMP frame buffer (only allocated if MJPEG clients connect) */
static u8 *bmpBuf = NULL;

static u32 getCurrentCamSelect(void) {
    return usingInnerCam ? SELECT_IN1 : SELECT_OUT1;
}

/* ─── Camera Setup ─── */
static Result configureCam(void) {
    Result res;
    u32 cam = getCurrentCamSelect();

    res = CAMU_SetSize(cam, SIZE_QVGA, CONTEXT_A);
    if (R_FAILED(res)) return res;
    res = CAMU_SetOutputFormat(cam, OUTPUT_RGB_565, CONTEXT_A);
    if (R_FAILED(res)) return res;
    res = CAMU_SetFrameRate(cam, FRAME_RATE_15);
    if (R_FAILED(res)) return res;
    res = CAMU_SetTrimming(PORT_CAM1, false);
    if (R_FAILED(res)) return res;

    s16 maxLines = 0;
    res = CAMU_GetMaxLines(&maxLines, CAM_WIDTH, CAM_HEIGHT);
    if (R_FAILED(res)) return res;
    res = CAMU_SetTransferLines(PORT_CAM1, maxLines, CAM_WIDTH, CAM_HEIGHT);
    if (R_FAILED(res)) return res;

    return 0;
}

/* ─── Capture a single frame (per-frame Start/Stop pattern) ─── */
static Result captureFrame(u8 *buf) {
    Result res;

    res = CAMU_Activate(getCurrentCamSelect());
    if (R_FAILED(res)) return res;

    svcSleepThread(30000000ULL); /* 30ms sensor warmup */

    res = CAMU_ClearBuffer(PORT_CAM1);
    if (R_FAILED(res)) goto deactivate;

    res = CAMU_StartCapture(PORT_CAM1);
    if (R_FAILED(res)) goto deactivate;

    Handle event = 0;
    res = CAMU_SetReceiving(&event, buf, PORT_CAM1, CAM_BUF_SZ, (s16)CAM_HEIGHT);
    if (R_FAILED(res)) goto stop;

    res = svcWaitSynchronization(event, 300000000ULL); /* 300ms timeout */
    svcCloseHandle(event);

stop:
    CAMU_StopCapture(PORT_CAM1);
deactivate:
    CAMU_Activate(SELECT_NONE);
    return res;
}

/* ─── Build BMP from RGB565 frame (MJPEG fallback only) ─── */
static void buildBMP(const u8 *rgb565) {
    if (!bmpBuf) {
        bmpBuf = (u8 *)malloc(BMP_FILE_SZ);
        if (!bmpBuf) return;
    }

    memset(bmpBuf, 0, BMP_HDR_SZ);
    bmpBuf[0] = 'B'; bmpBuf[1] = 'M';
    u32 fsize = BMP_FILE_SZ;
    memcpy(&bmpBuf[2], &fsize, 4);
    u32 offset = BMP_HDR_SZ;
    memcpy(&bmpBuf[10], &offset, 4);
    u32 dibsz = 40;
    memcpy(&bmpBuf[14], &dibsz, 4);
    s32 w = CAM_WIDTH;
    memcpy(&bmpBuf[18], &w, 4);
    s32 h = -(s32)CAM_HEIGHT;
    memcpy(&bmpBuf[22], &h, 4);
    u16 planes = 1;
    memcpy(&bmpBuf[26], &planes, 2);
    u16 bpp = 24;
    memcpy(&bmpBuf[28], &bpp, 2);
    u32 comp = 0;
    memcpy(&bmpBuf[30], &comp, 4);
    u32 dsz = BMP_DATA_SZ;
    memcpy(&bmpBuf[34], &dsz, 4);

    const u16 *pixels = (const u16 *)rgb565;
    u8 *dst = bmpBuf + BMP_HDR_SZ;

    for (int y = 0; y < CAM_HEIGHT; y++) {
        for (int x = 0; x < CAM_WIDTH; x++) {
            u16 px = pixels[y * CAM_WIDTH + x];
            u8 r = (px >> 11) & 0x1F; r = (r << 3) | (r >> 2);
            u8 g = (px >> 5)  & 0x3F; g = (g << 2) | (g >> 4);
            u8 b =  px        & 0x1F; b = (b << 3) | (b >> 2);
            *dst++ = b;
            *dst++ = g;
            *dst++ = r;
        }
        for (int p = 0; p < BMP_ROW_PAD; p++) *dst++ = 0;
    }
}

/* ─── Blit RGB565 to bottom screen (local preview) ─── */
static void blitToBottom(const u8 *buf) {
    u8 *fb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
    if (!fb) return;

    const u16 *pixels = (const u16 *)buf;
    for (int y = 0; y < CAM_HEIGHT; y++) {
        for (int x = 0; x < CAM_WIDTH; x++) {
            u16 px = pixels[y * CAM_WIDTH + x];
            u8 r = (px >> 11) & 0x1F; r = (r << 3) | (r >> 2);
            u8 g = (px >> 5)  & 0x3F; g = (g << 2) | (g >> 4);
            u8 b =  px        & 0x1F; b = (b << 3) | (b >> 2);

            /* 3DS bottom screen is rotated: column-major, bottom-to-top */
            int fx = y;
            int fy = (BOT_FB_WIDTH - 1) - x;
            if (fy < 0) fy = 0;
            int off = (fx * BOT_FB_WIDTH + fy) * 3;
            fb[off + 0] = b;
            fb[off + 1] = g;
            fb[off + 2] = r;
        }
    }
    gfxFlushBuffers();
    gfxSwapBuffers();
}

/* ─── HTML viewer with canvas-based RGB565 decoder ─── */
static const char viewer_html[] =
    "<!DOCTYPE html><html><head>"
    "<meta charset='utf-8'>"
    "<meta name='viewport' content='width=device-width,initial-scale=1,user-scalable=no'>"
    "<title>Kawaii Cam</title>"
    "<style>"
    "*{margin:0;padding:0;box-sizing:border-box}"
    "html,body{width:100%;height:100%;overflow:hidden;background:#000}"
    "canvas{position:absolute;top:0;left:0;width:100%;height:100%;"
    "object-fit:cover;image-rendering:auto}"
    "#hud{position:fixed;top:12px;right:16px;color:#0f0;font:bold 16px monospace;"
    "text-shadow:0 0 4px #000;z-index:10;pointer-events:none}"
    "#status{position:fixed;top:50%;left:50%;transform:translate(-50%,-50%);"
    "color:#fff;font:24px sans-serif;text-shadow:0 0 8px #000;z-index:10;"
    "pointer-events:none;transition:opacity .3s}"
    "</style></head><body>"
    "<div id='hud'></div>"
    "<div id='status'>Connecting...</div>"
    "<canvas id='c'></canvas>"
    "<script>"
    "const W=320,H=240,FSIZ=W*H*2;"
    "const c=document.getElementById('c');"
    "c.width=W;c.height=H;"
    "const ctx=c.getContext('2d');"
    "const img=ctx.createImageData(W,H);"
    "const hud=document.getElementById('hud');"
    "const st=document.getElementById('status');"
    "let frames=0,fps=0,lastT=performance.now();"
    "setInterval(()=>{fps=frames;frames=0},1000);"
    ""
    "function decode565(buf,off){"
    "const d=img.data;let p=0;"
    "for(let i=0;i<W*H;i++){"
    "const px=buf[off+i*2]|(buf[off+i*2+1]<<8);"
    "d[p++]=((px>>11)&0x1F)*255/31|0;"
    "d[p++]=((px>>5)&0x3F)*255/63|0;"
    "d[p++]=(px&0x1F)*255/31|0;"
    "d[p++]=255;"
    "}"
    "ctx.putImageData(img,0,0);"
    "frames++;"
    "hud.textContent=fps+'fps';"
    "}"
    ""
    "function connect(){"
    "st.style.opacity='1';st.textContent='Connecting...';"
    "fetch('/raw').then(r=>{"
    "if(!r.ok)throw new Error(r.status);"
    "st.style.opacity='0';"
    "const reader=r.body.getReader();"
    "let buf=new Uint8Array(0);"
    "const NEED=4+FSIZ;"
    ""
    "function pump(){"
    "reader.read().then(({done,value})=>{"
    "if(done){reconnect();return;}"
    "const nb=new Uint8Array(buf.length+value.length);"
    "nb.set(buf);nb.set(value,buf.length);buf=nb;"
    "while(buf.length>=NEED){"
    "const len=buf[0]|(buf[1]<<8)|(buf[2]<<16)|(buf[3]<<24);"
    "if(len!==FSIZ){buf=new Uint8Array(0);reconnect();return;}"
    "decode565(buf,4);"
    "buf=buf.slice(NEED);"
    "}"
    "pump();"
    "}).catch(()=>reconnect());"
    "}"
    "pump();"
    "}).catch(()=>reconnect());"
    "}"
    ""
    "function reconnect(){"
    "st.style.opacity='1';st.textContent='Reconnecting...';"
    "setTimeout(connect,1000);"
    "}"
    "connect();"
    "</script></body></html>";

/* ─── HTTP Response Helpers ─── */
static const char http_200_html[] =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: text/html; charset=utf-8\r\n"
    "Connection: close\r\n"
    "\r\n";

static const char http_raw_hdr[] =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: application/octet-stream\r\n"
    "Cache-Control: no-cache\r\n"
    "Connection: keep-alive\r\n"
    "\r\n";

static const char http_mjpeg_hdr[] =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
    "Cache-Control: no-cache\r\n"
    "Connection: keep-alive\r\n"
    "\r\n";

static const char http_404[] =
    "HTTP/1.1 404 Not Found\r\n"
    "Content-Type: text/plain\r\n"
    "Connection: close\r\n"
    "\r\n"
    "404 Not Found\n";

/* ─── Networking ─── */
static Result initNetwork(void) {
    SOC_buffer = (u32 *)memalign(SOC_ALIGN, SOC_BUFFERSIZE);
    if (!SOC_buffer) return -1;

    Result res = socInit(SOC_buffer, SOC_BUFFERSIZE);
    if (R_FAILED(res)) {
        free(SOC_buffer);
        SOC_buffer = NULL;
    }
    return res;
}

static int createServer(void) {
    int sock = socket(AF_INET, SOCK_STREAM, IPPROTO_IP);
    if (sock < 0) return -1;

    int yes = 1;
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(HTTP_PORT);
    addr.sin_addr.s_addr = gethostid();

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        close(sock);
        return -1;
    }

    fcntl(sock, F_SETFL, fcntl(sock, F_GETFL, 0) | O_NONBLOCK);

    if (listen(sock, 5) < 0) {
        close(sock);
        return -1;
    }

    return sock;
}

static void disconnectClient(int i) {
    if (clientSocks[i] >= 0) {
        close(clientSocks[i]);
        clientSocks[i] = -1;
        clientType[i] = CLIENT_NONE;
    }
}

/* Try to accept a new client, handle the HTTP request */
static void acceptClients(void) {
    struct sockaddr_in client;
    socklen_t clientlen = sizeof(client);

    int csock = accept(serverSock, (struct sockaddr *)&client, &clientlen);
    if (csock < 0) return;

    /* Set client to blocking for sends */
    fcntl(csock, F_SETFL, fcntl(csock, F_GETFL, 0) & ~O_NONBLOCK);

    /* Set a large send buffer to help throughput */
    int sndbuf = 32768;
    setsockopt(csock, SOL_SOCKET, SO_SNDBUF, &sndbuf, sizeof(sndbuf));

    /* Read the HTTP request */
    char reqbuf[512];
    memset(reqbuf, 0, sizeof(reqbuf));
    recv(csock, reqbuf, sizeof(reqbuf) - 1, 0);

    if (strstr(reqbuf, "GET /raw")) {
        /* Raw RGB565 stream endpoint */
        send(csock, http_raw_hdr, strlen(http_raw_hdr), 0);

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clientSocks[i] < 0) {
                clientSocks[i] = csock;
                clientType[i] = CLIENT_RAW;
                return;
            }
        }
        close(csock);
    } else if (strstr(reqbuf, "GET /stream")) {
        /* MJPEG fallback stream endpoint */
        send(csock, http_mjpeg_hdr, strlen(http_mjpeg_hdr), 0);

        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (clientSocks[i] < 0) {
                clientSocks[i] = csock;
                clientType[i] = CLIENT_MJPEG;
                return;
            }
        }
        close(csock);
    } else if (strstr(reqbuf, "GET / ") || strstr(reqbuf, "GET / HTTP") ||
               strstr(reqbuf, "GET /index") || strstr(reqbuf, "GET /favicon")) {
        send(csock, http_200_html, strlen(http_200_html), 0);
        if (!strstr(reqbuf, "favicon")) {
            send(csock, viewer_html, strlen(viewer_html), 0);
        }
        close(csock);
    } else {
        send(csock, http_404, strlen(http_404), 0);
        close(csock);
    }
}

/* Send raw RGB565 data with 4-byte length prefix to all raw clients */
static void sendRawToClients(const u8 *buf) {
    u32 len = CAM_BUF_SZ;  /* 153600 */

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clientSocks[i] < 0 || clientType[i] != CLIENT_RAW) continue;

        /* Send 4-byte length header (little-endian) */
        int ret = send(clientSocks[i], &len, 4, 0);
        if (ret <= 0) { disconnectClient(i); continue; }

        /* Send raw frame data in chunks */
        int sent = 0;
        while (sent < (int)CAM_BUF_SZ) {
            int chunk = CAM_BUF_SZ - sent;
            if (chunk > 8192) chunk = 8192;
            ret = send(clientSocks[i], buf + sent, chunk, 0);
            if (ret <= 0) { disconnectClient(i); break; }
            sent += ret;
        }
    }
}

/* Send one BMP frame as MJPEG part to MJPEG clients */
static void sendMjpegToClients(const u8 *rgb565) {
    /* Check if any MJPEG clients exist first */
    bool hasMjpeg = false;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clientSocks[i] >= 0 && clientType[i] == CLIENT_MJPEG) {
            hasMjpeg = true;
            break;
        }
    }
    if (!hasMjpeg) return;

    /* Only build BMP if needed */
    buildBMP(rgb565);
    if (!bmpBuf) return;

    char partHdr[128];
    int hdrLen = snprintf(partHdr, sizeof(partHdr),
        "\r\n--frame\r\n"
        "Content-Type: image/bmp\r\n"
        "Content-Length: %d\r\n"
        "\r\n", BMP_FILE_SZ);

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clientSocks[i] < 0 || clientType[i] != CLIENT_MJPEG) continue;

        int ret = send(clientSocks[i], partHdr, hdrLen, 0);
        if (ret <= 0) { disconnectClient(i); continue; }

        int sent = 0;
        while (sent < (int)BMP_FILE_SZ) {
            int chunk = BMP_FILE_SZ - sent;
            if (chunk > 4096) chunk = 4096;
            ret = send(clientSocks[i], bmpBuf + sent, chunk, 0);
            if (ret <= 0) { disconnectClient(i); break; }
            sent += ret;
        }
    }
}

static int countClients(void) {
    int n = 0;
    for (int i = 0; i < MAX_CLIENTS; i++)
        if (clientSocks[i] >= 0) n++;
    return n;
}

/* ─── Main ─── */
int main(int argc, char **argv) {
    gfxInitDefault();
    gfxSetDoubleBuffering(GFX_BOTTOM, false);
    consoleInit(GFX_TOP, NULL);

    for (int i = 0; i < MAX_CLIENTS; i++) {
        clientSocks[i] = -1;
        clientType[i] = CLIENT_NONE;
    }

    printf("=============================\n");
    printf("  Kawaii Cam  [v2 Fixed]\n");
    printf("=============================\n\n");

    /* ── Open cam:s ── */
    printf("Opening cam:s service...\n");
    Handle myHandle = 0;
    Result res = srvGetServiceHandle(&myHandle, "cam:s");
    if (R_FAILED(res)) {
        printf("\x1b[31mFailed: 0x%08lX\x1b[0m\n", res);
        printf("\nPress START to exit.\n");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START) break;
            gspWaitForVBlank();
        }
        gfxExit();
        return 1;
    }
    camHandle = myHandle;
    printf("\x1b[32mOK!\x1b[0m\n");

    /* ── Configure camera ── */
    printf("Configuring camera...\n");
    res = configureCam();
    if (R_FAILED(res)) {
        printf("\x1b[31mConfig failed: 0x%08lX\x1b[0m\n", res);
        printf("\nPress START to exit.\n");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START) break;
            gspWaitForVBlank();
        }
        svcCloseHandle(myHandle);
        gfxExit();
        return 1;
    }
    printf("\x1b[32mCamera ready!\x1b[0m\n");

    /* ── Init networking ── */
    printf("Initializing network...\n");
    res = initNetwork();
    if (R_FAILED(res)) {
        printf("\x1b[31mNetwork failed: 0x%08lX\x1b[0m\n", res);
        printf("WiFi connected?\n");
        printf("\nPress START to exit.\n");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START) break;
            gspWaitForVBlank();
        }
        svcCloseHandle(myHandle);
        gfxExit();
        return 1;
    }

    /* ── Create HTTP server ── */
    serverSock = createServer();
    if (serverSock < 0) {
        printf("\x1b[31mServer failed! errno=%d\x1b[0m\n", errno);
        printf("\nPress START to exit.\n");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & KEY_START) break;
            gspWaitForVBlank();
        }
        socExit();
        free(SOC_buffer);
        svcCloseHandle(myHandle);
        gfxExit();
        return 1;
    }

    /* Show connection info */
    struct in_addr ip;
    ip.s_addr = gethostid();
    printf("\n\x1b[33m>>> Stream URL: <<<\x1b[0m\n");
    printf("\x1b[32mhttp://%s:%d/\x1b[0m\n\n", inet_ntoa(ip), HTTP_PORT);

    printf("Camera: %s\n", usingInnerCam ? "INNER (front)" : "OUTER (back)");
    printf("Preview: bottom screen\n");
    printf("\n--- Controls ---\n");
    printf("  B     = Switch camera\n");
    printf("  START = Exit\n\n");

    /* ── Allocate capture buffer ── */
    u8 *capBuf = (u8 *)malloc(CAM_BUF_SZ);
    if (!capBuf) {
        printf("\x1b[31mOut of memory!\x1b[0m\n");
        close(serverSock);
        socExit();
        free(SOC_buffer);
        svcCloseHandle(myHandle);
        gfxExit();
        return 1;
    }
    memset(capBuf, 0, CAM_BUF_SZ);

    /* ── Main loop: per-frame capture + stream ── */
    int frameCount = 0;
    u64 lastStatusTick = svcGetSystemTick();

    while (aptMainLoop()) {
        hidScanInput();
        u32 kDown = hidKeysDown();

        if (kDown & KEY_START) break;

        /* Toggle camera */
        if (kDown & KEY_B) {
            usingInnerCam = !usingInnerCam;
            printf("Switched to: %s\n",
                   usingInnerCam ? "INNER (front)" : "OUTER (back)");
            configureCam();
        }

        /* Accept new HTTP connections (non-blocking) */
        acceptClients();

        /* Capture a frame (per-frame Start/Stop — proven working pattern) */
        res = captureFrame(capBuf);
        if (R_SUCCEEDED(res)) {
            frameCount++;

            /* Local preview on bottom screen */
            blitToBottom(capBuf);

            /* Stream to connected clients */
            if (countClients() > 0) {
                sendRawToClients(capBuf);
                sendMjpegToClients(capBuf);
            }
        }

        /* Status update every ~3 seconds (268 MHz tick rate) */
        u64 now = svcGetSystemTick();
        if (now - lastStatusTick > 268000000ULL * 3) {
            printf("\r\x1b[36mFrames: %d | Viewers: %d\x1b[0m   ",
                   frameCount, countClients());
            lastStatusTick = now;
        }

        /* Small yield to not hog CPU */
        svcSleepThread(1000000ULL); /* 1ms */
    }

    /* ── Cleanup ── */
    printf("\nShutting down...\n");

    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (clientSocks[i] >= 0) close(clientSocks[i]);
    }
    close(serverSock);

    if (bmpBuf) free(bmpBuf);
    free(capBuf);
    socExit();
    free(SOC_buffer);
    camHandle = 0;
    svcCloseHandle(myHandle);
    gfxExit();

    return 0;
}
