// SPDX-License-Identifier: MIT
//
// M6: close the channels that bypass property spoofing.
//
// Four leaks survived M5:
//
//   /dev/socket/adbd     the socket file exists while init.svc.adbd says
//                        stopped. open() and stat() still reach it and
//                        access() returns EACCES instead of ENOENT.
//   @jdwp-control        abstract socket stays listable and connectable.
//   /proc/net/unix       prints both of the above by name.
//   /proc/modules        prints adbhide_kmod itself.
//
// Sequence output is filtered like netseq: remember seq->count on entry and
// restore it on return when the appended row names adbd, jdwp or our module.
// Path lookups are failed with -ENOENT for target uids only, so the owner of
// the phone keeps working adb.

#include <linux/module.h>
#include <linux/kprobes.h>
#include <linux/seq_file.h>
#include <linux/fs.h>
#include <linux/dcache.h>
#include <linux/path.h>
#include <linux/namei.h>
#include <linux/workqueue.h>
#include <linux/socket.h>
#include <linux/un.h>
#include <linux/kernel.h>
#include <linux/ptrace.h>
#include <linux/jiffies.h>
#include <linux/net.h>
#include <linux/string.h>
#include <linux/uaccess.h>
#include <linux/slab.h>
#include <asm/page.h>
#include <net/sock.h>
#include "adbhide.h"

/* Huawei/Honor run their own bridge daemon (hdbd) instead of adbd. Both are
 * handled; each name keeps its own inode so getdents/stat stay consistent. */
static const char *const sock_names[] = { "adbd", "hdbd" };
#define ABD_NSOCKS ARRAY_SIZE(sock_names)

static unsigned long sock_ino[ABD_NSOCKS];
static struct super_block *sock_sb[ABD_NSOCKS];
static struct delayed_work adbd_resolve_work;

static bool name_is(const char *s, size_t len, const char *want)
{
	size_t n = strlen(want);

	return len == n && memcmp(s, want, n) == 0;
}

static bool sock_name_is(const char *s, size_t len)
{
	int i;

	for (i = 0; i < ABD_NSOCKS; i++) {
		if (name_is(s, len, sock_names[i]))
			return true;
	}
	return false;
}

static bool sock_path_is(const char *path)
{
	char want[32];
	int i;

	if (!path)
		return false;
	for (i = 0; i < ABD_NSOCKS; i++) {
		snprintf(want, sizeof(want), "/dev/socket/%s", sock_names[i]);
		if (!strcmp(path, want))
			return true;
	}
	return false;
}

static bool inode_is_sock(struct inode *inode)
{
	int i;

	if (!inode)
		return false;
	for (i = 0; i < ABD_NSOCKS; i++) {
		if (sock_ino[i] && inode->i_ino == sock_ino[i] &&
		    (!sock_sb[i] || inode->i_sb == sock_sb[i]))
			return true;
	}
	return false;
}

/* ------------------------------------------------------------ hidden paths */

/*
 * Files listed in hide_paths are invisible to target uids: open() is failed
 * (any descriptor already created is closed), stat()/statx() return ENOENT and
 * readdir() drops the record. Matching walks the dentry names, so there is no
 * path building, no mount namespace and no per-app mount.
 */

#define AB_HIDE_MAX 8

struct ab_hide_rule {
	char full[160];
	char name[64];
	char parent[72];
	char grand[72];
};

static struct ab_hide_rule hide_rules[AB_HIDE_MAX];
static int hide_rule_count;

static char *hide_paths = "";
module_param(hide_paths, charp, 0444);
MODULE_PARM_DESC(hide_paths, "Comma-separated absolute paths hidden from target uids");

