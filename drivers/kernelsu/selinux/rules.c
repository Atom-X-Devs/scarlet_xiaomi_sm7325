#include <linux/sched/mm.h>

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0)
#define SELINUX_POLICY_INSTEAD_SELINUX_SS
#endif

#define ALL NULL

#if ((!defined(KSU_COMPAT_USE_SELINUX_STATE)) || LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0))
extern int avc_ss_reset(u32 seqno);
#else
extern int avc_ss_reset(struct selinux_avc *avc, u32 seqno);
#endif
// reset avc cache table, otherwise the new rules will not take effect if already denied
static void reset_avc_cache(u32 seqno)
{
	extern void selnl_notify_policyload(u32 seqno);
#if ((!defined(KSU_COMPAT_USE_SELINUX_STATE)) || LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0))
	avc_ss_reset(seqno);
	selnl_notify_policyload(seqno);
	selinux_status_update_policyload(seqno);
#else
	struct selinux_avc *avc = selinux_state.avc;
	avc_ss_reset(avc, seqno);
	selnl_notify_policyload(seqno);
	selinux_status_update_policyload(&selinux_state, seqno);
#endif
	selinux_xfrm_notify_policyload();
}

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 10, 0)

// redundant for selinux apply, it already locks itself.
// this is just so we wont be step on our own feet on
// some work before apply (see: handle_sepolicy)
static DEFINE_MUTEX(selinux_rules_mutex);

#if defined(KSU_COMPAT_USE_SELINUX_STATE)
static struct policydb *get_policydb(void)
{
	return &selinux_state.ss->policydb;
}
static u32 get_latest_granting_inc(void)
{
	selinux_state.ss->latest_granting++;
	return selinux_state.ss->latest_granting;
}
static int ksu_security_load_policy(void *data, size_t len)
{
	return security_load_policy(&selinux_state, data, len);
}
#else /* ! KSU_COMPAT_USE_SELINUX_STATE */
static struct policydb *get_policydb(void)
{
	return &policydb;
}
static u32 get_latest_granting_inc(void)
{
	extern u32 latest_granting __weak;
	if (!&latest_granting)
		return 0;	
	latest_granting++;
	return latest_granting;
}
static int ksu_security_load_policy(void *data, size_t len)
{
	return security_load_policy(data, len);
}
#endif /* ! KSU_COMPAT_USE_SELINUX_STATE */

// override if kallsyms_all
#if !defined(KSU_COMPAT_USE_SELINUX_STATE) && defined(CONFIG_KALLSYMS_ALL)
static noinline u32 ksym_get_latest_granting_inc(void)
{
	static bool initialized = false;
	static u32 *granting = nullptr;
	if (!initialized) {
		granting = (u32 *)kallsyms_lookup_name("latest_granting");
		initialized = true;
	}

	if (!granting)
		return 0;

	(*granting)++;
	return *granting;
}
#define get_latest_granting_inc ksym_get_latest_granting_inc
#endif

// see ksu_dup_sepolicy, basically android's bullshit
static void fixup_policydb_netlink_config(const struct policydb *db, void *data, size_t len)
{
	constexpr size_t kConfigOff = 20;
	if (!(len >= kConfigOff + sizeof(u32)))
		return;

	u32 *config_ptr = (u32 *)((uintptr_t)data + kConfigOff);
#ifdef POLICYDB_CONFIG_ANDROID_NETLINK_ROUTE
	if (db->android_netlink_route) {
		pr_info("adding POLICYDB_CONFIG_ANDROID_NETLINK_ROUTE\n");
		*config_ptr |= POLICYDB_CONFIG_ANDROID_NETLINK_ROUTE;
	}
#endif
#ifdef POLICYDB_CONFIG_ANDROID_NETLINK_GETNEIGH
	if (db->android_netlink_getneigh) {
		pr_info("adding POLICYDB_CONFIG_ANDROID_NETLINK_GETNEIGH\n");
		*config_ptr |= POLICYDB_CONFIG_ANDROID_NETLINK_GETNEIGH;
	}
#endif
}

