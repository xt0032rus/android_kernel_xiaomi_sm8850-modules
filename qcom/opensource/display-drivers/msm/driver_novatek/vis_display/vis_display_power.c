// SPDX-License-Identifier: GPL-2.0-only

#include <linux/err.h>
#include <linux/kthread.h>
#include "vis_display_internal.h"

static struct task_struct *preloadCodeTask;

long vis_power_powerOff(void)
{
	if (gpstVisDriverStatus->u32Option & VIS_OPT_FACTORY_ENV) {
		VIS_LOG_INFO("power off new usecase request-> keep factory test env \n");
		gpstVisDriverStatus->u32Option |= BIT(21);
		return VIS_SUCCESS;
	}

	vis_ops_cancel_heartbeat_work();
	vis_gpio_power_off();
	vis_ops_resetIC();
	VIS_LOG_INFO("Done.");

	return VIS_SUCCESS;
}

long vis_power_sendCommand(enum EN_POWER_CMD enCmd)
{
	long ret = VIS_SUCCESS;
	enum EN_DISPLAY_STATE enState;

	if ((gpstVisDriverStatus->u32Option & (VIS_OPT_FACTORY_STOP_PWR | VIS_OPT_KEEP_FACTORY_ENV)) ==
	    (VIS_OPT_FACTORY_STOP_PWR | VIS_OPT_KEEP_FACTORY_ENV)) {
		VIS_LOG_INFO("Factory: Skip power control.\n");
		return VIS_SUCCESS;
	}

	enState = gpstVisDriverStatus->enState;
	VIS_LOG_INFO("Start: Command(%d) with Device State(%d)\n", enCmd, enState);

	if (!(gpstVisDriverStatus->u32Option & VIS_OPT_FORCE_SET_POWER)) {
		switch (enCmd) {
		case EN_POWER_CMD_POWER_ON:
			if (enState != EN_DISPLAY_STATE_INACTIVE) {
				VIS_LOG_INFO("No need to power on.\n");
				return VIS_SUCCESS;
			}
			break;
		case EN_POWER_CMD_POWER_OFF:
			if (enState == EN_DISPLAY_STATE_INACTIVE) {
				VIS_LOG_INFO("No need to power off.\n");
				return VIS_SUCCESS;
			}
			break;
		case EN_POWER_CMD_BOOTUP:
			if (enState >= EN_DISPLAY_STATE_ROMCODE) {
				VIS_LOG_INFO("No need to bootup.\n");
				return VIS_SUCCESS;
			}
			break;
		case EN_POWER_CMD_SHUTDOWN:
			if (enState <= EN_DISPLAY_STATE_STANDBY) {
				VIS_LOG_INFO("No need to shutdown.\n");
				return VIS_SUCCESS;
			}
			break;
		case EN_POWER_CMD_RESET:
			if (enState == EN_DISPLAY_STATE_INACTIVE) {
				VIS_LOG_INFO("No need to reset.\n");
				return VIS_SUCCESS;
			}
			break;
		case EN_POWER_CMD_RECOVERY:
			if (enState <= EN_DISPLAY_STATE_STANDBY) {
				VIS_LOG_INFO("No need to recovery.\n");
				return VIS_SUCCESS;
			}
			break;
		default:
			VIS_LOG_WARN("The command is not exist.\n");
			return VIS_SUCCESS;
		}
	}

	switch (enCmd) {
	case EN_POWER_CMD_POWER_ON:
		ret = vis_gpio_power_on();
		if (ret)
			break;
		gpstVisDriverStatus->enState = EN_DISPLAY_STATE_STANDBY;
		if (gpstVisDriverStatus->u32Option & (VIS_OPT_PRELOAD_BOOTCODE | VIS_OPT_PRELOAD_MAINCODE)) {
			atomic_set(&gpstVisDriverStatus->abort_preload, 0);
			preloadCodeTask = kthread_create(vis_boot_preloadCodeThread,
							 &gpstVisDriverStatus->enState,
							 "EN_DISPLAY_STATE_STANDBY");
			if (!IS_ERR(preloadCodeTask)) {
				wake_up_process(preloadCodeTask);
				VIS_LOG_DETAIL("Create: preload-code task");
			} else {
				VIS_LOG_ERR("It is failed to create preload-code task");
			}
		}
		break;

	case EN_POWER_CMD_POWER_OFF:
		VIS_LOG_DETAIL("Usecase %d\n", gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID);
		ret = vis_power_powerOff();
		break;

	case EN_POWER_CMD_BOOTUP:
		if (enState == EN_DISPLAY_STATE_INACTIVE) {
			ret = vis_gpio_power_on();
			if (ret) {
				VIS_LOG_ERR("Bootup: Power on fail.\n");
				break;
			}
		}
		vis_gpio_bootup();
		if (gpstVisDriverStatus->u32Option & VIS_OPT_CHECK_ROMCODE_READY) {
			ret = pollingRegister(VIS_REG_DEVICE_STATE,
					      VIS_SIG_ROMCODE_ACTIVE,
					      0xffffffffU, 5000);
			if (ret) {
				VIS_LOG_ERR("It is failed to wait for romcode ready.\n");
				break;
			}
		}
		gpstVisDriverStatus->enState = EN_DISPLAY_STATE_ROMCODE;
		break;

	case EN_POWER_CMD_SHUTDOWN:
		gpstVisDriverStatus->u32PrevNNID = (u32)-1;
		ret = vis_gpio_shutdown();
		if (!ret)
			gpstVisDriverStatus->enState = EN_DISPLAY_STATE_STANDBY;
		break;

	case EN_POWER_CMD_RESET:
		ret = vis_gpio_reset();
		if (ret)
			break;
		if (gpstVisDriverStatus->u32Option & VIS_OPT_CHECK_ROMCODE_READY) {
			ret = pollingRegister(VIS_REG_DEVICE_STATE,
					      VIS_SIG_ROMCODE_ACTIVE,
					      0xffffffffU, 5000);
			if (ret) {
				VIS_LOG_ERR("It is failed to wait for romcode ready.\n");
				break;
			}
		}
		gpstVisDriverStatus->enState = EN_DISPLAY_STATE_ROMCODE;
		break;

	case EN_POWER_CMD_RECOVERY:
		ret = vis_gpio_shutdown();
		if (ret)
			break;
		vis_ops_resetIC();
		gpstVisDriverStatus->enState = EN_DISPLAY_STATE_STANDBY;
		gpstVisDriverStatus->u32Option &= ~(VIS_OPT_RELOAD_BOOTCODE | VIS_OPT_RELOAD_MAINCODE);
		break;

	default:
		VIS_LOG_WARN("The command is not exist.\n");
		return VIS_SUCCESS;
	}

	if (ret)
		VIS_LOG_ERR("End: %d failed", enCmd);
	else
		VIS_LOG_DETAIL("End: %d worked", enCmd);

	return ret;
}