static void hide_rules_parse(void)
{
	char *buf, *cur;

	hide_rule_count = 0;
	if (!hide_paths || !*hide_paths)
		return;
	buf = kstrdup(hide_paths, GFP_KERNEL);
	if (!buf)
		return;

	cur = buf;
	while (cur && *cur && hide_rule_count < AB_HIDE_MAX) {
		char *comma = strchr(cur, ',');
		struct ab_hide_rule *r;
		char *last, *prev;

		if (comma)
			*comma = '\0';
		if (*cur != '/')
			goto next;

		r = &hide_rules[hide_rule_count];
		memset(r, 0, sizeof(*r));
		strscpy(r->full, cur, sizeof(r->full));

		last = strrchr(cur, '/');
		if (!last)
			goto next;
		strscpy(r->name, last + 1, sizeof(r->name));
		*last = '\0';

		prev = strrchr(cur, '/');
		if (prev) {
			strscpy(r->parent, prev + 1, sizeof(r->parent));
			*prev = '\0';
			{
				char *prev2 = strrchr(cur, '/');

				if (prev2)
					strscpy(r->grand, prev2 + 1, sizeof(r->grand));
			}
		}
		if (r->name[0] && r->parent[0])
			hide_rule_count++;
next:
		cur = comma ? comma + 1 : NULL;
	}
	kfree(buf);
	pr_info("adbhide_kmod: %d hidden path rule(s)\n", hide_rule_count);
}

static bool dentry_is_hidden(const struct dentry *d)
{
	int i;

	if (!d || !d->d_parent)
		return false;
	for (i = 0; i < hide_rule_count; i++) {
		const struct ab_hide_rule *r = &hide_rules[i];

		if (!name_is(d->d_name.name, d->d_name.len, r->name))
			continue;
		if (!name_is(d->d_parent->d_name.name, d->d_parent->d_name.len,
			     r->parent))
			continue;
		if (r->grand[0]) {
			if (!d->d_parent->d_parent)
				continue;
			if (!name_is(d->d_parent->d_parent->d_name.name,
				     d->d_parent->d_parent->d_name.len, r->grand))
				continue;
		}
		return true;
	}
	return false;
}

static bool path_is_hidden(const char *path)
{
	int i;

	if (!path)
		return false;
	for (i = 0; i < hide_rule_count; i++) {
		if (!strcmp(path, hide_rules[i].full))
			return true;
	}
	return false;
}

static bool name_is_hidden(const char *name)
{
	int i;

	for (i = 0; i < hide_rule_count; i++) {
		if (!strcmp(name, hide_rules[i].name))
			return true;
	}
	return false;
}

/* ------------------------------------------------- hidden path: open() */

/*
 * do_dentry_open() calls security_file_open() after the file is set up and
 * closes it again when the hook fails, so overriding a success here denies the
 * open without leaking a descriptor. Doing the same in vfs_open() would need
 * filp_close() from a kretprobe handler, which can sleep.
 */

struct fopen_data {
	bool hide;
};

static int file_open_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct fopen_data *d = (struct fopen_data *)ri->data;
	struct file *file = (struct file *)regs_get_kernel_argument(regs, 0);

	d->hide = false;
	if (!hide_rule_count)
		return 0;
	if (!adbhide_target_count() || !adbhide_uid_is_target(adbhide_uid_now()))
		return 0;
	if (!file || !file->f_path.dentry)
		return 0;
	d->hide = dentry_is_hidden(file->f_path.dentry);
	return 0;
}

static int file_open_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct fopen_data *d = (struct fopen_data *)ri->data;

	if (d->hide && (long)regs_return_value(regs) == 0) {
		regs_set_return_value(regs, -ENOENT);
		adbhide_counter_bump(CNT_SOCK_HIDDEN);
		adbhide_event_add("file", "hidden");
	}
	return 0;
}

static struct kretprobe file_open_krp = {
	.kp.symbol_name = "security_file_open",
	.entry_handler = file_open_entry,
	.handler = file_open_ret,
	.data_size = sizeof(struct fopen_data),
	.maxactive = 64,
};

static bool file_open_active;

/* ---------------------------------------------------------------- adbd file */

struct open_data {
	bool hit;
};

static int vfs_open_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct open_data *d = (struct open_data *)ri->data;
	struct path *path = (struct path *)regs_get_kernel_argument(regs, 0);

	d->hit = false;
	if (!adbhide_target_count())
		return 0;
	if (!adbhide_uid_is_target(adbhide_uid_now()))
		return 0;
	if (!path || !path->dentry || !path->dentry->d_parent)
		return 0;
	if (sock_name_is(path->dentry->d_name.name, path->dentry->d_name.len) &&
	    name_is(path->dentry->d_parent->d_name.name,
		    path->dentry->d_parent->d_name.len, "socket")) {
		d->hit = true;
		return 0;
	}
	return 0;
}

