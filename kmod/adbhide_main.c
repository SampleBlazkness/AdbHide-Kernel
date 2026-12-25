// SPDX-License-Identifier: MIT
//
// AdbHide-Kernel — kernel-level ADB hiding.
//
// M2: read-only probes. Nothing here changes a syscall result yet; the module
// only reports what target apps actually touch, so M3 can hook the right place.

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/proc_fs.h>
#include <linux/seq_file.h>
#include <linux/utsname.h>
#include <linux/spinlock.h>
#include <linux/ktime.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include "adbhide.h"

/* filp_open() and kern_path() live in the VFS namespace on GKI kernels. */
MODULE_IMPORT_NS(VFS_internal_I_am_really_a_filesystem_and_am_NOT_a_driver);

char adbhide_targets[512] = "";
module_param_string(target_uids, adbhide_targets, sizeof(adbhide_targets), 0400);
MODULE_PARM_DESC(target_uids, "Comma separated app uids to watch");

static struct adbhide_event events[ADBHIDE_MAX_EVENTS];
static unsigned int ev_head;
static unsigned int ev_count;
static unsigned int ev_overwritten;
static u64 ev_next_seq;
static DEFINE_SPINLOCK(ev_lock);

void adbhide_event_add(const char *tag, const char *action, const char *name)
{
	struct adbhide_event *e;
	unsigned long flags;
	u32 uid = adbhide_uid_now();

	adbhide_hits_bump(uid);
	spin_lock_irqsave(&ev_lock, flags);
	e = &events[ev_head];
	e->seq = ++ev_next_seq;
	e->ts_ns = ktime_get_ns();
	e->uid = uid;
	e->pid = (u32)task_tgid_nr(current);
	strscpy(e->tag, tag, sizeof(e->tag));
	strscpy(e->action, action, sizeof(e->action));
	strscpy(e->name, name, sizeof(e->name));
	strscpy(e->comm, current->comm, sizeof(e->comm));
	ev_head = (ev_head + 1) % ADBHIDE_MAX_EVENTS;
	if (ev_count < ADBHIDE_MAX_EVENTS)
		ev_count++;
	else
		ev_overwritten++;
	spin_unlock_irqrestore(&ev_lock, flags);
}

unsigned int adbhide_event_count(void)
{
	return ev_count;
}

static void seq_print_events(struct seq_file *m)
{
	unsigned int i, start;

	seq_printf(m, "events count=%u next_seq=%llu overwritten=%u\n",
		   ev_count, ev_next_seq, ev_overwritten);
	if (!ev_count)
		return;

	start = (ev_count == ADBHIDE_MAX_EVENTS) ? ev_head : 0;
	for (i = 0; i < ev_count; i++) {
		const struct adbhide_event *e =
			&events[(start + i) % ADBHIDE_MAX_EVENTS];
		seq_printf(m,
			   "  ev seq=%llu ts=%llu uid=%u pid=%u comm=%s tag=%s action=%s name=%s\n",
			   e->seq, e->ts_ns, e->uid, e->pid, e->comm,
			   e->tag, e->action, e->name);
	}
}

static int adbhide_proc_show(struct seq_file *m, void *v)
{
	int i, n = adbhide_target_count();

	seq_printf(m, "adbhide_kmod %s\n", ADBHIDE_KVER);
	seq_printf(m, "kernel %s\n", init_uts_ns.name.release);
	seq_puts(m, "mode probe\n");

	seq_printf(m, "targets %d:", n);
	for (i = 0; i < n; i++)
		seq_printf(m, " %u", adbhide_target_at(i));
	seq_putc(m, '\n');
	for (i = 0; i < n; i++)
		seq_printf(m, "hits uid=%u events=%u\n",
			   adbhide_target_at(i), adbhide_hit_at(i));

	seq_printf(m, "probes %s=%s %s=%s\n",
		   adbhide_probe_names[0], adbhide_probe_ok[0] ? "ok" : "failed",
		   adbhide_probe_names[1], adbhide_probe_ok[1] ? "ok" : "failed");

	seq_printf(m, "counters prop_open=%u tcp_read=%u tcp6_read=%u redirect=%u net_hidden=%u sock_hidden=%u unix_hidden=%u mod_hidden=%u\n",
		   adbhide_counter_get(CNT_PROP_OPEN),
		   adbhide_counter_get(CNT_TCP_READ),
		   adbhide_counter_get(CNT_TCP6_READ),
		   adbhide_counter_get(CNT_REDIRECT),
		   adbhide_counter_get(CNT_NET_HIDDEN),
		   adbhide_counter_get(CNT_SOCK_HIDDEN),
		   adbhide_counter_get(CNT_UNIX_HIDDEN),
		   adbhide_counter_get(CNT_MOD_HIDDEN));

	seq_printf(m, "redirect %s\n", adbhide_redirect_active() ? "active" : "off");
	seq_printf(m, "netseq %s\n", adbhide_netseq_active() ? "active" : "off");
	{
		unsigned int pb, pk, pe;

		adbhide_props_stats(&pb, &pk, &pe);
		seq_printf(m, "stat_hook %s\n", adbhide_stat_hook());
		seq_printf(m, "getdents_hook %s\n", adbhide_getdents_hook());
		seq_printf(m, "props blobs=%u patched=%u/%u\n", pb, pk, pe);
	}

	seq_print_events(m);
	return 0;
}

