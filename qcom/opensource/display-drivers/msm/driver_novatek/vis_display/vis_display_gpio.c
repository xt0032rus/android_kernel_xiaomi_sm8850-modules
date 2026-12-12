// SPDX-License-Identifier: GPL-2.0-only

#include <linux/delay.h>
#include <linux/err.h>
#include <linux/gpio.h>
#include <linux/interrupt.h>
#include <linux/of_gpio.h>
#include <linux/uaccess.h>
#include "vis_display_internal.h"

#define USE_TARGET_BOARD 1

struct vis_spidev_data *gpstSpiDevData;

static void vis_gpio_set_frc_clock(bool bEnable)
{
	if (!gpstSpiDevData->clk)
		return;

	mutex_lock(&gpstVisDriverStatus->stClockLock);
	if (bEnable) {
		if (!gpstVisDriverStatus->bClockEnabled) {
			clk_prepare_enable(gpstSpiDevData->clk);
			gpstVisDriverStatus->bClockEnabled = true;
			VIS_LOG_INFO("Enable IC clock success finish.\n");
		}
	} else {
		if (gpstVisDriverStatus->bClockEnabled) {
			clk_disable_unprepare(gpstSpiDevData->clk);
			gpstVisDriverStatus->bClockEnabled = false;
			VIS_LOG_INFO("Disable IC clock finish.\n");
		}
	}
	mutex_unlock(&gpstVisDriverStatus->stClockLock);
}

int vis_gpio_set_pin(enum EN_VIS_GPIO_PIN enPinType, int enLevel)
{
	int ret = 0;

	VIS_LOG_DETAIL("USE_TARGET_BOARD = %d\n", USE_TARGET_BOARD);

	switch (enPinType) {
	case EN_PIN_ALWAYSON08:
		if (gpstSpiDevData->gpio_alwaysOn08 < 0) {
			VIS_LOG_ERR("alwaysOn08(%d) is invalide number\n",
				    gpstSpiDevData->gpio_alwaysOn08);
			return VIS_ERROR_FAIL;
		}
		gpio_set_value(gpstSpiDevData->gpio_alwaysOn08, enLevel);
		break;

	case EN_PIN_VSEL:
		if (gpstSpiDevData->gpio_vsel < 0) {
			VIS_LOG_ERR("vsel_en(%d) is invalide number\n",
				    gpstSpiDevData->gpio_vsel);
			return VIS_ERROR_FAIL;
		}
		gpio_set_value(gpstSpiDevData->gpio_vsel, enLevel);
		break;

	case EN_PIN_ALWAYSON18:
		if (gpstSpiDevData->gpio_alwaysOn18 >= 0) {
			gpio_set_value(gpstSpiDevData->gpio_alwaysOn18, enLevel);
		} else {
			VIS_LOG_INFO("no found AP alwaysOn18 gpio, try to set regulator_ason_1p8\n");
			if (!gpstSpiDevData->regulator_ason_1p8) {
				VIS_LOG_ERR("regulator_ason_1p8 is NULL\n");
				return VIS_ERROR_FAIL;
			}
			ret = enLevel ? regulator_enable(gpstSpiDevData->regulator_ason_1p8)
				      : regulator_disable(gpstSpiDevData->regulator_ason_1p8);
			if (ret) {
				VIS_LOG_ERR("set requlator_ason_1p8 fail. enLevel = %d\n", enLevel);
				return ret;
			}
		}
		break;

	case EN_PIN_ALWAYSON12:
		if (gpstSpiDevData->gpio_alwaysOn12 >= 0) {
			gpio_set_value(gpstSpiDevData->gpio_alwaysOn12, enLevel);
		} else {
			VIS_LOG_INFO("no found AP alwaysOn12 gpio, try to set regulator_ason_1p2\n");
			if (!gpstSpiDevData->regulator_ason_1p2) {
				VIS_LOG_ERR("regulator_ason_1p2 is NULL\n");
				return VIS_ERROR_FAIL;
			}
			ret = enLevel ? regulator_enable(gpstSpiDevData->regulator_ason_1p2)
				      : regulator_disable(gpstSpiDevData->regulator_ason_1p2);
			if (ret) {
				VIS_LOG_ERR("set requlator_ason_1p8 fail. enLevel = %d\n", enLevel);
				return ret;
			}
		}
		break;

	case EN_PIN_RESETN:
		if (gpstSpiDevData->gpio_resetN < 0) {
			VIS_LOG_ERR("resetN(%d) is invalide number\n",
				    gpstSpiDevData->gpio_resetN);
			return VIS_ERROR_FAIL;
		}
		gpstSpiDevData->bResetNHigh = (enLevel != 0);
		gpio_set_value(gpstSpiDevData->gpio_resetN, enLevel);
		VIS_LOG_DETAIL("set resetN %d\n", enLevel);
		break;

	case EN_PIN_RESETN_OLD:
		if (gpstSpiDevData->gpio_resetN < 0) {
			VIS_LOG_ERR("resetNold(%d) is invalide number\n",
				    gpstSpiDevData->gpio_resetN);
			return VIS_ERROR_FAIL;
		}
		gpstSpiDevData->bResetNHigh = (enLevel != 0);
		gpio_set_value(gpstSpiDevData->gpio_resetN, enLevel);
		VIS_LOG_INFO("set resetNold %d\n", enLevel);
		break;

	case EN_PIN_FRC_CLK:
		vis_gpio_set_frc_clock(enLevel != 0);
		break;

	case EN_PIN_XTAL_EN:
		if (gpstSpiDevData->gpio_xtal_en < 0) {
			VIS_LOG_ERR("xtal_en(%d) is invalide number\n",
				    gpstSpiDevData->gpio_xtal_en);
			return VIS_ERROR_FAIL;
		}
		gpio_set_value(gpstSpiDevData->gpio_xtal_en, enLevel);
		VIS_LOG_DETAIL("set xtal_en %d\n", enLevel);
		break;

	case EN_PIN_NOP:
		break;

	default:
		VIS_LOG_WARN("Do Nothing Type(%d)\n", enPinType);
		break;
	}

	return VIS_SUCCESS;
}

