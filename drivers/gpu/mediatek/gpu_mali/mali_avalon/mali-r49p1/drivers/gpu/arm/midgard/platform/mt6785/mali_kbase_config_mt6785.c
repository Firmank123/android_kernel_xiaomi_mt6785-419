// SPDX-License-Identifier: GPL-2.0
/*
 * Copyright (c) 2019-2024 MediaTek Inc.
 */

#include <linux/ioport.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/device.h>
#include <linux/delay.h>
#include <linux/spinlock.h>
#include <mali_kbase.h>
#include <mali_kbase_defs.h>
#include <mali_kbase_config.h>
#include "mali_kbase_config_platform.h"
#include <platform/mtk_platform_common.h>
#include <ged_dvfs.h>
#include <mtk_gpufreq.h>
#include <mtk_gpu_utility.h>
#ifdef MT_GPUFREQ_SRAM_DEBUG
#include <mt-plat/mboot_params.h>
#endif

#define MALI_TAG                "[GPU/MALI]"
#define mali_pr_info(fmt, args...)      pr_info(MALI_TAG "[INFO]" fmt, ##args)
#define mali_pr_debug(fmt, args...)     pr_debug(MALI_TAG "[DEBUG]" fmt, ##args)

/* Diekspor untuk drivers/gpu/mediatek/gpufreq/mt6785/mtk_gpufreq_core.c */
DEFINE_MUTEX(g_mfg_lock);

static void __iomem *g_MFG_base;
static int g_curFreqID = -1;
static int g_is_suspend;

static void __mtk_check_MFG_bus_idle(void)
{
	u32 val = 0;
	int retry;

	if (!g_MFG_base)
		return;

	/* MFG_QCHANNEL_CON (0x13fb_f0b4) bit [1:0] = 0x1 */
	writel(0x00000001, g_MFG_base + 0xb4);
	/* MFG_DEBUG_SEL (0x13fb_f170) bit [7:0] = 0x03 */
	writel(0x00000003, g_MFG_base + 0x170);

	/* Poll MFG_DEBUG_TOP (0x13fb_f178) bit 2 == 1 (bus idle) */
	for (retry = 0; retry < 1000; retry++) {
		val = readl(g_MFG_base + 0x178);
		if ((val & 0x4) == 0x4)
			break;
		udelay(1);
	}
	if ((val & 0x4) != 0x4)
		pr_warn_ratelimited(MALI_TAG "MFG bus idle timeout: 0x%x\n", val);
}

static void __mtk_set_MFG_HW_CG(void)
{
	u32 val;

	if (!g_MFG_base)
		return;

	/* MFG_GLOBAL_CON: 0x13fb_f0b0 bit [8]=0, bit [10]=0 */
	val = readl(g_MFG_base + 0xb0);
	val &= ~(1UL << 8);
	val &= ~(1UL << 10);
	writel(val, g_MFG_base + 0xb0);

	/* MFG_ASYNC_CON: 0x13fb_f020 bit [23]=1, bit [25]=1 */
	val = readl(g_MFG_base + 0x20);
	val |= (1UL << 23);
	val |= (1UL << 25);
	writel(val, g_MFG_base + 0x20);

	/* MFG_ASYNC_CON_1: 0x13fb_f024 bit [0]=1 */
	writel(readl(g_MFG_base + 0x24) | 1UL, g_MFG_base + 0x24);
}

static inline void gpu_dvfs_status_reset_footprint(void)
{
#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(0);
#endif
}

static int pm_callback_power_on_nolock(struct kbase_device *kbdev)
{
	if (mtk_common_pm_is_mfg_active())
		return 0;

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0x1 | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

	if (g_is_suspend == 1) {
		mali_pr_info("@%s: discard powering on since GPU is suspended\n", __func__);
		return 0;
	}

	/* Power on SWCG(BG3D) / MTCMOS / BUCK */
	mt_gpufreq_power_control_enable(true, true, true);

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0x2 | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

	/* Set HWCG(DCM) */
	__mtk_set_MFG_HW_CG();

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0x3 | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

	/* Enable timestamp register (0x13fb_f130) */
	if (g_MFG_base)
		writel(0x00000003, g_MFG_base + 0x130);

	/* Enable GPU DVFS flag */
	mtk_common_pm_mfg_active();

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0x4 | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

	/* Resume last frequency */
	if (g_curFreqID < 0)
		g_curFreqID = (int)mt_gpufreq_get_cur_freq_index();
	if (g_curFreqID >= 0)
		mtk_common_gpufreq_commit(g_curFreqID);

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0x5 | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

#if IS_ENABLED(CONFIG_MALI_MIDGARD_DVFS) && IS_ENABLED(CONFIG_MALI_MTK_DVFS_POLICY)
	ged_dvfs_gpu_clock_switch_notify(1);
#endif
	mtk_notify_gpu_power_change(1);

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0x6 | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

	return 1;
}

