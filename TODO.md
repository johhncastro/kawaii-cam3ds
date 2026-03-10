# Kawaii Cam - TODO List

## Setup
- [ ] Run `./setup-devkitpro.sh` to install devkitPro
- [ ] Source the environment: `source ~/.zshrc`
- [ ] Create icon: `romfs/icon.png` (48x48 PNG)
- [ ] Build project: `make`

## Development Tasks

### Phase 1: Basic Server (DONE - in main.c)
- [x] HTTP server on port 8080
- [x] HTML viewer page
- [x] IP address display

### Phase 2: Camera Integration
- [ ] Proper CAMU service initialization
- [ ] Frame capture from outer/inner camera
- [ ] RGB565 to JPEG encoding
- [ ] MJPEG streaming endpoint

### Phase 3: UI Polish
- [ ] Kawaii graphics using citro2d/citro3d
- [ ] Camera selection (inner/outer/both)
- [ ] Status indicators
- [ ] FPS counter

### Phase 4: Features
- [ ] QR code display for easy URL sharing
- [ ] Multiple quality settings
- [ ] Screenshot button
- [ ] Record to SD card

## Testing
- [ ] Test in Citra emulator
- [ ] Test on real 3DS hardware
- [ ] Test with multiple viewers

## Resources Needed
- libjpeg-turbo (for JPEG encoding) - install via: `sudo dkp-pacman -S 3ds-libjpeg-turbo`
- citro2d (for graphics) - install via: `sudo dkp-pacman -S 3ds-citro2d`

## Notes
- 3DS has 2 cameras: outer (front) and inner (facing you)
- Camera resolution: 640x480 max
- Network: 3DS WiFi can handle MJPEG streams at lower quality
- Consider using YUV2 format for better performance