static int vfs_open_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct open_data *d = (struct open_data *)ri->data;

	if (d->hit && (long)regs_return_value(regs) < 0) {
		regs_set_return_value(regs, -ENOENT);
		adbhide_counter_bump(CNT_SOCK_HIDDEN);
		adbhide_event_add("sock", "adbd");
	}
	return 0;
}

static struct kretprobe vfs_open_krp = {
	.kp.symbol_name = "vfs_open",
	.entry_handler = vfs_open_entry,
	.handler = vfs_open_ret,
	.data_size = sizeof(struct open_data),
	.maxactive = 64,
};

struct stat_data {
	bool hit;
};

static bool socket_adbd_path(struct path *path)
{
	if (!path || !path->dentry || !path->dentry->d_parent)
		return false;
	if (!sock_name_is(path->dentry->d_name.name, path->dentry->d_name.len))
		return false;
	return name_is(path->dentry->d_parent->d_name.name,
		       path->dentry->d_parent->d_name.len, "socket");
}

/* 5.19+: vfs_statx(dfd, struct filename *filename, ...) */
static int vfs_statx_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct stat_data *d = (struct stat_data *)ri->data;
	struct filename *fn;

	d->hit = false;
	if (!adbhide_target_count())
		return 0;
	if (!adbhide_uid_is_target(adbhide_uid_now()))
		return 0;

	fn = (struct filename *)regs_get_kernel_argument(regs, 1);
	if (!fn || IS_ERR(fn) || !fn->name)
		return 0;
	if (path_is_hidden(fn->name) || sock_path_is(fn->name)) {
		d->hit = true;
		return 0;
	}
	return 0;
}

/* Fallback for kernels where vfs_statx is absent from kallsyms, and the
 * primary path on <5.19 where its filename argument is a user pointer. */
static int vfs_getattr_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct stat_data *d = (struct stat_data *)ri->data;
	struct path *path;

	d->hit = false;
	if (!adbhide_target_count())
		return 0;
	if (!adbhide_uid_is_target(adbhide_uid_now()))
		return 0;

	path = (struct path *)regs_get_kernel_argument(regs, 0);
	d->hit = socket_adbd_path(path) ||
		 (path && path->dentry && dentry_is_hidden(path->dentry));
	return 0;
}

static int stat_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct stat_data *d = (struct stat_data *)ri->data;

	if (d->hit) {
		regs_set_return_value(regs, -ENOENT);
		adbhide_counter_bump(CNT_SOCK_HIDDEN);
	}
	return 0;
}

static struct kretprobe vfs_statx_krp = {
	.kp.symbol_name = "vfs_statx",
	.entry_handler = vfs_statx_entry,
	.handler = stat_ret,
	.data_size = sizeof(struct stat_data),
	.maxactive = 64,
};

static struct kretprobe vfs_getattr_krp = {
	.kp.symbol_name = "vfs_getattr",
	.entry_handler = vfs_getattr_entry,
	.handler = stat_ret,
	.data_size = sizeof(struct stat_data),
	.maxactive = 64,
};

static bool stat_getattr_active;

/* access() goes through inode_permission; SELinux answers EACCES and the
 * detector reads that as "file exists". Turn it into ENOENT for the socket
 * inode only. */
struct perm_data {
	bool hit;
};

static int inode_permission_entry(struct kretprobe_instance *ri,
				  struct pt_regs *regs)
{
	struct perm_data *d = (struct perm_data *)ri->data;
	struct inode *inode = (struct inode *)regs_get_kernel_argument(regs, 1);

	d->hit = false;
	if (!inode)
		return 0;
	if (!adbhide_target_count() || !adbhide_uid_is_target(adbhide_uid_now()))
		return 0;
	if (!S_ISSOCK(inode->i_mode) || !inode_is_sock(inode))
		return 0;
	d->hit = true;
	return 0;
}

static int inode_permission_ret(struct kretprobe_instance *ri,
				struct pt_regs *regs)
{
	struct perm_data *d = (struct perm_data *)ri->data;

	if (d->hit && (long)regs_return_value(regs) == -EACCES) {
		regs_set_return_value(regs, -ENOENT);
		adbhide_counter_bump(CNT_SOCK_HIDDEN);
	}
	return 0;
}

