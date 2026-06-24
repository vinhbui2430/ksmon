# GIẢI THÍCH CÁC KHÁI NIỆM HỆ ĐIỀU HÀNH
## Phần lý thuyết cho báo cáo môn HĐH

---

## 1. KERNEL SPACE vs USER SPACE

```
+------------------------------------------+
|              USER SPACE                  |
|  Applications, Libraries (glibc, etc)    |
|  Python, C programs, bash scripts        |
|  OLED_Stats (repo ban đầu tham khảo)    |
+------- System Call Interface ------------+
|              KERNEL SPACE                |
|  Linux Kernel: scheduler, MM, VFS, ...  |
|  Device drivers (I2C, GPIO, SPI)         |
|  rpi4_ssd1306.ko, rpi4_ksmon.ko         |
+------------------------------------------+
|              HARDWARE                    |
|  CPU, RAM, I2C, GPIO, SPI, ...          |
+------------------------------------------+
```

**Tại sao project này chọn kernel space?**

| Tiêu chí | User Space (Python/OLED_Stats) | Kernel Space (Project này) |
|----------|-------------------------------|---------------------------|
| Truy cập dữ liệu | Qua /proc, /sys (gián tiếp) | Trực tiếp từ cấu trúc kernel |
| Độ trễ | Cao (system call overhead) | Thấp (không qua syscall) |
| Truy cập scheduler | Không thể | Trực tiếp qua tracepoint |
| I2C control | Thông qua /dev/i2c | Kernel I2C subsystem |
| Tính năng | Hạn chế | Toàn quyền |
| Nguy hiểm | Ít | Cao (crash kernel nếu code sai) |

**Điểm bảo vệ trước giảng viên:**
> "Sự khác biệt cơ bản là kernel space có thể đọc trực tiếp cấu trúc dữ liệu
> như `task_struct`, `kernel_cpustat`, không cần parse chuỗi từ /proc.
> Đồng thời có thể đăng ký tracepoint để nhận notification từ scheduler
> - điều không thể làm từ user space."

---

## 2. SCHEDULER VÀ CONTEXT SWITCH

### 2.1 Linux Completely Fair Scheduler (CFS)

Linux sử dụng CFS (Completely Fair Scheduler) là scheduler mặc định từ kernel 2.6.23.

```
  task1(prio 0)   task2(prio 0)   task3(prio -5)
        |               |               |
        v               v               v
  +-----------+   +-----------+   +-----------+
  | vruntime  |   | vruntime  |   | vruntime  |
  | tăng khi  |   | tăng khi  |   | tăng chậm |
  | running   |   | running   |   | (nice < 0)|
  +-----------+   +-----------+   +-----------+
        \               |               /
         \              |              /
          v             v             v
         +------ Red-Black Tree ------+
         |  Sắp xếp theo vruntime     |
         |  Task nhỏ nhất = chạy tiếp |
         +----------------------------+
```

**vruntime**: Thời gian ảo (virtual runtime) = thời gian thực / weight
Mục tiêu CFS: mọi task đều có vruntime xấp xỉ nhau = "fair"

### 2.2 Context Switch

Context switch xảy ra khi:
1. Task hết timeslice (preemption)
2. Task tự yield (sleep, I/O wait)
3. Task ưu tiên cao hơn sẵn sàng

```
CPU đang chạy task A:

  Task A          Kernel                 Task B
    |               |                     |
    | (running)     |                     | (sleeping)
    |               |                     |
    | <-- interrupt / timeslice expire
    |               |
    |         [save context A]
    |         - save registers (r0-r30 trên ARM64)
    |         - save PC, SP, PSTATE
    |         - lưu vào task_struct A
    |               |
    |         [load context B]
    |         - load registers từ task_struct B
    |         - restore PC, SP
    |               |
                    |               (running)
                    |                    |
                    | <-- I/O done, A cần CPU
              [reschedule]
              pick_next_task()
              -> chọn A hoặc B tùy vruntime
```

**task_struct quan trọng nhất trong kernel Linux:**
```c
struct task_struct {
    volatile long state;      // TASK_RUNNING, TASK_INTERRUPTIBLE, ...
    void *stack;              // kernel stack
    unsigned int flags;       // PF_KTHREAD, PF_EXITING, ...
    int prio;                 // priority
    u64 se.vruntime;          // virtual runtime (CFS)
    u64 utime, stime;         // user/system time
    pid_t pid, tgid;          // process/thread group ID
    char comm[16];            // task name
    struct mm_struct *mm;     // memory map (NULL cho kthread)
    struct sched_entity se;   // CFS scheduling entity
    ...
};
```

