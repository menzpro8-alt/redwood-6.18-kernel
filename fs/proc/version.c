// SPDX-License-Identifier: GPL-2.0
#include <linux/cred.h>
#include <linux/fs.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/string.h>
#include <linux/uidgid.h>
#include <linux/utsname.h>
#include "internal.h"

static int version_proc_show(struct seq_file *m, void *v)
{
	if (current_uid().val >= 10000) {
		char rel[__NEW_UTS_LEN + 1];
		char *p;

		strscpy(rel, utsname()->release, sizeof(rel));
		p = strstr(rel, "-Suvkernel");
		if (p)
			strscpy(p, "-4k", sizeof(rel) - (p - rel));

		seq_printf(m,
			"%s version %s (android-build@abfarm-us-west1-c-0001) (Android clang version 22.0.2, LLD 22.0.2) %s\n",
			utsname()->sysname, rel, utsname()->version);
		return 0;
	}

	seq_printf(m, linux_proc_banner,
		utsname()->sysname,
		utsname()->release,
		utsname()->version);
	return 0;
}

static int __init proc_version_init(void)
{
	struct proc_dir_entry *pde;

	pde = proc_create_single("version", 0, NULL, version_proc_show);
	pde_make_permanent(pde);
	return 0;
}
fs_initcall(proc_version_init);
