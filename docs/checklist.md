# CHECKLIST NGHIỆM THU VÀ ĐÁNH GIÁ ĐỀ TÀI
## "Khủng" cho bài tập lớn môn Hệ điều hành

---

## TIÊU CHÍ NGHIỆM THU KỸ THUẬT

### A. OLED SSD1306 Driver (rpi4_ssd1306.ko)

- [ ] `insmod rpi4_ssd1306.ko` không có error trong dmesg
- [ ] `lsmod | grep rpi4_ssd1306` hiện module đã load
- [ ] `i2cdetect -y 1` thấy thiết bị tại 0x3c
- [ ] `/sys/bus/i2c/devices/1-003c/` tồn tại sau probe
- [ ] Màn hình hiện thông báo "RPI4 KSMON" khi probe thành công
- [ ] `rmmod rpi4_ssd1306` không crash (sau khi rmmod ksmon)
- [ ] Màn hình tắt sạch khi rmmod (ssd1306_remove gọi DISPLAY_OFF)
- [ ] Kernel log hiện "SSD1306 hardware init OK" và "SSD1306 probe OK"

### B. CPU Monitoring (rpi4_ksmon.ko)

- [ ] `cat /proc/ksmon` hiện CPU0-CPU3 với usage % (0-100)
- [ ] CPU usage thay đổi khi chạy `stress-ng --cpu 1`
- [ ] CPU usage gần với `mpstat -P ALL 1 1` (sai số < 5%)
- [ ] Khi stress 1 CPU: chỉ CPU đó tăng, các CPU khác không đổi
- [ ] Khi stress 4 CPU: tất cả CPU0-3 đều ~100%
- [ ] CPU usage trên OLED thay đổi mỗi 1 giây

### C. Context Switch và IRQ

- [ ] `cat /proc/ksmon` hiện ctx_switches > 0 cho mỗi CPU
- [ ] ctx_switches tăng khi hệ thống có nhiều task context switching
- [ ] irq_count > 0 và tăng theo thời gian
- [ ] So sánh với `cat /proc/interrupts` gần đúng
- [ ] ctx_switches tăng nhanh hơn khi chạy nhiều process

### D. Memory Monitoring

- [ ] mem_total_mb hiện đúng tổng RAM (RPi4 thường 4096 MB)
- [ ] mem_free_mb giảm khi cấp phát bộ nhớ
- [ ] `cat /proc/ksmon` vs `free -m`: sai số < 10%

### E. Scheduler Tracepoint và Thread Tracking

- [ ] `cat /proc/ksmon` phần "All Tracked Tasks" hiện > 5 task
- [ ] Khi chạy `stress-ng`, "stress" xuất hiện trong task list
- [ ] Top thread = stress khi stress đang chạy
- [ ] top_task.runtime tăng theo thời gian
- [ ] last_cpu đúng: khi dùng `taskset -c 0 stress-ng`, last_cpu = 0
- [ ] switch_count tăng theo thời gian

### F. GPIO LED Cảnh báo

- [ ] LED tắt khi CPU < 80% và nhiệt độ < 70°C
- [ ] LED bật khi chạy `stress-ng --cpu 4 --cpu-load 90`
- [ ] LED tắt lại sau khi dừng stress
- [ ] Không có lỗi GPIO trong dmesg
- [ ] OLED dòng 7 hiện "LED ON" khi LED bật

### G. Stability (Ổn định)

- [ ] Module chạy ổn định 10 phút không crash
- [ ] `sudo rmmod rpi4_ksmon` thành công sau khi module đang chạy
- [ ] `sudo rmmod rpi4_ssd1306` thành công sau khi ksmon đã unload
- [ ] Không có kernel warning trong dmesg sau load/unload
- [ ] Load/unload 5 lần liên tiếp không gây vấn đề
- [ ] `sudo dmesg | grep -i "BUG\|WARN\|ERROR\|Oops"` = trống

---

## CHECKLIST "ĐỦ KHỦNG" CHO GIẢNG VIÊN

### Level 1 - Cơ bản (phải có)
- [ ] Có ít nhất 2 kernel module (.ko)
- [ ] Module compile được với kernel headers RPi4
- [ ] Module load/unload không crash
- [ ] Có /proc entry cho debug
- [ ] Có Makefile