**Điểm bảo vệ trước giảng viên:**
> "Project của chúng tôi đọc trực tiếp task_struct.comm, task_struct.pid
> trong tracepoint handler - đây là truy cập kernel data structure trực tiếp.
> Chúng tôi đo vruntime delta giữa sched_switch events để tính CPU runtime
> của từng thread, chính xác hơn việc đọc /proc/PID/stat từ user space."

---

## 3. TASK_STRUCT VÀ THREAD

Trong Linux, thread và process chia sẻ cùng struct task_struct.
Sự khác biệt là thread trong cùng process share `mm_struct` (memory map).

```
Process (pid=100, tgid=100)
  |
  +-- Main thread (pid=100, tgid=100)
  |     task_struct { mm=0xA, files=0xB }
  |
  +-- Thread 1 (pid=101, tgid=100)   <- clone() với CLONE_VM
  |     task_struct { mm=0xA, files=0xB }  <- SAME mm và files
  |
  +-- Thread 2 (pid=102, tgid=100)
        task_struct { mm=0xA, files=0xB }
```

**Kthread (kernel thread):**
```c
// task_struct của kthread có mm = NULL
// Ví dụ: worker thread của workqueue
// [kworker/0:0], [kworker/1:1], ...
```

---

## 4. PER-CPU STATISTICS

RPi4 có 4 lõi CPU. Để tránh cache line bouncing và false sharing,
Linux dùng kiến trúc per-CPU data:

```
CPU 0                  CPU 1
+------------------+   +------------------+
| kernel_cpustat   |   | kernel_cpustat   |
|  CPUTIME_USER    |   |  CPUTIME_USER    |
|  CPUTIME_SYSTEM  |   |  CPUTIME_SYSTEM  |
|  CPUTIME_IDLE    |   |  CPUTIME_IDLE    |
+------------------+   +------------------+

CPU 2                  CPU 3
+------------------+   +------------------+
| kernel_cpustat   |   | kernel_cpustat   |
|  CPUTIME_USER    |   |  CPUTIME_USER    |
|  CPUTIME_SYSTEM  |   |  CPUTIME_SYSTEM  |
|  CPUTIME_IDLE    |   |  CPUTIME_IDLE    |
+------------------+   +------------------+
```

**API truy cập:**
```c
// Lấy cpustat của CPU X:
struct kernel_cpustat *kcs = &kcpustat_cpu(X);
u64 user_time = kcs->cpustat[CPUTIME_USER];

// Tính % usage:
delta_total = curr.total - prev.total;
delta_idle  = curr.idle  - prev.idle;
usage_pct   = (delta_total - delta_idle) * 100 / delta_total;
```

**Điểm bảo vệ:**
> "kcpustat_cpu() là per-CPU structure, không có lock vì mỗi CPU
> chỉ ghi vào bản sao của chính nó. Đây là kỹ thuật lockless per-CPU
> data trong SMP Linux - hiệu quả hơn global lock rất nhiều."

---

## 5. INTERRUPT VÀ SOFTIRQ

```
Hardware IRQ (Level 0 - ưu tiên cao nhất):
  Thiết bị gửi IRQ signal -> CPU dừng tất cả
  -> Chạy IRQ handler (nhanh, không được sleep)
  -> Nếu cần làm việc nặng hơn -> defer sang SoftIRQ

SoftIRQ (Level 1 - ưu tiên thấp hơn):
  Chạy sau khi IRQ handler trả về
  Ví dụ: network packet processing (NET_RX_SOFTIRQ)
         timer handling (TIMER_SOFTIRQ)
         tasklet (TASKLET_SOFTIRQ)

Workqueue (Process context - ưu tiên thấp nhất):
  Delayed_work của chúng ta chạy ở đây
  CÓ THỂ sleep, dùng mutex, gọi I2C
```

**Đọc IRQ count trong kernel:**
```c
// Tổng IRQ trên CPU X:
for (irq = 0; irq < nr_irqs; irq++) {
    count += kstat_irqs_cpu(irq, cpu_x);
}
```

---

## 6. I2C KERNEL DRIVER

### 6.1 Kiến trúc I2C trong Linux

```
Application (user space)
  |--- open("/dev/i2c-1") ---> I2C dev interface
                                    |
                          I2C Core (i2c-core.c)
                                    |
                   +----------------+----------------+
                   |                                 |
          I2C Bus Driver                      I2C Client Driver
          (i2c-bcm2835.c)                   (rpi4_ssd1306.c)
          Quản lý hardware I2C               Giao tiếp với SSD1306
          BCM2711 controller
                   |
                   |--- SCL/SDA signals ---> SSD1306
```

### 6.2 Giao thức I2C SSD1306

