/* SPDX-License-Identifier: MIT */
#ifndef ADBHIDE_H
#define ADBHIDE_H

#include <linux/types.h>
#include <linux/version.h>
#include <linux/cred.h>
#include <linux/sched.h>

/*
 * Kernel API compatibility matrix, checked against the ACK branches for every
 * supported KMI (android12-5.10 .. android16-6.12) and the OnePlus PGZ110
 * 5.10.236 vendor tree:
 *
 *   5.10            inode_permission(inode, mask)
 *                   vfs_statx(dfd, const char __user *filename, ...)
 *                   kmap()/kunmap(); no vm_flags_set()
 *   5.12+           inode_permission(idmap, inode, mask) -> inode is arg 1
 *   5.11+           kmap_local_page()/kunmap_local()
 *   6.1+            vfs_statx(dfd, struct filename *filename, ...)
 *                   vm_flags_set()
 *   6.6/6.12        mnt_userns renamed to mnt_idmap; still arg 0, inode arg 1
 *
 * Keep version decisions here; callers use the ADBHIDE_* feature macros.
 */
#define ADBHIDE_KVER_GE(a, b, c) \
	(LINUX_VERSION_CODE >= KERNEL_VERSION(a, b, c))

#define ADBHIDE_HAS_KMAP_LOCAL_PAGE ADBHIDE_KVER_GE(5, 11, 0)
#define ADBHIDE_HAS_VM_FLAGS_SET ADBHIDE_KVER_GE(6, 1, 0)
#define ADBHIDE_VFS_STATX_TAKES_FILENAME ADBHIDE_KVER_GE(6, 1, 0)

#if ADBHIDE_KVER_GE(5, 12, 0)
#define ADBHIDE_PERM_INODE_ARG 1
#else
#define ADBHIDE_PERM_INODE_ARG 0
#endif

/* 5.10..6.12: kmap_local_page()/kunmap_local() arrived in 5.11. */
#if ADBHIDE_HAS_KMAP_LOCAL_PAGE
#define adbhide_kmap_local(page) kmap_local_page(page)
#define adbhide_kunmap_local(addr) kunmap_local(addr)
#else
#define adbhide_kmap_local(page) kmap(page)
#define adbhide_kunmap_local(addr) kunmap(addr)
#endif

/* Android 6.1 GKI backports the const vm_flags API together with vm_flags_set(). */
#if ADBHIDE_HAS_VM_FLAGS_SET
#define adbhide_vm_flags_set(vma, flags) vm_flags_set(vma, flags)
#else
#define adbhide_vm_flags_set(vma, flags) ((vma)->vm_flags |= (flags))
#endif

#ifndef ADBHIDE_KVER
#define ADBHIDE_KVER      "unknown"
#endif
#define ADBHIDE_MAX_UIDS  64
#define ADBHIDE_MAX_EVENTS 512

struct adbhide_event {
	u64 seq;
	u64 ts_ns;
	u32 uid;
	u32 pid;
	char tag[12];
	char action[12];
	char name[40];
	char comm[16];
};

/* uids.c */
int adbhide_parse_targets(const char *spec);
int adbhide_target_count(void);
u32 adbhide_target_at(int idx);
int adbhide_uid_index(u32 uid);
bool adbhide_uid_is_target(u32 uid);
u32 adbhide_uid_now(void);
void adbhide_hits_reset(void);
void adbhide_hits_bump(u32 uid);
u32 adbhide_hit_at(int idx);

enum adbhide_counter {
	CNT_PROP_OPEN = 0,
	CNT_TCP_READ,
	CNT_TCP6_READ,
	CNT_REDIRECT,
	CNT_NET_HIDDEN,
	CNT_SOCK_HIDDEN,
	CNT_UNIX_HIDDEN,
	CNT_MOD_HIDDEN,
	CNT_MAX,
};

void adbhide_counter_bump(enum adbhide_counter c);
u32 adbhide_counter_get(enum adbhide_counter c);

/* adbhide_main.c */
void adbhide_event_add(const char *tag, const char *action, const char *name);
unsigned int adbhide_event_count(void);

/* adbhide_probes.c */
extern bool adbhide_probe_ok[2];
extern const char *const adbhide_probe_names[2];

int adbhide_probes_register(void);
void adbhide_probes_unregister(void);

/* adbhide_netseq.c (M4) */
int adbhide_netseq_init(void);
void adbhide_netseq_exit(void);
int adbhide_netseq_active(void);

/* adbhide_sockets.c (M6) */
int adbhide_sockets_init(void);
void adbhide_sockets_exit(void);
int adbhide_sockets_active(void);

/* adbhide_vma.c (M4) */
int adbhide_vma_init(void);
void adbhide_vma_exit(void);

/* adbhide_props.c (M3) */
int adbhide_props_init(void);
void adbhide_props_exit(void);
int adbhide_redirect_active(void);
const char *adbhide_stat_hook(void);
const char *adbhide_getdents_hook(void);
void adbhide_props_stats(unsigned int *blobs, unsigned int *patched, unsigned int *expected);

#endif