// serialize_policydb, https://github.com/tiann/KernelSU/pull/4148
static void *__serialize_policydb(struct policydb *db, size_t *len)
{
	size_t capacity, prev_len = 0;

	// Some device policy db seems not marking type itself in type_attr_map_array
	// policydb_read() adds each type to its own attribute map, so db->len may be smaller
	// preserve one ebitmap entry for this condition to avoid trigger -EINVAL
	capacity = *len + (size_t)db->p_types.nprim * (sizeof(u32) + sizeof(u64));

	for (;;) {
		void *data = kvmalloc(capacity, GFP_KERNEL); // kvmalloc
		struct policy_file fp = { .data = data, .len = capacity };
		size_t written;
		int ret;

		if (!data) {
			pr_err("alloc policy buffer len %zu\n", capacity);
			return ERR_PTR(-ENOMEM);
		}

		ret = policydb_write(db, &fp);
		written = capacity - fp.len;
		if (!ret) {
			fixup_policydb_netlink_config(db, data, written); // ^^
			*len = written;
			return data;
		}
		kvfree(data);

		// put_entry() returns -EINVAL on a short buffer. Stop if a larger buffer made no progress
		if (ret != -EINVAL || written <= prev_len || capacity > SIZE_MAX / 2) {
			pr_err("sepolicy: policydb_write: %d\n", ret);
			return ERR_PTR(ret);
		}
		prev_len = written;
		capacity *= 2;
	}
}
DEFINE_SCOPE_EXIT(policydb_destroy, struct policydb *);
#endif // < 5.10

static int apply_kernelsu_rules_fn(void *ptr)
{
	struct policydb *db = ptr;

	ksu_type(db, KERNEL_SU_DOMAIN, "domain");
	ksu_permissive(db, KERNEL_SU_DOMAIN);
	ksu_typeattribute(db, KERNEL_SU_DOMAIN, "mlstrustedsubject");
	ksu_typeattribute(db, KERNEL_SU_DOMAIN, "netdomain");
	ksu_typeattribute(db, KERNEL_SU_DOMAIN, "bluetoothdomain");

	// Create unconstrained file type
	ksu_type(db, KERNEL_SU_FILE, "file_type");
	ksu_typeattribute(db, KERNEL_SU_FILE, "mlstrustedobject");
	ksu_allow(db, "domain", KERNEL_SU_FILE, ALL, ALL);

	// allow all!
	ksu_allow(db, KERNEL_SU_DOMAIN, ALL, ALL, ALL);

	// allow us do any ioctl
	if (db->policyvers >= POLICYDB_VERSION_XPERMS_IOCTL) {
		ksu_allowxperm(db, KERNEL_SU_DOMAIN, ALL, "blk_file", ALL);
		ksu_allowxperm(db, KERNEL_SU_DOMAIN, ALL, "fifo_file", ALL);
		ksu_allowxperm(db, KERNEL_SU_DOMAIN, ALL, "chr_file", ALL);
		ksu_allowxperm(db, KERNEL_SU_DOMAIN, ALL, "file", ALL);
	}

	// our ksud triggered by init
	ksu_allow(db, "init", KERNEL_SU_DOMAIN, ALL, ALL);

	// restored from https://github.com/tiann/KernelSU/pull/3031 
	ksu_allow(db, "init", "adb_data_file", "file", ALL);
	ksu_allow(db, "init", "adb_data_file", "dir", ALL); // #1289

	// copied from Magisk rules
	// suRights
	ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "dir", "search");
	ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "dir", "read");
	ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "file", "open");
	ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "file", "read");
	ksu_allow(db, "servicemanager", KERNEL_SU_DOMAIN, "process", "getattr");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "process", "sigchld");

	// allowLog
	ksu_allow(db, "logd", KERNEL_SU_DOMAIN, "dir", "search");
	ksu_allow(db, "logd", KERNEL_SU_DOMAIN, "file", "read");
	ksu_allow(db, "logd", KERNEL_SU_DOMAIN, "file", "open");
	ksu_allow(db, "logd", KERNEL_SU_DOMAIN, "file", "getattr");

	// dumpsys, send fd
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fd", "use");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fifo_file", "write");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fifo_file", "read");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fifo_file", "open");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "fifo_file", "getattr");

	// use memfd created by su domain
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "memfd_file", "execute");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "memfd_file", "getattr");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "memfd_file", "map");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "memfd_file", "read");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "memfd_file", "write");

	// bootctl
	ksu_allow(db, "hwservicemanager", KERNEL_SU_DOMAIN, "dir", "search");
	ksu_allow(db, "hwservicemanager", KERNEL_SU_DOMAIN, "file", "read");
	ksu_allow(db, "hwservicemanager", KERNEL_SU_DOMAIN, "file", "open");
	ksu_allow(db, "hwservicemanager", KERNEL_SU_DOMAIN, "process", "getattr");

	// Allow all binder transactions
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "binder", ALL);

	// Let logd get root process attr
	ksu_allow(db, "logd", KERNEL_SU_DOMAIN, "process", "getattr");

	// Allow system server kill su process
	ksu_allow(db, "system_server", KERNEL_SU_DOMAIN, "process", "getpgid");
	ksu_allow(db, "system_server", KERNEL_SU_DOMAIN, "process", "sigkill");

	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "read");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "write");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "connectto");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "getopt");
	ksu_allow(db, "domain", KERNEL_SU_DOMAIN, "unix_stream_socket", "getattr");

	return 0;
}

