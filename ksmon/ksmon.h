/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * ksmon.h - Header dùng chung cho tất cả file của rpi4_ksmon module
 *
 * Định nghĩa:
 * - Cấu hình toàn module (ngưỡng cảnh báo, tần suất cập nhật)
 * - Struct lưu số liệu CPU
 * - Struct lưu số liệu per-task/thread
 * - Struct trạng thái module tổng
 * - Prototype hàm giữa các file .c
 *
 */

#ifndef _KSMON_H
#define _KSMON_H

#include <linux/types.h>
#include <linux/spinlock.h>
#include <linux/workqueue.h>
#include <linux/gpio/consumer.h>
#include <linux/sched.h>

/* =========================================================
 * THÔNG SỐ CẤU HÌNH
 * ========================================================= */

/* Chu kỳ cập nhật màn hình (milliseconds) */
#define KSMON_UPDATE_INTERVAL_MS    1000

/* Số lõi CPU tối đa hỗ trợ (RPi4 có 4) */
#define KSMON_MAX_CPUS              4

/* Ngưỡng CPU usage để bật LED cảnh báo (%) */
#define KSMON_CPU_WARN_THRESHOLD    80

/* Ngưỡng nhiệt độ để bật LED cảnh báo (°C) */
#define KSMON_TEMP_WARN_THRESHOLD   70

/* Số task tối đa theo dõi trong scheduler tracepoint */
#define KSMON_MAX_TASKS             64

/* GPIO pin của LED cảnh báo (BCM numbering) */
#define KSMON_LED_GPIO_PIN          23

/* =========================================================
 * STRUCT: CPU STATISTICS
 * ========================================================= */

/**
 * struct cpu_stat_snapshot - Snapshot số liệu CPU tại một thời điểm
 *
 * Lấy từ kernel_cpustat (kcpustat_cpu) - đây là cách kernel-space
 * chính thức để đọc thông số CPU mà không qua /proc/stat.
 *
 * Đơn vị: jiffies (kernel time unit, thường 1/250s hoặc 1/1000s)
 *
 * @user:    Thời gian chạy user-mode (jiffies)
 * @nice:    Thời gian chạy user-mode nice (jiffies)
 * @system:  Thời gian chạy kernel-mode (jiffies)
 * @idle:    Thời gian idle (jiffies)
 * @iowait:  Thời gian chờ I/O (jiffies)
 * @irq:     Thời gian xử lý IRQ (jiffies)
 * @softirq: Thời gian xử lý softIRQ (jiffies)
 * @steal:   Thời gian steal (VM guest)
 * @total:   Tổng tất cả (để tính delta)
 * @timestamp_ns: Thời điểm lấy snapshot (ns, từ ktime_get())
 */
struct cpu_stat_snapshot {
    u64 user;
    u64 nice;
    u64 system;
    u64 idle;
    u64 iowait;
    u64 irq;
    u64 softirq;
    u64 steal;
    u64 total;           /* = sum of all above */
    u64 timestamp_ns;    /* ktime_get_ns() */
};

/**
 * struct cpu_info - Thông tin xử lý của 1 lõi CPU
 *
 * @prev_snap:   Snapshot của chu kỳ trước (để tính delta)
 * @curr_snap:   Snapshot hiện tại
 * @usage_pct:   CPU usage % (0..100) sau khi tính delta
 * @ctx_switches: Số context switch trên CPU này trong chu kỳ vừa qua
 * @irq_count:   Số IRQ đã xử lý trong chu kỳ vừa qua
 * @softirq_count: Số softIRQ đã xử lý
 */
struct cpu_info {
    struct cpu_stat_snapshot prev_snap;
    struct cpu_stat_snapshot curr_snap;
    u32 usage_pct;
    u64 ctx_switches;
    u64 irq_count;
    u64 softirq_count;
};

/* =========================================================
 * STRUCT: TASK/THREAD STATISTICS (Scheduler Tracepoint)
 * ========================================================= */

