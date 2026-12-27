// SPDX-License-Identifier: GPL-2.0
/*
 * /proc/bootconfig - Extra boot configuration
 */
#include <linux/cred.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/printk.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/bootconfig.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uidgid.h>

static char *saved_boot_config;
static char *sanitized_boot_config;

struct bootcfg_replace {
	const char *old_str;
	const char *new_str;
};

static const struct bootcfg_replace bootcfg_replacements[] __initconst = {
	{ "androidboot.verifiedbootstate = \"orange\"", "androidboot.verifiedbootstate = \"green\"" },
	{ "androidboot.verifiedbootstate = \"yellow\"", "androidboot.verifiedbootstate = \"green\"" },
	{ "androidboot.verifiedbootstate = \"red\"", "androidboot.verifiedbootstate = \"green\"" },
	{ "androidboot.vbmeta.device_state = \"unlocked\"", "androidboot.vbmeta.device_state = \"locked\"" },
	{ "androidboot.flash.locked = \"0\"", "androidboot.flash.locked = \"1\"" },
	{ "androidboot.veritymode = \"disabled\"", "androidboot.veritymode = \"enforcing\"" },
	{ "androidboot.veritymode = \"eio\"", "androidboot.veritymode = \"enforcing\"" },
	{ "androidboot.veritymode = \"logging\"", "androidboot.veritymode = \"enforcing\"" },
	{ "androidboot.verifiedbootstate=orange", "androidboot.verifiedbootstate=green" },
	{ "androidboot.vbmeta.device_state=unlocked", "androidboot.vbmeta.device_state=locked" },
	{ "androidboot.flash.locked=0", "androidboot.flash.locked=1" },
	{ "androidboot.veritymode=disabled", "androidboot.veritymode=enforcing" },
	{ "androidboot.veritymode=eio", "androidboot.veritymode=enforcing" },
};

static char * __init build_sanitized_bootcfg(const char *src)
{
	size_t alloc_size = strlen(src) + 256;
	char *buf = kzalloc(alloc_size, GFP_KERNEL);
	char *tmp = kzalloc(alloc_size, GFP_KERNEL);
	size_t i;

	if (!buf || !tmp) {
		kfree(buf);
		kfree(tmp);
		return NULL;
	}

	strscpy(buf, src, alloc_size);

	for (i = 0; i < ARRAY_SIZE(bootcfg_replacements); i++) {
		const char *old_s = bootcfg_replacements[i].old_str;
		const char *new_s = bootcfg_replacements[i].new_str;
		size_t old_len = strlen(old_s);
		size_t new_len = strlen(new_s);
		const char *p = buf;
		char *dst = tmp;
		size_t rem = alloc_size - 1;
		const char *match;

		while ((match = strstr(p, old_s)) != NULL) {
			size_t prefix = match - p;

			if (prefix > rem)
				prefix = rem;
			memcpy(dst, p, prefix);
			dst += prefix;
			rem -= prefix;

			if (new_len <= rem) {
				memcpy(dst, new_s, new_len);
				dst += new_len;
				rem -= new_len;
			}
			p = match + old_len;
		}
		strscpy(dst, p, rem + 1);
		strscpy(buf, tmp, alloc_size);
	}

	kfree(tmp);
	return buf;
}

#ifdef CONFIG_KSU_SUSFS_SPOOF_CMDLINE_OR_BOOTCONFIG
extern struct static_key_false susfs_is_fake_cmdline_or_bootconfig_buffer_set;
extern void susfs_spoof_cmdline_or_bootconfig(struct seq_file *m);
#endif

static int boot_config_proc_show(struct seq_file *m, void *v)
{
#ifdef CONFIG_KSU_SUSFS_SPOOF_CMDLINE_OR_BOOTCONFIG
	if (static_branch_likely(&susfs_is_fake_cmdline_or_bootconfig_buffer_set)) {
		if (saved_boot_config) {
			susfs_spoof_cmdline_or_bootconfig(m);
			return 0;
		}
	}
#endif
	if (current_uid().val >= 10000 && sanitized_boot_config)
		seq_puts(m, sanitized_boot_config);
	else if (saved_boot_config)
		seq_puts(m, saved_boot_config);
	return 0;
}

/* Rest size of buffer */
#define rest(dst, end) ((end) > (dst) ? (end) - (dst) : 0)

/* Return the needed total length if @size is 0 */
static int __init copy_xbc_key_value_list(char *dst, size_t size)
{
	struct xbc_node *leaf, *vnode;
	char *key, *end = dst + size;
	const char *val;
	char q;
	int ret = 0;

	key = kzalloc(XBC_KEYLEN_MAX, GFP_KERNEL);
	if (!key)
		return -ENOMEM;

	xbc_for_each_key_value(leaf, val) {
		ret = xbc_node_compose_key(leaf, key, XBC_KEYLEN_MAX);
		if (ret < 0)
			break;
		ret = snprintf(dst, rest(dst, end), "%s = ", key);
		if (ret < 0)
			break;
		dst += ret;
		vnode = xbc_node_get_child(leaf);
		if (vnode) {
			xbc_array_for_each_value(vnode, val) {
				if (strchr(val, '"'))
					q = '\'';
				else
					q = '"';
				ret = snprintf(dst, rest(dst, end), "%c%s%c%s",
					q, val, q, xbc_node_is_array(vnode) ? ", " : "\n");
				if (ret < 0)
					goto out;
				dst += ret;
			}
		} else {
			ret = snprintf(dst, rest(dst, end), "\"\"\n");
			if (ret < 0)
				break;
			dst += ret;
		}
	}
	if (cmdline_has_extra_options() && ret >= 0 && boot_command_line[0]) {
		ret = snprintf(dst, rest(dst, end), "# Parameters from bootloader:\n# %s\n",
			       boot_command_line);
		if (ret > 0)
			dst += ret;
	}
out:
	kfree(key);

	return ret < 0 ? ret : dst - (end - size);
}

static int __init proc_boot_config_init(void)
{
	int len;

	len = copy_xbc_key_value_list(NULL, 0);
	if (len < 0)
		return len;

	if (len > 0) {
		saved_boot_config = kzalloc(len + 1, GFP_KERNEL);
		if (!saved_boot_config)
			return -ENOMEM;

		len = copy_xbc_key_value_list(saved_boot_config, len + 1);
		if (len < 0) {
			kfree(saved_boot_config);
			return len;
		}
		sanitized_boot_config = build_sanitized_bootcfg(saved_boot_config);
	}

	proc_create_single("bootconfig", 0, NULL, boot_config_proc_show);

	return 0;
}
fs_initcall(proc_boot_config_init);