void apply_kernelsu_rules()
{
	struct policydb *db;

	if (!getenforce()) {
		pr_info("SELinux permissive or disabled, apply rules!\n");
	}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0)
	struct selinux_policy *pol, *old_pol;
	mutex_lock(&selinux_state.policy_mutex);
	old_pol = rcu_dereference_protected(selinux_state.policy, lockdep_is_held(&selinux_state.policy_mutex));
	pol = ksu_dup_sepolicy(old_pol);
	if (IS_ERR(pol)) {
		pr_err("failed to dup selinux_policy: %ld\n", PTR_ERR(pol));
		goto out_unlock;
	}
	db = &pol->policydb;

	apply_kernelsu_rules_fn((void *)db);

	if (ksu_update_sepolicy_len(db, &old_pol->policydb)) {
		ksu_destroy_sepolicy(pol);
		goto out_unlock;
	}

	pol->latest_granting = old_pol->latest_granting + 1;
	rcu_assign_pointer(selinux_state.policy, pol);
	synchronize_rcu();
	ksu_destroy_sepolicy(old_pol);

	reset_avc_cache(pol->latest_granting);
out_unlock:
	mutex_unlock(&selinux_state.policy_mutex);
#else
	unsigned int nofs_flags;

	lock_guard(mutex, &selinux_rules_mutex);
	db = get_policydb();

	/**
	 * this is here so we do NOT get lost:
	 *
	 * 1. shallow snapshot and serialize original db -> in_data
	 * 2. allocate new db and parse in_data -> new_db (policydb_read)
	 * 3. do our shit on new_db
	 * 4. serialize new_db -> out_data
	 * 5. verify if db is still db, if not, retry from 1
	 * 6. security_load_policy, load out_data (new_db, see: 4)
	 * ^ for any other failure, just fallback to hotpatch.
	 */
