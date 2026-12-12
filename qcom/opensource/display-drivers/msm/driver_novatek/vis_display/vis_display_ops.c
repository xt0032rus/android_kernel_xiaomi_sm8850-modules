// SPDX-License-Identifier: GPL-2.0-only

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/mutex.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/compat.h>
#include <linux/delay.h>
#include <linux/kthread.h>
#include <linux/workqueue.h>
#include <linux/ktime.h>
#include <linux/spi/spi.h>
#include <linux/of.h>
#include <linux/pm.h>
#include <linux/irqreturn.h>
#include <linux/ioctl.h>
#include <linux/string.h>
#include <video/mipi_display.h>

#include "sde_connector.h"
#include "dsi_display.h"
#include "dsi_panel.h"
#include "mi_dsi_display.h"
#include "mi_dsi_panel.h"

#include "vis_display_internal.h"

#define VIS_REG_TE_PANEL			VIS_REG_FACTORY_PWD

int debug_level = 3;
module_param(debug_level, int, 0644);

DEFINE_MUTEX(device_list_lock);
static u32 gu32ASICDebugLevel = 0x7d9;

struct vis_driver_status *gpstVisDriverStatus;

char gstrLoadBootComplete[32]    = "LoadBootComplete";
char gstrLoadMainComplete[32]    = "LoadMainComplete";
char gstrReadyToSend[32]         = "ReadyToSend";
char gstrForceToAB[32]           = "ForceToAB";
char gstrESD_ResetAB[32]         = "ESDResetAB";
char gstrESD_Recover_Usecase[32] = "ESDRcvUsecase";

static void __maybe_unused *vis_ops_callback;
static int (*vis_display_ops_send_mipi_cmd)(struct dsi_display *display,
					    struct dsi_panel_cmd_set *cmd_sets);
static void (*vis_display_ops_set_idlemgr)(int enable);
static void (*vis_display_ops_set_pq_trigger)(int enable);
static void (*vis_display_ops_mipilock)(int lock);
static irqreturn_t (*vis_mi_esd_recover_handle)(int irq, void *data);

static u32 burst_cmd_count;
static u32 gu32CountryVersion;
static int idlemgr_param;
static struct task_struct *setIdlemgrTask;
static int pq_trigger_param;
static struct task_struct *setPQTriggerTask;

static struct workqueue_struct *workqueue_Heartbeat;
static struct work_struct work_Heartbeat;
static struct task_struct *checkHeartbeatTask;
static u32 SendMagicValue;

static inline u64 vis_ktime_delta_ms(ktime_t start)
{
	return (u64)ktime_to_ms(ktime_get()) - (u64)ktime_to_ms(start);
}

static const u32 gau32IoctlCmdPassInAll[] = {
	NVT_IOC_WR_RESET,
	NVT_IOC_WR_FRC_STATUS,
	NVT_IOC_RD_READY_STATUS,
	NVT_IOC_WR_TIMESTAMP,
	NVT_IOC_WR_DEBUG,
	NVT_IOC_WR_WATCHDOG,
	NVT_IOC_WR_DSI,
	NVT_IOC_WR_SPI,
	NVT_IOC_WR_STEP_TEST,
	NVT_IOC_WR_SEND_3DLUT,
	NVT_IOC_WR_TOUCHINFO,
	NVT_IOC_WR_ASIC_DEBUG_MESSAGE,
	NVT_IOC_WR_POWER,
	NVT_IOC_WR_GPIO,
	NVT_IOC_WR_FACTORY,
	NVT_IOC_RD_PANEL_FPS,
	NVT_IOC_WR_DEVICE_OPS,
	NVT_IOC_WR_SEND_PQ_TABLE,
	NVT_IOC_WR_BOOT,
	NVT_IOC_RD_PANEL_LCM_ID,
	NVT_IOC_WR_ORIENTATION,
};

static const u32 gau32IoctlCmdPassStandby[] = {
	NVT_IOC_WR_USECASE,
};

static const u32 gau32IoctlCmdPassRomcode[] = {
	NVT_IOC_WR_USECASE,
	NVT_IOC_WR_TIMESTAMP,
	NVT_IOC_WR_BASETEST,
	NVT_IOC_RD_REGISTER,
};

static const u32 gau32IoctlCmdPassMaincode[] = {
	NVT_IOC_WR_USECASE,
	NVT_IOC_WR_TRIGGER,
	NVT_IOC_WR_API_CMD,
	NVT_IOC_WR_BASETEST,
	NVT_IOC_RD_REGISTER,
	NVT_IOC_WR_USE_CASE_READY,
};

static const u32 gau32IoctlCmdPassUsecaseReady[] = {
	NVT_IOC_WR_USECASE,
	NVT_IOC_WR_TRIGGER,
	NVT_IOC_WR_API_CMD,
	NVT_IOC_WR_TIMESTAMP,
	NVT_IOC_RD_REGISTER,
	NVT_IOC_WR_BASETEST,
	NVT_IOC_WR_HDR_LIGHT_PLUS,
	NVT_IOC_WR_USE_CASE_READY,
	NVT_IOC_RD_ABNORMAL_STATUS,
	NVT_IOC_WR_LIGHTPLUS_ON_PARAM,
};

void vis_ops_callback_notify(void *cb)
{
	VIS_LOG_INFO("callback to DSI driver");
	if (cb)
		vis_ops_callback = cb;
	else
		VIS_LOG_ERR("dsi_send_mipiCmd is NULL! Please check dsi driver probe function");
}
EXPORT_SYMBOL(vis_ops_callback_notify);

void vis_display_ops_send_mipi_cmd_notify(
	int (*cb)(struct dsi_display *display, struct dsi_panel_cmd_set *cmd_sets))
{
	if (cb) {
		VIS_LOG_INFO("[VIS][vis_display_ops_send_mipi_cmd_notify] callback send_mipi_cmd = %p\n", cb);
		vis_display_ops_send_mipi_cmd = cb;
	} else {
		vis_display_ops_send_mipi_cmd = NULL;
		VIS_LOG_INFO("[VIS][vis_display_ops_send_mipi_cmd_notify] send_mipi_cmd is NULL.");
	}
}
EXPORT_SYMBOL(vis_display_ops_send_mipi_cmd_notify);

void vis_display_ops_set_idlemgr_notify(void (*cb)(int enable))
{
	if (cb) {
		VIS_LOG_INFO("[VIS][vis_display_ops_set_idlemgr_notify]callback set_idlemgr=%p\n", cb);
		vis_display_ops_set_idlemgr = cb;
	} else {
		vis_display_ops_set_idlemgr = NULL;
		VIS_LOG_INFO("[VIS][vis_display_ops_set_idlemgr_notify]set_idlemgr is NULL.");
	}
}
EXPORT_SYMBOL(vis_display_ops_set_idlemgr_notify);

void vis_display_ops_set_pq_trigger_notify(void (*cb)(int enable))
{
	if (cb) {
		VIS_LOG_INFO("[VIS][vis_display_ops_set_pq_trigger_notify]callback set_pq_trigger=%p\n", cb);
		vis_display_ops_set_pq_trigger = cb;
	} else {
		vis_display_ops_set_pq_trigger = NULL;
		VIS_LOG_INFO("[VIS][vis_display_ops_set_pq_trigger_notify]set_pq_trigger is NULL.");
	}
}
EXPORT_SYMBOL(vis_display_ops_set_pq_trigger_notify);

void vis_display_ops_update_sde_connector(struct sde_connector *conn)
{
	if (!conn || !gpstVisDriverStatus) {
		VIS_LOG_ERR("set sde connector fail\n");
		return;
	}
	VIS_LOG_INFO("set sde connector success\n");
	gpstVisDriverStatus->pstSdeConnector = conn;
}
EXPORT_SYMBOL(vis_display_ops_update_sde_connector);

void vis_display_ops_mipilock_notify(void (*cb)(int lock))
{
	if (cb) {
		VIS_LOG_INFO("[VIS][vis_display_ops_mipilock_notify] mipilock notify callback\n");
		vis_display_ops_mipilock = cb;
	} else {
		vis_display_ops_mipilock = NULL;
		VIS_LOG_INFO("[VIS][vis_display_ops_mipilock_notify] mipilock is NULL.");
	}
}
EXPORT_SYMBOL(vis_display_ops_mipilock_notify);

void vis_mi_esd_recover_handle_notify(irqreturn_t (*cb)(int irq, void *data))
{
	if (cb) {
		VIS_LOG_INFO("[VIS][vis_mi_esd_recover_handle_notify] callback set esd_recover_handle \n");
		vis_mi_esd_recover_handle = cb;
	} else {
		vis_mi_esd_recover_handle = NULL;
		VIS_LOG_INFO("[VIS][vis_mi_esd_recover_handle_notify] esd_recover_handle is NULL.");
	}
}
EXPORT_SYMBOL(vis_mi_esd_recover_handle_notify);

bool is_mi_dev_support_nova(void)
{
	static int cached_support = -1;
	const char *pname = product_name_get();
	struct device_node *np;

	if (debug_level <= 1)
		VIS_LOG_PE("product_name_get = %s, gu32CountryVersion = %d\n",
			   pname ? pname : "(null)", gu32CountryVersion);

	if (cached_support >= 0)
		return cached_support > 0;

	if (pname && strcmp(pname, "myron") == 0) {
		cached_support = 1;
		return true;
	}

	np = of_find_compatible_node(NULL, NULL, "novatek,vis-display");
	if (np) {
		cached_support = of_device_is_available(np) ? 1 : 0;
		of_node_put(np);
		return cached_support > 0;
	}

	cached_support = 0;
	return false;
}
EXPORT_SYMBOL(is_mi_dev_support_nova);

bool vis_is_analog_bypass(void)
{
	if (!gpstVisDriverStatus) {
		VIS_LOG_ERR("vis not initial\n");
		return false;
	}
	return gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID == EN_USECASE_ID_ANALOG_BYPASS;
}
EXPORT_SYMBOL(vis_is_analog_bypass);

bool vis_display_can_send_mipi_cmd(void)
{
	if (!gpstVisDriverStatus) {
		VIS_LOG_ERR("vis not initial\n");
		return false;
	}
	return !gpstVisDriverStatus->bMipilock;
}
EXPORT_SYMBOL(vis_display_can_send_mipi_cmd);

u32 vis_display_get_CurrentUsecaseID(void)
{
	if (!gpstVisDriverStatus) {
		VIS_LOG_ERR("gpstVisDriverStatus is NULL, and return AB status\n");
		return EN_USECASE_ID_ANALOG_BYPASS;
	}
	if (gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID != EN_USECASE_ID_ANALOG_BYPASS)
		return gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID;
	if (gpstVisDriverStatus->bPreloadProcess == 1) {
		VIS_LOG_INFO("preload process, EN_USECASE_ID_ANALOG_BYPASS\n");
		return EN_USECASE_ID_ANALOG_BYPASS;
	}
	return (gpstVisDriverStatus->enState < EN_DISPLAY_STATE_ROMCODE) ?
	       EN_USECASE_ID_ANALOG_BYPASS : EN_USECASE_ID_UNKNOWN;
}
EXPORT_SYMBOL(vis_display_get_CurrentUsecaseID);

void vis_ops_DisableMipilock(void)
{
	VIS_LOG_INFO("[vis_ops] unlock display mipi cmd\n");
	gpstVisDriverStatus->bMipilock = 0;
	if (vis_display_ops_mipilock)
		vis_display_ops_mipilock(0);
}

void vis_ops_EnableMipilock(void)
{
	s64 deadline_ms;

	VIS_LOG_INFO("[vis_ops] enable lock display mipi cmd\n");
	gpstVisDriverStatus->bMipilock = 1;
	deadline_ms = ktime_to_ms(ktime_get()) + 50;
	while (ktime_to_ms(ktime_get()) < deadline_ms) {
		if (vis_gpio_get_abnormal_status() == 0) {
			vis_ops_DisableMipilock();
			return;
		}
		if (!gpstVisDriverStatus ||
		    gpstVisDriverStatus->enState == EN_DISPLAY_STATE_INACTIVE ||
		    atomic_read(&gpstVisDriverStatus->abort_preload))
			break;
		usleep_range(500, 1000);
	}
	VIS_LOG_INFO("[vis_ops] timeout, unlock display mipi cmd\n");
	vis_ops_DisableMipilock();
}

void vis_ops_resetUsecaseCmd(struct vis_usecase_info *pstUsecaseInfo)
{
	memset(pstUsecaseInfo, 0, sizeof(*pstUsecaseInfo));
	pstUsecaseInfo->u8UsecaseDefault3 = 15;
	pstUsecaseInfo->u8PQOption2Byte2  = 80;
}

