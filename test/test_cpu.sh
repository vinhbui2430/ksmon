#!/bin/bash
# test/test_cpu.sh - Test CPU usage với stress-ng
#
# MỤC ĐÍCH:
# - Tạo tải CPU có kiểm soát trên từng lõi
# - Quan sát OLED thay đổi CPU% theo thời gian thực
# - Xác nhận LED bật khi CPU > 80%
# - So sánh số liệu OLED với cat /proc/ksmon và top

echo "=== TEST: CPU Usage với stress-ng ==="
echo ""

# Kiểm tra stress-ng
if ! command -v stress-ng &> /dev/null; then
    echo "Cài stress-ng: sudo apt install stress-ng"
    exit 1
fi

# Kiểm tra module đã load
if ! lsmod | grep -q "rpi4_ksmon"; then
    echo "rpi4_ksmon chưa load. Chạy: sudo ./load.sh"
    exit 1
fi

echo "--- Baseline (không có tải) ---"
echo "OLED và /proc/ksmon phải hiện CPU0-3 ~0-5%"
cat /proc/ksmon | head -6
sleep 3

echo ""
echo "--- Kiểm tra Data Collection Latency ---"
echo "Phải thấy dòng 'Data Collection Latency: ... ns'"
cat /proc/ksmon | grep "Data Collection Latency"

echo ""
echo "--- Test 1: Stress 1 lõi CPU (CPU0 phải ~100%) ---"
echo "Xem OLED: C0 ~100%, C1 C2 C3 ~0%"
# Gán stress vào CPU0 bằng taskset -c 0
taskset -c 0 stress-ng --cpu 1 --cpu-load 100 --timeout 10s &
STRESS_PID=$!
sleep 3
echo "=== /proc/ksmon khi stress CPU0 ==="
cat /proc/ksmon
wait $STRESS_PID
echo "Stress CPU0 xong"

sleep 2

echo ""
echo "--- Test 2: Stress tất cả 4 lõi (CPU0-3 phải ~100%) ---"
echo "Xem OLED: Tất cả CPU ~100%, LED phải BẬT"
stress-ng --cpu 4 --cpu-load 100 --timeout 15s &
STRESS_PID=$!
sleep 5
echo "=== /proc/ksmon khi stress 4 CPU ==="
cat /proc/ksmon
echo ""
echo "LED GPIO state:"
# Đọc trạng thái GPIO (nếu sysfs GPIO available)
cat /sys/class/gpio/gpio23/value 2>/dev/null || echo "GPIO sysfs không available"
wait $STRESS_PID
echo "Stress 4 CPU xong"

sleep 2

echo ""
echo "--- Test 3: So sánh với mpstat ---"
echo "Kết quả OLED và /proc/ksmon phải gần với mpstat:"
if command -v mpstat &> /dev/null; then
    mpstat -P ALL 1 3
else
    echo "mpstat không có. Cài: sudo apt install sysstat"
fi

echo ""
echo "=== TEST CPU: DONE ==="
