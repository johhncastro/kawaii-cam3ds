# 🎀 Kawaii Cam — Build Guide

## Prerequisites

### 1. Install devkitPro (One-time setup)

```bash
# Navigate to project
cd /Users/miku/.openclaw/workspace/KawaiiCam

# Run setup script
./setup-devkitpro.sh

# Reload shell configuration
source ~/.zshrc
```

### 2. Install Additional Libraries (for JPEG encoding)

```bash
# Install libjpeg-turbo for JPEG encoding
sudo dkp-pacman -S 3ds-libjpeg-turbo

# Install citro2d for graphics (optional, for better UI)
sudo dkp-pacman -S 3ds-citro2d
```

## Building

```bash
# Navigate to project
cd /Users/miku/.openclaw/workspace/KawaiiCam

# Build
make

# Output will be in:
#   build/KawaiiCam.3dsx  (Homebrew Launcher format)
#   build/KawaiiCam.smdh  (Icon/metadata)
```

## Testing

### Option 1: Citra Emulator (Recommended for development)

```bash
# Install Citra (if not already installed)
brew install --cask citra-nightly

# Run the built app
citra-gui build/KawaiiCam.3dsx

# Note: Camera won't work in Citra, but you can test the UI and network code
```

### Option 2: Real 3DS Hardware

1. Copy files to SD card:
   ```
   SD Card Structure:
   /3ds/
     └── KawaiiCam/
         ├── KawaiiCam.3dsx
         └── KawaiiCam.smdh
   ```

2. Launch via Homebrew Launcher on your 3DS

3. Connect your viewing device to the same WiFi

4. Open the displayed URL in a browser (e.g., `http://192.168.1.100:8080`)

## Troubleshooting

### "command not found: make"
Make sure you've sourced the devkitPro environment:
```bash
source ~/.zshrc
```

### "fatal error: 3ds.h: No such file or directory"
The 3DS libraries aren't installed properly. Re-run:
```bash
sudo dkp-pacman -S 3ds-dev
```

### Camera not working on real 3DS
- Ensure your 3DS has camera access enabled
- Try outer camera first (front-facing)
- Check that you're not in a dark environment

## Project Status

**Current State:** Basic server framework is ready

**Missing:**
- JPEG encoding (need libjpeg-turbo integration)
- Proper CAMU frame capture
- UI polish

Want me to implement the JPEG encoding and camera capture next? 🎀
