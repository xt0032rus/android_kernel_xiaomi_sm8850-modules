// SPDX-License-Identifier: GPL-2.0-only

#include <linux/delay.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/string.h>
#include "vis_display_internal.h"

struct vis_dsi_status *gpstVisDsiStatus;

char gstrICSwitchToAB[32]   = "ICSwitchToAB";
char gstrAPPowerOn[32]      = "APPowerOn";
char gstrAPPowerOff[32]     = "APPowerOff";
char gstrFPSswitchto144[32] = "FPSswitchto144";
char gstrFPSswitchto120[32] = "FPSswitchto120";
char gstrFPSswitchto90[32]  = "FPSswitchto90";
char gstrFPSswitchto60[32]  = "FPSswitchto60";
char gstrFPSswitch_end[32]  = "FPSswitch_end";
char gstrSetBacklightOn[32] = "SetBacklightOn";

long vis_dsi_initVisDsiStatus(void)
{
	gpstVisDsiStatus = kzalloc(sizeof(*gpstVisDsiStatus), GFP_KERNEL);
	if (!gpstVisDsiStatus) {
		VIS_LOG_ERR("gsVisDsiStatus kzalloc failed\n");
		return VIS_ERROR_MEMORY;
	}

	gpstVisDsiStatus->u32PanelFps = 0;
	gpstVisDsiStatus->u32DataRate = 0;
	mutex_init(&gpstVisDsiStatus->stVisDsiCmdSendLock);

	VIS_LOG_INFO("vis_dsi_initVisDsiStatus success\n");
	return VIS_SUCCESS;
}

bool vis_dsi_isPanelFpsMatch(int s32SettingFps)
{
	unsigned int u32PanelFps = gpstVisDsiStatus->u32PanelFps;

	VIS_LOG_DETAIL("panel fps = %u\n", u32PanelFps);

	if ((s32SettingFps == EN_PANEL_FPS_120 && u32PanelFps == 120) ||
	    (s32SettingFps == EN_PANEL_FPS_90  && u32PanelFps == 90)  ||
	    (s32SettingFps == EN_PANEL_FPS_60  && u32PanelFps == 60)  ||
	    (s32SettingFps == EN_PANEL_FPS_144 && u32PanelFps == 144) ||
	    u32PanelFps == 0)
		return true;

	VIS_LOG_WARN("panel fps = %u, setting fps = %d\n", u32PanelFps, s32SettingFps);
	return false;
}

long vis_dsi_switchDsiClock(unsigned long arg)
{
	u16 u16ClockOpt = (u16)arg;

	if (u16ClockOpt > 1) {
		VIS_LOG_WARN("Invalid clock option : %d\n", u16ClockOpt);
		return VIS_ERROR_PARAMETER;
	}

	VIS_LOG_WARN("clock option : %d\n", u16ClockOpt);
	return sendDeviceCommand(0x04, 0x01, (u32)arg);
}

bool vis_dsi_isMipiBusReady(void)
{
	u32 u32Val = 0;

	if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_STANDBY ||
	    gpstVisDriverStatus->enState == EN_DISPLAY_STATE_USECASE_READY)
		return true;

	getDeviceRegister(VIS_REG_USECASE_SYS, &u32Val);
	if ((u32Val >> 16) == (VIS_SIG_USECASE_READY >> 16))
		return true;

	VIS_LOG_INFO("USECASE_INFO_SYS(0x%08x) = 0x%08x\n",
		     VIS_REG_USECASE_SYS, u32Val);
	return false;
}

long vis_dsi_sendDsiCmd(unsigned long arg)
{
	VIS_LOG_INFO("arg = %lu\n", arg);

	if (arg == EN_DSI_CMD_POWER_ON ||
	    arg == EN_DSI_CMD_POWER_OFF ||
	    arg == EN_DSI_CMD_RESET)
		vis_dsi_cmd_send((enum EN_DSI_CMD)arg, 0, NULL);
	else
		VIS_LOG_WARN("Invalid option\n");

	return VIS_SUCCESS;
}