/**
 * struct task_stat - Thống kê runtime của một task/thread
 *
 * Được cập nhật bởi sched_switch tracepoint handler.
 * QUAN TRỌNG: Handler chạy trong atomic context, không sleep được.
 *
 * @pid:           Process ID của task
 * @comm:          Tên task (tối đa 16 ký tự, từ task_struct.comm)
 * @total_runtime: Tổng thời gian chạy từ khi module load (nanoseconds)
 * @last_switch_ns: Thời điểm task được switch IN lần cuối (ktime_get_ns())
 * @switch_count:  Số lần context switch của task này
 * @last_cpu:      CPU cuối cùng task chạy trên đó
 * @is_active:     Task này có đang được theo dõi không
 *
 * Bảo vệ: spinlock (không dùng mutex vì cập nhật trong tracepoint)
 */
struct task_stat {
    pid_t pid;
    char  comm[TASK_COMM_LEN]; /* TASK_COMM_LEN = 16 */
    u64   total_runtime;       /* nanoseconds */
    u64   last_switch_ns;      /* nanoseconds */
    u64   switch_count;
    int   last_cpu;
    bool  is_active;
};

/* =========================================================
 * STRUCT: MODULE STATE TỔNG
 * ========================================================= */

/**
 * struct ksmon_state - Trạng thái toàn module rpi4_ksmon
 *
 * Singleton: chỉ có 1 instance, được khai báo trong ksmon_main.c
 *
 * @cpu:          Mảng thông tin từng lõi CPU
 * @task_table:   Bảng theo dõi per-task runtime
 * @task_count:   Số task đang theo dõi
 * @task_lock:    Spinlock bảo vệ task_table (cần atomic vì tracepoint)
 *
 * @mem_total_mb: Tổng RAM (MB)
 * @mem_free_mb:  RAM còn trống (MB)
 * @mem_avail_mb: RAM available (MB, = free + reclaimable)
 *
 * @temp_celsius: Nhiệt độ CPU (°C), -1 nếu không đọc được
 *
 * @display_work: delayed_work để cập nhật màn hình định kỳ
 *
 * @led_gpio:     GPIO descriptor của LED cảnh báo
 * @led_on:       Trạng thái LED hiện tại
 *
 * @is_loaded:    Module đã load thành công chưa (dùng để dừng work)
 */
struct ksmon_state {
    /* CPU statistics */
    struct cpu_info cpu[KSMON_MAX_CPUS];

    /* Scheduler task table */
    struct task_stat task_table[KSMON_MAX_TASKS];
    int              task_count;
    spinlock_t       task_lock;    /* Bảo vệ task_table */

    /* Memory */
    u64 mem_total_mb;
    u64 mem_free_mb;
    u64 mem_avail_mb;

    /* Data collection latency */
    u64 data_collect_lat_ns;

    /* Temperature */
    int temp_celsius;

    /* Display work */
    struct delayed_work display_work;

    /* GPIO LED */
    struct gpio_desc *led_gpio;
    bool              led_on;

    /* Module state */
    bool is_loaded;
};

/* =========================================================
 * EXTERN: BIẾN TOÀN CỤC (định nghĩa trong ksmon_main.c)
 * ========================================================= */

/* Trạng thái module, các file .c khác dùng extern */
extern struct ksmon_state g_ksmon;

/* =========================================================
 * FUNCTION PROTOTYPES
 * ========================================================= */

/* ksmon_cpu.c */
int  ksmon_cpu_init(void);
void ksmon_cpu_exit(void);
void ksmon_cpu_collect(void);    /* Lấy snapshot CPU usage + IRQ */
int  ksmon_cpu_usage_pct(int cpu); /* Trả về usage % của 1 lõi */

/* ksmon_sched.c */
int  ksmon_sched_init(void);
void ksmon_sched_exit(void);
void ksmon_sched_get_top_task(struct task_stat *out_task); /* Task tốn CPU nhất */

/* ksmon_led.c */
int  ksmon_led_init(struct device *dev);
void ksmon_led_exit(void);
void ksmon_led_update(bool warn); /* true = bật LED, false = tắt */

/* ksmon_main.c */
void ksmon_display_workfn(struct work_struct *work); /* delayed_work callback */

#endif /* _KSMON_H */