long vis_gpio_shutdown(void)
{
	enum EN_VIS_GPIO_PIN reset_pin =
		(gpstVisDriverStatus->u32Option & VIS_OPT_NEW_RESET_N_GPIO)
			? EN_PIN_RESETN : EN_PIN_RESETN_OLD;

	vis_gpio_set_pin(reset_pin, 0);
	usleep_range(10000, 11000);
	vis_gpio_set_frc_clock(false);
	usleep_range(100, 200);
	vis_gpio_set_pin(EN_PIN_XTAL_EN, 0);
	usleep_range(2500, 3000);

	return VIS_SUCCESS;
}

long vis_gpio_reset(void)
{
	enum EN_VIS_GPIO_PIN reset_pin;

	if (gpstSpiDevData->gpio_resetN < 0) {
		VIS_LOG_ERR("resetN(%d) is invalide number\n",
			    gpstSpiDevData->gpio_resetN);
		return VIS_ERROR_FAIL;
	}

	reset_pin = (gpstVisDriverStatus->u32Option & VIS_OPT_NEW_RESET_N_GPIO)
			? EN_PIN_RESETN : EN_PIN_RESETN_OLD;
	vis_gpio_set_pin(reset_pin, 0);
	mdelay(11);

	reset_pin = (gpstVisDriverStatus->u32Option & VIS_OPT_NEW_RESET_N_GPIO)
			? EN_PIN_RESETN : EN_PIN_RESETN_OLD;
	vis_gpio_set_pin(reset_pin, 1);

	return VIS_SUCCESS;
}

long vis_gpio_power_off(void)
{
	enum EN_VIS_GPIO_PIN reset_pin;

	VIS_LOG_INFO("ASIC Power Off start\n");

	vis_gpio_disable_abnormal_irq();
	if (gpstVisDriverStatus && gpstVisDriverStatus->bMipilock)
		vis_ops_DisableMipilock();

	reset_pin = (gpstVisDriverStatus->u32Option & VIS_OPT_NEW_RESET_N_GPIO)
			? EN_PIN_RESETN : EN_PIN_RESETN_OLD;
	vis_gpio_set_pin(reset_pin, 0);
	usleep_range(10000, 11000);

	vis_gpio_set_frc_clock(false);
	usleep_range(100, 200);

	vis_gpio_set_pin(EN_PIN_XTAL_EN, 0);
	usleep_range(2500, 3000);

	if (gpstVisDriverStatus->u32Option & VIS_OPT_ALWAYS_ON_1P2V) {
		vis_gpio_set_pin(EN_PIN_ALWAYSON12, 0);
		usleep_range(10000, 11000);
	}

	vis_gpio_set_pin(EN_PIN_ALWAYSON18, 0);
	usleep_range(10000, 11000);

	vis_gpio_set_pin(EN_PIN_VSEL, 0);
	vis_gpio_set_pin(EN_PIN_ALWAYSON08, 0);
	usleep_range(10000, 11000);

	VIS_LOG_INFO("ASIC Power Off Done\n");
	return VIS_SUCCESS;
}