retry:;	// WARNING: unlimited retries :p
	scope_once() {
		size_t len = db->len;
		uint64_t snapshot = chibihash64(db, sizeof(*db), 0);
		// replacement window start
		void *in_data = __serialize_policydb(db, &len);
		if (IS_ERR(in_data))
			break;

		scope_exit(kvfree, in_data);
		struct policydb *new_db = kvzalloc(sizeof(*new_db), GFP_KERNEL);
		if (!new_db)
			break;

		scope_exit(kvfree, new_db);

		struct policy_file fp = { .data = in_data, .len = len };
		if (!!policydb_read(new_db, &fp))
			break;

		scope_exit(policydb_destroy, new_db);
		new_db->len = len;
		apply_kernelsu_rules_fn((void *)new_db);

		// see ksu_update_sepolicy_len
		size_t out_len = new_db->len;
		if (new_db->te_avtab.nel > db->te_avtab.nel)
			out_len += (new_db->te_avtab.nel - db->te_avtab.nel) * (sizeof(struct avtab_key) + sizeof(struct avtab_datum));

		void *out_data = __serialize_policydb(new_db, &out_len);
		if (IS_ERR(out_data))
			break;

		scope_exit(kvfree, out_data);

		/**
		 * this will not fully eliminate the window still though so hmmm
		 * ig for now fully relying on selinux itself while other cpus are spinning is still better
		 * verify and load policy inside pause machine? its using rwlock so it should work
		 * for now, just just rery, fallback to pause_machine for any other failure, best-effort basically.
		 * ref: https://github.com/tiann/KernelSU/commit/2bf6d88e92203802a07330f8063a998a247cea5f
		 */
		uint64_t verify = chibihash64(db, sizeof(*db), 0);
		if (snapshot != verify) {
			pr_info("sepolicy: db changed during dup! retry! snapshot: 0x%llx verify: 0x%llx\n", snapshot, verify);
			goto retry;
		}

		// load new db, replacement window ends
		if (!!ksu_security_load_policy(out_data, out_len))
			break;

		pr_info("sepolicy: policydb consistent! hash: 0x%llx \n", verify);
		pr_info("sepolicy: security_load_policy ok (%zu -> %zu bytes)\n", len, out_len);
		return; // security_load_policy already resets cache
	}
	pr_info("sepolicy: fallback to pause_machine\n");

	nofs_flags = memalloc_nofs_save();
	pause_machine(apply_kernelsu_rules_fn, (void *)db);
	memalloc_nofs_restore(nofs_flags);

	smp_mb();
	reset_avc_cache(get_latest_granting_inc());
#endif
}

#define KSU_SEPOLICY_MAX_BATCH_SIZE (8U * 1024U * 1024U)
#define KSU_SEPOLICY_MAX_ARGS 5

struct sepol_data {
	u32 cmd;
	u32 subcmd;
};

struct sepol_batch_cursor {
	const u8 *cur;
	const u8 *end;
};

static size_t sepol_remaining(const struct sepol_batch_cursor *cursor)
{
	return (size_t)(cursor->end - cursor->cur);
}

static int sepol_read_cmd_header(struct sepol_batch_cursor *cursor, struct sepol_data *header)
{
	if (sepol_remaining(cursor) < sizeof(*header)) {
		return -EINVAL;
	}

	memcpy(header, cursor->cur, sizeof(*header));
	cursor->cur += sizeof(*header);

	return 0;
}

static int sepol_read_string(struct sepol_batch_cursor *cursor, const char **out)
{
	u32 len;
	const char *str;

	if (sepol_remaining(cursor) < sizeof(len)) {
		return -EINVAL;
	}

	memcpy(&len, cursor->cur, sizeof(len));
	cursor->cur += sizeof(len);

	if (len >= sepol_remaining(cursor)) {
		return -EINVAL;
	}

	str = (const char *)cursor->cur;
	if (memchr(str, '\0', len) != NULL || str[len] != '\0') {
		return -EINVAL;
	}

	cursor->cur += len + 1;
	if (len == 0) {
		*out = ALL;
		return 0;
	}

	*out = str;
	return 0;
}

static int sepol_require_not_all(const char *value, const char *name)
{
	if (value != ALL) {
		return 0;
	}

	pr_err("sepol: %s cannot be ALL.\n", name);
	return -EINVAL;
}

