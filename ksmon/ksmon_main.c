// SPDX-License-Identifier: GPL-2.0-only
/*
 * ksmon_main.c - Module chính: init/exit, delayed_work, display
 *
 * ĐÂY LÀ FILE TRUNG TÂM của module rpi4_ksmon.ko
 *
 * LUỒNG HOẠT ĐỘNG:
 * ================
 * 1. ksmon_init() được gọi khi insmod:
 *    - Khởi tạo g_ksmon
 *    - Gọi ksmon_cpu_init()
 *    - Gọi ksmon_sched_init() -> đăng ký tracepoint
 *    - Gọi ksmon_led_init()
 *    - Schedule delayed_work lần đầu (sau 1 giây)
 *
 * 2. Tracepoint đang chạy liên tục (fast path, atomic context):
 *    - Mỗi context switch -> ksmon_sched_switch_handler()
 *    - Cập nhật task_table nhanh
 *
 * 3. Mỗi 1 giây, delayed_work thức dậy (process context, có thể sleep):
 *    - ksmon_display_workfn()
 *    - Thu thập snapshot tất cả số liệu
 *    - Render lên OLED buffer
 *    - Flush OLED qua I2C
 *    - Cập nhật LED
 *    - Schedule lại sau 1 giây nữa
 *
 * 4. ksmon_exit() khi rmmod:
 *    - cancel_delayed_work_sync() -> chờ work hiện tại xong
 *    - Unregister tracepoint
 *    - Cleanup GPIO
 *    - Cleanup CPU monitoring
 *
 * WORKQUEUE vs KTHREAD:
 * =====================
 * Ta dùng delayed_work (system_wq) thay vì kthread riêng vì:
 * - Đơn giản hơn: không cần quản lý kthread lifecycle
 * - Kernel quản lý thread pool
 * - schedule_delayed_work() cho phép delay chính xác
 * Nhược điểm: chia sẻ worker thread với các task khác
 * (không ảnh hưởng cho ứng dụng monitor 1 giây)
 *
 * Tác giả: Sinh viên HĐH - Raspberry Pi 4 Model B
 */

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/workqueue.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/platform_device.h>
#include <linux/mm.h>            /* si_meminfo, struct sysinfo - kernel 6.x */
#include <linux/thermal.h>       /* thermal_zone_get_temp */
#include <linux/jiffies.h>
#include <linux/proc_fs.h>       /* proc_create - cho debug entry */
#include <linux/seq_file.h>

/* External driver API */
#include "../ssd1306/rpi4_ssd1306.h"
#include "ksmon.h"

/* =========================================================
 * BIẾN TOÀN CỤC MODULE
 * ========================================================= */

/* Singleton state - dùng chung giữa tất cả .c file */
struct ksmon_state g_ksmon;

/* /proc/ksmon entry cho debug */
static struct proc_dir_entry *proc_entry;

/* Platform device để gắn GPIO descriptor */
static struct platform_device *ksmon_pdev;

/* =========================================================
 * ĐỌC THÔNG TIN BỘ NHỚ
 * ========================================================= */

/**
 * collect_memory_info() - Đọc thông tin RAM từ kernel
 *
 * si_meminfo() là API kernel chính thức để lấy thông tin RAM.
 * Đây chính xác là dữ liệu mà /proc/meminfo cung cấp,
 * nhưng ta đọc trực tiếp trong kernel space.
 *
 * struct sysinfo:
 *   totalram:  Tổng RAM (pages)
 *   freeram:   RAM còn trống (pages)
 *   mem_unit:  Kích thước 1 page (thường 4096 bytes)
 */
static void collect_memory_info(void)
{
    struct sysinfo si;

    /*
     * si_meminfo() là kernel-internal API.
     * Không cần mở /proc/meminfo, không cần string parsing.
     * Đây là điểm khác biệt quan trọng với Python/user-space approach.
     */
    si_meminfo(&si);

    /* Chuyển từ pages sang MB */
    g_ksmon.mem_total_mb = ((u64)si.totalram * si.mem_unit) >> 20;
    g_ksmon.mem_free_mb  = ((u64)si.freeram  * si.mem_unit) >> 20;
    g_ksmon.mem_avail_mb = ((u64)(si.freeram + si.bufferram) * si.mem_unit) >> 20;
}

/* =========================================================
 * ĐỌC NHIỆT ĐỘ CPU
 * ========================================================= */

/**
 * collect_temperature() - Đọc nhiệt độ CPU từ thermal zone
 *
 * Linux thermal subsystem quản lý cảm biến nhiệt độ.
 * thermal_zone_get_temp() là API kernel để đọc nhiệt độ.
 *
 * Trên RPi4, thermal zone 0 = CPU temperature.
 * Giá trị trả về: millidegrees Celsius (e.g., 55000 = 55°C)
 */
