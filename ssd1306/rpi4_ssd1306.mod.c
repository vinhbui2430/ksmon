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

KSYMTAB_FUNC(ssd1306_clear, "_gpl", "");
KSYMTAB_FUNC(ssd1306_draw_pixel, "_gpl", "");
KSYMTAB_FUNC(ssd1306_draw_char, "_gpl", "");
KSYMTAB_FUNC(ssd1306_draw_string, "_gpl", "");
KSYMTAB_FUNC(ssd1306_flush, "_gpl", "");
KSYMTAB_FUNC(ssd1306_is_ready, "_gpl", "");

SYMBOL_CRC(ssd1306_clear, 0x2063d6df, "_gpl");
SYMBOL_CRC(ssd1306_draw_pixel, 0x88c6684a, "_gpl");
SYMBOL_CRC(ssd1306_draw_char, 0xe41c0886, "_gpl");
SYMBOL_CRC(ssd1306_draw_string, 0xc2d1130f, "_gpl");
SYMBOL_CRC(ssd1306_flush, 0xe83d3e09, "_gpl");
SYMBOL_CRC(ssd1306_is_ready, 0x55aaac85, "_gpl");

static const struct modversion_info ____versions[]
__used __section("__versions") = {
	{ 0x4dfa8d4b, "mutex_lock" },
	{ 0xdcb764ad, "memset" },
	{ 0x3213f038, "mutex_unlock" },
	{ 0x19d81384, "i2c_transfer_buffer_flags" },
	{ 0xf0fdf6cb, "__stack_chk_fail" },
	{ 0x3d995928, "_dev_err" },
	{ 0x9d39fc37, "i2c_register_driver" },
	{ 0x3d4fd226, "i2c_del_driver" },
	{ 0x11e52b22, "kmalloc_caches" },
	{ 0xa96c7aac, "__kmalloc_cache_noprof" },
	{ 0x4829a47e, "memcpy" },
	{ 0xf561d14d, "i2c_transfer" },
	{ 0x037a0cba, "kfree" },
	{ 0x213d8de7, "_dev_warn" },
	{ 0x7f8c8ce2, "_dev_info" },
	{ 0x8792c986, "devm_kmalloc" },
	{ 0xcefb0c9f, "__mutex_init" },
	{ 0xecfaf3c9, "module_layout" },
};

MODULE_INFO(depends, "");

MODULE_ALIAS("i2c:ssd1306-custom");
MODULE_ALIAS("of:N*T*Chdh,ssd1306-custom");
MODULE_ALIAS("of:N*T*Chdh,ssd1306-customC*");

MODULE_INFO(srcversion, "FEF9E2EA6CCDD778CE4C14A");