void vis_ops_resetIC(void)
{
	VIS_LOG_INFO("Reset IC Status");
	vis_ops_resetUsecaseCmd(&gpstVisDriverStatus->stUsecaseInfo);
	gpstVisDriverStatus->u32Option |= (VIS_OPT_RELOAD_BOOTCODE | VIS_OPT_RELOAD_MAINCODE);
	gpstVisDriverStatus->u16Mode = 0;
	gpstVisDriverStatus->u16SDRMaxNits = 0;
	gpstVisDriverStatus->u16HDRMaxNits = 0;
	gpstVisDriverStatus->u16SDR2HDRThreshold = 0;
	gpstVisDriverStatus->u16HDRThreshold = 0;
	gpstVisDriverStatus->u16LightPlusReserved = 0;
	gpstVisDriverStatus->u32Prev3DLutId = (u32)-1;
	gpstVisDriverStatus->u32PrevNNID    = (u32)-1;
	gpstVisDriverStatus->u32Flow &= ~(VIS_FLOW_CUR_FPS_CHANGE | VIS_FLOW_PRE_FPS_CHANGE);
	gpstVisDriverStatus->bDataRateDiff  = 0;
	gpstVisDriverStatus->bDscEnable     = 0;
	gpstVisDriverStatus->enState        = EN_DISPLAY_STATE_INACTIVE;
	gpstVisDriverStatus->bHDRLightPlusChange = 0;
	gpstVisDriverStatus->u16XMLUpdateFlag    = 0;
	gpstVisDriverStatus->bPreloadProcess     = 0;
	gpstVisDriverStatus->bESDCheckEnable     = 0;
	gpstVisDriverStatus->bNeedRecovery       = 0;
	gpstVisDriverStatus->bMipilock           = 0;
}

void vis_display_reset_LightPlus_param(void)
{
	gpstVisDriverStatus->bHDRLightPlusChange = 1;
	gpstVisDriverStatus->u16Mode = 0;
	gpstVisDriverStatus->u16SDRMaxNits = 0;
	gpstVisDriverStatus->u16HDRMaxNits = 0;
	gpstVisDriverStatus->u16SDR2HDRThreshold = 0;
	gpstVisDriverStatus->u16HDRThreshold = 0;
	gpstVisDriverStatus->u16LightPlusReserved = 0;
	gpstVisDriverStatus->u16HDRLightPlusSdr2hdrRate = 0;
	gpstVisDriverStatus->u16HDRLightPlusSdr2hdrThresholdRate = 0;
}

static void vis_ops_initVisDriverStatus(void)
{
	gpstVisDriverStatus = kzalloc(sizeof(*gpstVisDriverStatus), GFP_KERNEL);
	if (!gpstVisDriverStatus) {
		VIS_LOG_ERR("gpstVisDriverStatus kzalloc failed\n");
		return;
	}
	mutex_init(&gpstVisDriverStatus->stIoctlLock);
	mutex_init(&gpstVisDriverStatus->stSetUsecaseLock);
	mutex_init(&gpstVisDriverStatus->st3DlutLock);
	vis_ops_resetIC();

	gpstVisDriverStatus->u32PanelId       = 50;
	gpstVisDriverStatus->u32SpiBufMode    = 1;
	gpstVisDriverStatus->u32SpiDebugFlags = 0;
	gpstVisDriverStatus->enState          = EN_DISPLAY_STATE_STANDBY;
	gpstVisDriverStatus->u32SpiBurstParam = 0;
	gpstVisDriverStatus->u32Option =
		(gpstVisDriverStatus->u32Option & 0xfc000013U) | 0x0200bda8U;

	gpstVisDriverStatus->u16LastHDRMaxNits = 0;
	gpstVisDriverStatus->u16PrevHDRMaxNits = 0;
	gpstVisDriverStatus->u16HDRLightPlusGradientOnParam = 0;
	gpstVisDriverStatus->bGradientReset = 0;
	gpstVisDriverStatus->bGradientDone = 0;
	gpstVisDriverStatus->bMipilock = 0;
	gpstVisDriverStatus->bESDCheckEnable = 0;
	gpstVisDriverStatus->bNeedRecovery = 0;
	gpstVisDriverStatus->pstSdeConnector  = NULL;
	gpstVisDriverStatus->bPreloadProcess  = 0;
	atomic_set(&gpstVisDriverStatus->abort_preload, 0);
	mutex_init(&gpstVisDriverStatus->stClockLock);
	gpstVisDriverStatus->bClockEnabled    = 0;
}

void showUsecaseInfo(struct vis_usecase_info *p)
{
	if (debug_level > 3)
		return;
	VIS_LOG_INFO("UsecaseInfo:  0x%08X\n", p->raw[0]);
	VIS_LOG_INFO("Rx0:          0x%08X\n", p->raw[1]);
	VIS_LOG_INFO("Tx0:          0x%08X\n", p->raw[2]);
	VIS_LOG_INFO("RxTxFormat:   0x%08X\n", p->raw[3]);
	VIS_LOG_INFO("PQOption1:    0x%08X\n", p->raw[4]);
	VIS_LOG_INFO("ImageOption:  0x%08X\n", p->raw[5]);
	VIS_LOG_INFO("DataRate:     0x%08X\n", p->raw[6]);
	VIS_LOG_INFO("PQOption2:    0x%08X\n", p->raw[7]);
	VIS_LOG_INFO("PQOption3:    0x%08X\n", p->raw[8]);
	VIS_LOG_INFO("GEXSize:      0x%08X\n", p->raw[9]);
	VIS_LOG_INFO("MD1:          0x%08X\n", p->raw[10]);
	VIS_LOG_INFO("MD2:          0x%08X\n", p->raw[11]);
	VIS_LOG_INFO("MDMV1:        0x%08X\n", p->raw[12]);
	VIS_LOG_INFO("MDMV2:        0x%08X\n", p->raw[13]);
	VIS_LOG_INFO("MDUIFlag:     0x%08X\n", p->raw[14]);
	VIS_LOG_INFO("Customization:0x%08X\n", p->raw[15]);
	VIS_LOG_INFO("GEXOption:    0x%08X\n", p->raw[16]);
	VIS_LOG_INFO("PQID:         0x%08X\n", p->raw[18]);
	VIS_LOG_INFO("NNID:         0x%08X\n", p->raw[19]);
	VIS_LOG_INFO("LUTID:        0x%08X\n", p->raw[20]);
	VIS_LOG_INFO("PPSID:        0x%08X\n", p->raw[21]);
}

long prepareUsecase(struct vis_usecase_info *pstUsecaseInfo)
{
	u8 target = pstUsecaseInfo->u8UsecaseID;
	u8 cur    = gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID;
	u16 flow;

	gpstVisDriverStatus->u32Flow = VIS_FLOW_BURST_CMD;

	if (target == EN_USECASE_ID_ANALOG_BYPASS) {
		gpstVisDriverStatus->bESDCheckEnable = 0;
		if (cur == 1 || cur == 2 || cur == 5) {
			flow = 0x6204;
		} else if (cur == 0) {
			gpstVisDriverStatus->u32Flow = 0;
			flow = 0;
		} else {
			VIS_LOG_ERR("unsupport Target Usecase ID.\n");
			return VIS_ERROR_PARAMETER;
		}
	} else if (target == EN_USECASE_ID_D2) {
		if (cur == 1 || cur == 2 || cur == 5) {
			flow = 0x2204;
		} else if (cur == 0) {
			flow = 0x22df;
		} else {
			VIS_LOG_ERR("unsupport Target Usecase ID.\n");
			return VIS_ERROR_PARAMETER;
		}
	} else {
		if (cur == 1 || cur == 2) {
			flow = 0x2204;
		} else if (cur == 5) {
			flow = 0x2205;
		} else if (cur == 0) {
			flow = 0x22de;
		} else {
			VIS_LOG_ERR("unsupport Target Usecase ID.\n");
			return VIS_ERROR_PARAMETER;
		}
	}
	gpstVisDriverStatus->u32Flow = (gpstVisDriverStatus->u32Flow & 0xffff0000U) | flow;

	if (pstUsecaseInfo->u32NNID != gpstVisDriverStatus->u32PrevNNID) {
		VIS_LOG_INFO("NNID Change : %d -> %d\n",
			     gpstVisDriverStatus->u32PrevNNID, pstUsecaseInfo->u32NNID);
		VIS_LOG_INFO("set gpstVisDriverStatus->unFlow.bNNTable = 1");
		gpstVisDriverStatus->u32Flow |= VIS_FLOW_NN_TABLE;
	}
	if (((pstUsecaseInfo->u32MD1 >> 16) & 0x3) == 0) {
		gpstVisDriverStatus->u32Flow &= ~VIS_FLOW_NN_TABLE;
		gpstVisDriverStatus->u32PrevNNID = (u32)-1;
	}
	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_NN_TABLE) {
		VIS_LOG_INFO("Differen from the previous NN Table.\n");
		pstUsecaseInfo->u32MD1 |= BIT(15);
	} else {
		VIS_LOG_INFO("no need to load NN Table.\n");
		pstUsecaseInfo->u32MD1 &= ~BIT(15);
	}

	if (cur != EN_USECASE_ID_ANALOG_BYPASS &&
	    pstUsecaseInfo->u8Tx0FpsIdx != gpstVisDriverStatus->stUsecaseInfo.u8Tx0FpsIdx)
		gpstVisDriverStatus->u32Flow |= VIS_FLOW_CUR_FPS_CHANGE;
	else
		gpstVisDriverStatus->u32Flow &= ~VIS_FLOW_CUR_FPS_CHANGE;

	if (pstUsecaseInfo->u8PQOption2Byte3 & BIT(3)) {
		if (!gpstVisDriverStatus->bDscEnable) {
			gpstVisDriverStatus->u32Flow =
				(gpstVisDriverStatus->u32Flow & ~0x7800U) | 0x1800U;
			gpstVisDriverStatus->bDscEnable = 1;
		}
	} else {
		if (gpstVisDriverStatus->bDscEnable) {
			gpstVisDriverStatus->u32Flow =
				(gpstVisDriverStatus->u32Flow & ~0x7800U) | 0x0800U;
			gpstVisDriverStatus->bDscEnable = 0;
		}
	}

	if (pstUsecaseInfo->u16RxDataRate != pstUsecaseInfo->u16TxDataRate) {
		if (!gpstVisDriverStatus->bDataRateDiff) {
			gpstVisDriverStatus->bDataRateDiff = 1;
			gpstVisDriverStatus->u32Flow =
				(gpstVisDriverStatus->u32Flow & ~0x6000U) | 0x0800U;
		}
	} else {
		if (gpstVisDriverStatus->bDataRateDiff) {
			gpstVisDriverStatus->bDataRateDiff = 0;
			gpstVisDriverStatus->u32Flow =
				(gpstVisDriverStatus->u32Flow & ~0x6000U) | 0x0800U;
		}
	}

	if (!(pstUsecaseInfo->u32PQOption1 & BIT(24))) {
		vis_display_reset_LightPlus_param();
	} else {
		u32 r = pstUsecaseInfo->u32LightPlusRate;
		gpstVisDriverStatus->u16HDRLightPlusSdr2hdrRate =
			((r >> 12) & 0xf) * 10 + ((r >> 8) & 0xf);
		gpstVisDriverStatus->u16HDRLightPlusSdr2hdrThresholdRate =
			((r >> 4) & 0xf) * 10 + (r & 0xf);
	}

	VIS_LOG_INFO("prepare Usecase Flow 0x%08X\n", gpstVisDriverStatus->u32Flow);
	gpstVisDriverStatus->u16XMLUpdateFlag |= 0x02e2;
	if ((gpstVisDriverStatus->u8TESource & 0xfe) == 0x0e)
		gpstVisDriverStatus->u32Flow |= VIS_FLOW_TE_SETUP;

	showUsecaseInfo(pstUsecaseInfo);
	VIS_LOG_INFO("Prepare Usecase Success");
	return VIS_SUCCESS;
}

static int setIdlemgrThread(void *data)
{
	VIS_LOG_DETAIL("idlemgr_param: %d\n", idlemgr_param);
	vis_display_ops_set_idlemgr(idlemgr_param);
	return 0;
}

static void createIdlemgrThread(int param)
{
	VIS_LOG_DETAIL("start\n");
	idlemgr_param = param;
	setIdlemgrTask = kthread_run(setIdlemgrThread, NULL, "VIS_SET_IDLEMGR");
	if (IS_ERR(setIdlemgrTask))
		VIS_LOG_ERR("It is failed to create setIdlemgrThread\n");
	VIS_LOG_DETAIL("end\n");
}

static int setPQTriggerThread(void *data)
{
	VIS_LOG_DETAIL("pq_trigger_param: %d\n", pq_trigger_param);
	vis_display_ops_set_pq_trigger(pq_trigger_param);
	return 0;
}

static void createPQTriggerThread(int param)
{
	VIS_LOG_DETAIL("start\n");
	pq_trigger_param = param;
	setPQTriggerTask = kthread_run(setPQTriggerThread, NULL, "VIS_SET_PQ_TRIGGER");
	if (IS_ERR(setPQTriggerTask))
		VIS_LOG_ERR("It is failed to create setPQTriggerThread\n");
	VIS_LOG_DETAIL("end\n");
}

