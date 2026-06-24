# BÁO CÁO ĐỀ TÀI: HỆ THỐNG GIÁM SÁT TÀI NGUYÊN KERNEL-SPACE
## Trên Raspberry Pi 4 Model B với SSD1306 OLED và GPIO LED

---

## 1. TÓM TẮT MỤC TIÊU ĐỀ TÀI

### 1.1 Mục tiêu tổng quát

Đề tài thiết kế và cài đặt một hệ thống giám sát tài nguyên **chạy hoàn toàn trong kernel-space**
trên nền tảng Raspberry Pi 4 Model B (CPU ARM Cortex-A72, kiến trúc ARMv8-A 64-bit).
Hệ thống bao gồm hai Linux kernel module phối hợp với nhau để:

- Thu thập số liệu CPU, bộ nhớ, ngắt và lịch trình trực tiếp từ các cấu trúc dữ liệu kernel
  mà không thông qua tầng user-space hay công cụ bên ngoài.
- Hiển thị thời gian thực lên màn hình OLED SSD1306 128x64 pixel qua giao thức I2C,
  sử dụng một kernel I2C client driver tối giản tự viết.
- Điều khiển LED cảnh báo qua GPIO khi tải CPU hoặc nhiệt độ vượt ngưỡng,
  sử dụng GPIO descriptor API hiện đại của kernel Linux.
- Phân tích hành vi scheduler đa lõi thông qua tracepoint `sched_switch`,
  theo dõi runtime từng thread/task Linux theo từng chu kỳ 1 giây.

### 1.2 Ý nghĩa khoa học và kỹ thuật

| Khía cạnh | Ý nghĩa |
|-----------|---------|
| Kernel driver I2C | Hiểu cách kernel giao tiếp với thiết bị ngoại vi qua I2C subsystem |
| Scheduler tracepoint | Hiểu cách kernel theo dõi và phân tích hành vi lịch trình đa lõi |
| Per-CPU statistics | Hiểu kiến trúc NUMA/per-CPU data trong SMP Linux |
| GPIO descriptor API | Nắm được chuẩn hiện đại quản lý GPIO trong kernel |
| Workqueue/delayed_work | Hiểu cơ chế xử lý tác vụ bất đồng bộ trong kernel |
| Kernel synchronization | Nắm vững spinlock, mutex, atomic trong môi trường đa lõi |

### 1.3 Phạm vi thực hiện

- **Phần cứng**: Raspberry Pi 4 Model B, OLED SSD1306 I2C 128x64, LED đơn trên GPIO
- **Hệ điều hành**: Raspberry Pi OS 64-bit (Linux kernel 6.x)
- **Ngôn ngữ**: C (kernel module), DTS (Device Tree overlay), Bash (build/test script)
- **Không bao gồm**: GUI, user-space daemon, database lưu trữ lịch sử

---

## 2. SƠ ĐỒ KHỐI HỆ THỐNG (ASCII)

```
+==============================================================================+
|                     HE THONG GIAM SAT KERNEL-SPACE                         |
|                     Raspberry Pi 4 Model B - ARMv8-A                       |
+==============================================================================+
|                                                                              |
|  +---------------------------+       +------------------------------------+  |
|  |   rpi4_ksmon.ko           |       |   rpi4_ssd1306.ko                 |  |
|  |   (Kernel Resource Mon)   |       |   (I2C OLED Driver)               |  |
|  |                           |       |                                    |  |
|  | +-----------------------+ |       | +--------------------------------+ |  |
|  | | sched_switch tracepoint| |       | | I2C Client Driver              | |  |
|  | | - per-task runtime    | |       | | - i2c_driver probe/remove      | |  |
|  | | - context switches    | |       | | - SSD1306 init sequence        | |  |
|  | +-----------------------+ |       | +--------------------------------+ |  |
|  |            |              |       |             |                      |  |
|  | +-----------------------+ |       | +--------------------------------+ |  |
|  | | Per-CPU statistics    | |  EXP  | | Framebuffer 1-bit 128x64       | |  |
|  | | - cpu_usage[]         | |------>| | - 1024 bytes RAM buffer        | |  |
|  | | - ctx_switch[]        | | SYMB  | | - draw_pixel/char/string       | |  |
|  | | - irq_count[]         | |  OL   | | - flush via I2C write          | |  |
|  | | - softirq_count[]     | |       | +--------------------------------+ |  |
|  | +-----------------------+ |       |                                    |  |
|  |            |              |       +------------------------------------+  |
|  | +-----------------------+ |                      |                        |
|  | | Memory Monitor        | |                      v                        |
|  | | - totalram/freeram    | |            +-----------------+                |
|  | | - temperature         | |            |  OLED SSD1306   |                |
|  | +-----------------------+ |            |  128 x 64 px    |                |
|  |            |              |            |  I2C addr 0x3C  |                |
|  | +-----------------------+ |            +-----------------+                |
|  | | delayed_work (1 sec)  | |                                               |
|  | | - collect snapshot    | |       +------------------------------------+  |
|  | | - render OLED buffer  | |       |  GPIO LED Warning                  |  |
|  | | - update LED GPIO     | |       |  - gpiod_set_value()               |  |
|  | +-----------------------+ |------>|  - ON: CPU > 80% or TEMP > 70C    |  |
|  +---------------------------+       +------------------------------------+  |
|                                                                              |
+==============================================================================+
|                          KERNEL SUBSYSTEMS                                   |
|  +----------+  +----------+  +----------+  +----------+  +----------+       |
|  | Scheduler|  |I2C Core  |  |GPIO Core |  |IRQ Sub   |  |Memory    |       |
|  | sched.*  |  |i2c-bcm2  |  |pinctrl   |  |System    |  |Manager   |       |
|  +----------+  +----------+  +----------+  +----------+  +----------+       |
+==============================================================================+
|                          HARDWARE (Raspberry Pi 4)                           |
|  +----------+  +----------+  +----------+  +----------+                      |
|  | ARM A72  |  | I2C-1    |  | GPIO     |  | Thermal  |                      |
|  | 4 cores  |  | BCM2711  |  | BCM2711  |  | Sensor   |                      |
|  +----------+  +----------+  +----------+  +----------+                      |
+==============================================================================+
```