static void collect_temperature(void)
{
    struct thermal_zone_device *tzd;
    int temp_mc = 0; /* millidegrees Celsius */
    int ret;

    /* Lấy thermal zone 0 (CPU zone trên RPi) */
    tzd = thermal_zone_get_zone_by_name("cpu-thermal");
    if (IS_ERR_OR_NULL(tzd)) {
        /* Thử tên khác trên RPi4 */
        tzd = thermal_zone_get_zone_by_name("cpu_thermal");
    }

    if (!IS_ERR_OR_NULL(tzd)) {
        ret = thermal_zone_get_temp(tzd, &temp_mc);
        if (ret == 0)
            g_ksmon.temp_celsius = temp_mc / 1000;
        else
            g_ksmon.temp_celsius = -1;
    } else {
        g_ksmon.temp_celsius = -1;
        pr_debug("ksmon: thermal zone not found\n");
    }
}

/* =========================================================
 * RENDER VÀ FLUSH OLED
 * ========================================================= */

/**
 * render_oled() - Vẽ toàn bộ màn hình OLED
 *
 * Gọi từ workqueue (process context) - có thể sleep.
 * Sử dụng API export từ rpi4_ssd1306.ko.
 *
 * Layout 8 dòng x 8 pixel:
 *   Line 0 (y=0):  "RPI4 KSMON" - title
 *   Line 1 (y=8):  "C0 XX% C1 XX%"
 *   Line 2 (y=16): "C2 XX% C3 XX%"
 *   Line 3 (y=24): "CTX XXXX I XX"
 *   Line 4 (y=32): "MEM XXXX/XXXXMB"
 *   Line 5 (y=40): "TOP <taskname>"
 *   Line 6 (y=48): "TID XXXXX CX"
 *   Line 7 (y=56): "TMP XXC LED XX"
 */
static void render_oled(void)
{
    char line[22]; /* 21 chars + null, 21 = 128/6 */
    struct task_stat top_task;
    int cpu;
    u64 total_ctx = 0;
    u64 total_irq = 0;

    /* Không render nếu SSD1306 driver chưa sẵn sàng */
    if (!ssd1306_is_ready())
        return;

    /* Xóa framebuffer */
    ssd1306_clear();

    /* ----- Dòng 0: Title ----- */
    snprintf(line, sizeof(line), "KSMON L:%lluns", g_ksmon.data_collect_lat_ns);
    ssd1306_draw_string(0, 0, line);

    /* ----- Dòng 1: CPU0, CPU1 ----- */
    for (cpu = 0; cpu < KSMON_MAX_CPUS; cpu++) {
        total_ctx += g_ksmon.cpu[cpu].ctx_switches;
        total_irq += g_ksmon.cpu[cpu].irq_count;
    }

    snprintf(line, sizeof(line), "C0%3u%% C1%3u%%",
             g_ksmon.cpu[0].usage_pct,
             g_ksmon.cpu[1].usage_pct);
    ssd1306_draw_string(0, 8, line);

    /* ----- Dòng 2: CPU2, CPU3 ----- */
    snprintf(line, sizeof(line), "C2%3u%% C3%3u%%",
             g_ksmon.cpu[2].usage_pct,
             g_ksmon.cpu[3].usage_pct);
    ssd1306_draw_string(0, 16, line);

    /* ----- Dòng 3: Context switch, IRQ ----- */
    /*
     * Hiển thị tổng ctx switch/s và tổng IRQ trong chu kỳ vừa qua.
     * Dùng %llu nhưng font chỉ có ký tự ASCII, cắt bớt nếu quá dài.
     */
    snprintf(line, sizeof(line), "CTX%5llu I%5llu",
             total_ctx, total_irq);
    ssd1306_draw_string(0, 24, line);

    /* ----- Dòng 4: Memory ----- */
    snprintf(line, sizeof(line), "MEM%4llu/%4lluMB",
             g_ksmon.mem_total_mb - g_ksmon.mem_free_mb,
             g_ksmon.mem_total_mb);
    ssd1306_draw_string(0, 32, line);

    /* ----- Dòng 5 & 6: Top task ----- */
    ksmon_sched_get_top_task(&top_task);

    /* Tên task (tối đa 10 ký tự để vừa màn hình) */
    snprintf(line, sizeof(line), "TOP %-10.10s", top_task.comm);
    ssd1306_draw_string(0, 40, line);

    /* TID và CPU cuối, runtime (ms) */
    snprintf(line, sizeof(line), "T%5d C%d %5llums",
             top_task.pid,
             top_task.last_cpu >= 0 ? top_task.last_cpu : 0,
             top_task.total_runtime / 1000000ULL); /* ns -> ms */
    ssd1306_draw_string(0, 48, line);

    /* ----- Dòng 7: Nhiệt độ và LED ----- */
    if (g_ksmon.temp_celsius >= 0) {
        snprintf(line, sizeof(line), "TMP%3dC LED%-3s",
                 g_ksmon.temp_celsius,
                 g_ksmon.led_on ? "ON" : "OFF");
    } else {
        snprintf(line, sizeof(line), "TMP N/A LED%-3s",
                 g_ksmon.led_on ? "ON" : "OFF");
    }
    ssd1306_draw_string(0, 56, line);

    /*
     * FLUSH XUỐNG MÀN HÌNH QUA I2C
     * Đây là blocking call - I2C transfer xảy ra ở đây.
     * An toàn vì ta đang trong workqueue context (có thể sleep).
     */
    ssd1306_flush();
}

