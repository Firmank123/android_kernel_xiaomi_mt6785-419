/* SPDX-License-Identifier: GPL-2.0 */
#ifndef __MTK_COMPAT_419_H__
#define __MTK_COMPAT_419_H__

#include <linux/version.h>

#if LINUX_VERSION_CODE < KERNEL_VERSION(5, 0, 0)

/*
 * MT6785 gpufreq v1 (drivers/gpu/mediatek/gpufreq/mt6785/mtk_gpufreq.h)
 * tidak mendefinisikan mt_gpufreq_bringup() maupun mt_gpufreq_get_shader_present().
 */
static inline int mt_gpufreq_bringup(void)
{
	return 0;
}

static inline unsigned int mt_gpufreq_get_shader_present(void)
{
	return 0;
}

/*
 * GED 4.19 ged_dvfs_gpu_clock_switch_notify(bool bSwitch) menerima bool (0/1).
 */
#ifndef GED_POWER_OFF
#define GED_POWER_OFF 0
#endif
#ifndef GED_SLEEP
#define GED_SLEEP 0
#endif
#ifndef GED_POWER_ON
#define GED_POWER_ON 1
#endif

#ifndef MIN
#define MIN(x, y) ((x) < (y) ? (x) : (y))
#endif

#ifndef MAX
#define MAX(x, y) ((x) > (y) ? (x) : (y))
#endif

#endif /* LINUX_VERSION_CODE < 5.0.0 */
#endif /* __MTK_COMPAT_419_H__ */
