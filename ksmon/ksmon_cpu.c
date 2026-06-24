// SPDX-License-Identifier: GPL-2.0-only
/*
 * ksmon_cpu.c - Thu thập số liệu CPU per-core
 *
 * CÁCH HOẠT ĐỘNG:
 * ===============
 * Kernel Linux lưu CPU statistics trong struct kernel_cpustat.
 * Đây là per-CPU data (mỗi lõi có bản sao riêng để tránh false sharing).
 *
 * API truy cập:
 *   kcpustat_cpu(cpu) -> kernel_cpustat của lõi cpu
 *   Nội dung: cpustat[CPUTIME_USER], cpustat[CPUTIME_SYSTEM], ...
 *
 * IRQ statistics:
 *   kstat_irqs_cpu(irq, cpu) -> số lần IRQ xảy ra trên cpu
 *   irq_desc[irq] -> struct irq_desc chứa toàn bộ thông tin IRQ
 *
 * Context switch:
 *   per_cpu(nr_context_switches, cpu) -> counter context switch
 *   Hoặc: task_nr_voluntary_switches / nonvoluntary_switches trong task_struct
 *
 * Tác giả: Sinh viên HĐH - Raspberry Pi 4 Model B
 */

#include <linux/kernel.h>
#include <linux/kernel_stat.h>   /* kcpustat_cpu, CPUTIME_IRQ, CPUTIME_SOFTIRQ */
#include <linux/sched.h>
#include <linux/cpumask.h>
#include <linux/percpu.h>

#include "ksmon.h"

/* Biến theo dõi IRQ+softIRQ jiffies từ chu kỳ trước (dùng delta để tính/s) */
static u64 prev_irq_jiffies[KSMON_MAX_CPUS];

/* =========================================================
 * HÀM NỘI BỘ: Lấy snapshot CPU stats của 1 lõi
 * ========================================================= */

/**
 * take_cpu_snapshot() - Lấy snapshot kernel_cpustat của lõi cpu_id
 *
 * kernel_cpustat lưu thời gian (jiffies) mà CPU đã dùng cho mỗi trạng thái.
 * Để tính % usage: lấy delta giữa 2 lần đọc liên tiếp.
 *
 * @cpu_id: ID lõi CPU (0..NR_CPUS-1)
 * @snap:   Output snapshot
 *
 * QUAN TRỌNG VỀ ĐỒNG BỘ:
 * ========================
 * kcpustat_cpu() đọc per-CPU data.
 * Trên SMP, per-CPU data được thiết kế để đọc không cần lock
 * (mỗi CPU chỉ ghi vào bản sao của mình).
 * Tuy nhiên khi đọc từ CPU khác, có thể thấy dữ liệu hơi cũ.
 * Điều này chấp nhận được cho monitoring 1 giây.
 */
static void take_cpu_snapshot(int cpu_id, struct cpu_stat_snapshot *snap)
{
    struct kernel_cpustat *kstat;

    /* Lấy per-CPU cpustat của lõi cpu_id */
    kstat = &kcpustat_cpu(cpu_id);

    snap->user    = kstat->cpustat[CPUTIME_USER];
    snap->nice    = kstat->cpustat[CPUTIME_NICE];
    snap->system  = kstat->cpustat[CPUTIME_SYSTEM];
    snap->idle    = kstat->cpustat[CPUTIME_IDLE];
    snap->iowait  = kstat->cpustat[CPUTIME_IOWAIT];
    snap->irq     = kstat->cpustat[CPUTIME_IRQ];
    snap->softirq = kstat->cpustat[CPUTIME_SOFTIRQ];
    snap->steal   = kstat->cpustat[CPUTIME_STEAL];

    /* Tổng = tất cả trạng thái, để tính % */
    snap->total = snap->user + snap->nice + snap->system +
                  snap->idle + snap->iowait + snap->irq +
                  snap->softirq + snap->steal;

    snap->timestamp_ns = ktime_get_ns();
}

/**
 * calc_cpu_usage() - Tính CPU usage % từ 2 snapshot
 *
 * Công thức:
 *   delta_total = curr.total - prev.total
 *   delta_idle  = curr.idle  - prev.idle
 *   usage% = (delta_total - delta_idle) * 100 / delta_total
 *
 * Nếu delta_total = 0 (không có thời gian trôi qua): trả về 0.
 *
 * @prev: Snapshot lần trước
 * @curr: Snapshot lần này
 * Return: CPU usage % (0..100)
 */
static u32 calc_cpu_usage(const struct cpu_stat_snapshot *prev,
                           const struct cpu_stat_snapshot *curr)
{
    u64 delta_total, delta_idle;

    if (curr->total <= prev->total)
        return 0;

    delta_total = curr->total - prev->total;
    delta_idle  = curr->idle  - prev->idle;

    /* Tránh chia cho 0 */
    if (delta_total == 0)
        return 0;

    /* Tính % idle trước để tránh tràn số */
    if (delta_idle > delta_total)
        delta_idle = delta_total;

    return (u32)(((delta_total - delta_idle) * 100) / delta_total);
}