### Level 2 - Trung bình (nên có)
- [ ] OLED hiển thị được text
- [ ] CPU usage đọc từ kernel_cpustat (không qua /proc)
- [ ] Memory info từ si_meminfo()
- [ ] GPIO LED hoạt động
- [ ] Device Tree overlay

### Level 3 - Tốt (quan trọng với giảng viên HĐH)
- [ ] sched_switch tracepoint đăng ký thành công
- [ ] Per-task runtime tracking với spinlock
- [ ] delayed_work cho display update
- [ ] Phân biệt rõ spinlock vs mutex và giải thích được lý do
- [ ] EXPORT_SYMBOL_GPL giữa 2 module
- [ ] cancel_delayed_work_sync() trong exit

### Level 4 - Xuất sắc (gây ấn tượng)
- [ ] Giải thích được tại sao KHÔNG gọi I2C trong tracepoint handler
- [ ] Giải thích được tracepoint_synchronize_unregister()
- [ ] Giải thích per-CPU data và false sharing
- [ ] Phân tích scheduler CFS và vruntime
- [ ] So sánh per-thread runtime với /proc/PID/stat
- [ ] Giải thích devm_ prefix và resource management

---

## CÂU HỎI CÓ THỂ GIẢNG VIÊN HỎI

### Câu hỏi về I2C Driver:
**Q:** Tại sao probe() được gọi tự động?
**A:** Kernel I2C subsystem dùng of_device_id để match "compatible" trong DTS với
driver. Khi match -> gọi probe(). Đây là driver model tách biệt driver và device.

**Q:** Sự khác biệt giữa i2c_master_send và i2c_transfer?
**A:** i2c_master_send là wrapper đơn giản, i2c_transfer linh hoạt hơn (có thể
kết hợp read/write trong 1 transaction, dùng struct i2c_msg).

### Câu hỏi về Scheduler:
**Q:** Tại sao không gọi mutex_lock trong tracepoint handler?
**A:** Tracepoint handler chạy trong atomic context (preemption disabled).
mutex_lock có thể sleep nếu mutex đang bị giữ -> kernel panic:
"BUG: scheduling while atomic".

**Q:** Tracepoint khác kprobe ở điểm nào?
**A:** Tracepoint được compile vào kernel source (static), ổn định hơn.
Kprobe động, có thể gắn vào bất kỳ địa chỉ nào nhưng không stable qua versions.

### Câu hỏi về Locking:
**Q:** spin_lock vs spin_lock_irqsave khác nhau thế nào?
**A:** spin_lock_irqsave disable IRQ trên CPU hiện tại trước khi lock,
tránh deadlock khi IRQ handler cũng cần lock đó. PHẢI dùng khi lock
có thể được lấy từ cả process context lẫn interrupt context.

### Câu hỏi về Workqueue:
**Q:** Tại sao dùng delayed_work thay vì kthread?
**A:** delayed_work đơn giản hơn (kernel manage thread pool), schedule_delayed_work
cho phép delay chính xác. kthread cần quản lý thủ công (kthread_create, stop, wake).
Cho use case 1s update, delayed_work đủ và đơn giản hơn.

**Q:** cancel_delayed_work_sync() vs cancel_delayed_work() khác nhau?
**A:** _sync chờ work đang chạy hoàn thành rồi mới return.
Không có _sync -> có thể return khi work vẫn đang execute -> use-after-free crash.

---

## BẢNG CHẤM ĐIỂM TỰ ĐÁNH GIÁ

| Hạng mục | Điểm tối đa | Tự chấm | Ghi chú |
|----------|------------|---------|---------|
| 2 kernel module build được | 10 | | |
| OLED hiển thị thông tin | 15 | | |
| CPU usage per-core | 10 | | |
| Memory info từ kernel | 5 | | |
| IRQ/softIRQ stats | 5 | | |
| Context switch per CPU | 10 | | |
| Scheduler tracepoint | 15 | | |
| Per-thread runtime tracking | 15 | | |
| GPIO LED cảnh báo | 5 | | |
| Device Tree overlay | 5 | | |
| Báo cáo giải thích HĐH | 10 | | |
| Stability (không crash) | 10 | | |
| **TỔNG** | **115** | | |

> Lưu ý: 115 điểm vì một số hạng mục overlap,
> điểm thực tế được normalize theo thang của giảng viên.