int vis_dsi_cmd_send(enum EN_DSI_CMD enCmdType, unsigned int u32Length,
		     unsigned char *pu8Buffer)
{
	int ret = VIS_SUCCESS;
	unsigned int i;
	enum EN_DISPLAY_STATE enState;
	u32 u32PanelId = 0;

	if (!gpstVisDsiStatus) {
		VIS_LOG_ERR("gpstVisDsiStatus not initial\n");
		return VIS_ERROR_PARAMETER;
	}
	if (!gpstVisDriverStatus) {
		VIS_LOG_ERR("gpstVisDriverStatus not initial\n");
		return VIS_ERROR_PARAMETER;
	}

	VIS_LOG_DETAIL("[PE_VisDsiCmd]0_Start");
	VIS_LOG_DETAIL("[PE_VisDsiCmd]1_VisDsiCmdSend: start");

	mutex_lock(&gpstVisDsiStatus->stVisDsiCmdSendLock);

	VIS_LOG_DETAIL("enCmdType = %d\n", enCmdType);
	VIS_LOG_DETAIL("u32Length = %u\n", u32Length);
	for (i = 0; i < u32Length; i++)
		VIS_LOG_DETAIL("pu8Buffer[%d] = 0x%02x\n", i, pu8Buffer[i]);

	switch (enCmdType) {
	case EN_DSI_CMD_POWER_ON:
		VIS_LOG_INFO("[PE_VisDsiCmd]31_setPowerOn u32Length(%d)", u32Length);
		VIS_ATRACE_BEGIN("ASIC_vis_power_on");
		atomic_set(&gpstVisDriverStatus->abort_preload, 0);
		if (u32Length) {
			VIS_LOG_INFO("[paneldata]get lcm id \n");
			vis_boot_setPanelId(pu8Buffer[0]);
		}
		vis_notify_send_msg(gstrAPPowerOn, strlen(gstrAPPowerOn));
		ret = vis_power_sendCommand(EN_POWER_CMD_POWER_ON);
		VIS_ATRACE_END("ASIC_vis_power_on");
		break;

	case EN_DSI_CMD_POWER_OFF:
		VIS_LOG_INFO("[PE_VisDsiCmd]32_setPowerOff");
		VIS_ATRACE_BEGIN("ASIC_vis_power_off");
		atomic_set(&gpstVisDriverStatus->abort_preload, 1);
		gpstVisDriverStatus->bESDCheckEnable = 0;

		if (gpstVisDriverStatus->bPreloadProcess)
			VIS_LOG_INFO("waiting preload process\n");
		mutex_lock(&gpstVisDriverStatus->stSetUsecaseLock);
		mutex_unlock(&gpstVisDriverStatus->stSetUsecaseLock);

		enState = gpstVisDriverStatus->enState;
		VIS_LOG_INFO("in enState[%d], and notify hal to power off\n", enState);

		if (enState == EN_DISPLAY_STATE_INACTIVE ||
		    enState == EN_DISPLAY_STATE_STANDBY ||
		    enState == EN_DISPLAY_STATE_FORCE_AB) {
			VIS_LOG_INFO("in enState[EN_DISPLAY_STATE_INACTIVE|EN_DISPLAY_STATE_STANDBY], do nothing\n");
		} else {
			VIS_LOG_INFO("in enState[%d], and notify hal force to switch to AB\n",
				     enState);
			gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID = 0;
			vis_notify_send_msg(gstrICSwitchToAB, strlen(gstrICSwitchToAB));
			setDeviceRegister(VIS_REG_FORCE_AB, VIS_SIG_FORCE_AB_REQ);
			if (pollingRegister(VIS_REG_FORCE_AB,
					    VIS_SIG_FORCE_AB_ACK, 0xffffffffU, 100) == 0) {
				VIS_LOG_INFO("polling MAIN_CONTROL_FORCE_AB sucess\n");
				memset(&gpstVisDriverStatus->stUsecaseInfo, 0,
				       sizeof(gpstVisDriverStatus->stUsecaseInfo));
				gpstVisDriverStatus->enState = EN_DISPLAY_STATE_FORCE_AB;
				gpstVisDriverStatus->bESDCheckEnable = 0;
			} else {
				VIS_LOG_INFO("polling MAIN_CONTROL_FORCE_AB failed\n");
			}
		}

		vis_notify_send_msg(gstrAPPowerOff, strlen(gstrAPPowerOff));
		ret = vis_power_sendCommand(EN_POWER_CMD_POWER_OFF);
		VIS_ATRACE_END("ASIC_vis_power_off");
		break;

	case EN_DSI_CMD_RESET:
		VIS_LOG_INFO("[PE_VisDsiCmd]33_resetPower");
		ret = vis_power_sendCommand(EN_POWER_CMD_RESET);
		break;

	case EN_DSI_CMD_PANEL_ID:
		VIS_LOG_INFO("[PE_VisDsiCmd]36_panel id");
		VIS_LOG_INFO("[paneldata]get lcm id u32Length(%d)\n", u32Length);
		if (u32Length) {
			if (u32Length < sizeof(u32PanelId)) {
				memcpy(&u32PanelId, pu8Buffer, u32Length);
				vis_boot_setPanelId(u32PanelId);
			} else {
				vis_boot_setPanelId(*(u32 *)pu8Buffer);
			}
		}
		ret = VIS_SUCCESS;
		break;

	case EN_DSI_CMD_SET_BACKLIGHT_ON:
		VIS_LOG_DETAIL("[PE_VisDsiCmd]3c_setbacklighton\n");
		if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_FORCE_AB) {
			VIS_LOG_INFO("in force AB, reset 335 and send setbacklight on to hal\n");
			ret = vis_power_sendCommand(EN_POWER_CMD_RECOVERY);
			vis_notify_send_msg(gstrSetBacklightOn, strlen(gstrSetBacklightOn));
		}
		break;

	case EN_DSI_CMD_SET_BACKLIGHT_OFF:
		VIS_LOG_INFO("[PE_VisDsiCmd]3c_setbacklightoff\n");
		enState = gpstVisDriverStatus->enState;
		if (enState <= EN_DISPLAY_STATE_STANDBY) {
			VIS_LOG_INFO("in enState[EN_DISPLAY_STATE_INACTIVE|EN_DISPLAY_STATE_STANDBY], do nothing\n");
			ret = VIS_SUCCESS;
		} else {
			VIS_LOG_INFO("in enState[%d], and notify hal force to switch to AB\n",
				     enState);
			gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID = 0;
			vis_notify_send_msg(gstrICSwitchToAB, strlen(gstrICSwitchToAB));
			setDeviceRegister(VIS_REG_FORCE_AB, VIS_SIG_FORCE_AB_REQ);
			ret = pollingRegister(VIS_REG_FORCE_AB,
					      VIS_SIG_FORCE_AB_ACK, 0xffffffffU, 100);
			if (ret == 0) {
				VIS_LOG_INFO("polling MAIN_CONTROL_FORCE_AB sucess\n");
				gpstVisDriverStatus->enState = EN_DISPLAY_STATE_FORCE_AB;
				memset(&gpstVisDriverStatus->stUsecaseInfo, 0,
				       sizeof(gpstVisDriverStatus->stUsecaseInfo));
				gpstVisDriverStatus->bESDCheckEnable = 0;
			} else {
				VIS_LOG_INFO("polling MAIN_CONTROL_FORCE_AB failed\n");
			}
		}
		break;

	default:
		VIS_LOG_ERR("Invalid type = %d\n", enCmdType);
		ret = VIS_ERROR_PARAMETER;
		break;
	}

	mutex_unlock(&gpstVisDsiStatus->stVisDsiCmdSendLock);
	VIS_LOG_DETAIL("[PE_VisDsiCmd]4_End");
	return ret;
}