static struct kretprobe inode_permission_krp = {
	.kp.symbol_name = "inode_permission",
	.entry_handler = inode_permission_entry,
	.handler = inode_permission_ret,
	.data_size = sizeof(struct perm_data),
	.maxactive = 64,
};

/* ---------------------------------------------------- /dev/socket 列表 */

/*
 * Hiding the inode alone leaves the "adbd" name in the getdents64 buffer, so a
 * detector sees a name without a matching stat(). Denying the whole listing is
 * a signal of its own, so drop just that record and keep the buffer otherwise
 * untouched.
 */
struct gd_data {
	void __user *buf;
	unsigned int count;
	bool hit;
};

static int gd_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct gd_data *d = (struct gd_data *)ri->data;

	d->hit = false;
	d->buf = NULL;
	d->count = 0;
	if (!adbhide_target_count())
		return 0;
	if (!adbhide_uid_is_target(adbhide_uid_now()))
		return 0;
	/* The arm64 syscall wrapper receives a pt_regs pointer, not the raw args. */
	{
		struct pt_regs *ur = (struct pt_regs *)regs_get_kernel_argument(regs, 0);

		if (!ur)
			return 0;
		d->buf = (void __user *)ur->regs[1];
		d->count = (unsigned int)ur->regs[2];
	}
	d->hit = d->buf && d->count >= 32 && d->count <= 262144;
	if (d->hit)
		adbhide_event_add("gd", "hit");
	return 0;
}

static int gd_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct gd_data *d = (struct gd_data *)ri->data;
	long n = (long)regs_return_value(regs);
	long off = 0, out = 0;
	unsigned char *tmp;
	bool changed = false;

	if (!d->hit || n <= 0 || (unsigned long)n > d->count)
		return 0;

	tmp = kmalloc(n, GFP_ATOMIC);
	if (!tmp)
		return 0;
	{
		unsigned long left;

		pagefault_disable();
		left = raw_copy_from_user(tmp, d->buf, n);
		pagefault_enable();
		if (left) {
			kfree(tmp);
			return 0;
		}
	}

	while (off + 19 <= n) {
		unsigned int reclen = tmp[off + 16] | (tmp[off + 17] << 8);
		const char *name = (const char *)(tmp + off + 19);

		if (reclen < 19 || off + reclen > n)
			break;
		if (sock_name_is(name, strlen(name)) || name_is_hidden(name)) {
			changed = true;
			off += reclen;
			continue;
		}
		if (out != off)
			memmove(tmp + out, tmp + off, reclen);
		out += reclen;
		off += reclen;
	}
	if (changed) {
		unsigned long left;

		pagefault_disable();
		left = raw_copy_to_user(d->buf, tmp, out);
		pagefault_enable();
		if (!left) {
			regs_set_return_value(regs, out);
			adbhide_counter_bump(CNT_SOCK_HIDDEN);
		}
	}
	kfree(tmp);
	return 0;
}

static struct kretprobe getdents_krp = {
	.kp.symbol_name = "__arm64_sys_getdents64",
	.entry_handler = gd_entry,
	.handler = gd_ret,
	.data_size = sizeof(struct gd_data),
	.maxactive = 32,
};

/* The compat syscall wrapper is not always in kallsyms (or is compiled out);
 * ksys_getdents64 takes plain arguments instead of a pt_regs pointer. */
static int gd_entry_direct(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct gd_data *d = (struct gd_data *)ri->data;

	d->hit = false;
	d->buf = NULL;
	d->count = 0;
	if (!adbhide_target_count())
		return 0;
	if (!adbhide_uid_is_target(adbhide_uid_now()))
		return 0;
	d->buf = (void __user *)regs_get_kernel_argument(regs, 1);
	d->count = (unsigned int)regs_get_kernel_argument(regs, 2);
	d->hit = d->buf && d->count >= 32 && d->count <= 262144;
	return 0;
}

static struct kretprobe ksys_getdents_krp = {
	.kp.symbol_name = "ksys_getdents64",
	.entry_handler = gd_entry_direct,
	.handler = gd_ret,
	.data_size = sizeof(struct gd_data),
	.maxactive = 32,
};

static bool getdents_direct_active;

/* ---------------------------------------------------- /dev/socket 列表 */


/* ---------------------------------------------------- sock_diag 套接字 */


