#!/bin/bash
# test/test_sched.sh - Test scheduler tracepoint và thread tracking
#
# MỤC ĐÍCH:
# - Xác nhận tracepoint sched_switch hoạt động
# - Thấy top thread trên OLED thay đổi khi stress
# - Verify runtime tracking chính xác

echo "=== TEST: Scheduler Tracepoint và Thread Runtime ==="
echo ""

if ! lsmod | grep -q "rpi4_ksmon"; then
    echo "Module chưa load"
    exit 1
fi

echo "--- Baseline: Xem task table hiện tại ---"
cat /proc/ksmon | grep -A 50 "All Tracked Tasks"
sleep 2

echo ""
echo "--- Test 1: Tạo nhiều thread với stress-ng --thread ---"
echo "Kỳ vọng: task_table tăng lên, top thread = stress"
stress-ng --thread 4 --cpu 2 --timeout 20s &
STRESS_PID=$!

sleep 5
echo ""
echo "=== Task Table sau 5 giây stress ==="
cat /proc/ksmon
echo ""

sleep 5
echo "=== Task Table sau 10 giây stress ==="
cat /proc/ksmon | grep -A 20 "All Tracked"
echo ""

wait $STRESS_PID
echo "Stress xong"

echo ""
echo "--- Test 2: Taskset + stress để force lên CPU cụ thể ---"
echo "Kỳ vọng: last_cpu của top task = 0"
taskset -c 0 stress-ng --cpu 1 --timeout 10s &
STRESS_PID=$!
sleep 5
echo "=== Top task (phải thấy C0) ==="
cat /proc/ksmon | grep -A 5 "Top Thread"
wait $STRESS_PID

echo ""
echo "--- Test 3: Context switch per CPU ---"
echo "Số context switch phải tăng liên tục"
echo "Trước:"
cat /proc/ksmon | grep "CPU"
sleep 5
echo "Sau 5 giây:"
cat /proc/ksmon | grep "CPU"

echo ""
echo "--- Cross-check với /proc/schedstat ---"
echo "schedstat context switches (cột 9 trong /proc/schedstat):"
cat /proc/schedstat | head -10

echo ""
echo "=== TEST SCHEDULER: DONE ==="