```
Write command:
  [START] [0x3C + W] [ACK] [0x00 - ctrl] [ACK] [CMD] [ACK] [STOP]

Write data (framebuffer):
  [START] [0x3C + W] [ACK] [0x40 - ctrl] [ACK] [DATA0] [ACK] ... [STOP]

Trong kernel C code:
  u8 buf[] = {0x00, cmd_byte};    // ctrl + cmd
  i2c_master_send(client, buf, 2);
```

### 6.3 I2C Driver Model

```c
static struct i2c_driver ssd1306_driver = {
    .driver = {
        .name           = "rpi4_ssd1306",
        .of_match_table = ssd1306_of_match,  // match DTS "compatible"
    },
    .probe    = ssd1306_probe,    // gọi khi device được phát hiện
    .remove   = ssd1306_remove,   // gọi khi device bị remove
    .id_table = ssd1306_id_table, // legacy matching
};
module_i2c_driver(ssd1306_driver); // đăng ký với I2C subsystem
```

---

## 7. GPIO KERNEL API

### 7.1 Legacy vs Descriptor API

```c
// LEGACY (deprecated - ĐỪNG dùng):
gpio_request(23, "led");
gpio_direction_output(23, 0);
gpio_set_value(23, 1);
gpio_free(23);

// DESCRIPTOR API (hiện đại - dùng cái này):
struct gpio_desc *led;
led = devm_gpiod_get(dev, "warning", GPIOD_OUT_LOW);
gpiod_set_value(led, 1);
// Tự giải phóng khi device detach (devm_)
```

### 7.2 Device Tree integration

```dts
// Trong DTS:
ksmon-monitor {
    compatible = "rpi4,ksmon";
    warning-gpios = <&gpio 23 GPIO_ACTIVE_HIGH>;
};

// Trong driver:
led = devm_gpiod_get(dev, "warning", GPIOD_OUT_LOW);
//                         ^^^^^^^
//                         Prefix của property "warning-gpios"
```

---

## 8. WORKQUEUE VÀ DELAYED_WORK

```
Kernel Workqueue Architecture:

  schedule_delayed_work(&work, HZ)   <- gọi từ module
                |
                v (sau 1 giây)
  +---------------------------+
  | Kernel Worker Thread Pool |
  | [kworker/0:1]             |
  | [kworker/1:2]             |
  | [kworker/2:1]             |
  | [kworker/3:0]             |
  +---------------------------+
                |
                v
  ksmon_display_workfn()    <- chạy trong kworker context
    - collect CPU stats     <- process context: CÓ THỂ sleep
    - collect memory
    - render OLED buffer
    - ssd1306_flush()       <- CÓ THỂ gọi I2C (blocking)
    - gpiod_set_value()     <- CÓ THỂ gọi GPIO
    - schedule_delayed_work() lại <- lặp sau 1 giây
```

**Tại sao không dùng timer trực tiếp?**
```
Timer callback chạy trong softirq context -> không sleep được.
delayed_work chạy trong process context -> có thể sleep.
I2C transfer cần sleep -> phải dùng workqueue.
```

---

## 9. ĐỒNG BỘ TRONG KERNEL

### 9.1 Spinlock vs Mutex

| Đặc điểm | Spinlock | Mutex |
|----------|----------|-------|
| Chờ bằng cách | Spin (vòng lặp bận) | Sleep (block) |
| Có thể sleep không | KHÔNG | CÓ |
| Dùng trong interrupt? | CÓ | KHÔNG |
| Dùng trong tracepoint? | CÓ | KHÔNG |
| Dùng khi gọi I2C? | KHÔNG | CÓ |
| Overhead | Thấp | Cao hơn |

### 9.2 Trong project này:

```
Tracepoint handler (atomic context):
  spin_lock_irqsave(&task_lock, flags)   <- PHẢI dùng spinlock
    update task_table
  spin_unlock_irqrestore(&task_lock, flags)

delayed_work (process context):
  mutex_lock(&ssd1306_dev->lock)         <- CÓ THỂ dùng mutex
    do I2C transfer
  mutex_unlock(&ssd1306_dev->lock)
```

### 9.3 Atomic Operations

```c
// atomic_t: thao tác nguyên tử không cần lock
atomic_t counter = ATOMIC_INIT(0);
atomic_inc(&counter);           // ++counter atomic
atomic_read(&counter);          // đọc giá trị
atomic_add(5, &counter);        // counter += 5
```

**Điểm bảo vệ:**
> "Chúng tôi cẩn thận phân biệt 2 vùng code:
> (1) Tracepoint handler: chạy atomic, chỉ dùng spinlock, không sleep.
> (2) delayed_work: chạy process context, dùng mutex, có thể I2C.
> Nếu nhầm lẫn - ví dụ gọi mutex_lock từ tracepoint - kernel sẽ cảnh báo
> 'sleeping function called from invalid context' và có thể crash."