/* ------------------------------------------------------------------ seq过滤 */

struct seq_data {
	struct seq_file *seq;
	size_t saved;
	bool hit;
};

static bool seq_has(struct seq_file *seq, size_t from, const char *needle)
{
	size_t n = strlen(needle);
	size_t i;

	if (!seq || !seq->buf || seq->count <= from)
		return false;
	if (seq->count - from < n)
		return false;
	for (i = from; i + n <= seq->count; i++)
		if (!memcmp(seq->buf + i, needle, n))
			return true;
	return false;
}

static int seq_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct seq_data *d = (struct seq_data *)ri->data;

	d->hit = false;
	if (!adbhide_target_count())
		return 0;
	if (!adbhide_uid_is_target(adbhide_uid_now()))
		return 0;
	d->seq = (struct seq_file *)regs_get_kernel_argument(regs, 0);
	d->saved = d->seq ? d->seq->count : 0;
	d->hit = d->seq != NULL;
	return 0;
}

static int unix_seq_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct seq_data *d = (struct seq_data *)ri->data;

	if (!d->hit)
		return 0;
	if (seq_has(d->seq, d->saved, "/adbd") ||
	    seq_has(d->seq, d->saved, "/hdbd") ||
	    seq_has(d->seq, d->saved, "jdwp-control")) {
		d->seq->count = d->saved;
		adbhide_counter_bump(CNT_UNIX_HIDDEN);
		adbhide_event_add("unix", "adbd/jdwp");
	}
	return 0;
}

static struct kretprobe unix_seq_krp = {
	.kp.symbol_name = "unix_seq_show",
	.entry_handler = seq_entry,
	.handler = unix_seq_ret,
	.data_size = sizeof(struct seq_data),
	.maxactive = 64,
};

static int mod_seq_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct seq_data *d = (struct seq_data *)ri->data;

	if (!d->hit)
		return 0;
	if (seq_has(d->seq, d->saved, "adbhide")) {
		d->seq->count = d->saved;
		adbhide_counter_bump(CNT_MOD_HIDDEN);
	}
	return 0;
}

static struct kretprobe mod_seq_krp = {
	.kp.symbol_name = "m_show",
	.entry_handler = seq_entry,
	.handler = mod_seq_ret,
	.data_size = sizeof(struct seq_data),
	.maxactive = 64,
};

/* ------------------------------------------------------- @jdwp-control link */

struct conn_data {
	bool hit;
	bool adbd;
};

static bool is_jdwp(struct sockaddr *addr, int addr_len)
{
	struct sockaddr_un *un = (struct sockaddr_un *)addr;

	if (!addr || addr->sa_family != AF_UNIX)
		return false;
	if (addr_len <= offsetof(struct sockaddr_un, sun_path))
		return false;
	if (un->sun_path[0] != '\0')
		return false;
	if (addr_len < offsetof(struct sockaddr_un, sun_path) + 13)
		return false;
	return !memcmp(un->sun_path + 1, "jdwp-control", 12);
}

/* The adbd socket is a filesystem path, not an abstract name. */
static bool is_adbd_sock(struct sockaddr *addr, int addr_len)
{
	struct sockaddr_un *un = (struct sockaddr_un *)addr;
	int i;

	if (!addr || addr->sa_family != AF_UNIX)
		return false;
	if (addr_len <= offsetof(struct sockaddr_un, sun_path))
		return false;
	if (un->sun_path[0] != '/')
		return false;
	if (addr_len < offsetof(struct sockaddr_un, sun_path) + 12)
		return false;
	if (memcmp(un->sun_path, "/dev/socket/", 12))
		return false;
	for (i = 0; i < ABD_NSOCKS; i++) {
		size_t n = strlen(sock_names[i]);

		if (addr_len >= offsetof(struct sockaddr_un, sun_path) + 12 + n &&
		    !memcmp(un->sun_path + 12, sock_names[i], n) &&
		    (addr_len == offsetof(struct sockaddr_un, sun_path) + 12 + n ||
		     un->sun_path[12 + n] == '\0'))
			return true;
	}
	return false;
}

