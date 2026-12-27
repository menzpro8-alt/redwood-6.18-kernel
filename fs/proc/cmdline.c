// SPDX-License-Identifier: GPL-2.0
#include <linux/cred.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/slab.h>
#include <linux/string.h>
#include <linux/uidgid.h>
#include "internal.h"

static char *sanitized_command_line;

struct cmdline_replace {
	const char *old_str;
	const char *new_str;
};

static const struct cmdline_replace cmdline_replacements[] __initconst = {
	{ "androidboot.verifiedbootstate=orange", "androidboot.verifiedbootstate=green" },
	{ "androidboot.verifiedbootstate=yellow", "androidboot.verifiedbootstate=green" },
	{ "androidboot.verifiedbootstate=red", "androidboot.verifiedbootstate=green" },
	{ "androidboot.vbmeta.device_state=unlocked", "androidboot.vbmeta.device_state=locked" },
	{ "androidboot.flash.locked=0", "androidboot.flash.locked=1" },
	{ "androidboot.veritymode=disabled", "androidboot.veritymode=enforcing" },
	{ "androidboot.veritymode=eio", "androidboot.veritymode=enforcing" },
	{ "androidboot.veritymode=logging", "androidboot.veritymode=enforcing" },
	{ "androidboot.warranty_bit=1", "androidboot.warranty_bit=0" },
};

static char * __init build_sanitized_cmdline(const char *src)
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

	for (i = 0; i < ARRAY_SIZE(cmdline_replacements); i++) {
		const char *old_s = cmdline_replacements[i].old_str;
		const char *new_s = cmdline_replacements[i].new_str;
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

static int cmdline_proc_show(struct seq_file *m, void *v)
{
	if (current_uid().val >= 10000 && sanitized_command_line)
		seq_puts(m, sanitized_command_line);
	else
		seq_puts(m, saved_command_line);
	seq_putc(m, '\n');
	return 0;
}

static int __init proc_cmdline_init(void)
{
	struct proc_dir_entry *pde;

	sanitized_command_line = build_sanitized_cmdline(saved_command_line);

	pde = proc_create_single("cmdline", 0, NULL, cmdline_proc_show);
	pde_make_permanent(pde);
	pde->size = saved_command_line_len + 1;
	return 0;
}
fs_initcall(proc_cmdline_init);
