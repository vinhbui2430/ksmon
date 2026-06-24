// SPDX-License-Identifier: GPL-2.0-only
/*
 * ksmon_sched.c - Theo doi scheduler qua tracepoint sched_switch
 *
 * VAN DE VOI KERNEL 6.12 RPi:
 * ==============================
 * register_trace_sched_switch() yeu cau kernel export symbol
 * __tracepoint_sched_switch qua EXPORT_TRACEPOINT_SYMBOL_GPL.
 * Kernel RPi 6.12 khong export symbol nay -> loi modpost.
 *
 * GIAI PHAP:
 * ===========
 * Dung for_each_kernel_tracepoint() de tim tracepoint tai runtime,
 * sau do dung tracepoint_probe_register() de dang ky handler.
 * Cach nay KHONG can exported symbol, hoat dong tren moi kernel version.
 *
 * RANG BUOC ATOMIC CONTEXT:
 * ==========================
 * Handler chay trong preemption-disabled context.
 * KHONG sleep, KHONG mutex, KHONG I2C!
 * Chi spinlock va thao tac nhanh.
 *
 * Tac gia: Sinh vien HDH - Raspberry Pi 4 Model B
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/sched.h>
#include <linux/sched/clock.h>   /* sched_clock() */
#include <linux/spinlock.h>
#include <linux/string.h>
#include <linux/tracepoint.h>    /* for_each_kernel_tracepoint, tracepoint_probe_register */

#include "ksmon.h"

/* Con tro toi tracepoint struct (tim tai runtime, khong can exported symbol) */
static struct tracepoint *ksmon_sched_switch_tp = NULL;

/* =========================================================
 * HAM NOI BO: Tim hoac tao entry trong task_table
 * ========================================================= */

static struct task_stat *find_or_alloc_task_stat(pid_t pid, const char *comm)
{
    int i;
    int free_slot = -1;

    for (i = 0; i < KSMON_MAX_TASKS; i++) {
        if (g_ksmon.task_table[i].is_active &&
            g_ksmon.task_table[i].pid == pid)
            return &g_ksmon.task_table[i];

        if (!g_ksmon.task_table[i].is_active && free_slot == -1)
            free_slot = i;
    }

    if (free_slot == -1)
        return NULL;

    g_ksmon.task_table[free_slot].pid            = pid;
    g_ksmon.task_table[free_slot].total_runtime  = 0;
    g_ksmon.task_table[free_slot].last_switch_ns = 0;
    g_ksmon.task_table[free_slot].switch_count   = 0;
    g_ksmon.task_table[free_slot].last_cpu       = -1;
    g_ksmon.task_table[free_slot].is_active      = true;

    /* strscpy thay the strlcpy (da bi xoa tu kernel 6.8) */
    strscpy(g_ksmon.task_table[free_slot].comm, comm, TASK_COMM_LEN);

    if (g_ksmon.task_count < KSMON_MAX_TASKS)
        g_ksmon.task_count++;

    return &g_ksmon.task_table[free_slot];
}

/* =========================================================
 * TRACEPOINT HANDLER
 * ATOMIC CONTEXT: KHONG sleep, KHONG mutex, KHONG I2C!
 * ========================================================= */

static void ksmon_sched_switch_handler(void *data, bool preempt,
                                        struct task_struct *prev,
                                        struct task_struct *next,
                                        unsigned int prev_state)
{
    struct task_stat *prev_stat, *next_stat;
    u64 now_ns;
    int cpu;
    unsigned long flags;

    /*
     * sched_clock(): lay thoi gian nhanh, khong can lock phan cung.
     * Chinh xac hon ktime_get_ns() trong atomic context.
     */
    now_ns = sched_clock();
    cpu    = smp_processor_id();

    /* spin_lock_irqsave: disable IRQ tren CPU hien tai tranh deadlock */
    spin_lock_irqsave(&g_ksmon.task_lock, flags);

    /* ---- Xu ly task PREV (vua bi switch OUT) ---- */
    prev_stat = find_or_alloc_task_stat(prev->pid, prev->comm);
    if (prev_stat) {
        if (prev_stat->last_switch_ns > 0 &&
            now_ns > prev_stat->last_switch_ns)
            prev_stat->total_runtime += (now_ns - prev_stat->last_switch_ns);
        prev_stat->switch_count++;
        prev_stat->last_cpu       = cpu;
        prev_stat->last_switch_ns = 0; /* Khong con running */
    }

    /* ---- Xu ly task NEXT (sap duoc switch IN) ---- */
    next_stat = find_or_alloc_task_stat(next->pid, next->comm);
    if (next_stat) {
        next_stat->last_switch_ns = now_ns;
        next_stat->last_cpu       = cpu;
    }

    spin_unlock_irqrestore(&g_ksmon.task_lock, flags);

    /* Tang context switch counter cua CPU nay */
    if (cpu < KSMON_MAX_CPUS)
        g_ksmon.cpu[cpu].ctx_switches++;
}