int vis_fps_notify(unsigned int u32Fps)
{
	VIS_LOG_DETAIL("Dsi Set Panel FPS to driver = %u\n", u32Fps);

	if (!gpstVisDsiStatus) {
		VIS_LOG_ERR("gpstVisDsiStatus not initial\n");
		return VIS_ERROR_PARAMETER;
	}

	gpstVisDsiStatus->u32PanelFps = u32Fps;
	return VIS_SUCCESS;
}

unsigned int vis_dis_get_fps(void)
{
	if (!gpstVisDsiStatus) {
		VIS_LOG_ERR("gpstVisDsiStatus not initial\n");
		return 0;
	}

	VIS_LOG_DETAIL("Current Panel FPS = %u\n", gpstVisDsiStatus->u32PanelFps);
	return gpstVisDsiStatus->u32PanelFps;
}

int vis_dsi_rate_notify(unsigned int u32DataRate)
{
	if (!gpstVisDsiStatus) {
		VIS_LOG_ERR("gpstVisDsiStatus not initial\n");
		return VIS_ERROR_PARAMETER;
	}

	VIS_LOG_INFO("Panel DataRate = %d Hz\n", u32DataRate);
	gpstVisDsiStatus->u32DataRate = u32DataRate;
	return VIS_SUCCESS;
}