static int connect_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct conn_data *d = (struct conn_data *)ri->data;
	struct sockaddr *addr = (struct sockaddr *)regs_get_kernel_argument(regs, 1);
	int len = (int)regs_get_kernel_argument(regs, 2);

	d->hit = false;
	d->adbd = false;
	if (!adbhide_target_count())
		return 0;
	if (!adbhide_uid_is_target(adbhide_uid_now()))
		return 0;
	if (is_jdwp(addr, len)) {
		d->hit = true;
	} else if (is_adbd_sock(addr, len)) {
		d->hit = true;
		d->adbd = true;
	}
	return 0;
}

static int connect_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct conn_data *d = (struct conn_data *)ri->data;

	long ret = (long)regs_return_value(regs);

	if (d->hit && (ret == 0 || (d->adbd && ret < 0))) {
		regs_set_return_value(regs, d->adbd ? -ENOENT : -ECONNREFUSED);
		adbhide_counter_bump(CNT_UNIX_HIDDEN);
		adbhide_event_add("unix", d->adbd ? "adbd-connect" : "jdwp-connect");
	}
	return 0;
}

static struct kretprobe stream_connect_krp = {
	.kp.symbol_name = "unix_stream_connect",
	.entry_handler = connect_entry,
	.handler = connect_ret,
	.data_size = sizeof(struct conn_data),
	.maxactive = 32,
};

static struct kretprobe dgram_connect_krp = {
	.kp.symbol_name = "unix_dgram_connect",
	.entry_handler = connect_entry,
	.handler = connect_ret,
	.data_size = sizeof(struct conn_data),
	.maxactive = 32,
};

/* SELinux denies connect() to /dev/socket/adbd inside security_socket_connect,
 * before the unix layer is reached. Rewrite that EACCES to ENOENT here. */
struct lsm_data {
	bool hit;
};

static int lsm_entry(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct lsm_data *d = (struct lsm_data *)ri->data;
	struct sockaddr *addr = (struct sockaddr *)regs_get_kernel_argument(regs, 1);
	int len = (int)regs_get_kernel_argument(regs, 2);

	d->hit = false;
	if (!adbhide_uid_is_target(adbhide_uid_now()))
		return 0;
	if (is_adbd_sock(addr, len))
		d->hit = true;
	return 0;
}

static int lsm_ret(struct kretprobe_instance *ri, struct pt_regs *regs)
{
	struct lsm_data *d = (struct lsm_data *)ri->data;

	if (d->hit) {
		regs_set_return_value(regs, -ENOENT);
		adbhide_counter_bump(CNT_SOCK_HIDDEN);
		adbhide_event_add("sock", "adbd-lsm");
	}
	return 0;
}

static struct kretprobe lsm_connect_krp = {
	.kp.symbol_name = "security_socket_connect",
	.entry_handler = lsm_entry,
	.handler = lsm_ret,
	.data_size = sizeof(struct lsm_data),
	.maxactive = 64,
};

/* ------------------------------------------------------------------ 生命周期 */

static void adbd_resolve(struct work_struct *w)
{
	static int tries;
	char path[32];
	int i, found = 0;

	for (i = 0; i < ABD_NSOCKS; i++) {
		struct path p;

		snprintf(path, sizeof(path), "/dev/socket/%s", sock_names[i]);
		if (kern_path(path, LOOKUP_FOLLOW, &p)) {
			continue;
		}
		{
			struct inode *inode = d_backing_inode(p.dentry);

			if (inode) {
				sock_ino[i] = inode->i_ino;
				sock_sb[i] = inode->i_sb;
				found++;
				pr_info("adbhide_kmod: %s inode %lu\n",
					sock_names[i], sock_ino[i]);
			}
		}
		path_put(&p);
	}
	if (!found && ++tries < 30)
		schedule_delayed_work(&adbd_resolve_work, 2 * HZ);
}

static bool sock_active;