/* =========================================================
 * DELAYED_WORK CALLBACK - TRUNG TÂM XỬ LÝ
 * ========================================================= */

/**
 * ksmon_display_workfn() - Handler cho delayed_work, chạy mỗi 1 giây
 *
 * Đây là "vòng lặp chính" của module.
 * Chạy trong kernel worker thread context (process context):
 * - CÓ THỂ sleep
 * - CÓ THỂ dùng mutex
 * - CÓ THỂ gọi I2C (blocking)
 *
 * Quy trình:
 * 1. Collect CPU snapshot (delta so với lần trước)
 * 2. Collect memory info
 * 3. Collect temperature
 * 4. Quyết định LED state
 * 5. Render OLED
 * 6. Update LED GPIO
 * 7. Reschedule sau KSMON_UPDATE_INTERVAL_MS
 *
 * @work: work_struct embedded trong delayed_work
 */
void ksmon_display_workfn(struct work_struct *work)
{
    int cpu;
    bool should_warn = false;
    u64 t_start, t_end;

    /* Kiểm tra module đang unload -> không reschedule */
    if (!g_ksmon.is_loaded)
        return;

    t_start = ktime_get_ns();

    /* ---- Bước 1: Thu thập CPU stats ---- */
    ksmon_cpu_collect();

    /* ---- Bước 2: Bộ nhớ ---- */
    collect_memory_info();

    /* ---- Bước 3: Nhiệt độ ---- */
    collect_temperature();

    t_end = ktime_get_ns();
    g_ksmon.data_collect_lat_ns = t_end - t_start;

    /* ---- Bước 4: Quyết định LED ---- */
    /* Cảnh báo nếu bất kỳ CPU nào vượt ngưỡng */
    for (cpu = 0; cpu < KSMON_MAX_CPUS; cpu++) {
        if (g_ksmon.cpu[cpu].usage_pct >= KSMON_CPU_WARN_THRESHOLD) {
            should_warn = true;
            break;
        }
    }

    /* Hoặc nhiệt độ vượt ngưỡng */
    if (g_ksmon.temp_celsius >= KSMON_TEMP_WARN_THRESHOLD)
        should_warn = true;

    /* ---- Bước 5: Render OLED ---- */
    render_oled();

    /* ---- Bước 6: Cập nhật LED ---- */
    ksmon_led_update(should_warn);

    /*
     * ---- Bước 7: Reschedule sau 1 giây ----
     *
     * schedule_delayed_work() đặt work vào hàng đợi.
     * msecs_to_jiffies() chuyển đổi ms sang jiffies.
     * Work sẽ thực thi sau KSMON_UPDATE_INTERVAL_MS ms.
     *
     * Lưu ý: ta dùng container_of() để lấy lại delayed_work từ work_struct.
     */
    if (g_ksmon.is_loaded) {
        schedule_delayed_work(&g_ksmon.display_work,
                              msecs_to_jiffies(KSMON_UPDATE_INTERVAL_MS));
    }
}

/* =========================================================
 * DEBUG: /proc/ksmon ENTRY
 * ========================================================= */

/**
 * ksmon_proc_show() - Hiển thị số liệu qua /proc/ksmon
 *
 * Dùng để debug khi không có màn hình OLED.
 * seq_printf() là cách chuẩn để ghi ra /proc file.
 */