/*
 * KHÔNG dùng kstat_irqs_cpu() vì không được EXPORT_SYMBOL trong kernel 6.12.
 * Thay bằng: đọc CPUTIME_IRQ + CPUTIME_SOFTIRQ từ kernel_cpustat.
 * Đây là thời gian (jiffies) CPU đã dành để xử lý IRQ/softIRQ.
 * Delta giữa 2 chu kỳ = thời gian IRQ trong 1 giây.
 * Cách này thậm chí còn tốt hơn cho báo cáo HĐH!
 */

/* =========================================================
 * PUBLIC API
 * ========================================================= */

/**
 * ksmon_cpu_init() - Khởi tạo CPU monitoring
 *
 * Lấy snapshot ban đầu để có baseline cho lần tính delta đầu tiên.
 */
int ksmon_cpu_init(void)
{
    int cpu;

    pr_info("ksmon_cpu: Initializing CPU monitoring for %d cores\n",
            KSMON_MAX_CPUS);

    for (cpu = 0; cpu < KSMON_MAX_CPUS && cpu < num_online_cpus(); cpu++) {
        /* Lấy snapshot ban đầu */
        take_cpu_snapshot(cpu, &g_ksmon.cpu[cpu].prev_snap);
        g_ksmon.cpu[cpu].usage_pct     = 0;
        g_ksmon.cpu[cpu].ctx_switches  = 0;
        g_ksmon.cpu[cpu].irq_count     = 0;

        /* Lưu baseline IRQ jiffies từ snapshot ban đầu */
        prev_irq_jiffies[cpu] = g_ksmon.cpu[cpu].prev_snap.irq +
                                 g_ksmon.cpu[cpu].prev_snap.softirq;
    }

    return 0;
}

/**
 * ksmon_cpu_exit() - Cleanup CPU monitoring
 * Không cần làm gì đặc biệt (không có resource cần giải phóng).
 */
void ksmon_cpu_exit(void)
{
    pr_info("ksmon_cpu: Cleanup\n");
}

/**
 * ksmon_cpu_collect() - Thu thập số liệu CPU cho chu kỳ hiện tại
 *
 * Gọi mỗi giây từ delayed_work handler.
 * Tính delta so với lần trước để ra CPU usage %.
 *
 * Lấy thêm:
 * - IRQ count delta
 * - Context switch count (từ nr_context_switches_cpu() nếu có,
 *   hoặc tổng từ task_struct trong tracepoint - xem ksmon_sched.c)
 */
void ksmon_cpu_collect(void)
{
    int cpu;
    u64 irq_curr, irq_delta;

    for (cpu = 0; cpu < KSMON_MAX_CPUS && cpu < num_online_cpus(); cpu++) {
        struct cpu_info *ci = &g_ksmon.cpu[cpu];

        /* Lấy snapshot mới */
        take_cpu_snapshot(cpu, &ci->curr_snap);

        /* Tính CPU usage % */
        ci->usage_pct = calc_cpu_usage(&ci->prev_snap, &ci->curr_snap);

        /* Tính IRQ delta từ CPUTIME_IRQ + CPUTIME_SOFTIRQ (jiffies) */
        /* Không cần kstat_irqs_cpu() - dùng dữ liệu đã có trong snapshot */
        irq_curr  = ci->curr_snap.irq + ci->curr_snap.softirq;
        irq_delta = irq_curr - prev_irq_jiffies[cpu];
        ci->irq_count = irq_delta;

        /* Cập nhật baseline */
        prev_irq_jiffies[cpu] = irq_curr;
        ci->prev_snap = ci->curr_snap;

        pr_debug("ksmon_cpu: CPU%d usage=%u%% irq=%llu\n",
                 cpu, ci->usage_pct, ci->irq_count);
    }
}

/**
 * ksmon_cpu_usage_pct() - Trả về CPU usage % của lõi cpu
 *
 * @cpu: ID lõi (0..KSMON_MAX_CPUS-1)
 * Return: usage % (0..100), hoặc 0 nếu cpu không hợp lệ
 */
int ksmon_cpu_usage_pct(int cpu)
{
    if (cpu < 0 || cpu >= KSMON_MAX_CPUS)
        return 0;
    return (int)g_ksmon.cpu[cpu].usage_pct;
}
/*
 * LƯU Ý: Hàm nr_context_switches() không được EXPORT_SYMBOL trong kernel 6.12,
 * không thể gọi trực tiếp từ module ngoài.
 * Context switch đã được đếm per-CPU trong ksmon_sched_switch_handler()
 * thông qua g_ksmon.cpu[cpu].ctx_switches++ nên không cần hàm này.
 */