int adbhide_sockets_init(void)
{
	int r;

	sock_active = true;
	hide_rules_parse();
	INIT_DELAYED_WORK(&adbd_resolve_work, adbd_resolve);
	schedule_delayed_work(&adbd_resolve_work, 0);

	r = register_kretprobe(&vfs_open_krp);
	if (r) {
		pr_warn("adbhide_kmod: vfs_open probe failed: %d\n", r);
		sock_active = false;
	}
	r = register_kretprobe(&vfs_statx_krp);
	if (r) {
		/* Some 6.12 GKI builds ship without vfs_statx in kallsyms. */
		int r2 = register_kretprobe(&vfs_getattr_krp);

		if (r2) {
			pr_warn("adbhide_kmod: stat probes failed: %d / %d\n", r, r2);
		} else {
			stat_getattr_active = true;
			pr_info("adbhide_kmod: vfs_statx unavailable (%d), using vfs_getattr\n", r);
		}
	}
	r = register_kretprobe(&inode_permission_krp);
	if (r)
		pr_warn("adbhide_kmod: inode_permission probe failed: %d\n", r);
	r = register_kretprobe(&unix_seq_krp);
	if (r)
		pr_warn("adbhide_kmod: unix_seq_show probe failed: %d\n", r);
	r = register_kretprobe(&mod_seq_krp);
	if (r)
		pr_warn("adbhide_kmod: m_show probe failed: %d\n", r);
	r = register_kretprobe(&getdents_krp);
	if (r) {
		int r2 = register_kretprobe(&ksys_getdents_krp);

		if (r2) {
			pr_warn("adbhide_kmod: getdents probes failed: %d / %d\n", r, r2);
		} else {
			getdents_direct_active = true;
			pr_info("adbhide_kmod: using ksys_getdents64 fallback\n");
		}
	}

	r = register_kretprobe(&stream_connect_krp);
	if (r)
		pr_warn("adbhide_kmod: unix_stream_connect probe failed: %d\n", r);
	r = register_kretprobe(&dgram_connect_krp);
	if (r)
		pr_warn("adbhide_kmod: unix_dgram_connect probe failed: %d\n", r);
	r = register_kretprobe(&lsm_connect_krp);
	if (r)
		pr_warn("adbhide_kmod: security_socket_connect probe failed: %d\n", r);
	if (hide_rule_count) {
		r = register_kretprobe(&file_open_krp);
		if (r) {
			pr_warn("adbhide_kmod: security_file_open probe failed: %d\n", r);
		} else {
			file_open_active = true;
			pr_info("adbhide_kmod: %d hidden path rule(s) active\n",
				hide_rule_count);
		}
	}

	pr_info("adbhide_kmod: socket hiding %s\n", sock_active ? "on" : "off");
	return sock_active ? 0 : -ENOENT;
}

void adbhide_sockets_exit(void)
{
	if (!sock_active)
		return;
	cancel_delayed_work_sync(&adbd_resolve_work);
	if (vfs_open_krp.kp.addr)
		unregister_kretprobe(&vfs_open_krp);
	if (stat_getattr_active && vfs_getattr_krp.kp.addr)
		unregister_kretprobe(&vfs_getattr_krp);
	if (vfs_statx_krp.kp.addr)
		unregister_kretprobe(&vfs_statx_krp);
	if (inode_permission_krp.kp.addr)
		unregister_kretprobe(&inode_permission_krp);
	if (unix_seq_krp.kp.addr)
		unregister_kretprobe(&unix_seq_krp);
	if (mod_seq_krp.kp.addr)
		unregister_kretprobe(&mod_seq_krp);
	if (getdents_krp.kp.addr)
		unregister_kretprobe(&getdents_krp);
	if (getdents_direct_active && ksys_getdents_krp.kp.addr)
		unregister_kretprobe(&ksys_getdents_krp);
	if (stream_connect_krp.kp.addr)
		unregister_kretprobe(&stream_connect_krp);
	if (dgram_connect_krp.kp.addr)
		unregister_kretprobe(&dgram_connect_krp);
	if (lsm_connect_krp.kp.addr)
		unregister_kretprobe(&lsm_connect_krp);
	if (file_open_active)
		unregister_kretprobe(&file_open_krp);
	sock_active = false;
}

int adbhide_sockets_active(void)
{
	return sock_active;
}

const char *adbhide_stat_hook(void)
{
	if (vfs_statx_krp.kp.addr)
		return "vfs_statx";
	if (stat_getattr_active && vfs_getattr_krp.kp.addr)
		return "vfs_getattr";
	return "off";
}

const char *adbhide_getdents_hook(void)
{
	if (getdents_krp.kp.addr)
		return "__arm64_sys_getdents64";
	if (getdents_direct_active && ksys_getdents_krp.kp.addr)
		return "ksys_getdents64";
	return "off";
}