long vis_gpio_bootup(void)
{
	int s32Retry = 3;
	int i;
	enum EN_VIS_GPIO_PIN reset_pin;

	if (!gpstSpiDevData->spi) {
		VIS_LOG_ERR("There is no spi device\n");
		return VIS_ERROR_FAIL;
	}

	while (s32Retry >= 0) {
		vis_gpio_set_pin(EN_PIN_XTAL_EN, 1);
		usleep_range(100, 200);
		vis_gpio_set_frc_clock(true);
		usleep_range(10000, 10100);

		VIS_LOG_DETAIL("set resetN(%d) as 1\n", gpstSpiDevData->gpio_resetN);
		reset_pin = (gpstVisDriverStatus->u32Option & VIS_OPT_NEW_RESET_N_GPIO)
				? EN_PIN_RESETN : EN_PIN_RESETN_OLD;
		vis_gpio_set_pin(reset_pin, 1);
		usleep_range(12000, 12100);

		if (gpstVisDriverStatus->u32Option & VIS_OPT_CHECK_READY_PIN) {
			for (i = 0; i < 6; i++) {
				if (gpio_get_value(gpstSpiDevData->gpio_ready) == 1)
					break;
				usleep_range(5000, 5100);
			}
			if (gpio_get_value(gpstSpiDevData->gpio_ready) == 1)
				break;
		} else {
			VIS_LOG_DETAIL("skip check ready pin\n");
			break;
		}

		VIS_LOG_WARN("Get Ready Pin Low... retry = %d\n", s32Retry);
		VIS_LOG_WARN("Check Ready PIN Fail -> Re-config CLK/Reset PIN\n");

		reset_pin = (gpstVisDriverStatus->u32Option & VIS_OPT_NEW_RESET_N_GPIO)
				? EN_PIN_RESETN : EN_PIN_RESETN_OLD;
		vis_gpio_set_pin(reset_pin, 0);
		usleep_range(10000, 11000);
		vis_gpio_set_frc_clock(false);
		usleep_range(100, 200);
		vis_gpio_set_pin(EN_PIN_XTAL_EN, 0);
		usleep_range(2500, 3000);
		s32Retry--;
	}

	if (s32Retry <= 0) {
		VIS_LOG_ERR("Check Ready PIN Fail\n");
		return VIS_ERROR_TIMEOUT;
	}

	return VIS_SUCCESS;
}

long vis_gpio_power_on(void)
{
	VIS_LOG_INFO("ASIC Power On start,vis display driver version: %08x\n",
		     VIS_DRIVER_VERSION);

	if (!gpstSpiDevData->spi) {
		VIS_LOG_ERR("There is no spi device\n");
		return VIS_ERROR_FAIL;
	}

	vis_gpio_set_pin(EN_PIN_VSEL, 1);
	vis_gpio_set_pin(EN_PIN_ALWAYSON08, 1);
	usleep_range(4500, 4600);

	vis_gpio_set_pin(EN_PIN_ALWAYSON18, 1);

	if (gpstVisDriverStatus->u32Option & VIS_OPT_ALWAYS_ON_1P2V) {
		usleep_range(4500, 4600);
		vis_gpio_set_pin(EN_PIN_ALWAYSON12, 1);
	}

	usleep_range(11000, 11100);
	vis_gpio_set_pin(EN_PIN_XTAL_EN, 1);
	usleep_range(100, 200);
	vis_gpio_set_frc_clock(true);
	usleep_range(6000, 6100);
	vis_gpio_set_frc_clock(false);
	usleep_range(100, 200);
	vis_gpio_set_pin(EN_PIN_XTAL_EN, 0);
	usleep_range(1000, 1100);

	vis_gpio_enable_abnormal_irq();

	VIS_LOG_INFO("ASIC Power On Done\n");
	return VIS_SUCCESS;
}

