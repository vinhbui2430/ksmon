#!/bin/bash
# test/test_oled.sh - Test OLED SSD1306 driver
#
# MỤC ĐÍCH:
# - Xác nhận OLED driver probe thành công
# - Xác nhận hiển thị thay đổi theo thời gian
# - Test I2C communication

echo "=== TEST: OLED SSD1306 I2C Driver ==="
echo ""

# Kiểm tra I2C bus
echo "--- Kiểm tra I2C bus ---"
if command -v i2cdetect &> /dev/null; then
    echo "i2cdetect trên I2C bus 1 (GPIO 2/3):"
    i2cdetect -y 1
    echo ""
    echo "Phải thấy thiết bị tại địa chỉ 0x3c"
else
    echo "i2cdetect không có. Cài: sudo apt install i2c-tools"
fi

echo ""
echo "--- Kiểm tra driver probe ---"
if ls /sys/bus/i2c/devices/ | grep -q "1-003c"; then
    echo "OK: SSD1306 device tìm thấy tại /sys/bus/i2c/devices/1-003c"
    ls -la /sys/bus/i2c/devices/1-003c/
else
    echo "WARN: Không thấy SSD1306 device - có thể DTS chưa load"
    echo "Thử: sudo dtoverlay rpi4-ksmon.dtbo"
fi

echo ""
echo "--- Kiểm tra module load ---"
lsmod | grep rpi4_ssd1306 && echo "OK: rpi4_ssd1306.ko loaded" || echo "FAIL: module not loaded"

echo ""
echo "--- Kernel log cho SSD1306 ---"
dmesg | grep -i ssd1306 | tail -20

echo ""
echo "--- Kiểm tra /proc/ksmon (nếu ksmon module đã load) ---"
if lsmod | grep -q "rpi4_ksmon"; then
    cat /proc/ksmon | head -10
else
    echo "rpi4_ksmon chưa load"
fi

echo ""
echo "--- Quan sát OLED ---"
echo "Kiểm tra thủ công:"
echo "  1. Màn hình phải hiện 'KSMON L:...' (Data Latency) ở dòng đầu"
echo "  2. CPU0-CPU3 phải thay đổi theo tải"
echo "  3. Màn hình cập nhật mỗi 1 giây"
echo ""
echo "=== TEST OLED: DONE ==="
