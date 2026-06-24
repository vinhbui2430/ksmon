#!/bin/bash
# unload.sh - Unload modules theo thứ tự NGƯỢC
#
# THỨ TỰ UNLOAD:
#   1. rpi4_ksmon.ko trước (phụ thuộc vào ssd1306)
#   2. rpi4_ssd1306.ko sau
#
# Nếu unload ngược -> lỗi "Module is in use"
#
# QUAN TRỌNG: ksmon_exit() gọi cancel_delayed_work_sync()
# và tracepoint_synchronize_unregister() trước khi rmmod trả về.
# Điều này đảm bảo tất cả kernel work đã hoàn thành trước khi
# code module bị xóa khỏi bộ nhớ.

set -e

COLOR_GREEN="\033[0;32m"
COLOR_YELLOW="\033[0;33m"
COLOR_RESET="\033[0m"

log_info() { echo -e "${COLOR_GREEN}[INFO]${COLOR_RESET} $1"; }
log_warn() { echo -e "${COLOR_YELLOW}[WARN]${COLOR_RESET} $1"; }

if [ "$EUID" -ne 0 ]; then
    echo "Cần quyền root. Chạy: sudo ./unload.sh"
    exit 1
fi

# Unload ksmon trước
if lsmod | grep -q "rpi4_ksmon"; then
    log_info "Unloading rpi4_ksmon.ko..."
    rmmod rpi4_ksmon
    log_info "rpi4_ksmon.ko unloaded"
else
    log_warn "rpi4_ksmon.ko was not loaded"
fi

sleep 1

# Unload ssd1306 sau
if lsmod | grep -q "rpi4_ssd1306"; then
    log_info "Unloading rpi4_ssd1306.ko..."
    rmmod rpi4_ssd1306
    log_info "rpi4_ssd1306.ko unloaded"
else
    log_warn "rpi4_ssd1306.ko was not loaded"
fi

echo ""
log_info "All modules unloaded"
log_info "Kernel log:"
dmesg | tail -20