long vis_gpio_set_frc_reset_by_user(void)
{
	u32 u32Val = 0;
	int i;

	if (gpstSpiDevData->gpio_resetN < 0) {
		VIS_LOG_ERR("resetN(%d) is invalide number\n",
			    gpstSpiDevData->gpio_resetN);
		return VIS_ERROR_FAIL;
	}

	for (i = 0; i < 4; i++) {
		vis_gpio_set_pin(EN_PIN_RESETN, 0);
		mdelay(11);
		vis_gpio_set_pin(EN_PIN_RESETN, 1);
		mdelay(11);

		u32Val = 0;
		getDeviceRegister(VIS_REG_DEVICE_STATE, &u32Val);
		if (u32Val == VIS_SIG_ROMCODE_ACTIVE) {
			VIS_LOG_INFO("Enter ROM(0x%08x)\n", u32Val);
			return VIS_SUCCESS;
		}
		VIS_LOG_INFO("Other(0x%08x)\n", u32Val);
		msleep(20);
	}

	return VIS_ERROR_TIMEOUT;
}

int vis_gpio_get_ready_status(void)
{
	return gpio_get_value(gpstSpiDevData->gpio_ready);
}

long vis_gpio_get_ready_status_from_user(unsigned long arg)
{
	int s32Status = gpio_get_value(gpstSpiDevData->gpio_ready);

	if (copy_to_user((void __user *)arg, &s32Status, sizeof(s32Status)))
		return VIS_ERROR_COPY_FROM_USER;

	return VIS_SUCCESS;
}

int vis_gpio_get_abnormal_status(void)
{
	VIS_LOG_DETAIL("Abnormal gpio pin val:%d\n", gpstSpiDevData->gpio_abnormal);
	if (gpstSpiDevData->gpio_abnormal < 0) {
		VIS_LOG_ERR("Abnormal(%d) is invalid number\n",
			    gpstSpiDevData->gpio_abnormal);
		return -1;
	}
	return gpio_get_value(gpstSpiDevData->gpio_abnormal);
}

void vis_gpio_disable_abnormal_irq(void)
{
	if (!gpstSpiDevData || gpstSpiDevData->abnormal_irq <= 0)
		return;
	if (atomic_xchg(&gpstSpiDevData->abnormal_irq_enabled, 0) == 1)
		disable_irq(gpstSpiDevData->abnormal_irq);
}

void vis_gpio_enable_abnormal_irq(void)
{
	if (!gpstSpiDevData || gpstSpiDevData->abnormal_irq <= 0)
		return;
	if (atomic_cmpxchg(&gpstSpiDevData->abnormal_irq_enabled, 0, 1) == 0)
		enable_irq(gpstSpiDevData->abnormal_irq);
}

static irqreturn_t abnormal_irq_handler(int irq, void *dev_id)
{
	struct vis_spidev_data *spidev = dev_id;

	if (gpio_get_value(spidev->gpio_abnormal))
		vis_ops_EnableMipilock();
	else
		vis_ops_DisableMipilock();

	return IRQ_HANDLED;
}