---

## 3. SƠ ĐỒ LUỒNG DỮ LIỆU (ASCII)

```
SCHEDULER / PER-CPU EVENTS                    DISPLAY / OUTPUT
=====================================================
                                               
  [Core 0] [Core 1] [Core 2] [Core 3]         
     |         |        |        |             
     v         v        v        v             
+--------------------------------------------+
|          sched_switch TRACEPOINT           |
|   fires on every context switch event      |
+--------------------------------------------+
              |
              | (ATOMIC: spinlock held)
              v
+--------------------------------------------+
|      ksmon_sched_handler()                 |
|  - record prev_task runtime delta          |
|  - increment ctx_switch[cpu]              |
|  - update task_table[tid].runtime         |
|  - update task_table[tid].last_cpu        |
|  NOTE: NO I2C, NO sleep, NO mutex here!   |
+--------------------------------------------+
              |
              | (per-CPU kernel vars updated)
              v
+--------------------------------------------+
|           Runtime Table (RAM)              |
|   task_table[MAX_TASKS]:                   |
|     .tid       -> thread ID               |
|     .comm      -> task name               |
|     .runtime   -> ns accumulated          |
|     .switches  -> ctx switch count        |
|     .last_cpu  -> last CPU ran on         |
+--------------------------------------------+
              |
              | (read every 1 second)
              v
+--------------------------------------------+
|       delayed_work: ksmon_display_workfn() |
|  Runs in kernel worker thread context      |
|  CAN use mutex, CAN sleep, CAN do I2C     |
|                                            |
|  1. collect_cpu_snapshot()                 |
|     - read kcpustat_cpu(i) for each core  |
|     - compute delta usage %               |
|  2. collect_memory_info()                 |
|     - si_meminfo(&si)                     |
|  3. collect_irq_stats()                   |
|     - kstat_irqs_cpu(irq, cpu)            |
|  4. collect_thermal()                     |
|     - read /sys/class/thermal (or kernel) |
|  5. select_top_tasks()                    |
|     - sort task_table by runtime          |
|  6. decide_led_state()                    |
|     - if cpu_avg > THRESH or temp > THRESH|
|       -> gpiod_set_value(led_gpio, 1)     |
|  7. render_oled_buffer()                  |
|     - ssd1306_clear()                     |
|     - ssd1306_draw_string() x N lines     |
|     - ssd1306_flush()      [I2C transfer] |
+--------------------------------------------+
         |                    |
         v                    v
+------------------+   +-----------------+
|  GPIO LED        |   | OLED SSD1306    |
|  gpiod_set_value |   | I2C write cmd   |
|  HIGH = warning  |   | framebuffer->   |
|  LOW  = normal   |   | 128x64 pixels   |
+------------------+   +-----------------+

TIME LINE:
  t=0: boot, insmod rpi4_ssd1306.ko, insmod rpi4_ksmon.ko
       -> sched_switch tracepoint registered
       -> delayed_work scheduled (1s)
  
  [continuous events]
  | sched_switch fires -> update task runtime (fast path)
  | IRQ fires -> kernel increments kstat counters
  | context switch -> ctx_switch[cpu]++
  
  t=1s: delayed_work wakes up
  | collect all snapshots
  | compute deltas from previous snapshot
  | render 8 lines on OLED
  | update LED
  | reschedule delayed_work for next 1s
  
  t=2s: repeat...
```

---

## 4. CẤU TRÚC THƯ MỤC PROJECT

