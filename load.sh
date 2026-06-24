#!/bin/bash
# load.sh - Load các module theo đúng thứ tự
#
# THỨ TỰ LOAD QUAN TRỌNG:
#   1. rpi4_ssd1306.ko trước (export các symbol)
#   2. rpi4_ksmon.ko sau (import các symbol)
#
# Nếu load ngược -> lỗi "Unknown symbol in module"

set -e

COLOR_GREEN="\033[0;32m"
COLOR_RED="\033[0;31m"
COLOR_RESET="\033[0m"

log_info()  { echo -e "${COLOR_GREEN}[INFO]${COLOR_RESET} $1"; }
log_error() { echo -e "${COLOR_RED}[ERROR]${COLOR_RESET} $1"; }

# Kiểm tra quyền root
if [ "$EUID" -ne 0 ]; then
    log_error "Cần quyền root. Chạy: sudo ./load.sh"
    exit 1
fi

# Kiểm tra file .ko tồn tại
if [ ! -f "ssd1306/rpi4_ssd1306.ko" ]; then
    log_error "rpi4_ssd1306.ko not found. Run ./build.sh first"
    exit 1
fi

if [ ! -f "ksmon/rpi4_ksmon.ko" ]; then
    log_error "rpi4_ksmon.ko not found. Run ./build.sh first"
    exit 1
fi

# Unload cũ nếu đang load (tránh conflict)
log_info "Unloading old modules if present..."
rmmod rpi4_ksmon   2>/dev/null || true
rmmod rpi4_ssd1306 2>/dev/null || true
sleep 1

# Bước 1: Load SSD1306 driver
log_info "Loading rpi4_ssd1306.ko (I2C OLED driver)..."
insmod ssd1306/rpi4_ssd1306.ko

# Đợi driver probe
sleep 2

# Kiểm tra load thành công
if lsmod | grep -q "rpi4_ssd1306"; then
    log_info "rpi4_ssd1306.ko loaded OK"
else
    log_error "rpi4_ssd1306.ko load failed!"
    dmesg | tail -20
    exit 1
fi

# Kiểm tra thiết bị SSD1306 đã probe
log_info "Checking SSD1306 device..."
if ls /sys/bus/i2c/devices/*/driver 2>/dev/null | grep -q ssd1306; then
    log_info "SSD1306 device probed successfully"
else
    log_info "Note: SSD1306 device probe status unknown (may need DTS overlay)"
fi

# Bước 2: Load ksmon module
log_info "Loading rpi4_ksmon.ko (kernel resource monitor)..."
insmod ksmon/rpi4_ksmon.ko

sleep 1

if lsmod | grep -q "rpi4_ksmon"; then
    log_info "rpi4_ksmon.ko loaded OK"
else
    log_error "rpi4_ksmon.ko load failed!"
    dmesg | tail -20
    exit 1
fi

# Thống kê
echo ""
log_info "===== Modules loaded ====="
lsmod | grep rpi4
echo ""
log_info "===== Kernel log (last 30 lines) ====="
dmesg | tail -30
echo ""
log_info "===== Monitor output ====="
log_info "Watch OLED display for live stats"
log_info "Or: cat /proc/ksmon"
log_info "Or: watch -n 1 cat /proc/ksmon"