static int ksmon_proc_show(struct seq_file *m, void *v)
{
    int cpu;
    struct task_stat top_task;

    seq_printf(m, "=== RPI4 Kernel Space Monitor ===\n\n");
    
    /* Data collection latency */
    seq_printf(m, "Data Collection Latency: %llu ns\n\n", g_ksmon.data_collect_lat_ns);

    /* CPU usage */
    for (cpu = 0; cpu < KSMON_MAX_CPUS && cpu < num_online_cpus(); cpu++) {
        seq_printf(m, "CPU%d: usage=%u%% ctx_switches=%llu irq=%llu\n",
                   cpu,
                   g_ksmon.cpu[cpu].usage_pct,
                   g_ksmon.cpu[cpu].ctx_switches,
                   g_ksmon.cpu[cpu].irq_count);
    }

    /* Memory */
    seq_printf(m, "\nMemory: %llu MB used / %llu MB total\n",
               g_ksmon.mem_total_mb - g_ksmon.mem_free_mb,
               g_ksmon.mem_total_mb);

    /* Temperature */
    if (g_ksmon.temp_celsius >= 0)
        seq_printf(m, "Temperature: %d C\n", g_ksmon.temp_celsius);
    else
        seq_printf(m, "Temperature: N/A\n");

    /* LED state */
    seq_printf(m, "LED Warning: %s\n", g_ksmon.led_on ? "ON" : "OFF");

    /* Top task */
    ksmon_sched_get_top_task(&top_task);
    seq_printf(m, "\nTop Thread:\n");
    seq_printf(m, "  PID=%d comm=%s runtime=%llu ms cpu=%d switches=%llu\n",
               top_task.pid,
               top_task.comm,
               top_task.total_runtime / 1000000ULL,
               top_task.last_cpu,
               top_task.switch_count);

    /* Task table */
    seq_printf(m, "\nAll Tracked Tasks (%d):\n", g_ksmon.task_count);
    {
        int i;
        unsigned long flags;
        spin_lock_irqsave(&g_ksmon.task_lock, flags);
        for (i = 0; i < KSMON_MAX_TASKS; i++) {
            if (!g_ksmon.task_table[i].is_active)
                continue;
            seq_printf(m, "  PID=%d comm=%-15s runtime=%llu ms cpu=%d\n",
                       g_ksmon.task_table[i].pid,
                       g_ksmon.task_table[i].comm,
                       g_ksmon.task_table[i].total_runtime / 1000000ULL,
                       g_ksmon.task_table[i].last_cpu);
        }
        spin_unlock_irqrestore(&g_ksmon.task_lock, flags);
    }

    return 0;
}

static int ksmon_proc_open(struct inode *inode, struct file *file)
{
    return single_open(file, ksmon_proc_show, NULL);
}

/* proc_ops (kernel >= 5.6) thay cho file_operations */
static const struct proc_ops ksmon_proc_ops = {
    .proc_open    = ksmon_proc_open,
    .proc_read    = seq_read,
    .proc_lseek   = seq_lseek,
    .proc_release = single_release,
};

/* =========================================================
 * MODULE INIT / EXIT
 * ========================================================= */

/**
 * ksmon_init() - Module initialization
 *
 * Thứ tự khởi tạo quan trọng:
 * 1. Khởi tạo state
 * 2. Platform device (để gắn GPIO)
 * 3. CPU monitoring
 * 4. Scheduler tracepoint
 * 5. LED GPIO
 * 6. /proc debug entry
 * 7. Schedule delayed_work
 *
 * Nếu bất kỳ bước nào thất bại, dọn dẹp các bước trước đó (goto error).
 */
