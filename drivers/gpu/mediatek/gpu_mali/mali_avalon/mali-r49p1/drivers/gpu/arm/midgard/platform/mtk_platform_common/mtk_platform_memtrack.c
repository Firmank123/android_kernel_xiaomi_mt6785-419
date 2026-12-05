// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2022 MediaTek Inc.
 */

#include <linux/seq_file.h>
#if IS_ENABLED(CONFIG_PROC_FS)
#include <linux/proc_fs.h>
#endif
#include <mali_kbase.h>
#include <mali_kbase_defs.h>
#include <platform/mtk_platform_common.h>
#include <platform/mtk_platform_common/mtk_platform_memtrack.h>

extern unsigned int (*mtk_get_gpu_memory_usage_fp)(void);

#if IS_ENABLED(CONFIG_PROC_FS)
/* name of the proc entry */
#define	PROC_GPU_MEMORY "gpu_memory"

#if IS_ENABLED(CONFIG_MALI_MTK_MEMORY_DEBUG)
static DEFINE_MUTEX(memtrack_lock);
#define MAX_GPU_MEMORY_STR_LEN        256
static inline const char *get_gpu_memory_str(struct kbase_context *kctx) {
	static char gpu_memory_str[MAX_GPU_MEMORY_STR_LEN];
	int offset = 0, i;
	if (unlikely(kctx->target_mem_profiling)) {
		offset += snprintf(gpu_memory_str, MAX_GPU_MEMORY_STR_LEN, "%10u (", atomic_read(&(kctx->used_pages)));
		for (i = 0; i < KBASE_MEM_LABEL_COUNT;i++) {
			offset += snprintf(gpu_memory_str + offset, MAX_GPU_MEMORY_STR_LEN - offset, "%s%10u", i ? ", " : "", atomic_read(&(kctx->used_pages_categories[i])));
		}
		offset += snprintf(gpu_memory_str + offset, MAX_GPU_MEMORY_STR_LEN - offset, ") %10u %s", kctx->tgid, kctx->process_name);
	}
	else
		offset += snprintf(gpu_memory_str, MAX_GPU_MEMORY_STR_LEN, "%10u %10u", atomic_read(&(kctx->used_pages)), kctx->tgid);
	return gpu_memory_str;
}
#endif /* CONFIG_MALI_MTK_MEMORY_DEBUG */

static int mtk_gpu_memory_show(struct seq_file *m, void *v)
{
	struct kbase_device *kbdev = (struct kbase_device *)mtk_common_get_kbdev();
	struct kbase_context *kctx;

	if (IS_ERR_OR_NULL(kbdev))
		return -ENODEV;

#if IS_ENABLED(CONFIG_MALI_MTK_MEMORY_DEBUG)
	if (mutex_lock_interruptible(&memtrack_lock))
		return -ERESTARTSYS;
#endif

	if (mutex_lock_interruptible(&kbdev->kctx_list_lock)) {
#if IS_ENABLED(CONFIG_MALI_MTK_MEMORY_DEBUG)
		mutex_unlock(&memtrack_lock);
#endif
		return -ERESTARTSYS;
	}

	/* output the total memory usage */
	seq_printf(m, "%-16s  %10u\n",
	           kbdev->devname,
	           atomic_read(&(kbdev->memdev.used_pages)));

	list_for_each_entry(kctx, &kbdev->kctx_list, kctx_list_link) {
		/* output the memory usage and cap for each kctx */
#if IS_ENABLED(CONFIG_MALI_MTK_MEMORY_DEBUG)
		seq_printf(m, "  %s-0x%pK %s\n",
		           "kctx",
		           kctx, get_gpu_memory_str(kctx));
#else
		seq_printf(m, "  %s-0x%pK %10u %10u\n",
		           "kctx",
		           kctx,
		           atomic_read(&(kctx->used_pages)),
		           kctx->tgid);
#endif /* CONFIG_MALI_MTK_MEMORY_DEBUG */
	}
	mutex_unlock(&kbdev->kctx_list_lock);
#if IS_ENABLED(CONFIG_MALI_MTK_MEMORY_DEBUG)
	mutex_unlock(&memtrack_lock);
#endif

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(mtk_gpu_memory);

int mtk_memtrack_procfs_init(struct kbase_device *kbdev, struct proc_dir_entry *parent)
{
	if (IS_ERR_OR_NULL(kbdev))
		return -1;

	proc_create(PROC_GPU_MEMORY, 0444, parent, &mtk_gpu_memory_fops);

	return 0;
}

int mtk_memtrack_procfs_term(struct kbase_device *kbdev, struct proc_dir_entry *parent)
{
	if (IS_ERR_OR_NULL(kbdev))
		return -1;

	remove_proc_entry(PROC_GPU_MEMORY, parent);

	return 0;
}
#else
int mtk_memtrack_procfs_init(struct kbase_device *kbdev, struct proc_dir_entry *parent)
{
	return 0;
}

int mtk_memtrack_procfs_term(struct kbase_device *kbdev, struct proc_dir_entry *parent)
{
	return 0;
}
#endif /* CONFIG_PROC_FS */

/* Return the total memory usage */
static unsigned int mtk_memtrack_gpu_memory_total(void)
{
	struct kbase_device *kbdev = (struct kbase_device *)mtk_common_get_kbdev();
	u64 bytes;

	if (IS_ERR_OR_NULL(kbdev))
		return 0;

	bytes = (u64)atomic_read(&(kbdev->memdev.used_pages)) << PAGE_SHIFT;

	return (bytes > UINT_MAX) ? UINT_MAX : (unsigned int)bytes;
}

int mtk_memtrack_init(struct kbase_device *kbdev)
{
	if (IS_ERR_OR_NULL(kbdev))
		return -1;

	mtk_get_gpu_memory_usage_fp = mtk_memtrack_gpu_memory_total;

	return 0;
}

int mtk_memtrack_term(struct kbase_device *kbdev)
{
	if (IS_ERR_OR_NULL(kbdev))
		return -1;

	mtk_get_gpu_memory_usage_fp = NULL;

	return 0;
}