static int sepol_expected_argc(u32 cmd)
{
	switch (cmd) {
	case KSU_SEPOLICY_CMD_NORMAL_PERM:
		return 4;
	case KSU_SEPOLICY_CMD_XPERM:
		return 5;
	case KSU_SEPOLICY_CMD_TYPE_STATE:
		return 1;
	case KSU_SEPOLICY_CMD_TYPE:
	case KSU_SEPOLICY_CMD_TYPE_ATTR:
		return 2;
	case KSU_SEPOLICY_CMD_ATTR:
		return 1;
	case KSU_SEPOLICY_CMD_TYPE_TRANSITION:
		return 5;
	case KSU_SEPOLICY_CMD_TYPE_CHANGE:
		return 4;
	case KSU_SEPOLICY_CMD_GENFSCON:
		return 3;
	default:
		return -EINVAL;
	}
}

static int apply_one_sepolicy_cmd(struct policydb *db, const struct sepol_data *header, const char **args)
{
	bool success = false;
	int ret;

	switch (header->cmd) {
	case KSU_SEPOLICY_CMD_NORMAL_PERM:
		if (header->subcmd == KSU_SEPOLICY_SUBCMD_NORMAL_PERM_ALLOW) {
			success = ksu_allow(db, args[0], args[1], args[2], args[3]);
		} else if (header->subcmd == KSU_SEPOLICY_SUBCMD_NORMAL_PERM_DENY) {
			success = ksu_deny(db, args[0], args[1], args[2], args[3]);
		} else if (header->subcmd == KSU_SEPOLICY_SUBCMD_NORMAL_PERM_AUDITALLOW) {
			success = ksu_auditallow(db, args[0], args[1], args[2], args[3]);
		} else if (header->subcmd == KSU_SEPOLICY_SUBCMD_NORMAL_PERM_DONTAUDIT) {
			success = ksu_dontaudit(db, args[0], args[1], args[2], args[3]);
		} else {
			pr_err("sepol: unknown subcmd: %d\n", header->subcmd);
		}
		return success ? 0 : -EINVAL;

	case KSU_SEPOLICY_CMD_XPERM:
		ret = sepol_require_not_all(args[3], "operation");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[4], "perm_set");
		if (ret < 0) {
			return ret;
		}

		if (header->subcmd == KSU_SEPOLICY_SUBCMD_XPERM_ALLOW) {
			success = ksu_allowxperm(db, args[0], args[1], args[2], args[4]);
		} else if (header->subcmd == KSU_SEPOLICY_SUBCMD_XPERM_AUDITALLOW) {
			success = ksu_auditallowxperm(db, args[0], args[1], args[2], args[4]);
		} else if (header->subcmd == KSU_SEPOLICY_SUBCMD_XPERM_DONTAUDIT) {
			success = ksu_dontauditxperm(db, args[0], args[1], args[2], args[4]);
		} else {
			pr_err("sepol: unknown subcmd: %d\n", header->subcmd);
		}
		return success ? 0 : -EINVAL;

	case KSU_SEPOLICY_CMD_TYPE_STATE:
		ret = sepol_require_not_all(args[0], "type");
		if (ret < 0) {
			return ret;
		}

		if (header->subcmd == KSU_SEPOLICY_SUBCMD_TYPE_STATE_PERMISSIVE) {
			success = ksu_permissive(db, args[0]);
		} else if (header->subcmd == KSU_SEPOLICY_SUBCMD_TYPE_STATE_ENFORCE) {
			success = ksu_enforce(db, args[0]);
		} else {
			pr_err("sepol: unknown subcmd: %d\n", header->subcmd);
		}
		return success ? 0 : -EINVAL;

	case KSU_SEPOLICY_CMD_TYPE:
	case KSU_SEPOLICY_CMD_TYPE_ATTR:
		ret = sepol_require_not_all(args[0], "type");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[1], "attribute");
		if (ret < 0) {
			return ret;
		}

		if (header->cmd == KSU_SEPOLICY_CMD_TYPE) {
			success = ksu_type(db, args[0], args[1]);
		} else {
			success = ksu_typeattribute(db, args[0], args[1]);
		}
		if (!success) {
			pr_err("sepol: %d failed.\n", header->cmd);
			return -EINVAL;
		}
		return 0;

	case KSU_SEPOLICY_CMD_ATTR:
		ret = sepol_require_not_all(args[0], "attribute");
		if (ret < 0) {
			return ret;
		}

		if (!ksu_attribute(db, args[0])) {
			pr_err("sepol: %d failed.\n", header->cmd);
			return -EINVAL;
		}
		return 0;

	case KSU_SEPOLICY_CMD_TYPE_TRANSITION: {
		const char *object = ALL;

		ret = sepol_require_not_all(args[0], "src");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[1], "tgt");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[2], "cls");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[3], "default_type");
		if (ret < 0) {
			return ret;
		}

		object = args[4];

		success = ksu_type_transition(db, args[0], args[1], args[2], args[3], object);
		return success ? 0 : -EINVAL;
	}

	case KSU_SEPOLICY_CMD_TYPE_CHANGE:
		ret = sepol_require_not_all(args[0], "src");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[1], "tgt");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[2], "cls");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[3], "default_type");
		if (ret < 0) {
			return ret;
		}

		if (header->subcmd == KSU_SEPOLICY_SUBCMD_TYPE_CHANGE_CHANGE) {
			success = ksu_type_change(db, args[0], args[1], args[2], args[3]);
		} else if (header->subcmd == KSU_SEPOLICY_SUBCMD_TYPE_CHANGE_MEMBER) {
			success = ksu_type_member(db, args[0], args[1], args[2], args[3]);
		} else {
			pr_err("sepol: unknown subcmd: %d\n", header->subcmd);
		}
		return success ? 0 : -EINVAL;

	case KSU_SEPOLICY_CMD_GENFSCON:
		ret = sepol_require_not_all(args[0], "name");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[1], "path");
		if (ret < 0) {
			return ret;
		}
		ret = sepol_require_not_all(args[2], "context");
		if (ret < 0) {
			return ret;
		}

		if (!ksu_genfscon(db, args[0], args[1], args[2])) {
			pr_err("sepol: %d failed.\n", header->cmd);
			return -EINVAL;
		}
		return 0;

	default:
		pr_err("sepol: unknown cmd: %d\n", header->cmd);
		return -EINVAL;
	}
}