static int __init ksmon_init(void)
{
    int ret;

    pr_info("rpi4_ksmon: Loading kernel resource monitor\n");
    pr_info("rpi4_ksmon: Update interval: %d ms\n", KSMON_UPDATE_INTERVAL_MS);

    /* Khởi tạo global state */
    memset(&g_ksmon, 0, sizeof(g_ksmon));
    g_ksmon.is_loaded    = false;
    g_ksmon.temp_celsius = -1;
    g_ksmon.led_gpio     = NULL;

    /*
     * Tạo platform device để có struct device cho GPIO.
     * Trong dự án thực, device sẽ đến từ Device Tree.
     * Đây là workaround cho việc load module thủ công.
     */
    ksmon_pdev = platform_device_alloc("rpi4_ksmon", -1);
    if (!ksmon_pdev) {
        pr_err("rpi4_ksmon: Failed to alloc platform device\n");
        return -ENOMEM;
    }

    ret = platform_device_add(ksmon_pdev);
    if (ret) {
        pr_err("rpi4_ksmon: Failed to add platform device: %d\n", ret);
        platform_device_put(ksmon_pdev);
        return ret;
    }

    /* Khởi tạo CPU monitoring */
    ret = ksmon_cpu_init();
    if (ret) {
        pr_err("rpi4_ksmon: CPU init failed: %d\n", ret);
        goto err_pdev;
    }

    /* Đăng ký scheduler tracepoint */
    ret = ksmon_sched_init();
    if (ret) {
        pr_err("rpi4_ksmon: Sched init failed: %d\n", ret);
        goto err_cpu;
    }

    /* Khởi tạo LED GPIO */
    ret = ksmon_led_init(&ksmon_pdev->dev);
    if (ret && ret != -ENOENT) {
        pr_err("rpi4_ksmon: LED init failed: %d\n", ret);
        goto err_sched;
    }

    /* Tạo /proc/ksmon debug entry */
    proc_entry = proc_create("ksmon", 0444, NULL, &ksmon_proc_ops);
    if (!proc_entry) {
        pr_warn("rpi4_ksmon: Failed to create /proc/ksmon (non-fatal)\n");
        /* Không phải lỗi nghiêm trọng, tiếp tục */
    }

    /* Khởi tạo delayed_work */
    INIT_DELAYED_WORK(&g_ksmon.display_work, ksmon_display_workfn);

    /* Module đã sẵn sàng */
    g_ksmon.is_loaded = true;

    /*
     * Schedule lần chạy đầu tiên sau 2 giây.
     * Delay dài hơn để đảm bảo SSD1306 module đã probe xong.
     */
    schedule_delayed_work(&g_ksmon.display_work,
                          msecs_to_jiffies(2000));

    pr_info("rpi4_ksmon: Module loaded successfully!\n");
    pr_info("rpi4_ksmon: Debug: cat /proc/ksmon\n");
    return 0;

err_sched:
    ksmon_sched_exit();
err_cpu:
    ksmon_cpu_exit();
err_pdev:
    platform_device_unregister(ksmon_pdev);
    return ret;
}

/**
 * ksmon_exit() - Module cleanup
 *
 * Thứ tự cleanup NGƯỢC với thứ tự init:
 * 1. Báo hiệu module đang unload (dừng reschedule work)
 * 2. cancel_delayed_work_sync() - chờ work hiện tại xong
 * 3. Unregister tracepoint (PHẢI sau cancel work vì work dùng task_table)
 * 4. LED cleanup
 * 5. CPU cleanup
 * 6. /proc cleanup
 * 7. Platform device cleanup
 *
 * QUAN TRỌNG: cancel_delayed_work_sync() đảm bảo:
 * - Nếu work đang chạy, chờ đến khi nó xong
 * - Nếu work đang chờ, hủy bỏ nó
 * - Sau khi hàm này trả về, work sẽ không bao giờ chạy nữa
 */
static void __exit ksmon_exit(void)
{
    pr_info("rpi4_ksmon: Unloading module\n");

    /* Báo hiệu không reschedule nữa */
    g_ksmon.is_loaded = false;

    /*
     * Hủy delayed_work và chờ hoàn thành.
     * ĐÂY LÀ BƯỚC QUAN TRỌNG NHẤT trong cleanup.
     * Không có bước này, work có thể chạy khi module đã unload -> crash.
     */
    cancel_delayed_work_sync(&g_ksmon.display_work);

    /* Xóa /proc entry */
    if (proc_entry) {
        remove_proc_entry("ksmon", NULL);
        proc_entry = NULL;
    }

    /* Unregister tracepoint */
    ksmon_sched_exit();

    /* LED cleanup */
    ksmon_led_exit();

    /* CPU monitoring cleanup */
    ksmon_cpu_exit();

    /* Xóa màn hình OLED trước khi thoát */
    if (ssd1306_is_ready()) {
        ssd1306_clear();
        ssd1306_draw_string(0, 20, "KSMON UNLOADED");
        ssd1306_flush();
    }

    /* Platform device cleanup */
    platform_device_unregister(ksmon_pdev);

    pr_info("rpi4_ksmon: Module unloaded cleanly\n");
}

module_init(ksmon_init);
module_exit(ksmon_exit);

MODULE_LICENSE("GPL v2");
MODULE_AUTHOR("Sinh vien HDH - RPi4 OS Course");
MODULE_DESCRIPTION("Kernel Resource Monitor with SSD1306 and GPIO LED");
MODULE_VERSION("1.0");

/*
 * Khai báo dependency vào rpi4_ssd1306.ko
 * MODULE_SOFTDEP đảm bảo modprobe load SSD1306 trước ksmon.
 */
MODULE_SOFTDEP("pre: rpi4_ssd1306");