/* =========================================================
 * TIM TRACEPOINT TAI RUNTIME
 * ========================================================= */

/**
 * tp_finder() - Callback cua for_each_kernel_tracepoint()
 *
 * Duoc goi cho moi tracepoint trong kernel.
 * Tim tracepoint ten "sched_switch" va luu con tro lai.
 *
 * Day la key insight: for_each_kernel_tracepoint() DUOC export
 * (EXPORT_SYMBOL_GPL), con __tracepoint_sched_switch thi KHONG
 * duoc export tren RPi kernel 6.12.
 */
static void tp_finder(struct tracepoint *tp, void *priv)
{
    if (!strcmp(tp->name, "sched_switch"))
        ksmon_sched_switch_tp = tp;
}

/* =========================================================
 * PUBLIC API
 * ========================================================= */

int ksmon_sched_init(void)
{
    int ret;

    pr_info("ksmon_sched: Searching for sched_switch tracepoint...\n");

    /* Khoi tao */
    spin_lock_init(&g_ksmon.task_lock);
    memset(g_ksmon.task_table, 0, sizeof(g_ksmon.task_table));
    g_ksmon.task_count    = 0;
    ksmon_sched_switch_tp = NULL;

    /*
     * for_each_kernel_tracepoint(): duyet tat ca tracepoints trong kernel.
     * - Duoc EXPORT_SYMBOL_GPL nen module dung duoc.
     * - Goi tp_finder() cho moi tracepoint.
     * - Sau khi xong, ksmon_sched_switch_tp tro toi "sched_switch".
     *
     * Day la cach chuan de tim tracepoint khi EXPORT_TRACEPOINT_SYMBOL_GPL
     * khong co san trong kernel build cu the.
     */
    for_each_kernel_tracepoint(tp_finder, NULL);

    if (!ksmon_sched_switch_tp) {
        pr_err("ksmon_sched: sched_switch tracepoint not found!\n");
        return -ENOENT;
    }

    pr_info("ksmon_sched: Found sched_switch at %p, registering...\n",
            ksmon_sched_switch_tp);

    /*
     * tracepoint_probe_register(): dang ky handler qua struct tracepoint*.
     * Khong can __tracepoint_sched_switch symbol duoc export.
     * Hoat dong tuong duong register_trace_sched_switch() nhung portable hon.
     */
    ret = tracepoint_probe_register(ksmon_sched_switch_tp,
                                    ksmon_sched_switch_handler,
                                    NULL);
    if (ret) {
        pr_err("ksmon_sched: tracepoint_probe_register failed: %d\n", ret);
        return ret;
    }

    pr_info("ksmon_sched: sched_switch tracepoint registered OK\n");
    return 0;
}

void ksmon_sched_exit(void)
{
    pr_info("ksmon_sched: Unregistering sched_switch tracepoint\n");

    if (ksmon_sched_switch_tp) {
        tracepoint_probe_unregister(ksmon_sched_switch_tp,
                                    ksmon_sched_switch_handler,
                                    NULL);
        ksmon_sched_switch_tp = NULL;
    }

    /*
     * BUOC QUAN TRONG: cho tat ca CPU hoan thanh handler dang chay.
     * Khong co buoc nay -> use-after-free khi module code bi xoa.
     */
    tracepoint_synchronize_unregister();

    pr_info("ksmon_sched: Tracepoint unregistered cleanly\n");
}

void ksmon_sched_get_top_task(struct task_stat *out_task)
{
    int i;
    u64 max_runtime = 0;
    unsigned long flags;

    if (!out_task)
        return;

    memset(out_task, 0, sizeof(*out_task));
    strscpy(out_task->comm, "idle", TASK_COMM_LEN);

    spin_lock_irqsave(&g_ksmon.task_lock, flags);

    for (i = 0; i < KSMON_MAX_TASKS; i++) {
        if (!g_ksmon.task_table[i].is_active)
            continue;
        if (g_ksmon.task_table[i].pid == 0)
            continue; /* Bo qua idle task */
        if (g_ksmon.task_table[i].total_runtime > max_runtime) {
            max_runtime = g_ksmon.task_table[i].total_runtime;
            *out_task   = g_ksmon.task_table[i];
        }
    }

    spin_unlock_irqrestore(&g_ksmon.task_lock, flags);
}