#if LINUX_VERSION_CODE >= KERNEL_VERSION(5, 10, 0)
int handle_sepolicy(void __user *user_data, u64 data_len)
{
	struct selinux_policy *pol, *old_pol;
	struct policydb *db;
	struct sepol_batch_cursor cursor;
	u8 *payload;
	int ret;
	int success_cmd_count;
	u32 cmd_index;

	if (!user_data || !data_len) {
		return -EINVAL;
	}

	if (data_len > KSU_SEPOLICY_MAX_BATCH_SIZE) {
		return -E2BIG;
	}

	payload = kvmalloc((size_t)data_len, GFP_KERNEL);
	if (!payload) {
		return -ENOMEM;
	}

	if (copy_from_user(payload, user_data, (size_t)data_len)) {
		ret = -EFAULT;
		goto out_free;
	}

	if (!getenforce()) {
		pr_info("SELinux permissive or disabled when handle policy!\n");
	}

	mutex_lock(&selinux_state.policy_mutex);

	old_pol = rcu_dereference_protected(selinux_state.policy, lockdep_is_held(&selinux_state.policy_mutex));
	pol = ksu_dup_sepolicy(old_pol);
	if (IS_ERR(pol)) {
		ret = PTR_ERR(pol);
		pr_err("ksu_dup_sepolicy err: %d\n", ret);
		goto out_unlock;
	}
	db = &pol->policydb;

	cursor.cur = payload;
	cursor.end = payload + (size_t)data_len;

	ret = 0;
	success_cmd_count = 0;
	cmd_index = 0;
	while (cursor.cur < cursor.end) {
		struct sepol_data header;
		const char *args[KSU_SEPOLICY_MAX_ARGS] = { 0 };
		int expected_argc;
		u32 arg_index;

		ret = sepol_read_cmd_header(&cursor, &header);
		if (ret < 0) {
			pr_err("sepol: failed to read cmd header #%u.\n", cmd_index);
			goto out_drop_new_policy;
		}

		expected_argc = sepol_expected_argc(header.cmd);
		if (expected_argc < 0 || expected_argc > KSU_SEPOLICY_MAX_ARGS) {
			ret = -EINVAL;
			pr_err("sepol: invalid cmd header #%u.\n", cmd_index);
			goto out_drop_new_policy;
		}

		for (arg_index = 0; arg_index < (u32)expected_argc; arg_index++) {
			ret = sepol_read_string(&cursor, &args[arg_index]);
			if (ret < 0) {
				pr_err("sepol: failed to read cmd #%u arg #%u.\n", cmd_index, arg_index);
				goto out_drop_new_policy;
			}
		}

		ret = apply_one_sepolicy_cmd(db, &header, args);
		if (ret < 0) {
			pr_err("sepol: cmd #%u failed, cmd=%u subcmd=%u.\n", cmd_index, header.cmd, header.subcmd);
		} else {
			success_cmd_count++;
			ksu_add_shit_to_list(header.cmd, args);
		}
		cmd_index++;
	}

	ret = ksu_update_sepolicy_len(db, &old_pol->policydb);
	if (ret)
		goto out_drop_new_policy;

	pol->latest_granting = old_pol->latest_granting + 1;
	rcu_assign_pointer(selinux_state.policy, pol);
	synchronize_rcu();
	ksu_destroy_sepolicy(old_pol);

	reset_avc_cache(pol->latest_granting);
	ret = success_cmd_count;
	goto out_unlock;

out_drop_new_policy:
	ksu_destroy_sepolicy(pol);
out_unlock:
	mutex_unlock(&selinux_state.policy_mutex);
out_free:
	kvfree(payload);

	return ret;
}
#else