int vis_dsi_getDateRate(unsigned int *pu32DataRateKHz)
{
	if (!gpstVisDsiStatus || gpstVisDsiStatus->u32DataRate == 0) {
		VIS_LOG_ERR("gpstVisDsiStatus not initial\n");
		return VIS_ERROR_PARAMETER;
	}

	if (pu32DataRateKHz) {
		*pu32DataRateKHz = gpstVisDsiStatus->u32DataRate / 100000U;
		VIS_LOG_INFO("get DataRate = %d KHz \n", *pu32DataRateKHz);
	}

	return VIS_SUCCESS;
}

int vis_dsi_cmd_recv(enum EN_DSI_CMD enCmdType, unsigned int u32Length,
		     unsigned char *pu8Buffer)
{
	if (!gpstVisDriverStatus) {
		VIS_LOG_ERR("vis not initial\n");
		return VIS_ERROR_PARAMETER;
	}

	switch (enCmdType) {
	case EN_DSI_CMD_IS_ANALOG_BYPASS:
		if (!u32Length || !pu8Buffer)
			return VIS_ERROR_PARAMETER;
		*pu8Buffer = (gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID == 0) ? 1 : 0;
		return VIS_SUCCESS;

	case EN_DSI_CMD_IS_USECASE_SETTING:
		if (!u32Length || !pu8Buffer)
			return VIS_ERROR_PARAMETER;
		*pu8Buffer = (gpstVisDriverStatus->enState >= EN_DISPLAY_STATE_ROMCODE &&
			      gpstVisDriverStatus->enState <= EN_DISPLAY_STATE_MAINCODE) ? 1 : 0;
		return VIS_SUCCESS;

	default:
		VIS_LOG_ERR("Invalid type = %d\n", enCmdType);
		return VIS_ERROR_PARAMETER;
	}
}

void vis_dsi_fps_update(int s32Fps)
{
	char strMsg[32] = { 0 };

	switch (s32Fps) {
	case 60:
		memcpy(strMsg, gstrFPSswitchto60, strlen(gstrFPSswitchto60));
		break;
	case 90:
		memcpy(strMsg, gstrFPSswitchto90, strlen(gstrFPSswitchto90));
		break;
	case 120:
		memcpy(strMsg, gstrFPSswitchto120, strlen(gstrFPSswitchto120));
		break;
	case 144:
		memcpy(strMsg, gstrFPSswitchto144, strlen(gstrFPSswitchto144));
		break;
	default:
		VIS_LOG_WARN("FPS not support\n");
		break;
	}

	vis_notify_send_msg(strMsg, strlen(strMsg));
}

