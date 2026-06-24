#include <linux/module.h>
#include <linux/export-internal.h>
#include <linux/compiler.h>

MODULE_INFO(name, KBUILD_MODNAME);

__visible struct module __this_module
__section(".gnu.linkonce.this_module") = {
	.name = KBUILD_MODNAME,
	.init = init_module,
#ifdef CONFIG_MODULE_UNLOAD
	.exit = cleanup_module,
#endif
	.arch = MODULE_ARCH_INIT,
};



static const struct modversion_info ____versions[]
__used __section("__versions") = {
	{ 0xb2588d72, "platform_device_put" },
	{ 0x55aaac85, "ssd1306_is_ready" },
	{ 0x21685f27, "tracepoint_probe_unregister" },
	{ 0xc02283c8, "gpiod_set_value" },
	{ 0xc60d0620, "__num_online_cpus" },
	{ 0xb58aeaab, "kernel_cpustat" },
	{ 0x31c95f6e, "proc_create" },
	{ 0x656e4a6e, "snprintf" },
	{ 0x97c01003, "seq_lseek" },
	{ 0x34db050b, "_raw_spin_lock_irqsave" },
	{ 0x341dbfa3, "__per_cpu_offset" },
	{ 0xe94986d6, "sched_clock" },
	{ 0x92997ed8, "_printk" },
	{ 0xf0fdf6cb, "__stack_chk_fail" },
	{ 0xb2fcb56d, "queue_delayed_work_on" },
	{ 0x476b165a, "sized_strscpy" },
	{ 0x6091797f, "synchronize_rcu" },
	{ 0x5500c3f1, "platform_device_unregister" },
	{ 0xb6c4379f, "system_percpu_wq" },
	{ 0xf6a0ddd2, "thermal_zone_get_temp" },
	{ 0x2317e5fa, "platform_device_add" },
	{ 0x1a67a0dc, "platform_device_alloc" },
	{ 0xd35cce70, "_raw_spin_unlock_irqrestore" },
	{ 0xe83d3e09, "ssd1306_flush" },
	{ 0xdcb764ad, "memset" },
	{ 0x6246a629, "synchronize_rcu_tasks_trace" },
	{ 0xe2d5255a, "strcmp" },
	{ 0x40c7247c, "si_meminfo" },
	{ 0xd7125d28, "seq_read" },
	{ 0x9fa7184a, "cancel_delayed_work_sync" },
	{ 0x1ff371e9, "devm_gpiod_get" },
	{ 0x88866a4e, "remove_proc_entry" },
	{ 0xb43f9365, "ktime_get" },
	{ 0xaea52813, "seq_printf" },
	{ 0x3681b4ba, "thermal_zone_get_zone_by_name" },
	{ 0xffeedf6a, "delayed_work_timer_fn" },
	{ 0x4eb28135, "single_release" },
	{ 0xf9ddb5d9, "timer_init_key" },
	{ 0x2063d6df, "ssd1306_clear" },
	{ 0xc2d1130f, "ssd1306_draw_string" },
	{ 0xc45335f7, "single_open" },
	{ 0x21066e98, "for_each_kernel_tracepoint" },
	{ 0x867a8807, "tracepoint_probe_register" },
	{ 0xecfaf3c9, "module_layout" },
};

MODULE_INFO(depends, "rpi4_ssd1306");


MODULE_INFO(srcversion, "978C620ECDB422B1AD6BCAD");