long vis_ops_setSceneMode(struct vis_usecase_info *pstUsecaseInfo)
{
	u8 cur_id = gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID;
	u8 new_id = pstUsecaseInfo->u8UsecaseID;
	u8 burst_buf[0x44];
	u32 reg_val = 0;
	ktime_t t_total, t_step;
	long ret;
	int rc;

	burst_cmd_count = (burst_cmd_count + 1 > 0xfffe) ? 0 : (burst_cmd_count + 1);
	VIS_LOG_INFO("from %d to %d usecase start u32SystemTimeMS: %d\n",
		     cur_id, new_id, pstUsecaseInfo->u32SystemTimeMS);

	if (cur_id == EN_USECASE_ID_ANALOG_BYPASS && new_id == EN_USECASE_ID_ANALOG_BYPASS) {
		VIS_LOG_WARN("The current and next usecase both are analog bypass.\n");
		return VIS_SUCCESS;
	}

	t_total = ktime_get();
	ret = prepareUsecase(pstUsecaseInfo);
	if (ret) {
		VIS_LOG_ERR("prepare usecase fail\n");
		return ret;
	}

	if ((gpstVisDriverStatus->u32Option & VIS_OPT_CHECK_FPS_MATCH) &&
	    ((gpstVisDriverStatus->u32Flow & (VIS_FLOW_TE_SETUP | VIS_FLOW_CHECK_FPS_MATCH)) == VIS_FLOW_CHECK_FPS_MATCH)) {
		VIS_LOG_DETAIL("Check FPS \n");
		if (!vis_dsi_isPanelFpsMatch(pstUsecaseInfo->u8Tx0FpsIdx)) {
			VIS_LOG_ERR("TX0 FPS does not match the panel fps\n");
			return VIS_ERROR_PARAMETER;
		}
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_POWER_BOOTUP) {
		t_step = ktime_get();
		ret = vis_power_sendCommand(EN_POWER_CMD_BOOTUP);
		if (ret) {
			VIS_LOG_ERR("PowerCommand: Bootup is failed.\n");
			return ret;
		}
		VIS_LOG_PE("It is success for the Romocde ready. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	if (gpstVisDriverStatus->u32Option & VIS_OPT_CROSS_CURSOR) {
		VIS_LOG_INFO("Enable IC debug cursor \n");
		pstUsecaseInfo->u8PQOption2Byte3 |= BIT(0);
	}

	if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_USECASE_READY &&
	    (gpstVisDriverStatus->stUsecaseInfo.u8PQOption2Byte3 & BIT(4))) {
		getDeviceRegister(VIS_REG_USECASE_SYS, &reg_val);
		VIS_LOG_INFO("Check IC state: 0x%x\n", reg_val);
		if (reg_val == VIS_SIG_BULLET_CHAT_RUN) {
			rc = sendDeviceCommand(0x0f, 0xfa, 1);
			if (rc) {
				VIS_LOG_ERR("notify IC switch error\n");
				return rc;
			}
			rc = pollingRegister(VIS_REG_USECASE_SYS, VIS_SIG_USECASE_READY,
					     0xffff0000U, 200);
			if (rc) {
				VIS_LOG_ERR("bullet chat mechanism swtiching error\n");
				return rc;
			}
		}
	}

	if (gpstVisDriverStatus->enState >= EN_DISPLAY_STATE_MAINCODE) {
		VIS_LOG_INFO("FPS change status cur:%d pre:%d",
			     !!(gpstVisDriverStatus->u32Flow & VIS_FLOW_CUR_FPS_CHANGE),
			     !!(gpstVisDriverStatus->u32Flow & VIS_FLOW_PRE_FPS_CHANGE));
		rc = pollingRegister(VIS_REG_USECASE_SYS, VIS_SIG_USECASE_READY,
				     0xffff0000U, 200);
		if (rc) {
			VIS_LOG_ERR("IC status error\n");
			sendDeviceCommand(0x0f, 0xff, 0);
			return rc;
		}
	}

	if (pstUsecaseInfo->u32SystemTimeMS != gpstVisDriverStatus->stUsecaseInfo.u32SystemTimeMS &&
	    new_id == EN_USECASE_ID_D2) {
		u32 cur_fps;
		VIS_LOG_INFO("timestamp pre: %d new: %d FPS: %d\n",
			     gpstVisDriverStatus->stUsecaseInfo.u32SystemTimeMS,
			     pstUsecaseInfo->u32SystemTimeMS, pstUsecaseInfo->u8Tx0FpsIdx);
		cur_fps = vis_dis_get_fps();
		VIS_LOG_INFO("Before FPS: %d %u\n", pstUsecaseInfo->u8Tx0FpsIdx, cur_fps);
		switch (cur_fps) {
		case 60:  pstUsecaseInfo->u8Tx0FpsIdx = 2; break;
		case 90:  pstUsecaseInfo->u8Tx0FpsIdx = 3; break;
		case 120: pstUsecaseInfo->u8Tx0FpsIdx = 4; break;
		case 144: pstUsecaseInfo->u8Tx0FpsIdx = 5; break;
		default:  VIS_LOG_INFO("Not change\n"); break;
		}
		VIS_LOG_INFO("After FPS: %d %u\n", pstUsecaseInfo->u8Tx0FpsIdx, cur_fps);
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_BURST_CMD) {
		t_step = ktime_get();
		if (memcmp(&gpstVisDriverStatus->stUsecaseInfo, pstUsecaseInfo, 0x44) == 0) {
			VIS_LOG_WARN("The burst command is same as previous.\n");
			return VIS_SUCCESS;
		}
		memcpy(burst_buf, pstUsecaseInfo, 0x44);
		rc = sendDeviceBurstCommand(0x44, burst_buf);
		if (rc) {
			VIS_LOG_ERR("It is failed to send usecase info.\n");
			return rc;
		}
		VIS_LOG_INFO("It is success to send usecase info sendDeviceBurstCommand. delta_time = %llu",
			     vis_ktime_delta_ms(t_step));
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_BOOTING_INFO) {
		t_step = ktime_get();
		ret = vis_boot_bootingInfo();
		if (ret) {
			VIS_LOG_ERR("It is failed to send Booting info.\n");
			return ret;
		}
		VIS_LOG_PE("It is success to send Booting info. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_SEND_XML) {
		t_step = ktime_get();
		ret = vis_pq_sendXMLData(pstUsecaseInfo);
		if (ret) {
			VIS_LOG_ERR("It is failed to send XML info.\n");
			return ret;
		}
		VIS_LOG_PE("It is success to send XML info. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	if ((gpstVisDriverStatus->u32Option & VIS_OPT_BOOT_BOOTCODE) &&
	    (gpstVisDriverStatus->u32Flow & VIS_FLOW_BOOTCODE)) {
		t_step = ktime_get();
		ret = vis_boot_bootcode(!!(gpstVisDriverStatus->u32Option & VIS_OPT_CHECKSUM_BOOTCODE),
					true, pstUsecaseInfo);
		if (ret) {
			VIS_LOG_ERR("It is failed to send bootcode.\n");
			return ret;
		}
		rc = pollingRegister(VIS_REG_DEVICE_STATE, VIS_SIG_BOOTCODE_ACTIVE,
				     0xffffffffU, 5000);
		if (rc) {
			VIS_LOG_ERR("It is failed to boot bootcode.\n");
			return rc;
		}
		gpstVisDriverStatus->enState = EN_DISPLAY_STATE_BOOTCODE;
		VIS_LOG_PE("It is success to boot bootcode. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_BURST_CMD) {
		u32 dbg_val = 0;
		setDeviceRegister(VIS_REG_DEBUG_EN, 0x5a000001U);
		setDeviceRegister(VIS_REG_ASIC_DEBUG_LVL, gu32ASICDebugLevel);
		getDeviceRegister(VIS_REG_ASIC_DEBUG_LVL, &dbg_val);
		VIS_LOG_INFO("debug log u32regValue:0x%08X\n", dbg_val);
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_TE_SETUP) {
		t_step = ktime_get();
		VIS_LOG_INFO("Usecase flow TE setup in IC stage(%d)\n",
			     gpstVisDriverStatus->enState);
		if ((gpstVisDriverStatus->u8TESource & 0xfe) == 0x0e) {
			VIS_LOG_INFO("Use Internal TE\n");
			vis_factory_set_pwd();
			gpstVisDriverStatus->u8TESource = 13;
		} else {
			VIS_LOG_INFO("Use Panel TE\n");
			setDeviceRegister(VIS_REG_TE_PANEL, 0x5a550000U);
		}
		VIS_LOG_INFO("It is success to set TE Source. delta_time = %llu",
			     vis_ktime_delta_ms(t_step));
		VIS_LOG_INFO("Give some delay!!\n");
		msleep(1000);
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_MAINCODE) {
		t_step = ktime_get();
		ret = vis_boot_maincode(!!(gpstVisDriverStatus->u32Option & VIS_OPT_CHECKSUM_MAINCODE),
					true, pstUsecaseInfo);
		if (ret) {
			VIS_LOG_ERR("It is failed to send maincode.\n");
			return ret;
		}
		rc = pollingRegister(VIS_REG_DEVICE_STATE, VIS_SIG_MAINCODE_ACTIVE,
				     0xffffffffU, 5000);
		if (rc) {
			VIS_LOG_ERR("It is failed to boot maincode.\n");
			return rc;
		}
		gpstVisDriverStatus->enState = EN_DISPLAY_STATE_MAINCODE;
		VIS_LOG_INFO("It is success to boot maincode. delta_time = %llu",
			     vis_ktime_delta_ms(t_step));
	}

	{
		u32 gex_val = 0;
		if (!getDeviceRegister(VIS_REG_GEX_EXT, &gex_val)) {
			VIS_LOG_ERR("It is failed to read GEX tabel extension result.(Reg:0x9F0A0210)\n");
		} else if (gex_val == 0x5a000001U) {
			VIS_LOG_INFO("F/W support GEX table extension.\n");
		} else {
			VIS_LOG_WARN("F/W does not support GEX table extension!(Reg:0x9F0A0210=0x%x)\n",
				     gex_val);
		}
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_BURST_NOTIFY) {
		t_step = ktime_get();
		rc = sendDeviceCommand(0x0f, 0xf8, (u16)burst_cmd_count);
		if (rc) {
			VIS_LOG_ERR("It is failed to send API CMD: BURST CMD updated.\n");
			return rc;
		}
		VIS_LOG_PE("It is success to process command. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_NN_TABLE) {
		t_step = ktime_get();
		rc = pollingRegister(VIS_REG_USECASE_SYS, VIS_SIG_NN_READY,
				     0xffff0000U, 5000);
		if (rc) {
			VIS_LOG_ERR("It is failed to NN ready.\n");
			return rc;
		}
		ret = vis_pq_sendDisplayNNTable(pstUsecaseInfo);
		if (ret) {
			VIS_LOG_ERR("It is failed to send NN Table.\n");
			return ret;
		}
		rc = sendDeviceCommand(0x0f, 0xf9, 0);
		if (rc) {
			VIS_LOG_ERR("It is failed to notify IC.\n");
			return rc;
		}
		VIS_LOG_PE("It is success to send NN Table. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_WAIT_READY_TO_SEND) {
		t_step = ktime_get();
		rc = pollingRegister(VIS_REG_USECASE_SYS, VIS_SIG_READY_TO_SEND,
				     0xffff0000U, 5000);
		if (rc) {
			VIS_LOG_ERR("It is failed to wait ready-to-send done.\n");
			return rc;
		}
		VIS_LOG_PE("It is success to switch stage: ReadyToSend. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_PPS_TABLE) {
		t_step = ktime_get();
		ret = vis_pq_sendPPSTable(pstUsecaseInfo);
		if (ret) {
			VIS_LOG_ERR("It is failed to send PPS Table.\n");
			return ret;
		}
		VIS_LOG_PE("It is success to send PPS Table. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	gpstVisDriverStatus->stUsecaseInfo = *pstUsecaseInfo;
	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_CUR_FPS_CHANGE)
		gpstVisDriverStatus->u32Flow |= VIS_FLOW_PRE_FPS_CHANGE;
	else
		gpstVisDriverStatus->u32Flow &= ~VIS_FLOW_PRE_FPS_CHANGE;

	VIS_LOG_INFO("from %d to %d usecase end\n", cur_id, new_id);
	VIS_LOG_PE("END, total_time = %llu", vis_ktime_delta_ms(t_total));
	return VIS_SUCCESS;
}

int vis_ops_forceAB(void)
{
	int rc;

	VIS_LOG_WARN("in enState[%d] and force to AB\n", gpstVisDriverStatus->enState);
	gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID = EN_USECASE_ID_ANALOG_BYPASS;
	vis_notify_send_msg(gstrForceToAB, strnlen(gstrForceToAB, sizeof(gstrForceToAB)));

	setDeviceRegister(VIS_REG_FORCE_AB, VIS_SIG_FORCE_AB_REQ);
	rc = pollingRegister(VIS_REG_FORCE_AB, VIS_SIG_FORCE_AB_ACK, 0xffffffffU, 100);
	if (rc) {
		VIS_LOG_WARN("polling MAIN_CONTROL_FORCE_AB failed\n");
		return rc;
	}
	VIS_LOG_INFO("polling MAIN_CONTROL_FORCE_AB sucess\n");
	memset(&gpstVisDriverStatus->stUsecaseInfo, 0, sizeof(gpstVisDriverStatus->stUsecaseInfo));
	gpstVisDriverStatus->enState         = EN_DISPLAY_STATE_FORCE_AB;
	gpstVisDriverStatus->bESDCheckEnable = 0;
	return 0;
}

long setSceneMode(unsigned long arg)
{
	struct vis_usecase_info stInfo = {};
	size_t missing;
	long ret;

	missing = copy_from_user(&stInfo, (void __user *)arg, sizeof(stInfo));
	if (missing) {
		VIS_LOG_ERR("missing = %zu\n", missing);
		return VIS_ERROR_COPY_FROM_USER;
	}

	if (stInfo.u8UsecaseID != EN_USECASE_ID_ANALOG_BYPASS && vis_display_ops_set_idlemgr) {
		VIS_LOG_INFO("disable idlemgr");
		createIdlemgrThread(0);
	}
	if ((stInfo.u32PQOption1 & 0xf) && vis_display_ops_set_pq_trigger) {
		VIS_LOG_INFO("disable pq trigger");
		createPQTriggerThread(2);
	}
	if (stInfo.u8UsecaseID == EN_USECASE_ID_ANALOG_BYPASS) {
		VIS_LOG_INFO("disable esd check");
		gpstVisDriverStatus->bESDCheckEnable = 0;
	}

	VIS_LOG_INFO("Kernel display state start %d", gpstVisDriverStatus->enState);
	ret = vis_ops_setSceneMode(&stInfo);
	if (ret) {
		VIS_LOG_WARN("It is failed to setSceneMode.\n");
		if (vis_display_ops_set_idlemgr) {
			VIS_LOG_INFO("enable idlemgr");
			createIdlemgrThread(1);
		}
		if (vis_display_ops_set_pq_trigger) {
			VIS_LOG_INFO("enable pq trigger");
			createPQTriggerThread(0);
		}
		if (gpstVisDriverStatus->u32Option & VIS_OPT_RESET_IC_ON_FAIL) {
			VIS_LOG_ERR("To Reset Device to Standby.\n");
			vis_ops_forceAB();
			vis_power_sendCommand(EN_POWER_CMD_RECOVERY);
		}
	}
	VIS_LOG_INFO("Kernel display state end %d", gpstVisDriverStatus->enState);
	return ret;
}

long vis_ops_setSceneTrigger(struct vis_usecase_info *pstUsecaseInfo)
{
	u8 cmd_id = pstUsecaseInfo->u8UsecaseID;
	ktime_t t_step;
	long ret;
	int rc;

	if (gpstVisDriverStatus->u32Option & VIS_OPT_CROSS_CURSOR) {
		VIS_LOG_INFO("Enable IC debug cursor \n");
		pstUsecaseInfo->u8PQOption2Byte3 |= BIT(0);
	}
	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_NN_TABLE) {
		VIS_LOG_INFO("Differen from the previous NN Table.\n");
		pstUsecaseInfo->u32MD1 |= BIT(15);
	} else {
		VIS_LOG_INFO("no need to load NN Table.\n");
		pstUsecaseInfo->u32MD1 &= ~BIT(15);
	}

	if (gpstVisDriverStatus->enState <= EN_DISPLAY_STATE_BOOTCODE) {
		VIS_LOG_WARN("The Display State is %d\n", gpstVisDriverStatus->enState);
		return VIS_ERROR_FAIL;
	}

	if ((gpstVisDriverStatus->u32Option & VIS_OPT_CHECK_USECASE_READY) &&
	    (gpstVisDriverStatus->u32Flow & VIS_FLOW_USECASE_READY)) {
		t_step = ktime_get();
		rc = pollingRegister(VIS_REG_USECASE_SYS, VIS_SIG_USECASE_READY | cmd_id,
				     0xffff00ffU, 700);
		if (rc) {
			VIS_LOG_ERR("It is failed to usecase ready enCmdUsecase:%d.\n", cmd_id);
			return rc;
		}
		gpstVisDriverStatus->enState = EN_DISPLAY_STATE_USECASE_READY;
		VIS_LOG_PE("It is success to switch stage: UsecaseReady. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	if (gpstVisDriverStatus->u32Flow & VIS_FLOW_POWER_STANDBY) {
		t_step = ktime_get();
		ret = vis_power_sendCommand(EN_POWER_CMD_SHUTDOWN);
		if (ret) {
			VIS_LOG_ERR("PowerCommand: Bootup is failed.\n");
			return ret;
		}
		VIS_LOG_PE("It is success to switch stage: ReadyToSend. delta_time = %llu",
			   vis_ktime_delta_ms(t_step));
	}

	if (pstUsecaseInfo->u8UsecaseID == EN_USECASE_ID_ANALOG_BYPASS) {
		gpstVisDriverStatus->u16Mode             = 0;
		gpstVisDriverStatus->u16SDRMaxNits       = 0;
		gpstVisDriverStatus->u16HDRMaxNits       = 0;
		gpstVisDriverStatus->u16SDR2HDRThreshold = 0;
		gpstVisDriverStatus->u16HDRThreshold     = 0;
	}
	return VIS_SUCCESS;
}

long setSceneTrigger(unsigned long arg)
{
	struct vis_usecase_info stInfo = {};
	size_t missing;
	long ret;

	missing = copy_from_user(&stInfo, (void __user *)arg, sizeof(stInfo));
	if (missing) {
		VIS_LOG_ERR("missing = %zu\n", missing);
		return VIS_ERROR_COPY_FROM_USER;
	}

	VIS_LOG_INFO("Kernel display state start %d", gpstVisDriverStatus->enState);
	ret = vis_ops_setSceneTrigger(&stInfo);
	if (ret) {
		VIS_LOG_WARN("It is failed to setSceneTrigger\n");
		sendDeviceCommand(0x0f, 0xff, 0);
		if (vis_display_ops_set_idlemgr) {
			VIS_LOG_INFO("enable idlemgr");
			createIdlemgrThread(1);
		}
		if (vis_display_ops_set_pq_trigger) {
			VIS_LOG_INFO("enable pq trigger");
			createPQTriggerThread(0);
		}
		if (gpstVisDriverStatus->u32Option & VIS_OPT_RESET_IC_ON_FAIL) {
			VIS_LOG_ERR("To Reset Device to Standby.\n");
			vis_ops_forceAB();
			vis_power_sendCommand(EN_POWER_CMD_RECOVERY);
		}
	} else {
		if (stInfo.u8UsecaseID == EN_USECASE_ID_ANALOG_BYPASS && vis_display_ops_set_idlemgr) {
			VIS_LOG_INFO("enable idlemgr");
			createIdlemgrThread(1);
		}
		if (!(stInfo.u32PQOption1 & 0xf) && vis_display_ops_set_pq_trigger) {
			VIS_LOG_INFO("enable pq trigger");
			createPQTriggerThread(0);
		}
		if (stInfo.u8UsecaseID != EN_USECASE_ID_ANALOG_BYPASS) {
			VIS_LOG_DETAIL("enable esd check");
			gpstVisDriverStatus->bESDCheckEnable = 1;
		}
	}
	VIS_LOG_INFO("Kernel display state end %d", gpstVisDriverStatus->enState);
	return ret;
}

int dsi_panel_send_asic_hdr_light_plus_cmd(void)
{
	struct dsi_panel_cmd_set cmd_sets = {};
	struct dsi_cmd_desc cmd = {};
	u8 payload[14];
	u8 uid;
	int rc;

	if (!gpstVisDriverStatus || !gpstVisDriverStatus->pstSdeConnector ||
	    !gpstVisDriverStatus->pstSdeConnector->display) {
		VIS_LOG_ERR("vis not initial\n");
		return (int)VIS_ERROR_PARAMETER;
	}

	uid = gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID;
	if (!(gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & BIT(24)) ||
	    (uid != EN_USECASE_ID_DB2 && uid != EN_USECASE_ID_DB3 && uid != EN_USECASE_ID_D2)) {
		gpstVisDriverStatus->bHDRLightPlusChange = 0;
		return (int)VIS_ERROR_FAIL;
	}

	gpstVisDriverStatus->bHDRLightPlusChange = 1;
	VIS_LOG_DETAIL("[in]bHDRLightPlusChange is True\n");

	payload[0] = 'N';
	payload[1] = 'V';
	payload[2] = 'T';
	payload[3] = '0';
	payload[4]  = gpstVisDriverStatus->u16Mode & 0xff;
	payload[5]  = (gpstVisDriverStatus->u16Mode >> 8) & 0xff;
	payload[6]  = gpstVisDriverStatus->u16SDRMaxNits & 0xff;
	payload[7]  = (gpstVisDriverStatus->u16SDRMaxNits >> 8) & 0xff;
	payload[8]  = gpstVisDriverStatus->u16HDRMaxNits & 0xff;
	payload[9]  = (gpstVisDriverStatus->u16HDRMaxNits >> 8) & 0xff;
	payload[10] = gpstVisDriverStatus->u16SDR2HDRThreshold & 0xff;
	payload[11] = (gpstVisDriverStatus->u16SDR2HDRThreshold >> 8) & 0xff;
	payload[12] = gpstVisDriverStatus->u16HDRThreshold & 0xff;
	payload[13] = (gpstVisDriverStatus->u16HDRThreshold >> 8) & 0xff;

	cmd.msg.channel = 0;
	cmd.msg.type    = MIPI_DSI_DCS_LONG_WRITE;
	cmd.msg.tx_len  = sizeof(payload);
	cmd.msg.tx_buf  = payload;

	cmd_sets.state  = DSI_CMD_SET_STATE_HS;    /* 1 */
	cmd_sets.count  = 1;
	cmd_sets.cmds   = &cmd;

	if (!vis_display_ops_send_mipi_cmd) {
		VIS_LOG_ERR("vis_display_ops_send_mipi_cmd is NULL! Check DSI driver probe status.");
		return (int)VIS_ERROR_FAIL;
	}
	VIS_LOG_DETAIL("[in]vis_display_ops_send_mipi_cmd is not NULL !!!\n");
	rc = vis_display_ops_send_mipi_cmd(
		(struct dsi_display *)gpstVisDriverStatus->pstSdeConnector->display,
		&cmd_sets);
	return (rc < 0) ? -ECOMM /* -70 */ : 0;
}
EXPORT_SYMBOL(dsi_panel_send_asic_hdr_light_plus_cmd);

int vis_ops_set_light_plus(unsigned long arg)
{
	struct vis_light_plus_param stParam = {};
	size_t missing;
	u16 hdr_max, sdr2hdr_th;

	missing = copy_from_user(&stParam, (void __user *)arg, sizeof(stParam));
	if (missing) {
		VIS_LOG_ERR("missing = %zu\n", missing);
		return (int)VIS_ERROR_COPY_FROM_USER;
	}

	if (gpstVisDriverStatus->u16SDRMaxNits != stParam.u16SDRMaxNits)
		gpstVisDriverStatus->bHDRLightPlusChange = 1;

	gpstVisDriverStatus->u16SDRMaxNits = stParam.u16SDRMaxNits;
	gpstVisDriverStatus->u16Mode       = stParam.u16Mode;

	hdr_max    = (u16)(((s32)gpstVisDriverStatus->u16HDRLightPlusSdr2hdrRate * stParam.u16SDRMaxNits) / 10);
	sdr2hdr_th = (u16)(((s32)gpstVisDriverStatus->u16HDRLightPlusSdr2hdrThresholdRate * stParam.u16SDRMaxNits) / 10);
	if (hdr_max >= 0x1ea)
		hdr_max = 0x1e9;

	gpstVisDriverStatus->u16HDRMaxNits       = hdr_max;
	gpstVisDriverStatus->u16SDR2HDRThreshold = sdr2hdr_th;
	gpstVisDriverStatus->u16HDRThreshold     = hdr_max;

	if (gpstVisDriverStatus->bGradientReset == 1) {
		gpstVisDriverStatus->u16LastHDRMaxNits = 0;
		gpstVisDriverStatus->u16PrevHDRMaxNits = 0;
		gpstVisDriverStatus->bGradientReset    = 0;
	}
	if (!gpstVisDriverStatus->bGradientDone) {
		if (gpstVisDriverStatus->u16HDRMaxNits == gpstVisDriverStatus->u16LastHDRMaxNits)
			gpstVisDriverStatus->bHDRLightPlusChange = 0;

		if ((gpstVisDriverStatus->u16HDRMaxNits < gpstVisDriverStatus->u16LastHDRMaxNits &&
		     gpstVisDriverStatus->u16LastHDRMaxNits < gpstVisDriverStatus->u16PrevHDRMaxNits) ||
		    stParam.u16SDRMaxNits >= gpstVisDriverStatus->u16HDRLightPlusGradientOnParam) {
			gpstVisDriverStatus->bGradientDone = 1;
		} else {
			u16 on_param = gpstVisDriverStatus->u16HDRLightPlusGradientOnParam;
			gpstVisDriverStatus->u16SDRMaxNits       = on_param;
			gpstVisDriverStatus->u16PrevHDRMaxNits   = gpstVisDriverStatus->u16LastHDRMaxNits;
			gpstVisDriverStatus->u16SDR2HDRThreshold =
				(u16)(((s32)gpstVisDriverStatus->u16HDRLightPlusSdr2hdrThresholdRate * on_param) / 10);
			gpstVisDriverStatus->u16LastHDRMaxNits   = gpstVisDriverStatus->u16HDRMaxNits;
		}
	}

	VIS_LOG_DETAIL("u16Mode = %d, u16SDRMaxNits = %d, u16HDRMaxNits = %d, u16SDR2HDRThreshold = %d, u16HDRThreshold = %d, bHDRLightPlusSdr2hdrRate = %02d, bHDRLightPlusSdr2hdrThresholdRate = %02d",
		       gpstVisDriverStatus->u16Mode,
		       gpstVisDriverStatus->u16SDRMaxNits,
		       gpstVisDriverStatus->u16HDRMaxNits,
		       gpstVisDriverStatus->u16SDR2HDRThreshold,
		       gpstVisDriverStatus->u16HDRThreshold,
		       gpstVisDriverStatus->u16HDRLightPlusSdr2hdrRate,
		       gpstVisDriverStatus->u16HDRLightPlusSdr2hdrThresholdRate);

	return dsi_panel_send_asic_hdr_light_plus_cmd();
}

int vis_dsi_send_touch_info(struct vis_touch_info *info)
{
	struct dsi_panel_cmd_set cmd_sets = {};
	struct dsi_cmd_desc cmd = {};
	struct dsi_display *display;
	u8 payload[16];
	u8 uid;
	ktime_t dsi_time;
	int rc;

	uid = gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID;
	if (uid != EN_USECASE_ID_DB2 && uid != EN_USECASE_ID_DB3 && uid != EN_USECASE_ID_D2)
		return (int)VIS_ERROR_FAIL;

	if (!gpstVisDriverStatus || !gpstVisDriverStatus->pstSdeConnector ||
	    !gpstVisDriverStatus->pstSdeConnector->display) {
		VIS_LOG_ERR("vis not initial\n");
		return (int)VIS_ERROR_PARAMETER;
	}
	display = (struct dsi_display *)gpstVisDriverStatus->pstSdeConnector->display;

	payload[0] = 'N';
	payload[1] = 'V';
	payload[2] = 'T';
	payload[3] = '2';
	memcpy(&payload[4], info, 12);

	cmd.msg.channel = 0;
	cmd.msg.type    = MIPI_DSI_DCS_LONG_WRITE;
	cmd.msg.tx_len  = sizeof(payload);
	cmd.msg.tx_buf  = payload;

	cmd_sets.state  = DSI_CMD_SET_STATE_HS;    /* 1 */
	cmd_sets.count  = 1;
	cmd_sets.cmds   = &cmd;

	dsi_time = ktime_get();
	if (!vis_display_ops_send_mipi_cmd) {
		VIS_LOG_ERR("vis_display_ops_send_mipi_cmd is NULL! Check DSI driver probe status.");
		return (int)VIS_ERROR_FAIL;
	}

	VIS_LOG_INFO("send touchInfo cmd Begin! \n");
	rc = vis_display_ops_send_mipi_cmd(display, &cmd_sets);
	if (rc) {
		VIS_LOG_ERR("send touchInfo cmd failed! \n");
		return (int)VIS_ERROR_FAIL;
	}
	VIS_LOG_INFO("send touchInfo cmd End! \n");
	VIS_LOG_DETAIL("enabled = (%u), gameType(%u), uiShift(%u), orientation(%u), eventFlag = (%u), direction(%u), positionX(%u), positionY(%u)\n",
		       info->enabled, info->gameType, info->uiShift, info->orientation,
		       info->eventFlag, info->direction, info->positionX, info->positionY);
	if (debug_level <= 2) {
		s64 delta_ns = ktime_to_ns(dsi_time) - (s64)info->touchInfoTime;
		long ms = (long)(delta_ns / 1000000);
		long us = (long)((delta_ns - ms * 1000000LL) / 1000);
		VIS_LOG_DETAIL("touchInfoTime = (%llu), DSI_Time = (%llu), Delta_Time = (%ld.%ld)\n",
			       info->touchInfoTime, (u64)ktime_to_ns(dsi_time), ms, us);
	}
	return 0;
}

static u32 get_fps_change_handshaking_delay(u8 fps_idx)
{
	static const u16 fps_tbl[4] = { 60, 90, 120, 144 };
	u32 fps, delay_ms;

	if ((u8)(fps_idx - 2) < 4) {
		fps = fps_tbl[fps_idx - 2];
	} else {
		VIS_LOG_WARN("invalid frame rate, so calculation equals to 60Hz\n");
		fps = 60;
	}
	delay_ms = (1000U / fps) * 4U;
	VIS_LOG_INFO("total_delay_ms:%d\n", delay_ms);
	return delay_ms;
}

int vis_ops_wait_handshaking_command(int cmd)
{
	u8 uid;
	u32 delay_ms;

	switch (cmd) {
	case EN_HANDSHAKE_FPS_START:
		if (!gpstVisDriverStatus) {
			VIS_LOG_ERR("vis not initial\n");
			return (int)VIS_ERROR_PARAMETER;
		}
		uid = gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID;
		if (uid == EN_USECASE_ID_DB2 || uid == EN_USECASE_ID_DB3) {
			VIS_LOG_INFO("DB2/DB3 fps change\n");
			delay_ms = get_fps_change_handshaking_delay(
				gpstVisDriverStatus->stUsecaseInfo.u8Tx0FpsIdx);
			return pollingRegister(VIS_REG_HANDSHAKE_FPS, 1, 1, delay_ms) != 0;
		} else if (uid == EN_USECASE_ID_ANALOG_BYPASS) {
			VIS_LOG_WARN("Invalid scenario, %d\n", uid);
			return 3;
		} else {
			VIS_LOG_INFO("(TODO) D2 fps change\n");
			return 0;
		}

	case EN_HANDSHAKE_FPS_STOP:
		if (!gpstVisDriverStatus) {
			VIS_LOG_ERR("vis not initial\n");
			return (int)VIS_ERROR_PARAMETER;
		}
		uid = gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID;
		if (uid == EN_USECASE_ID_DB2 || uid == EN_USECASE_ID_DB3) {
			VIS_LOG_INFO("DB/DB3 fps change\n");
			if (!setDeviceRegisterBit(VIS_REG_HANDSHAKE_FPS, 1, 1, 1)) {
				VIS_LOG_ERR("[setDeviceRegisterBit] fail to set reg(0x%08x)[1] = 1\n",
					    VIS_REG_HANDSHAKE_FPS);
				return 1;
			}
			return pollingRegister(VIS_REG_HANDSHAKE_FPS, 0, 1, 80) != 0;
		} else if (uid == EN_USECASE_ID_ANALOG_BYPASS) {
			VIS_LOG_WARN("Invalid scenario, %d\n", uid);
			return 3;
		} else {
			VIS_LOG_INFO("(TODO) D2 fps change\n");
			return 0;
		}

	case EN_HANDSHAKE_SCENE_1:
		return pollingRegister(VIS_REG_HANDSHAKE_SCENE, 1, 1, 50) != 0;

	case EN_HANDSHAKE_SCENE_2:
		return pollingRegister(VIS_REG_HANDSHAKE_SCENE, 2, 2, 50) != 0;

	case EN_HANDSHAKE_NOOP_4:
	case EN_HANDSHAKE_NOOP_5:
		return 0;

	default:
		VIS_LOG_WARN("Invalid cmd: %d\n", cmd);
		return 0;
	}
}
EXPORT_SYMBOL(vis_ops_wait_handshaking_command);

long vis_mi_esd_resetAB(void)
{
	int rc;

	VIS_LOG_INFO("%s[%d] send netlink to asic hal \n", __func__, __LINE__);
	vis_notify_send_msg(gstrESD_ResetAB, strnlen(gstrESD_ResetAB, sizeof(gstrESD_ResetAB)));

	if (!gpstVisDriverStatus) {
		VIS_LOG_ERR("gpstVisDriverStatus not initial\n");
		return VIS_ERROR_PARAMETER;
	}
	if (gpstVisDriverStatus->enState <= EN_DISPLAY_STATE_STANDBY) {
		VIS_LOG_INFO("in enState[EN_DISPLAY_STATE_INACTIVE|EN_DISPLAY_STATE_STANDBY], do nothing\n");
		return VIS_SUCCESS;
	}

	VIS_LOG_INFO("in enState[%d] and force to AB\n", gpstVisDriverStatus->enState);
	gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID = EN_USECASE_ID_ANALOG_BYPASS;
	setDeviceRegister(VIS_REG_FORCE_AB, VIS_SIG_FORCE_AB_REQ);
	rc = pollingRegister(VIS_REG_FORCE_AB, VIS_SIG_FORCE_AB_ACK, 0xffffffffU, 100);
	if (rc) {
		VIS_LOG_INFO("polling MAIN_CONTROL_FORCE_AB failed\n");
		return rc;
	}

	VIS_LOG_INFO("polling MAIN_CONTROL_FORCE_AB sucess\n");
	gpstVisDriverStatus->enState = EN_DISPLAY_STATE_FORCE_AB;
	memset(&gpstVisDriverStatus->stUsecaseInfo, 0, sizeof(gpstVisDriverStatus->stUsecaseInfo));
	gpstVisDriverStatus->bESDCheckEnable = 0;
	return VIS_SUCCESS;
}
EXPORT_SYMBOL(vis_mi_esd_resetAB);

long vis_mi_esd_recover_usecase(void)
{
	VIS_LOG_INFO("%s[%d] send netlink to asic hal \n", __func__, __LINE__);
	vis_notify_send_msg(gstrESD_Recover_Usecase,
			    strnlen(gstrESD_Recover_Usecase, sizeof(gstrESD_Recover_Usecase)));
	return VIS_SUCCESS;
}
EXPORT_SYMBOL(vis_mi_esd_recover_usecase);

static long sendAPICommand(unsigned long arg)
{
	struct vis_api_cmd stCmd = {};
	u32 raw_cmd = 0;
	size_t missing;
	int rc;

	missing = copy_from_user(&stCmd, (void __user *)arg, sizeof(stCmd));
	if (missing) {
		VIS_LOG_ERR("missing = %zu\n", missing);
		return VIS_ERROR_COPY_FROM_USER;
	}
	memcpy(&raw_cmd, &stCmd, sizeof(raw_cmd));
	VIS_LOG_INFO("api cmd: 0x%08X\n", raw_cmd);

	switch (stCmd.u8MainType) {
	case 0x00: /* generalSetting */
		if (stCmd.u8SubType != 0x00 && stCmd.u8SubType != 0x02) {
			VIS_LOG_WARN("Invalid Sub Type: %d\n", stCmd.u8SubType);
			return VIS_ERROR_PARAMETER;
		}
		if (stCmd.u16Value)
			stCmd.u16Value = 1;
		return sendDeviceCommand(0x00, stCmd.u8SubType, stCmd.u16Value);

	case 0x01: /* memcSetting */
		if (stCmd.u8SubType != 0x00 && stCmd.u8SubType != 0x03) {
			VIS_LOG_WARN("Invalid Sub Type: %d\n", stCmd.u8SubType);
			return VIS_ERROR_PARAMETER;
		}
		rc = sendDeviceCommand(0x01, stCmd.u8SubType, stCmd.u16Value);
		if (rc)
			return rc;
		gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 =
			(gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & ~0xfU) |
			(stCmd.u16Value & 0xfU);
		return 0;

	case 0x03: /* wbSetting */
		if (stCmd.u8SubType > 0x06) {
			VIS_LOG_WARN("Invalid Sub Type: %d\n", stCmd.u8SubType);
			return VIS_ERROR_PARAMETER;
		}
		if (stCmd.u8SubType == 0x00 && stCmd.u16Value)
			stCmd.u16Value = 1;
		return sendDeviceCommand(0x03, stCmd.u8SubType, stCmd.u16Value);

	case 0x04: /* mipiSetting */
		if (stCmd.u8SubType > 0x01) {
			VIS_LOG_WARN("Invalid Sub Type: %d\n", stCmd.u8SubType);
			return VIS_ERROR_PARAMETER;
		}
		return sendDeviceCommand(0x04, stCmd.u8SubType, stCmd.u16Value);

	case 0x07: /* windowSetting */
		if (stCmd.u8SubType != 0x01 && stCmd.u8SubType != 0x06) {
			VIS_LOG_WARN("Invalid Sub Type: %d\n", stCmd.u8SubType);
			return VIS_ERROR_PARAMETER;
		}
		return sendDeviceCommand(0x07, stCmd.u8SubType, stCmd.u16Value);

	case 0x0b: { /* pqSetting */
		bool valid = false;
		u8 sub = stCmd.u8SubType;
		u16 val = stCmd.u16Value;

		if (sub >= 0x20 && sub <= 0x55)
			valid = !!(BIT_ULL(sub - 0x20) & 0x003d000109ff000fULL);
		else if (sub >= 0x60 && sub <= 0x81)
			valid = !!(BIT_ULL(sub - 0x60) & 0x0000000300010003ULL);
		else if (sub >= 0xc0 && sub <= 0xc3)
			valid = true;

		if (!valid) {
			VIS_LOG_WARN("Invalid Sub Type: %d\n", sub);
			return VIS_ERROR_PARAMETER;
		}
		rc = sendDeviceCommand(0x0b, sub, val);
		if (rc)
			return rc;

		switch (sub) {
		case 0x20:
			gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 =
				(gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & ~(0x3U << 16)) |
				((val & 0x3U) << 16);
			break;
		case 0x30:
			gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 =
				(gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & ~(0x7U << 4)) |
				((val & 0x7U) << 4);
			break;
		case 0x37:
			gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 =
				(gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & ~(0x7U << 12)) |
				((val & 0x7U) << 12);
			break;
		case 0x40: {
			u32 pq1 = gpstVisDriverStatus->stUsecaseInfo.u32PQOption1;
			if (val == 0) {
				pq1 &= ~(BIT(15) | (0x3U << 18));
			} else if (val <= 3) {
				pq1 = (pq1 & ~(BIT(15) | (0x3U << 18))) | ((val & 0x3U) << 18);
			} else {
				pq1 = (pq1 & ~(0x3U << 18)) | BIT(15);
			}
			gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 = pq1;
			break;
		}
		case 0x50: {
			u32 pq1 = (gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & ~(0x7U << 25)) |
				  ((val & 0x7U) << 25);
			if (val & 0xf8)
				pq1 |= BIT(8);
			else
				pq1 &= ~BIT(8);
			gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 = pq1;
			break;
		}
		case 0x53: {
			u32 pq1 = (gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & ~(0x7U << 9)) |
				  ((val & 0x7U) << 9);
			if (val & 0xf8)
				pq1 |= BIT(7);
			else
				pq1 &= ~BIT(7);
			gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 = pq1;
			break;
		}
		case 0x54:
			gpstVisDriverStatus->stUsecaseInfo.u32MD1 =
				(gpstVisDriverStatus->stUsecaseInfo.u32MD1 & ~(0x3U << 12)) |
				((val & 0x3U) << 12);
			break;
		case 0x55: {
			u16 pq2 = (gpstVisDriverStatus->stUsecaseInfo.u16PQOption2Lo & ~0x7U) |
				  (val & 0x7U);
			if (val & 0xf8)
				pq2 |= BIT(5);
			else
				pq2 &= ~BIT(5);
			gpstVisDriverStatus->stUsecaseInfo.u16PQOption2Lo = pq2;
			break;
		}
		case 0x60:
			gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 =
				(gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & ~(0x3U << 20)) |
				((val & 0x3U) << 20);
			break;
		case 0x61:
			gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 =
				(gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & ~BIT(24)) |
				((val & 0x1U) << 24);
			break;
		default:
			break;
		}
		return 0;
	}

	case 0x0f: { /* customSetting */
		bool valid = false;
		u8 sub = stCmd.u8SubType;
		if (sub <= 0x30)
			valid = !!(BIT_ULL(sub) & (BIT_ULL(48) | (3ULL << 32) | 0x801fULL));
		else if (sub >= 0xf8 && sub <= 0xfa)
			valid = true;

		if (!valid) {
			VIS_LOG_WARN("Invalid Sub Type: %d\n", sub);
			return VIS_ERROR_PARAMETER;
		}
		return sendDeviceCommand(0x0f, sub, stCmd.u16Value);
	}

	default:
		VIS_LOG_WARN("Invalid Main Type: %d\n", stCmd.u8MainType);
		return VIS_ERROR_PARAMETER;
	}
}

static long vis_ops_getFrcStatus(unsigned long arg)
{
	struct vis_frc_status stStatus = {};

	stStatus.enState       = gpstVisDriverStatus->enState;
	stStatus.bMipiBusReady = vis_dsi_isMipiBusReady() ? 1 : 0;
	return copy_to_user((void __user *)arg, &stStatus, sizeof(stStatus));
}

static long getAbnormalStatus(unsigned long arg)
{
	u32 reg_val = 0;
	int pin;
	long ret;

	if (readAPICmd(0x8fa2ffffU, &reg_val)) {
		VIS_LOG_ERR("abnormal_check fail !!\n");
	} else {
		if (copy_to_user((void __user *)arg, &reg_val, sizeof(reg_val)))
			VIS_LOG_ERR("copy_to_user fail !!\n");
		else
			VIS_LOG_INFO("Get Abnormal Status : u32RegValue[0x%08x]\n", reg_val);
	}

	if (reg_val == 0x80118000U) {
		if (setDeviceRegister(VIS_REG_ABNORMAL_PIN_CTRL, 0x01810087U)) {
			VIS_LOG_INFO("abnormal pin start setting success, Give some delay!!\n");
			msleep(150);
		} else {
			VIS_LOG_INFO("abnormal pin start  setting fail!!\n");
		}
	}

	pin = vis_gpio_get_abnormal_status();
	VIS_LOG_INFO("Get Abnormal PIN: %d\n", pin);

	if ((pin == 1 && (reg_val & ~0x10U) == 0x80118000U) ||
	    (pin == 0 && reg_val == 0x00110000U)) {
		ret = VIS_SUCCESS;
	} else {
		VIS_LOG_ERR("-- Abnormal PIN && Status Inconsistency --\n");
		ret = VIS_ERROR_COPY_FROM_USER;
	}

	if (reg_val == 0x80118000U) {
		if (setDeviceRegister(VIS_REG_ABNORMAL_PIN_CTRL, 0x01810086U))
			VIS_LOG_INFO("abnormal pin close setting success\n");
		else
			VIS_LOG_INFO("abnormal pin close setting fail!!\n");
	}
	return ret;
}

static long getPanelESDStatus(unsigned long arg)
{
	u32 val = 0;

	if (!getDeviceRegister(VIS_REG_PANEL_ESD, &val)) {
		VIS_LOG_ERR("It is failed to read api result\n");
		return VIS_ERROR_FAIL;
	}
	val >>= 24;
	VIS_LOG_INFO("u32ESDStatus = 0x%08x\n", val);
	if (copy_to_user((void __user *)arg, &val, sizeof(val)))
		return VIS_ERROR_COPY_FROM_USER;
	return VIS_SUCCESS;
}

static long handleReadRegister(unsigned long arg)
{
	struct vis_read_reg stReg = {};
	size_t missing;

	missing = copy_from_user(&stReg, (void __user *)arg, sizeof(stReg));
	if (missing) {
		VIS_LOG_ERR("missing = %zu\n", missing);
		return VIS_ERROR_COPY_FROM_USER;
	}
	VIS_LOG_INFO("Read Register(0x%08X)", stReg.u32Address);
	if (!getDeviceRegister(stReg.u32Address, &stReg.u32Value)) {
		VIS_LOG_ERR("It is failed to getDeviceRegister\n");
		return VIS_ERROR_NOT_READY;
	}
	VIS_LOG_INFO("Read Register(0x%08X) Value (0x%08X)", stReg.u32Address, stReg.u32Value);
	missing = copy_to_user((void __user *)arg, &stReg, sizeof(stReg));
	if (missing) {
		VIS_LOG_ERR("missing = %zu\n", missing);
		return VIS_ERROR_COPY_FROM_USER;
	}
	return VIS_SUCCESS;
}

static long checkUseCaseReady(void)
{
	u32 reg_val = 0;
	int rc;

	if (!(gpstVisDriverStatus->u32Flow & VIS_FLOW_WAIT_READY_TO_SEND))
		return VIS_SUCCESS;

	rc = pollingRegister(VIS_REG_USECASE_SYS, VIS_SIG_USECASE_READY, 0xffff0000U, 5000);
	if (rc) {
		VIS_LOG_ERR("It is failed to usecase ready.\n");
		return rc;
	}
	getDeviceRegister(VIS_REG_USECASE_SYS, &reg_val);
	VIS_LOG_INFO("u32regValue: 0x%08X\n", reg_val);
	if ((reg_val & 0xffff000fU) == VIS_SIG_USECASE_READY)
		vis_power_sendCommand(EN_POWER_CMD_SHUTDOWN);
	else
		gpstVisDriverStatus->enState = EN_DISPLAY_STATE_USECASE_READY;
	return VIS_SUCCESS;
}

static long setSPISetting(unsigned long arg)
{
	struct vis_spi_setting stSpi = {};
	size_t missing;

	missing = copy_from_user(&stSpi, (void __user *)arg, sizeof(stSpi));
	if (missing) {
		VIS_LOG_ERR("missing = %zu\n", missing);
		return VIS_ERROR_COPY_FROM_USER;
	}

	switch (stSpi.u32Type) {
	case 0:
		setSpiClock(stSpi.u32Value);
		return 0;
	case 1:
		return reinitSpiWriteBufferMemory(0, stSpi.u32Value);
	case 2:
		return reinitSpiWriteBufferMemory(1, stSpi.u32Value);
	case 3:
		if (stSpi.u32Value == 0)
			setSpiClock(0x22);
		else if (stSpi.u32Value == 1)
			setSpiClock(1);
		return 0;
	case 4:
	case 5: {
		struct vis_spidev_data *pstSpiDevData = getSpiDevData();
		long status;

		if (!pstSpiDevData)
			return VIS_ERROR_NOT_READY;
		mutex_lock(&pstSpiDevData->RegisterAccessLock);
		if (pstSpiDevData->suspended) {
			mutex_unlock(&pstSpiDevData->RegisterAccessLock);
			return VIS_ERROR_NOT_READY;
		}
		status = (stSpi.u32Type == 4) ? getDeviceStatus() : getWriteStatus();
		mutex_unlock(&pstSpiDevData->RegisterAccessLock);
		return status;
	}
	case 6:
		gpstVisDriverStatus->u32SpiBufMode = stSpi.u32Value;
		return 0;
	case 7:
		if (stSpi.u32Value == 0)
			gpstVisDriverStatus->u32SpiDebugFlags = 0;
		else
			gpstVisDriverStatus->u32SpiDebugFlags |= stSpi.u32Value;
		return 0;
	case 8:
		reinitSpiWriteBufferMemory(0, stSpi.u32Value);
		return 0;
	case 9:
		reinitSpiWriteBufferMemory(1, stSpi.u32Value);
		return 0;
	case 10:
		gpstVisDriverStatus->u32SpiBurstParam = stSpi.u32Value;
		return 0;
	case 11:
		return getSpiClock();
	default:
		VIS_LOG_WARN("Invalid Type: %d\n", stSpi.u32Type);
		return VIS_ERROR_PARAMETER;
	}
}

static long vis_ops_handleReadPanelFPS(unsigned long arg)
{
	u32 fps = vis_dis_get_fps();
	size_t copied;

	VIS_LOG_INFO("handleReadPanelFPS : %d\n", fps);
	copied = copy_to_user((void __user *)arg, &fps, sizeof(fps));
	if (copied) {
		VIS_LOG_ERR("u32Copied = %zu\n", copied);
		return (long)(int)VIS_ERROR_COPY_FROM_USER;
	}
	return 0;
}

static long getAsicSetting(unsigned long arg)
{
	struct vis_usecase_info stInfo = gpstVisDriverStatus->stUsecaseInfo;
	size_t missing;

	missing = copy_to_user((void __user *)arg, &stInfo, sizeof(stInfo));
	if (missing) {
		VIS_LOG_ERR("missing = %zu\n", missing);
		return VIS_ERROR_COPY_FROM_USER;
	}
	return VIS_SUCCESS;
}

static int vis_ops_sendDisplayOrientation(unsigned long arg)
{
	u32 cmd = 0x0f620000U + (u32)arg;

	if (writeAPICmd(cmd)) {
		VIS_LOG_ERR("orientation:%d, writeAPICmd fail Cmd:(0x%08x)\n", (int)arg, cmd);
		return (int)VIS_ERROR_FAIL;
	}
	VIS_LOG_INFO("orientation = %d\n", (int)arg);
	return 0;
}

void vis_ops_cancel_heartbeat_work(void)
{
	if (workqueue_Heartbeat)
		cancel_work_sync(&work_Heartbeat);
}

static void handleWorkQueueCheckHeartbeat(struct work_struct *work)
{
	struct vis_spidev_data *pstSpiDevData = getSpiDevData();
	u32 rom_status = 0, usecase_sys = 0, rx_magic = 0;
	u32 abnormal_cnt = 0;
	int i;

	if (!pstSpiDevData || pstSpiDevData->suspended ||
	    !gpstVisDriverStatus || !gpstVisDriverStatus->bESDCheckEnable ||
	    gpstVisDriverStatus->enState != EN_DISPLAY_STATE_USECASE_READY ||
	    atomic_read(&gpstVisDriverStatus->abort_preload)) {
		if (gpstVisDriverStatus)
			gpstVisDriverStatus->bNeedRecovery = 0;
		return;
	}

	for (i = 0; i < 3; i++) {
		if (pstSpiDevData->suspended ||
		    !gpstVisDriverStatus->bESDCheckEnable ||
		    gpstVisDriverStatus->enState != EN_DISPLAY_STATE_USECASE_READY ||
		    atomic_read(&gpstVisDriverStatus->abort_preload)) {
			gpstVisDriverStatus->bNeedRecovery = 0;
			return;
		}
		VIS_LOG_DETAIL("i=%d\n", i);
		getDeviceRegister(VIS_REG_DEVICE_STATE, &rom_status);
		getDeviceRegister(VIS_REG_USECASE_SYS, &usecase_sys);
		VIS_LOG_DETAIL("u32RomInitStatus = 0x%08x, u32UsecaseSys = 0x%08x\n",
			       rom_status, usecase_sys);

		if (rom_status == VIS_SIG_MAINCODE_ACTIVE &&
		    ((usecase_sys & 0xffff0000U) == VIS_SIG_USECASE_READY ||
		     (usecase_sys & 0xffff0000U) == VIS_SIG_BULLET_CHAT_RUN)) {
			VIS_LOG_DETAIL("SendMagicValue=0x%x\n", SendMagicValue);
			setDeviceRegister(VIS_REG_HEARTBEAT_TX, SendMagicValue);
			msleep(300);
			if (pstSpiDevData->suspended ||
			    !gpstVisDriverStatus->bESDCheckEnable ||
			    gpstVisDriverStatus->enState != EN_DISPLAY_STATE_USECASE_READY) {
				gpstVisDriverStatus->bNeedRecovery = 0;
				return;
			}
			if (getDeviceRegister(VIS_REG_HEARTBEAT_RX, &rx_magic)) {
				VIS_LOG_DETAIL("ReceiveMagicValue=0x%x\n", rx_magic);
				if (rx_magic != SendMagicValue)
					abnormal_cnt++;
			}
		}
		SendMagicValue = (SendMagicValue + 1) & 0xffffU;
	}

	gpstVisDriverStatus->bNeedRecovery = (abnormal_cnt == 3) ? 1 : 0;
	VIS_LOG_DETAIL("u32AbnormalCount=%d, bNeedRecovery=%d\n",
		       abnormal_cnt, gpstVisDriverStatus->bNeedRecovery);

	if (gpstVisDriverStatus->bNeedRecovery == 1 &&
	    gpstVisDriverStatus->bESDCheckEnable &&
	    gpstVisDriverStatus->enState == EN_DISPLAY_STATE_USECASE_READY &&
	    !pstSpiDevData->suspended) {
		VIS_LOG_INFO("bNeedRecovery=%d\n", 1);
		VIS_LOG_INFO("ReceiveMagicValue=0x%x\n", rx_magic);
		if (vis_mi_esd_recover_handle) {
			struct sde_connector *conn = gpstVisDriverStatus->pstSdeConnector;
			struct dsi_display *display;

			if (!conn || !conn->display) {
				VIS_LOG_ERR("sde connector not initial\n");
				return;
			}
			display = (struct dsi_display *)conn->display;
			if (!display->panel) {
				VIS_LOG_ERR("invalid display/panel\n");
				return;
			}
			vis_mi_esd_recover_handle(display->panel->mi_cfg.esd_err_irq, conn);
		}
	}
}

static int checkHeartbeatThread(void *data)
{
	while (!kthread_should_stop()) {
		if (gpstVisDriverStatus && gpstVisDriverStatus->bESDCheckEnable == 1 &&
		    gpstVisDriverStatus->enState == EN_DISPLAY_STATE_USECASE_READY &&
		    !atomic_read(&gpstVisDriverStatus->abort_preload))
			queue_work(workqueue_Heartbeat, &work_Heartbeat);
		msleep(2000);
	}
	return 0;
}

static bool is_ioctl_allowed(u32 cmd)
{
	const u32 *tbl;
	size_t count, i;

	for (i = 0; i < ARRAY_SIZE(gau32IoctlCmdPassInAll); i++) {
		if (gau32IoctlCmdPassInAll[i] == cmd)
			return true;
	}

	switch (gpstVisDriverStatus->enState) {
	case EN_DISPLAY_STATE_STANDBY:
		tbl = gau32IoctlCmdPassStandby;
		count = ARRAY_SIZE(gau32IoctlCmdPassStandby);
		break;
	case EN_DISPLAY_STATE_ROMCODE:
		tbl = gau32IoctlCmdPassRomcode;
		count = ARRAY_SIZE(gau32IoctlCmdPassRomcode);
		break;
	case EN_DISPLAY_STATE_BOOTCODE:
		tbl = gau32IoctlCmdPassInAll;
		count = ARRAY_SIZE(gau32IoctlCmdPassInAll);
		break;
	case EN_DISPLAY_STATE_MAINCODE:
		tbl = gau32IoctlCmdPassMaincode;
		count = ARRAY_SIZE(gau32IoctlCmdPassMaincode);
		break;
	case EN_DISPLAY_STATE_USECASE_READY:
		tbl = gau32IoctlCmdPassUsecaseReady;
		count = ARRAY_SIZE(gau32IoctlCmdPassUsecaseReady);
		break;
	default:
		tbl = gau32IoctlCmdPassInAll;
		count = ARRAY_SIZE(gau32IoctlCmdPassInAll);
		break;
	}

	for (i = 0; i < count; i++) {
		if (tbl[i] == cmd)
			return true;
	}
	return false;
}

static long ioctl_vis_display(struct file *filp, unsigned int cmd, unsigned long arg)
{
	long ret = 0;

	if (_IOC_TYPE(cmd) != VIS_IOC_MAGIC) {
		VIS_LOG_ERR("%s(%d) wrong cmd = %u\n", __func__, __LINE__, cmd);
		return -ENOTTY;
	}

	if (!is_ioctl_allowed(cmd)) {
		VIS_LOG_WARN("It is not support to do ioctl in current state (%d), cmd:%d (cmd setusecase(1) = %lu).\n",
			     gpstVisDriverStatus->enState, cmd, (unsigned long)NVT_IOC_WR_USECASE);
		return VIS_ERROR_FAIL;
	}

	if ((gpstVisDriverStatus->u32Option & (VIS_OPT_FACTORY_ENV | VIS_OPT_KEEP_FACTORY_ENV)) ==
	    (VIS_OPT_FACTORY_ENV | VIS_OPT_KEEP_FACTORY_ENV) &&
	    cmd != NVT_IOC_WR_STEP_TEST && cmd != NVT_IOC_WR_BASETEST) {
		VIS_LOG_WARN("bKeepFactoryEnv is true -> skip all ioctl setting.\n");
		return 0;
	}

	mutex_lock(&gpstVisDriverStatus->stIoctlLock);

	switch (cmd) {
	case NVT_IOC_WR_USECASE:
		VIS_LOG_DETAIL("NVT_IOC_WR_USECASE\n");
		if ((gpstVisDriverStatus->u32Option & (VIS_OPT_FACTORY_ENV | VIS_OPT_KEEP_FACTORY_ENV)) ==
		    (VIS_OPT_FACTORY_ENV | VIS_OPT_KEEP_FACTORY_ENV)) {
			VIS_LOG_WARN("set usecase skip-> keep factory test env \n");
			ret = 0;
			break;
		}
		VIS_LOG_DETAIL("setSceneMode: start\n");
		mutex_lock(&gpstVisDriverStatus->stSetUsecaseLock);
		ret = setSceneMode(arg);
		VIS_LOG_INFO("%s(%d) NVT_IOC_WR_USECASE ret:%ld\n", __func__, __LINE__, ret);
		mutex_unlock(&gpstVisDriverStatus->stSetUsecaseLock);
		VIS_LOG_DETAIL("setSceneMode: end\n");
		if ((gpstVisDriverStatus->u32Option & VIS_OPT_FACTORY_ENV) && ret) {
			VIS_LOG_WARN("set usecase fail-> keep factory test env \n");
			gpstVisDriverStatus->u32Option |= VIS_OPT_KEEP_FACTORY_ENV;
		}
		break;

	case NVT_IOC_WR_TRIGGER:
		VIS_LOG_INFO("NVT_IOC_WR_TRIGGER\n");
		ret = setSceneTrigger(arg);
		break;

	case NVT_IOC_WR_API_CMD:
		VIS_LOG_DETAIL("NVT_IOC_WR_API_CMD\n");
		ret = sendAPICommand(arg);
		break;

	case NVT_IOC_WR_POWER:
		VIS_LOG_DETAIL("NVT_IOC_WR_POWER\n");
		ret = vis_test_setPower(arg);
		break;

	case NVT_IOC_WR_RESET:
		VIS_LOG_DETAIL("NVT_IOC_WR_RESET\n");
		ret = vis_power_sendCommand(EN_POWER_CMD_RESET);
		break;

	case NVT_IOC_WR_FRC_STATUS:
		VIS_LOG_DETAIL("NVT_IOC_WR_FRC_STATUS\n");
		ret = vis_ops_getFrcStatus(arg);
		break;

	case NVT_IOC_RD_ABNORMAL_STATUS:
		VIS_LOG_DETAIL("NVT_IOC_RD_ABNORMAL_STATUS\n");
		ret = getAbnormalStatus(arg);
		break;

	case NVT_IOC_RD_READY_STATUS:
		VIS_LOG_DETAIL("NVT_IOC_RD_READY_STATUS\n");
		ret = vis_gpio_get_ready_status_from_user(arg);
		break;

	case NVT_IOC_WR_DSI_CLOCK_SWITCH:
		VIS_LOG_DETAIL("NVT_IOC_WR_DSI_CLOCK_SWITCH\n");
		ret = vis_dsi_switchDsiClock(arg);
		break;

	case NVT_IOC_WR_ESD:
		VIS_LOG_DETAIL("NVT_IOC_WR_ESD\n");
		ret = getPanelESDStatus(arg);
		break;

	case NVT_IOC_WR_TIMESTAMP:
		VIS_LOG_DETAIL("NVT_IOC_WR_TIMESTAMP\n");
		ret = vis_boot_timestampInfo(arg);
		break;

	case NVT_IOC_RD_REGISTER:
		VIS_LOG_DETAIL("NVT_IOC_RD_REGISTER\n");
		ret = handleReadRegister(arg);
		break;

	case NVT_IOC_WR_USE_CASE_READY:
		VIS_LOG_DETAIL("NVT_IOC_WR_USE_CASE_READY\n");
		ret = checkUseCaseReady();
		break;

	case NVT_IOC_WR_DEBUG:
		VIS_LOG_DETAIL("NVT_IOC_WR_DEBUG: debug_level = %d arg = %lu\n", debug_level, arg);
		ret = vis_test_setDebugLevel(arg);
		break;

	case NVT_IOC_WR_STEP_TEST:
		VIS_LOG_DETAIL("NVT_IOC_WR_STEP_TEST\n");
		ret = vis_test_step_test(arg);
		break;

	case NVT_IOC_WR_SPI:
		VIS_LOG_DETAIL("NVT_IOC_WR_SPI\n");
		ret = setSPISetting(arg);
		break;

	case NVT_IOC_WR_BOOT:
		VIS_LOG_DETAIL("NVT_IOC_WR_BOOT\n");
		ret = vis_test_boot_test(arg);
		break;

	case NVT_IOC_WR_BASETEST:
		VIS_LOG_DETAIL("NVT_IOC_WR_BASETEST\n");
		ret = vis_test_base_test(arg);
		break;

	case NVT_IOC_WR_S_TIME:
		VIS_LOG_DETAIL("NVT_IOC_WR_S_TIME\n");
		ret = vis_test_sequential_time_test(arg);
		break;

	case NVT_IOC_WR_SENSOR:
		VIS_LOG_DETAIL("NVT_IOC_WR_SENSOR\n");
		ret = vis_test_sensor_test(arg);
		break;

	case NVT_IOC_WR_WATCHDOG:
		VIS_LOG_DETAIL("NVT_IOC_WR_WATCHDOG\n");
		ret = vis_test_watchdog_test(arg);
		break;

	case NVT_IOC_WR_FACTORY:
		VIS_LOG_DETAIL("NVT_IOC_WR_FACTORY\n");
		ret = vis_factory_set_factory_mode(arg);
		break;

	case NVT_IOC_RD_ASIC:
		VIS_LOG_DETAIL("NVT_IOC_RD_ASIC\n");
		ret = getAsicSetting(arg);
		break;

	case NVT_IOC_WR_DSI:
		VIS_LOG_DETAIL("NVT_IOC_WR_DSI\n");
		ret = vis_dsi_sendDsiCmd(arg);
		break;

	case NVT_IOC_WR_SEND_PQ_TABLE:
		VIS_LOG_DETAIL("NVT_IOC_WR_SEND_PQ_TABLE\n");
		ret = vis_test_pqTable_test(arg);
		break;

	case NVT_IOC_WR_SANITY_TEST:
		VIS_LOG_DETAIL("NVT_IOC_WR_SANITY_TEST\n");
		ret = vis_test_sanity_test(arg);
		break;

	case NVT_IOC_WR_DEVICE_OPS:
		VIS_LOG_DETAIL("NVT_IOC_WR_DEVICE_OPS: arg = %lu\n", arg);
		ret = vis_test_device_ops_test(arg);
		break;

	case NVT_IOC_WR_HDR10HLG_METADATA:
		VIS_LOG_DETAIL("NVT_IOC_WR_HDR10HLG_METADATA\n");
		ret = setHDR10HLGInfo(arg);
		break;

	case NVT_IOC_WR_HDR_LIGHT_PLUS:
		VIS_LOG_DETAIL("NVT_IOC_WR_HDR_LIGHT_PLUS\n");
		ret = vis_ops_set_light_plus(arg);
		break;

	case NVT_IOC_WR_SEND_3DLUT:
		VIS_LOG_INFO("NVT_IOC_WR_SEND_3DLUT\n");
		if (pollingRegister(VIS_REG_USECASE_SYS, VIS_SIG_USECASE_READY,
				    0xffff0000U, 5000)) {
			VIS_LOG_INFO("NVT_IOC_WR_SEND_3DLUT fail: Not in situation:5A21, no need to pass 3DLUT\n");
			ret = -ENOENT; /* -2 */
		} else {
			mutex_lock(&gpstVisDriverStatus->st3DlutLock);
			ret = vis_pq_send3DLUT9Info((u32)arg);
			mutex_unlock(&gpstVisDriverStatus->st3DlutLock);
		}
		break;

	case NVT_IOC_WR_PARTIAL_UPDATE:
		VIS_LOG_INFO("NVT_IOC_WR_PARTIAL_UPDATE\n");
		ret = vis_test_partial_update(arg);
		break;

	case NVT_IOC_WR_TOUCHINFO: {
		struct vis_touch_info stTouch = {};
		size_t missing;

		VIS_LOG_INFO("NVT_IOC_WR_TOUCHINFO\n");
		missing = copy_from_user(&stTouch, (void __user *)arg, sizeof(stTouch));
		if (missing) {
			VIS_LOG_ERR("missing = %zu\n", missing);
			ret = VIS_ERROR_COPY_FROM_USER;
		} else {
			VIS_LOG_INFO("eventFlag = (%u), direction(%u), positionX(%u), positionY(%u)\n",
				     stTouch.eventFlag, stTouch.direction,
				     stTouch.positionX, stTouch.positionY);
			ret = vis_dsi_send_touch_info(&stTouch);
		}
		break;
	}

	case NVT_IOC_WR_ASIC_DEBUG_MESSAGE:
		VIS_LOG_INFO("NVT_IOC_WR_ASIC_DEBUG_MESSAGE\n");
		gu32ASICDebugLevel = (u32)arg;
		VIS_LOG_INFO("gu32ASICDebugLevel = 0x%x\n", gu32ASICDebugLevel);
		ret = 0;
		break;

	case NVT_IOC_WR_GPIO:
		VIS_LOG_INFO("NVT_IOC_WR_GPIO\n");
		ret = vis_test_setGPIO(arg);
		break;

	case NVT_IOC_RD_PANEL_FPS:
		ret = vis_ops_handleReadPanelFPS(arg);
		break;

	case NVT_IOC_RD_PANEL_LCM_ID:
		VIS_LOG_INFO("NVT_IOC_RD_PANEL_LCM_ID\n");
		vis_boot_update_lcmid();
		ret = copy_to_user((void __user *)arg, &gpstVisDriverStatus->u32PanelId,
				   sizeof(gpstVisDriverStatus->u32PanelId));
		break;

	case NVT_IOC_WR_LIGHTPLUS_ON_PARAM:
		VIS_LOG_INFO("NVT_IOC_WR_LIGHTPLUS_ON_PARAM\n");
		if (!copy_from_user(&gpstVisDriverStatus->u16HDRLightPlusGradientOnParam,
				    (void __user *)arg, sizeof(u16))) {
			gpstVisDriverStatus->bGradientReset = 1;
			gpstVisDriverStatus->bGradientDone  = 0;
			VIS_LOG_INFO("get bHDRLightPlusGradientOnParam %d\n",
				     gpstVisDriverStatus->u16HDRLightPlusGradientOnParam);
		}
		ret = 0;
		break;

	case NVT_IOC_WR_ORIENTATION:
		VIS_LOG_INFO("NVT_IOC_WR_ORIENTATION\n");
		ret = vis_ops_sendDisplayOrientation(arg);
		break;

	default:
		VIS_LOG_WARN("default: arg = %lu\n", arg);
		ret = 0;
		break;
	}

	mutex_unlock(&gpstVisDriverStatus->stIoctlLock);
	return ret;
}

static long compat_ioctl_vis_display(struct file *filp, unsigned int cmd, unsigned long arg)
{
	return ioctl_vis_display(filp, cmd, (unsigned long)compat_ptr(arg));
}

static int open_vis_display(struct inode *inode, struct file *filp)
{
	struct vis_spidev_data *pstSpiDevData = getSpiDevData();
	int status;

	if (!pstSpiDevData) {
		VIS_LOG_ERR("There is no device\n");
		return -ENXIO;
	}
	mutex_lock(&device_list_lock);
	pstSpiDevData->users++;
	filp->private_data = pstSpiDevData;
	status = nonseekable_open(inode, filp);
	mutex_unlock(&device_list_lock);
	if (status)
		VIS_LOG_INFO("status = %d\n", status);
	return 0;
}

static int close_vis_display(struct inode *inode, struct file *filp)
{
	struct vis_spidev_data *pstSpiDevData;

	mutex_lock(&device_list_lock);
	filp->private_data = NULL;
	pstSpiDevData = getSpiDevData();
	if (!pstSpiDevData) {
		mutex_unlock(&device_list_lock);
		VIS_LOG_ERR("There is no pstSpiDevData\n");
		return (int)VIS_ERROR_PARAMETER;
	}
	pstSpiDevData->users--;
	mutex_unlock(&device_list_lock);
	if (pstSpiDevData->users)
		VIS_LOG_DETAIL("users = %u\n", pstSpiDevData->users);
	return 0;
}

static ssize_t read_vis_display(struct file *filp, char __user *buf,
				size_t count, loff_t *f_pos)
{
	VIS_LOG_INFO("START\n");
	return 0;
}

static ssize_t write_vis_display(struct file *filp, const char __user *buf,
				 size_t count, loff_t *f_pos)
{
	VIS_LOG_INFO("START\n");
	return 0;
}

static int fasync_vis_display(int fd, struct file *filp, int mode)
{
	struct vis_spidev_data *pstSpiDevData = getSpiDevData();

	if (!pstSpiDevData) {
		VIS_LOG_ERR("There is no spi data\n");
		return -1;
	}
	VIS_LOG_INFO("%s[%d]abnormal\n", __func__, __LINE__);
	return fasync_helper(fd, filp, mode, &pstSpiDevData->async_queue);
}

static const struct file_operations vis_display_fops = {
	.owner          = THIS_MODULE,
	.read           = read_vis_display,
	.write          = write_vis_display,
	.unlocked_ioctl = ioctl_vis_display,
	.compat_ioctl   = compat_ioctl_vis_display,
	.open           = open_vis_display,
	.release        = close_vis_display,
	.fasync         = fasync_vis_display,
};

static struct miscdevice vis_display_spidev = {
	.minor = MISC_DYNAMIC_MINOR,
	.name  = "vis_display_spidev",
	.fops  = &vis_display_fops,
};

static int vis_display_suspend(struct device *dev)
{
	struct vis_spidev_data *pstSpiDevData = getSpiDevData();

	if (gpstVisDriverStatus) {
		atomic_set(&gpstVisDriverStatus->abort_preload, 1);
		gpstVisDriverStatus->bESDCheckEnable = 0;
	}

	if (pstSpiDevData) {
		mutex_lock(&pstSpiDevData->RegisterAccessLock);
		pstSpiDevData->suspended = 1;
		mutex_unlock(&pstSpiDevData->RegisterAccessLock);
		vis_gpio_disable_abnormal_irq();
		vis_ops_cancel_heartbeat_work();
		VIS_LOG_INFO("vis_display: SPI quiesced for suspend\n");
	}
	return 0;
}

static int vis_display_resume(struct device *dev)
{
	struct vis_spidev_data *pstSpiDevData = getSpiDevData();

	if (pstSpiDevData) {
		mutex_lock(&pstSpiDevData->RegisterAccessLock);
		pstSpiDevData->suspended = 0;
		mutex_unlock(&pstSpiDevData->RegisterAccessLock);
		if (gpstVisDriverStatus &&
		    gpstVisDriverStatus->enState != EN_DISPLAY_STATE_INACTIVE)
			vis_gpio_enable_abnormal_irq();
		VIS_LOG_INFO("vis_display: SPI resumed\n");
	}
	return 0;
}

static const struct dev_pm_ops vis_display_pm_ops = {
	.suspend = vis_display_suspend,
	.resume  = vis_display_resume,
};

static int vis_display_host_probe(struct spi_device *spi)
{
	int status;

	VIS_LOG_INFO("%s[%d]\n", __func__, __LINE__);
	vis_display_spidev.parent = NULL;
	status = misc_register(&vis_display_spidev);
	if (status < 0) {
		VIS_LOG_ERR("misc_register : %d\n", status);
		return status;
	}
	VIS_LOG_INFO("%s[%d]\n", __func__, __LINE__);

	spi->bits_per_word = 8;
	setSpiDev(spi);
	vis_ops_initVisDriverStatus();
	vis_gpio_init(spi);
	vis_dsi_initVisDsiStatus();
	vis_notify_init();

	VIS_LOG_INFO("%s[%d]\n", __func__, __LINE__);
	return status;
}

static void vis_display_host_remove(struct spi_device *spi)
{
	releaseSpiDev();
	misc_deregister(&vis_display_spidev);
}

static const struct of_device_id vis_display_of_match[] = {
	{ .compatible = "novatek,vis-display" },
	{ }
};
MODULE_DEVICE_TABLE(of, vis_display_of_match);

struct spi_driver vis_display_host_driver = {
	.probe  = vis_display_host_probe,
	.remove = vis_display_host_remove,
	.driver = {
		.name           = "vis_display_host",
		.owner          = THIS_MODULE,
		.of_match_table = vis_display_of_match,
		.pm             = &vis_display_pm_ops,
	},
};
EXPORT_SYMBOL(vis_display_host_driver);

int __init vis_display_host_init(void)
{
	int status;

	gu32CountryVersion = get_hw_country_version();
	if (!is_mi_dev_support_nova())
		return 0;

	VIS_LOG_INFO("START\n");
	status = spi_register_driver(&vis_display_host_driver);
	VIS_LOG_INFO("status = %d\n", status);

	VIS_LOG_INFO("start\n");
	workqueue_Heartbeat = alloc_workqueue("workqueue_Heartbeat", 0, 0);
	INIT_WORK(&work_Heartbeat, handleWorkQueueCheckHeartbeat);
	checkHeartbeatTask = kthread_run(checkHeartbeatThread, NULL, "VIS_CHECK_HEARTBEAT");
	if (IS_ERR(checkHeartbeatTask))
		VIS_LOG_ERR("It is failed to create checkHeartbeatTask thread\n");
	VIS_LOG_INFO("end\n");
	return 0;
}

void __exit vis_display_host_exit(void)
{
	gu32CountryVersion = 0;
	if (!is_mi_dev_support_nova())
		return;

	VIS_LOG_INFO("START\n");
	vis_notify_exit();
	if (checkHeartbeatTask) {
		kthread_stop(checkHeartbeatTask);
		checkHeartbeatTask = NULL;
	}
	spi_unregister_driver(&vis_display_host_driver);
}