/* Live uid list update: sync.sh resolves package names and writes them here,
 * so a newly installed detector takes effect without reloading the module. */
static ssize_t adbhide_uids_write(struct file *file, const char __user *ubuf,
				  size_t len, loff_t *ppos)
{
	char buf[512];
	size_t n = len < sizeof(buf) - 1 ? len : sizeof(buf) - 1;
	size_t i;
	int parsed;

	if (len == 0)
		return 0;
	if (copy_from_user(buf, ubuf, n))
		return -EFAULT;
	buf[n] = '\0';
	for (i = 0; i < n; i++) {
		if (buf[i] == '\n' || buf[i] == ' ' || buf[i] == '\t')
			buf[i] = ',';
	}
	parsed = adbhide_parse_targets(buf);
	pr_info("adbhide_kmod: target list updated (%d uids)\n", parsed);
	return len;
}

static int adbhide_uids_show(struct seq_file *m, void *v)
{
	int i, n = adbhide_target_count();

	for (i = 0; i < n; i++)
		seq_printf(m, "%u\n", adbhide_target_at(i));
	return 0;
}

static int adbhide_uids_open(struct inode *inode, struct file *file)
{
	return single_open(file, adbhide_uids_show, NULL);
}

static const struct proc_ops adbhide_uids_ops = {
	.proc_open = adbhide_uids_open,
	.proc_read = seq_read,
	.proc_write = adbhide_uids_write,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};

static int adbhide_proc_open(struct inode *inode, struct file *file)
{
	return single_open(file, adbhide_proc_show, NULL);
}

static const struct proc_ops adbhide_proc_ops = {
	.proc_open = adbhide_proc_open,
	.proc_read = seq_read,
	.proc_lseek = seq_lseek,
	.proc_release = single_release,
};

/*
 * KNOWN EXPOSURE (accepted 2026-10-18): sysfs is generated by the kernel, so
 * /sys/module/adbhide_kmod remains visible to every uid even though
 * /proc/modules is filtered for target uids. kernfs has no per-read hook, so
 * this cannot be hidden without patching the kernel; a neutral module name is
 * the only mitigation. Revisit if a detector starts matching /sys/module.
 */
static int __init adbhide_init(void)
{
	int n;

	n = adbhide_parse_targets(adbhide_targets);
	if (n <= 0)
		pr_warn("adbhide_kmod: no target uids given (target_uids=)\n");

	adbhide_probes_register();
	adbhide_props_init();
	adbhide_netseq_init();
	adbhide_vma_init();
	adbhide_sockets_init();

	if (!proc_create("adbhide_kmod", 0400, NULL, &adbhide_proc_ops))
		pr_warn("adbhide_kmod: /proc entry not created\n");
	if (!proc_create("adbhide_uids", 0600, NULL, &adbhide_uids_ops))
		pr_warn("adbhide_kmod: /proc/adbhide_uids not created\n");

	pr_info("adbhide_kmod %s loaded (targets=%d)\n", ADBHIDE_KVER, n);
	return 0;
}

static void __exit adbhide_exit(void)
{
	remove_proc_entry("adbhide_uids", NULL);
	remove_proc_entry("adbhide_kmod", NULL);
	adbhide_sockets_exit();
	adbhide_vma_exit();
	adbhide_netseq_exit();
	adbhide_props_exit();
	adbhide_probes_unregister();
	pr_info("adbhide_kmod unloaded\n");
}

module_init(adbhide_init);
module_exit(adbhide_exit);

MODULE_LICENSE("Dual MIT/GPL");
MODULE_AUTHOR("Blazkness");
MODULE_DESCRIPTION("Kernel-level ADB hiding for selected apps (probe stage)");
MODULE_VERSION(ADBHIDE_KVER);
