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
	{ 0xd272d446, "__x86_return_thunk" },
	{ 0x39817072, "misc_deregister" },
	{ 0x092a35a2, "_copy_from_user" },
	{ 0x7b4f235c, "dma_buf_get" },
	{ 0xd272d446, "__stack_chk_fail" },
	{ 0xe36d0a35, "dma_buf_vmap" },
	{ 0xaeb80711, "dma_buf_put" },
	{ 0xe4de56b4, "__ubsan_handle_load_invalid_value" },
	{ 0x53a01c7a, "dma_buf_vunmap" },
	{ 0xd272d446, "__fentry__" },
	{ 0x0b0257b7, "misc_register" },
	{ 0xe8213e80, "_printk" },
	{ 0xc773217c, "module_layout" },
};

static const u32 ____version_ext_crcs[]
__used __section("__version_ext_crcs") = {
	0xd272d446,
	0x39817072,
	0x092a35a2,
	0x7b4f235c,
	0xd272d446,
	0xe36d0a35,
	0xaeb80711,
	0xe4de56b4,
	0x53a01c7a,
	0xd272d446,
	0x0b0257b7,
	0xe8213e80,
	0xc773217c,
};
static const char ____version_ext_names[]
__used __section("__version_ext_names") =
	"__x86_return_thunk\0"
	"misc_deregister\0"
	"_copy_from_user\0"
	"dma_buf_get\0"
	"__stack_chk_fail\0"
	"dma_buf_vmap\0"
	"dma_buf_put\0"
	"__ubsan_handle_load_invalid_value\0"
	"dma_buf_vunmap\0"
	"__fentry__\0"
	"misc_register\0"
	"_printk\0"
	"module_layout\0"
;

MODULE_INFO(depends, "");


MODULE_INFO(srcversion, "AA45C73250ECFF6D85A64D5");
