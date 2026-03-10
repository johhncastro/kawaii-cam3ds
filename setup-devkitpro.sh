#!/bin/bash
# setup-devkitpro.sh - Install devkitPro for 3DS homebrew development

set -e

echo "🎀 Setting up devkitPro for Kawaii Cam..."
echo ""

# Check if Homebrew is installed
if ! command -v brew &> /dev/null; then
    echo "❌ Homebrew not found! Please install it first:"
    echo "   /bin/bash -c \"\$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)\""
    exit 1
fi

echo "✅ Homebrew found"

# Install devkitPro pacman if not already installed
if ! command -v dkp-pacman &> /dev/null; then
    echo "📦 Installing devkitPro pacman..."
    brew install devkitpro-pacman
else
    echo "✅ devkitPro pacman already installed"
fi

# Set up environment variables
echo ""
echo "🔧 Setting up environment variables..."

DEVKITPRO_LINE='export DEVKITPRO=/opt/devkitpro'
DEVKITARM_LINE='export DEVKITARM=/opt/devkitpro/devkitARM'
PATH_LINE='export PATH=$DEVKITPRO/tools/bin:$PATH'

# Add to .zshrc if not already present
if ! grep -q "$DEVKITPRO_LINE" ~/.zshrc; then
    echo "$DEVKITPRO_LINE" >> ~/.zshrc
    echo "Added DEVKITPRO to .zshrc"
fi

if ! grep -q "$DEVKITARM_LINE" ~/.zshrc; then
    echo "$DEVKITARM_LINE" >> ~/.zshrc
    echo "Added DEVKITARM to .zshrc"
fi

if ! grep -q "devkitpro/tools/bin" ~/.zshrc; then
    echo "$PATH_LINE" >> ~/.zshrc
    echo "Added devkitPro tools to PATH in .zshrc"
fi

# Source the variables for current session
export DEVKITPRO=/opt/devkitpro
export DEVKITARM=/opt/devkitpro/devkitARM
export PATH=$DEVKITPRO/tools/bin:$PATH

echo ""
echo "📦 Installing 3DS development libraries..."
echo "(This may take a while...)"
echo ""

# Install 3DS toolchain and libraries
sudo dkp-pacman -Syu --noconfirm
sudo dkp-pacman -S --noconfirm 3ds-dev

echo ""
echo "✅ Installation complete!"
echo ""
echo "🎀 devkitPro is now ready for 3DS homebrew development!"
echo ""
echo "Next steps:"
echo "   1. Run: source ~/.zshrc"
echo "   2. cd /Users/miku/.openclaw/workspace/KawaiiCam"
echo "   3. Run: make"
echo ""
echo "To test without a 3DS, install Citra emulator:"
echo "   brew install --cask citra-nightly"
echo ""

exit 0