# 🎀 Kawaii Cam — 3DS Camera Streaming App

A homebrew application for Nintendo 3DS that streams the camera feed to devices on your local network.

## Features (Planned)
- 📸 Stream 3DS camera to any device on the same network
- 🌐 Web-based viewer (no app needed on receiving device)
- ⚡ Low-latency streaming
- 🎨 Kawaii UI on the 3DS

## Project Structure
```
KawaiiCam/
├── source/           # C/C++ source code
├── include/          # Header files
├── romfs/            # Resources (images, sounds)
├── build/            # Build output (ignored)
├── tools/            # Helper scripts
├── README.md         # This file
└── Makefile          # Build configuration
```

## Development Setup

### Prerequisites
1. **devkitPro** — The 3DS homebrew SDK
2. **libctru** — 3DS system library
3. **citro3d** — 3D graphics library (optional but nice)

### Installing devkitPro (macOS)

```bash
# Install devkitPro pacman (package manager)
brew install devkitpro-pacman

# Add devkitPro to PATH
echo 'export DEVKITPRO=/opt/devkitpro' >> ~/.zshrc
echo 'export DEVKITARM=/opt/devkitpro/devkitARM' >> ~/.zshrc
echo 'export PATH=$DEVKITPRO/tools/bin:$PATH' >> ~/.zshrc
source ~/.zshrc

# Install 3DS libraries
sudo dkp-pacman -S 3ds-dev
```

### Testing Without a 3DS (Citra Emulator)

You can test on **Citra** (3DS emulator for Mac):

```bash
# Install Citra via Homebrew (or download from citra-emu.org)
brew install --citra-nightly citra

# Run your .3dsx file
citra-gui build/KawaiiCam.3dsx
```

## Building

```bash
# Clone/navigate to project
cd /Users/miku/.openclaw/workspace/KawaiiCam

# Build the project
make

# Output: build/KawaiiCam.3dsx
```

## Running on Real 3DS

1. Copy `build/KawaiiCam.3dsx` to your SD card (`/3ds/KawaiiCam/`)
2. Launch via Homebrew Launcher
3. Connect your viewing device to the same WiFi
4. Open the displayed URL in a browser

## Network Streaming Approach

The 3DS will act as a **mini HTTP server**:

1. 3DS starts a lightweight HTTP server on port 8080
2. Captures camera frames using CAM service
3. Serves an HTML page with embedded MJPEG stream
4. Any device on the network can view via `http://<3ds-ip>:8080`

## Resources

- [3DS Homebrew Development Guide](https://devkitpro.org/wiki/Getting_Started)
- [libctru Documentation](https://libctru.devkitpro.org/)
- [3DS Camera Service (CAM)](https://github.com/devkitPro/libctru/blob/master/libctru/include/3ds/services/cam.h)

## License
MIT — Make it kawaii! 🎀
# kawaii-cam3ds