```
rpi4_ksmon/
|
|-- Makefile                        # Top-level Makefile cho toàn project
|-- README.md                       # Hướng dẫn build và chạy
|-- build.sh                        # Script build tự động
|-- load.sh                         # Script load modules theo thứ tự
|-- unload.sh                       # Script unload modules (ngược thứ tự)
|-- test/
|   |-- test_oled.sh                # Test OLED init và display
|   |-- test_cpu.sh                 # Test CPU usage với stress-ng
|   |-- test_sched.sh               # Test scheduler tracepoint
|   |-- test_led.sh                 # Test GPIO LED
|   |-- test_irq.sh                 # Test IRQ/softIRQ counting
|   `-- run_all_tests.sh            # Chạy tất cả test
|
|-- dts/
|   |-- rpi4-ksmon-overlay.dts      # Device Tree overlay
|   `-- Makefile                    # Build .dtbo từ .dts
|
|-- ssd1306/                        # Module 1: I2C OLED driver
|   |-- rpi4_ssd1306.c              # Main driver file
|   |-- rpi4_ssd1306.h              # Header: struct + exported API
|   |-- font5x7.h                   # Font bitmap 5x7 tối giản
|   `-- Makefile                    # Makefile cho module này
|
|-- ksmon/                          # Module 2: Kernel resource monitor
|   |-- ksmon_main.c                # Module init/exit, delayed_work
|   |-- ksmon_cpu.c                 # Per-CPU usage, ctx_switch, IRQ
|   |-- ksmon_sched.c               # Scheduler tracepoint handler
|   |-- ksmon_led.c                 # GPIO LED control
|   |-- ksmon.h                     # Shared header
|   `-- Makefile                    # Makefile cho module này
|
`-- docs/
    |-- bao_cao_tong_quan.md        # File này
    |-- os_concepts.md              # Giải thích khái niệm HĐH
    |-- so_sanh_oled_stats.md       # So sánh với OLED_Stats
    `-- checklist.md                # Checklist nghiệm thu
```

---

## 5. SƠ ĐỒ MODULE DEPENDENCY

```
Load order:

  insmod rpi4_ssd1306.ko
          |
          v
  insmod rpi4_ksmon.ko

Runtime dependency (EXPORT_SYMBOL_GPL):

+------------------+    EXPORT_SYMBOL_GPL    +------------------+
|  rpi4_ssd1306.ko | ----------------------> | rpi4_ksmon.ko   |
|                  |                         |                  |
|  ssd1306_clear() |                         | display_workfn   |
|  ssd1306_text()  |                         | monitor loop     |
|  ssd1306_flush() |                         | LED warning      |
+------------------+                         +------------------+

Unload order:

  rmmod rpi4_ksmon
          |
          v
  rmmod rpi4_ssd1306
```

---

## 6. SƠ ĐỒ FRAMEBUFFER SSD1306

```
OLED SSD1306 128 x 64 pixels

Screen pixels:
         x = 0 ......................... x = 127
y = 0    +------------------------------------------+
         |  Page 0: rows y = 0..7                   |
y = 7    |------------------------------------------|
y = 8    |  Page 1: rows y = 8..15                  |
y = 15   |------------------------------------------|
y = 16   |  Page 2: rows y = 16..23                 |
y = 23   |------------------------------------------|
y = 24   |  Page 3: rows y = 24..31                 |
y = 31   |------------------------------------------|
y = 32   |  Page 4: rows y = 32..39                 |
y = 39   |------------------------------------------|
y = 40   |  Page 5: rows y = 40..47                 |
y = 47   |------------------------------------------|
y = 48   |  Page 6: rows y = 48..55                 |
y = 55   |------------------------------------------|
y = 56   |  Page 7: rows y = 56..63                 |
y = 63   +------------------------------------------+

Framebuffer layout in RAM:
  u8 buffer[8 pages][128 columns] = 1024 bytes

  buffer[page][col] = 8 vertical pixels (1 bit each)

Address formula:
  page  = y / 8
  index = page * 128 + x
  bit   = y % 8

  To set pixel (x, y) ON:
    buffer[page * 128 + x] |= (1 << bit)

  To set pixel (x, y) OFF:
    buffer[page * 128 + x] &= ~(1 << bit)
```

---

## 7. SƠ ĐỒ GIAO DIỆN OLED DỰ KIẾN

```
+--------------------+
| RPI4 KSMON         |
| CPU0 35% CPU1 12%  |
| CPU2 81% CPU3 05%  |
| CTX 1240 IRQ 88    |
| MEM 1240/4096 MB   |
| TOP stress  38ms   |
| TID 1423 C2        |
| TEMP 62C LED ON    |
+--------------------+

Giải thích từng dòng:
  Line 0: Title (8px height)
  Line 1: CPU0 and CPU1 usage %
  Line 2: CPU2 and CPU3 usage %
  Line 3: Context switches/s and IRQ count
  Line 4: Memory used / total MB
  Line 5: Top thread name and runtime ms
  Line 6: Top thread TID and last CPU
  Line 7: Temperature and LED state
```