struct handle_sepolicy_args {
	void *ctx_policydb;
	void *ctx_success_cmd_count;
	void *ctx_payload;
	u64 ctx_data_len;
};

static int handle_sepolicy_fn(void *data)
{
	struct sepol_batch_cursor cursor;
	int ret = 0;
	u32 cmd_index = 0;
	int success_cmd_count = 0;

	struct handle_sepolicy_args *ctx = data;
	struct policydb *db = (ctx->ctx_policydb) ?: get_policydb();
	u8 *payload = (u8 *)ctx->ctx_payload;
	u64 data_len = ctx->ctx_data_len;

	cursor.cur = payload;
	cursor.end = payload + (size_t)data_len;

	while (cursor.cur < cursor.end) {
		struct sepol_data header;
		const char *args[KSU_SEPOLICY_MAX_ARGS] = { 0 };
		int expected_argc;
		u32 arg_index;

		ret = sepol_read_cmd_header(&cursor, &header);
		if (ret < 0) {
			pr_err("sepol: failed to read cmd header #%u.\n", cmd_index);
			goto out;
		}

		expected_argc = sepol_expected_argc(header.cmd);
		if (expected_argc < 0 || expected_argc > KSU_SEPOLICY_MAX_ARGS) {
			ret = -EINVAL;
			pr_err("sepol: invalid cmd header #%u.\n", cmd_index);
			goto out;
		}

		for (arg_index = 0; arg_index < (u32)expected_argc; arg_index++) {
			ret = sepol_read_string(&cursor, &args[arg_index]);
			if (ret < 0) {
				pr_err("sepol: failed to read cmd #%u arg #%u.\n", cmd_index, arg_index);
				goto out;
			}
		}

		ret = apply_one_sepolicy_cmd(db, &header, args);
		if (ret < 0)
			pr_err("sepol: cmd #%u failed, cmd=%u subcmd=%u.\n", cmd_index, header.cmd, header.subcmd);
		else {
			success_cmd_count++;
			ksu_add_shit_to_list(header.cmd, args);
		}

		cmd_index++;
	}

out:
	*(int *)(ctx->ctx_success_cmd_count) = success_cmd_count;
	return ret;
}
int handle_sepolicy(void __user *user_data, u64 data_len)
{
	u8 *payload;
	unsigned int nofs_flags;
	int success_cmd_count = 0;

	lock_guard(mutex, &selinux_rules_mutex);
	if (!user_data || !data_len)
    		return -EINVAL;

	if (data_len > KSU_SEPOLICY_MAX_BATCH_SIZE)
		return -E2BIG;

	payload = kvmalloc((size_t)data_len, GFP_KERNEL);
	if (!payload)
		return -ENOMEM;

	scope_exit(kvfree, payload);
	if (copy_from_user(payload, user_data, (size_t)data_len))
		return -EFAULT;

	if (!getenforce())
		pr_info("SELinux permissive or disabled when handle policy!\n");

	int ret;
	struct policydb *db = get_policydb();
	struct handle_sepolicy_args ctx;
	ctx.ctx_policydb = nullptr;
	ctx.ctx_success_cmd_count = (void *)&success_cmd_count;
	ctx.ctx_payload = (void *)payload;
	ctx.ctx_data_len = (u64)data_len;

retry:;
	scope_once() {
		size_t len = db->len;
		uint64_t snapshot = chibihash64(db, sizeof(*db), 0);
		void *in_data = __serialize_policydb(db, &len);
		if (IS_ERR(in_data))
			break;

		scope_exit(kvfree, in_data);
		struct policydb *new_db = kvzalloc(sizeof(*new_db), GFP_KERNEL);
		if (!new_db)
			break;

		scope_exit(kvfree, new_db);

		struct policy_file fp = { .data = in_data, .len = len };
		if (!!policydb_read(new_db, &fp))
			break;

		scope_exit(policydb_destroy, new_db);
		new_db->len = len;
		ctx.ctx_policydb = (void *)new_db;
		ret = handle_sepolicy_fn((void *)&ctx);
		if (ret)
			return ret;

		size_t out_len = new_db->len;
		if (new_db->te_avtab.nel > db->te_avtab.nel)
			out_len += (new_db->te_avtab.nel - db->te_avtab.nel) * (sizeof(struct avtab_key) + sizeof(struct avtab_datum));

		void *out_data = __serialize_policydb(new_db, &out_len);
		if (IS_ERR(out_data))
			break;

		scope_exit(kvfree, out_data);
		uint64_t verify = chibihash64(db, sizeof(*db), 0);
		if (snapshot != verify) {
			pr_info("sepolicy: db changed during dup! retry! snapshot: 0x%llx verify: 0x%llx\n", snapshot, verify);
			goto retry;
		}

		if (!!ksu_security_load_policy(out_data, out_len))
			break;

		pr_info("sepolicy: policydb consistent! hash: 0x%llx \n", verify);
		pr_info("sepolicy: security_load_policy ok (%zu -> %zu bytes)\n", len, out_len);
		return success_cmd_count;
	}
	pr_info("sepolicy: fallback to pause_machine\n");

	// this gets mutated to new_db on duplicate+swap above
	ctx.ctx_policydb = nullptr;
	nofs_flags = memalloc_nofs_save();
	ret = pause_machine(handle_sepolicy_fn, (void *)&ctx);
	memalloc_nofs_restore(nofs_flags);
	if (ret)
		return ret;

	smp_mb();
	reset_avc_cache(get_latest_granting_inc());
	return success_cmd_count;
}
#endif