int vis_gpio_init(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	int rc;

	VIS_LOG_INFO("%s[%d]\n", __func__, __LINE__);

	gpstSpiDevData = getSpiDevData();
	if (!gpstSpiDevData) {
		VIS_LOG_ERR("There is no spi data\n");
		return 0;
	}

	gpstSpiDevData->gpio_alwaysOn08 = of_get_named_gpio(dev->of_node, "nvt,always08", 0);
	if (gpstSpiDevData->gpio_alwaysOn08 < 0) {
		VIS_LOG_ERR("It is failed to get GPIO pin of always power on 0.8\n");
	} else {
		rc = gpio_request(gpstSpiDevData->gpio_alwaysOn08, "nvt_alwaysOn08");
		if (rc) {
			VIS_LOG_ERR("request GPIO %d failed, rc=%d\n",
				    gpstSpiDevData->gpio_alwaysOn08, rc);
			return 0;
		}
		gpio_direction_output(gpstSpiDevData->gpio_alwaysOn08, 1);
		VIS_LOG_INFO("set always power on 0.8 output 1\n");
	}

	gpstSpiDevData->gpio_vsel = of_get_named_gpio(dev->of_node, "nvt,vsel", 0);
	if (gpstSpiDevData->gpio_vsel < 0) {
		VIS_LOG_ERR("It is failed to get GPIO pin of vsel_en\n");
	} else {
		rc = gpio_request(gpstSpiDevData->gpio_vsel, "nvt_vsel");
		if (rc) {
			VIS_LOG_ERR("request GPIO %d failed, rc=%d\n",
				    gpstSpiDevData->gpio_vsel, rc);
			goto err_always08;
		}
		gpio_direction_output(gpstSpiDevData->gpio_vsel, 1);
		VIS_LOG_INFO("set nvt sel output enable\n");
	}

	gpstSpiDevData->gpio_alwaysOn18 = of_get_named_gpio(dev->of_node, "nvt,always18", 0);
	if (gpstSpiDevData->gpio_alwaysOn18 < 0) {
		VIS_LOG_WARN("no found AP alwaysOn18 gpio, try to find regulator gpio\n");
		gpstSpiDevData->regulator_ason_1p8 = devm_regulator_get(dev, "ason_1p8");
		if (IS_ERR(gpstSpiDevData->regulator_ason_1p8)) {
			VIS_LOG_ERR("no found regulator ason_1p8 gpio\n");
			gpstSpiDevData->regulator_ason_1p8 = NULL;
			goto err_vsel;
		}
		if (regulator_enable(gpstSpiDevData->regulator_ason_1p8) == 0)
			VIS_LOG_INFO("found regulator ason_1p8 and set on default\n");
	} else {
		rc = gpio_request(gpstSpiDevData->gpio_alwaysOn18, "nvt_alwaysOn18");
		if (rc) {
			VIS_LOG_ERR("request GPIO %d failed, rc=%d\n",
				    gpstSpiDevData->gpio_alwaysOn18, rc);
			goto err_vsel;
		}
		gpio_direction_output(gpstSpiDevData->gpio_alwaysOn18, 1);
		VIS_LOG_INFO("set always power on 1.8 output 1\n");
	}

	if (gpstVisDriverStatus->u32Option & VIS_OPT_ALWAYS_ON_1P2V) {
		gpstSpiDevData->gpio_alwaysOn12 = of_get_named_gpio(dev->of_node, "nvt,always12", 0);
		if (gpstSpiDevData->gpio_alwaysOn12 < 0) {
			VIS_LOG_WARN("no found AP alwaysOn12 gpio, try to find regulator gpio\n");
			gpstSpiDevData->regulator_ason_1p2 = devm_regulator_get(dev, "ason_1p2");
			if (IS_ERR(gpstSpiDevData->regulator_ason_1p2)) {
				VIS_LOG_ERR("no found regulator ason_1p2 gpio\n");
				gpstSpiDevData->regulator_ason_1p2 = NULL;
				goto err_always18;
			}
			if (regulator_enable(gpstSpiDevData->regulator_ason_1p2) == 0)
				VIS_LOG_INFO("found regulator ason_1p2 and set on default\n");
		} else {
			rc = gpio_request(gpstSpiDevData->gpio_alwaysOn12, "nvt_alwaysOn12");
			if (rc) {
				VIS_LOG_ERR("request GPIO %d failed, rc=%d\n",
					    gpstSpiDevData->gpio_alwaysOn12, rc);
				goto err_always18;
			}
			gpio_direction_output(gpstSpiDevData->gpio_alwaysOn12, 1);
			VIS_LOG_INFO("set always power on 1.2 output 1\n");
		}
	}

	gpstSpiDevData->gpio_resetN = of_get_named_gpio(dev->of_node, "nvt,resetN", 0);
	if (gpstSpiDevData->gpio_resetN < 0) {
		VIS_LOG_ERR("It is failed to get GPIO pin of resetN\n");
	} else {
		rc = gpio_request(gpstSpiDevData->gpio_resetN, "nvt_resetN");
		if (rc) {
			VIS_LOG_ERR("request GPIO %d failed, rc=%d\n",
				    gpstSpiDevData->gpio_resetN, rc);
			goto err_always12;
		}
		gpio_direction_output(gpstSpiDevData->gpio_resetN, 0);
		VIS_LOG_INFO("set reset pin output 0\n");
	}

	gpstSpiDevData->gpio_ready = of_get_named_gpio(dev->of_node, "nvt,ready", 0);
	if (gpstSpiDevData->gpio_ready < 0) {
		VIS_LOG_ERR("It is failed to get GPIO pin of ready\n");
	} else {
		rc = gpio_request(gpstSpiDevData->gpio_ready, "nvt_ready");
		if (rc) {
			VIS_LOG_ERR("request GPIO %d failed, rc=%d\n",
				    gpstSpiDevData->gpio_ready, rc);
			goto err_resetN;
		}
		gpio_direction_input(gpstSpiDevData->gpio_ready);
		VIS_LOG_INFO("set ready pin input\n");
	}

	gpstSpiDevData->gpio_abnormal = of_get_named_gpio(dev->of_node, "nvt,abnormal", 0);
	if (gpstSpiDevData->gpio_abnormal < 0) {
		VIS_LOG_ERR("It is failed to get GPIO pin of abnormal\n");
	} else {
		rc = gpio_request(gpstSpiDevData->gpio_abnormal, "nvt_abnormal");
		if (rc) {
			VIS_LOG_ERR("request GPIO %d failed, rc=%d\n",
				    gpstSpiDevData->gpio_abnormal, rc);
			goto err_ready;
		}
		gpio_direction_input(gpstSpiDevData->gpio_abnormal);
		atomic_set(&gpstSpiDevData->abnormal_irq_enabled, 0);
		gpstSpiDevData->abnormal_irq = gpio_to_irq(gpstSpiDevData->gpio_abnormal);
		rc = devm_request_threaded_irq(dev, gpstSpiDevData->abnormal_irq,
					       NULL, abnormal_irq_handler,
					       IRQF_TRIGGER_RISING | IRQF_TRIGGER_FALLING | IRQF_ONESHOT,
					       "abnormal_irq", gpstSpiDevData);
		if (rc) {
			VIS_LOG_ERR("request abnormal rising IRQ (%d) failed\n",
				    gpstSpiDevData->abnormal_irq);
			gpstSpiDevData->abnormal_irq = 0;
			goto err_ready;
		}
		atomic_set(&gpstSpiDevData->abnormal_irq_enabled, 1);
		VIS_LOG_INFO("request abnormal rising IRQ(%d) success\n",
			     gpstSpiDevData->abnormal_irq);
	}

	gpstSpiDevData->gpio_xtal_en = of_get_named_gpio(dev->of_node, "nvt,xtalEN", 0);
	if (gpstSpiDevData->gpio_xtal_en < 0) {
		VIS_LOG_ERR("It is failed to get GPIO pin of xtal_en\n");
	} else {
		rc = gpio_request(gpstSpiDevData->gpio_xtal_en, "xtal_en");
		if (rc) {
			VIS_LOG_ERR("request GPIO %d failed, rc=%d\n",
				    gpstSpiDevData->gpio_xtal_en, rc);
			goto err_abnormal;
		}
		gpio_direction_output(gpstSpiDevData->gpio_xtal_en, 0);
		VIS_LOG_INFO("set xtal_en pin output low\n");
	}

	gpstSpiDevData->clk = devm_clk_get(dev, "mclk");
	if (IS_ERR(gpstSpiDevData->clk)) {
		dev_err(dev, "Error %ld to get mclk\n", PTR_ERR(gpstSpiDevData->clk));
		goto err_xtal_en;
	}

	VIS_LOG_INFO("%s[%d]\n", __func__, __LINE__);
	return 1;

err_xtal_en:
	if (gpstSpiDevData->gpio_xtal_en >= 0)
		gpio_free(gpstSpiDevData->gpio_xtal_en);
err_abnormal:
	if (gpstSpiDevData->gpio_abnormal >= 0)
		gpio_free(gpstSpiDevData->gpio_abnormal);
err_ready:
	if (gpstSpiDevData->gpio_ready >= 0)
		gpio_free(gpstSpiDevData->gpio_ready);
err_resetN:
	if (gpstSpiDevData->gpio_resetN >= 0)
		gpio_free(gpstSpiDevData->gpio_resetN);
err_always12:
	if (gpstSpiDevData->gpio_alwaysOn12 >= 0)
		gpio_free(gpstSpiDevData->gpio_alwaysOn12);
err_always18:
	if (gpstSpiDevData->gpio_alwaysOn18 >= 0)
		gpio_free(gpstSpiDevData->gpio_alwaysOn18);
err_vsel:
	if (gpstSpiDevData->gpio_vsel >= 0)
		gpio_free(gpstSpiDevData->gpio_vsel);
err_always08:
	if (gpstSpiDevData->gpio_alwaysOn08 >= 0)
		gpio_free(gpstSpiDevData->gpio_alwaysOn08);
	return 0;
}