static void pm_callback_power_off_nolock(struct kbase_device *kbdev)
{
	int last_idx;

	if (!mtk_common_pm_is_mfg_active())
		return;

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0x7 | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

#if IS_ENABLED(CONFIG_MALI_MIDGARD_DVFS) && IS_ENABLED(CONFIG_MALI_MTK_DVFS_POLICY)
	ged_dvfs_gpu_clock_switch_notify(0);
#endif
	mtk_notify_gpu_power_change(0);

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0x8 | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

	/* Disable GPU DVFS flag */
	mtk_common_pm_mfg_idle();

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0x9 | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

	/* Save last frequency index */
	last_idx = mtk_common_ged_dvfs_get_last_commit_idx();
	if (last_idx >= 0)
		g_curFreqID = last_idx;

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0xA | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

	/* Wait MFG bus idle before power off */
	__mtk_check_MFG_bus_idle();

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0xB | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif

	/* Power off SWCG(BG3D) / MTCMOS / BUCK */
	mt_gpufreq_power_control_disable(true, true, true);

#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_status(
		0xC | (aee_rr_curr_gpu_dvfs_status() & 0xF0));
#endif
}

static int pm_callback_power_on(struct kbase_device *kbdev)
{
	int ret;

	mutex_lock(&g_mfg_lock);
	ret = pm_callback_power_on_nolock(kbdev);
	mutex_unlock(&g_mfg_lock);

	return ret;
}

static void pm_callback_power_off(struct kbase_device *kbdev)
{
	mutex_lock(&g_mfg_lock);
	pm_callback_power_off_nolock(kbdev);
	mutex_unlock(&g_mfg_lock);
}

static void pm_callback_power_suspend(struct kbase_device *kbdev)
{
	mutex_lock(&g_mfg_lock);
	if (mtk_common_pm_is_mfg_active()) {
		pm_callback_power_off_nolock(kbdev);
		mali_pr_info("@%s: force powering off GPU\n", __func__);
	}
	g_is_suspend = 1;
#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_vgpu(0x01);
#endif
	mutex_unlock(&g_mfg_lock);
}

static void pm_callback_power_resume(struct kbase_device *kbdev)
{
	mutex_lock(&g_mfg_lock);
	g_is_suspend = 0;
#ifdef MT_GPUFREQ_SRAM_DEBUG
	aee_rr_rec_gpu_dvfs_vgpu(0x02);
#endif
	mutex_unlock(&g_mfg_lock);
}

struct kbase_pm_callback_conf pm_callbacks = {
	.power_on_callback = pm_callback_power_on,
	.power_off_callback = pm_callback_power_off,
	.power_suspend_callback = pm_callback_power_suspend,
	.power_resume_callback = pm_callback_power_resume,
	.power_runtime_init_callback = NULL,
	.power_runtime_term_callback = NULL,
	.power_runtime_on_callback = NULL,
	.power_runtime_off_callback = NULL,
	.power_runtime_gpu_idle_callback = NULL,
	.power_runtime_gpu_active_callback = NULL,
};

static struct kbase_platform_config versatile_platform_config = {};

struct kbase_platform_config *kbase_get_platform_config(void)
{
	return &versatile_platform_config;
}

int mtk_platform_pm_init(struct kbase_device *kbdev)
{
	struct device_node *node;

	if (IS_ERR_OR_NULL(kbdev))
		return -EINVAL;

	gpu_dvfs_status_reset_footprint();

	node = of_find_compatible_node(NULL, NULL, "mediatek,mfgcfg");
	if (!node) {
		dev_err(kbdev->dev, "%s: cannot find mediatek,mfgcfg node\n", __func__);
		return -ENODEV;
	}

	g_MFG_base = of_iomap(node, 0);
	of_node_put(node);
	if (!g_MFG_base) {
		dev_err(kbdev->dev, "%s: failed to ioremap mediatek,mfgcfg\n", __func__);
		return -ENOMEM;
	}

	g_curFreqID = -1;
	g_is_suspend = 0;
	dev_info(kbdev->dev, "MT6785 GPU PM Callback initialized\n");
	return 0;
}

void mtk_platform_pm_term(struct kbase_device *kbdev)
{
	mutex_lock(&g_mfg_lock);
	if (mtk_common_pm_is_mfg_active())
		pm_callback_power_off_nolock(kbdev);
	if (g_MFG_base) {
		iounmap(g_MFG_base);
		g_MFG_base = NULL;
	}
	mutex_unlock(&g_mfg_lock);
}
