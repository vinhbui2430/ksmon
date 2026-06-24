# SO SÁNH VỚI REPO OLED_STATS BAN ĐẦU

## github.com/mklements/OLED_Stats vs rpi4_ksmon

---

## 1. BẢNG SO SÁNH TỔNG QUAN

| Tiêu chí | OLED_Stats (Python) | rpi4_ksmon (Kernel Module) |
|----------|--------------------|-----------------------------|
| **Ngôn ngữ** | Python 3 | C (kernel module) |
| **Không gian thực thi** | User space | Kernel space |
| **Cách lấy CPU %** | Đọc /proc/stat, parse string | kcpustat_cpu() trực tiếp |
| **Cách lấy RAM** | Đọc /proc/meminfo, parse | si_meminfo() kernel API |
| **Cách lấy nhiệt độ** | Đọc /sys/class/thermal | thermal_zone_get_temp() |
| **Cách lấy thông tin ổ đĩa** | shutil.disk_usage() | N/A (focus RAM/CPU) |
| **Driver OLED** | Thư viện lldoled/Adafruit | I2C kernel client driver tự viết |
| **Truy cập I2C** | /dev/i2c-X (user space) | i2c_master_send() kernel API |
| **Theo dõi scheduler** | Không thể | sched_switch tracepoint |
| **Per-thread runtime** | Không thể | task_table với spinlock |
| **GPIO LED** | Dùng RPi.GPIO library | gpiod_* kernel descriptor API |
| **Context switch** | Đọc /proc/stat (tổng) | Per-CPU, per-task kernel counter |
| **IRQ stats** | Không có | kstat_irqs_cpu() per CPU |
| **Tần suất cập nhật** | ~1-2 giây (Python overhead) | Chính xác 1 giây (HZ jiffies) |
| **Overhead** | Cao (Python GIL, subprocess) | Thấp (trực tiếp kernel) |
| **Độ phức tạp** | Thấp | Cao (cần hiểu kernel internals) |
| **Nguy hiểm** | Không crash hệ thống | Có thể crash kernel nếu sai |

---

## 2. PHÂN TÍCH CHI TIẾT TỪNG ĐIỂM

### 2.1 Đọc CPU Usage

**OLED_Stats (Python):**
```python
import psutil
cpu_percent = psutil.cpu_percent(interval=1, percpu=True)
# psutil đọc /proc/stat, parse, tính delta
# Đi qua: Python -> glibc -> syscall -> VFS -> /proc/stat -> string
```

**rpi4_ksmon (Kernel):**
```c
// Trực tiếp từ cấu trúc kernel
struct kernel_cpustat *kcs = &kcpustat_cpu(cpu_id);
u64 user = kcs->cpustat[CPUTIME_USER];
// Không qua VFS, không parse string, không syscall overhead
```

**Điểm khác biệt quan trọng:**
- Python psutil đọc /proc/stat, mỗi lần đọc tạo chuỗi ký tự, rồi parse
- Kernel module đọc trực tiếp u64 counter trong bộ nhớ kernel
- Không có string parsing, không có syscall boundary crossing

### 2.2 Theo dõi Scheduler

**OLED_Stats:** Hoàn toàn không có tính năng này. Python user-space không thể:
- Đăng ký tracepoint kernel
- Nhận notification mỗi context switch
- Theo dõi runtime của từng thread ở mức nanosecond

**rpi4_ksmon:**
```c
register_trace_sched_switch(handler, NULL);
// handler() được gọi MỖI context switch trên MỌI CPU
// Tích lũy runtime từng task với độ chính xác nanosecond
```

Đây là tính năng **không thể thực hiện từ user space**.

### 2.3 OLED Driver

**OLED_Stats:**
```python
from luma.oled import device, serial
from luma.core.interface.serial import i2c
serial = i2c(port=1, address=0x3C)
device = ssd1306(serial, width=128, height=64)
# Dùng thư viện user-space, giao tiếp qua /dev/i2c-1
```

**rpi4_ksmon:**
```c
// Tự viết I2C client driver theo mô hình kernel chuẩn
// probe/remove, i2c_driver struct, EXPORT_SYMBOL_GPL
// Quản lý framebuffer 1-bit, draw_pixel/char/string/flush
```

Giá trị học thuật: hiểu cách kernel driver hoạt động từ probe đến I2C transfer.

### 2.4 GPIO LED

**OLED_Stats:** Không có tính năng cảnh báo LED.

**rpi4_ksmon:**
```c
// Descriptor API (hiện đại, khuyến nghị):
led = devm_gpiod_get(dev, "warning", GPIOD_OUT_LOW);
gpiod_set_value(led, 1);
// Tự động xử lý active-low/active-high
// Lifetime management qua devm_
```

---

## 3. SƠ ĐỒ SO SÁNH LUỒNG DỮ LIỆU

**OLED_Stats:**
```
Hardware Sensors
      |
      v (sysfs/procfs)
/proc/stat
/proc/meminfo
/sys/class/thermal
      |
      v (file I/O + string parse)
Python psutil / subprocess
      |
      v (Python processing)
luma.oled library
      |
      v (/dev/i2c-1 write)
SSD1306 OLED
```

**rpi4_ksmon:**
```
Hardware / Kernel Events
      |
      v (direct struct access)
kernel_cpustat, si_meminfo()
sched_switch tracepoint
kstat_irqs_cpu()
thermal_zone_get_temp()
      |
      v (delayed_work - 1 giây)
ksmon_display_workfn()
      |
      v (kernel I2C API)
i2c_master_send()
      |
      v (hardware I2C controller)
SSD1306 OLED
```

---

## 4. TIÊU CHÍ ĐÁNH GIÁ "ĐỦ SÂU VỀ HĐH"

| Tiêu chí | OLED_Stats | rpi4_ksmon |
|----------|-----------|-----------|
| Kernel module | ❌ | ✅ |
| I2C kernel driver | ❌ | ✅ |
| GPIO kernel API | ❌ | ✅ |
| Scheduler tracepoint | ❌ | ✅ |
| Per-CPU data structures | ❌ | ✅ |
| Spinlock trong atomic context | ❌ | ✅ |
| Mutex cho I2C | ❌ | ✅ |
| delayed_work / workqueue | ❌ | ✅ |
| task_struct trực tiếp | ❌ | ✅ |
| EXPORT_SYMBOL_GPL | ❌ | ✅ |
| Device Tree overlay | ❌ | ✅ |
| Module init/exit đúng chuẩn | ❌ | ✅ |

**Kết luận:** rpi4_ksmon đạt 12/12 tiêu chí kernel-space, OLED_Stats đạt 0/12.