int vis_dsi_fps_switching_cmd(int s32Fps, bool bTrigger)
{
	struct vis_usecase_info stUsecaseInfo = { 0 };
	u32 u32RegValue = 0;
	enum EN_DISPLAY_STATE enState;
	int ret = VIS_SUCCESS;
	int count = 0;

	if (!gpstVisDriverStatus) {
		VIS_LOG_ERR("vis not initial\n");
		return VIS_ERROR_PARAMETER;
	}

	VIS_ATRACE_BEGIN("ASIC_vis_dsi_fps_switch");
	VIS_LOG_INFO("enState = %d fps = %d bTrigger:%d start\n",
		     gpstVisDriverStatus->enState, s32Fps, bTrigger);

	if (gpstVisDriverStatus->bPreloadProcess) {
		VIS_LOG_INFO("preload process, pass\n");
		VIS_ATRACE_END("ASIC_vis_dsi_fps_switch");
		return VIS_SUCCESS;
	}

	if (mutex_is_locked(&gpstVisDriverStatus->stSetUsecaseLock) && !bTrigger) {
		VIS_LOG_INFO("in setscenemode status, force to AB\n");
		ret = vis_ops_forceAB();
		if (ret == 0)
			vis_dsi_fps_update(s32Fps);
		vis_power_sendCommand(EN_POWER_CMD_RECOVERY);
		VIS_ATRACE_END("ASIC_vis_dsi_fps_switch");
		return ret;
	}

	enState = gpstVisDriverStatus->enState;
	if (enState <= EN_DISPLAY_STATE_STANDBY) {
		VIS_LOG_INFO("in AB mode\n");
		VIS_ATRACE_END("ASIC_vis_dsi_fps_switch");
		return VIS_SUCCESS;
	}

	if (bTrigger) {
		vis_notify_send_msg(gstrFPSswitch_end, strlen(gstrFPSswitch_end));
		goto out;
	}

	getDeviceRegister(VIS_REG_USECASE_SYS, &u32RegValue);
	if ((u32RegValue & 0xffff0000U) != VIS_SIG_USECASE_READY &&
	    (u32RegValue & 0xffff0000U) != VIS_SIG_BULLET_CHAT_RUN) {
		VIS_LOG_INFO("in trigger status u32regValue:0x%x\n", u32RegValue);
		if (pollingRegister(VIS_REG_USECASE_SYS, VIS_SIG_USECASE_READY,
				    0xffff0000U, 60) != 0) {
			VIS_LOG_WARN("in setscenetrigger status, force to AB\n");
			ret = vis_ops_forceAB();
			if (ret == 0)
				vis_dsi_fps_update(s32Fps);
			vis_power_sendCommand(EN_POWER_CMD_RECOVERY);
			VIS_ATRACE_END("ASIC_vis_dsi_fps_switch");
			return ret;
		}
		getDeviceRegister(VIS_REG_USECASE_SYS, &u32RegValue);
		VIS_LOG_INFO("in trigger status success u32regValue:0x%x\n", u32RegValue);
	}

	while (mutex_is_locked(&gpstVisDriverStatus->st3DlutLock) && count <= 50) {
		msleep(1);
		count++;
	}

	if (mutex_is_locked(&gpstVisDriverStatus->st3DlutLock)) {
		VIS_LOG_WARN("Timeout for 3DLUT  count:%d\n", count);
		VIS_LOG_WARN("in setscenetrigger status, force to AB\n");
		ret = vis_ops_forceAB();
		if (ret == 0)
			vis_dsi_fps_update(s32Fps);
		vis_power_sendCommand(EN_POWER_CMD_RECOVERY);
		return ret;
	}

	mutex_lock(&gpstVisDriverStatus->stSetUsecaseLock);

	memcpy(&stUsecaseInfo, &gpstVisDriverStatus->stUsecaseInfo, sizeof(stUsecaseInfo));
	vis_dsi_fps_update(s32Fps);

	switch (s32Fps) {
	case 60:
		stUsecaseInfo.u8Tx0FpsIdx = EN_PANEL_FPS_60;
		break;
	case 90:
		stUsecaseInfo.u8Tx0FpsIdx = EN_PANEL_FPS_90;
		break;
	case 120:
		stUsecaseInfo.u8Tx0FpsIdx = EN_PANEL_FPS_120;
		break;
	case 144:
		stUsecaseInfo.u8Tx0FpsIdx = EN_PANEL_FPS_144;
		break;
	default:
		stUsecaseInfo.u8Tx0FpsIdx = EN_PANEL_FPS_120;
		break;
	}

	ret = vis_ops_setSceneMode(&stUsecaseInfo);
	if (ret) {
		VIS_LOG_WARN("It is failed to setSceneMode.\n");
		vis_notify_send_msg(gstrFPSswitch_end, strlen(gstrFPSswitch_end));
		if (gpstVisDriverStatus->u32Option & VIS_OPT_RESET_IC_ON_FAIL) {
			VIS_LOG_INFO("To Reset Device to Standby.\n");
			vis_ops_forceAB();
			vis_power_sendCommand(EN_POWER_CMD_RECOVERY);
		}
	}

	mutex_unlock(&gpstVisDriverStatus->stSetUsecaseLock);

out:
	VIS_LOG_INFO("enState = %d fps = %d bTrigger:%d count = %d end\n",
		     enState, s32Fps, bTrigger, count);
	VIS_ATRACE_END("ASIC_vis_dsi_fps_switch");
	return ret;
}

EXPORT_SYMBOL(vis_dsi_cmd_send);
EXPORT_SYMBOL(vis_dsi_cmd_recv);
EXPORT_SYMBOL(vis_fps_notify);
EXPORT_SYMBOL(vis_dis_get_fps);
EXPORT_SYMBOL(vis_dsi_rate_notify);
EXPORT_SYMBOL(vis_dsi_fps_switching_cmd);
