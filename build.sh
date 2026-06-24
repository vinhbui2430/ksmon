#!/bin/bash
# build.sh - Script build tự động toàn project rpi4_ksmon
# Chạy trực tiếp trên Raspberry Pi 4 (native compile)
#
# Cách dùng:
#   chmod +x build.sh
#   ./build.sh
#
# Cross-compile (từ máy khác):
#   ./build.sh --cross
#   Yêu cầu: aarch64-linux-gnu-gcc đã cài, RPi4 kernel source

set -e  # Dừng ngay nếu có lỗi

# ===================== CẤU HÌNH =====================
KDIR="/lib/modules/$(uname -r)/build"
ARCH="arm64"
CROSS_COMPILE=""  # Để trống nếu compile native trên RPi4

# Cho cross-compile:
# KDIR="/home/user/rpi-kernel"
# ARCH="arm64"
# CROSS_COMPILE="aarch64-linux-gnu-"

COLOR_GREEN="\033[0;32m"
COLOR_RED="\033[0;31m"
COLOR_YELLOW="\033[0;33m"
COLOR_RESET="\033[0m"

log_info()  { echo -e "${COLOR_GREEN}[INFO]${COLOR_RESET} $1"; }
log_warn()  { echo -e "${COLOR_YELLOW}[WARN]${COLOR_RESET} $1"; }
log_error() { echo -e "${COLOR_RED}[ERROR]${COLOR_RESET} $1"; }

# ===================== KIỂM TRA MÔI TRƯỜNG =====================
log_info "Checking build environment..."

# Kiểm tra kernel headers
if [ ! -d "$KDIR" ]; then
    log_error "Kernel headers not found at: $KDIR"
    log_error "Install with: sudo apt install raspberrypi-kernel-headers"
    exit 1
fi

log_info "Kernel headers: $KDIR"
log_info "Kernel version: $(uname -r)"

# ===================== BUILD SSD1306 MODULE =====================
log_info "Building rpi4_ssd1306.ko..."
cd ssd1306

if [ -n "$CROSS_COMPILE" ]; then
    make KDIR="$KDIR" ARCH="$ARCH" CROSS_COMPILE="$CROSS_COMPILE"
else
    make KDIR="$KDIR"
fi

if [ ! -f "rpi4_ssd1306.ko" ]; then
    log_error "Build failed: rpi4_ssd1306.ko not found"
    exit 1
fi

log_info "rpi4_ssd1306.ko built successfully"
cd ..

# ===================== BUILD KSMON MODULE =====================
log_info "Building rpi4_ksmon.ko..."
cd ksmon

if [ -n "$CROSS_COMPILE" ]; then
    make KDIR="$KDIR" ARCH="$ARCH" CROSS_COMPILE="$CROSS_COMPILE"
else
    make KDIR="$KDIR"
fi

if [ ! -f "rpi4_ksmon.ko" ]; then
    log_error "Build failed: rpi4_ksmon.ko not found"
    exit 1
fi

log_info "rpi4_ksmon.ko built successfully"
cd ..

# ===================== BUILD DEVICE TREE OVERLAY =====================
log_info "Building Device Tree overlay..."
cd dts

if command -v dtc &> /dev/null; then
    dtc -@ -I dts -O dtb -o rpi4-ksmon.dtbo rpi4-ksmon-overlay.dts 2>/dev/null
    log_info "rpi4-ksmon.dtbo built successfully"
else
    log_warn "dtc not found, skipping DTS build"
    log_warn "Install with: sudo apt install device-tree-compiler"
fi
cd ..

# ===================== KẾT QUẢ =====================
echo ""
log_info "Build complete! Output files:"
echo "  ssd1306/rpi4_ssd1306.ko"
echo "  ksmon/rpi4_ksmon.ko"
echo "  dts/rpi4-ksmon.dtbo (if dtc was available)"
echo ""
log_info "To load modules: ./load.sh"
log_info "To check logs:   sudo dmesg | tail -50"
