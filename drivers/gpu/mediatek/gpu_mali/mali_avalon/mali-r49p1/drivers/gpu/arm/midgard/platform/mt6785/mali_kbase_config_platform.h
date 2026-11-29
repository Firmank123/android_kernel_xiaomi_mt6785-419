/* SPDX-License-Identifier: GPL-2.0 */
#ifndef _MALI_KBASE_CONFIG_PLATFORM_H_
#define _MALI_KBASE_CONFIG_PLATFORM_H_

/*
 * MT6785 Mali-G76 MC4 max OPP frequency (SEG_GPU_DVFS_FREQ0 = 900000 kHz).
 * Penting karena CONFIG_MALI_DEVFREQ=n (tanpa ini default fallback 5000 kHz).
 */
#define GPU_FREQ_KHZ_MAX (900000)

#define POWER_MANAGEMENT_CALLBACKS (&pm_callbacks)
#define PLATFORM_FUNCS (NULL)

extern struct kbase_pm_callback_conf pm_callbacks;

#endif /* _MALI_KBASE_CONFIG_PLATFORM_H_ */
