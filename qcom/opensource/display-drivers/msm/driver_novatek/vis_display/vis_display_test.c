// SPDX-License-Identifier: GPL-2.0-only
#include <linux/firmware.h>
#include "vis_display_internal.h"

int vis_test_setDebugLevel(unsigned long u32DebugLevel)
{
	int ret = 0;

	if (debug_level <= 3)
		pr_info("[VIS_INFO]%s(%d)u32DebugLevel = 0x%08X\n",
			__func__, __LINE__, (u32)u32DebugLevel);

	if (u32DebugLevel & BIT(2)) {
		if (u32DebugLevel & BIT(10)) {
			debug_level = 4;
		} else if (u32DebugLevel & BIT(9)) {
			debug_level = 3;
			pr_info("[VIS_INFO]%s(%d)u32DebugLevel: 0x%08X -> debug_level: %d\n",
				__func__, __LINE__, (u32)u32DebugLevel, debug_level);
		} else if (u32DebugLevel & BIT(8)) {
			debug_level = 1;
			pr_info("[VIS_INFO]%s(%d)u32DebugLevel: 0x%08X -> debug_level: %d\n",
				__func__, __LINE__, (u32)u32DebugLevel, debug_level);
		} else if (u32DebugLevel & BIT(11)) {
			debug_level = 2;
			pr_info("[VIS_INFO]%s(%d)u32DebugLevel: 0x%08X -> debug_level: %d\n",
				__func__, __LINE__, (u32)u32DebugLevel, debug_level);
		} else {
			debug_level = 5;
		}
	}

	if (u32DebugLevel & BIT(3)) {
		if (u32DebugLevel & BIT(10)) {
			ret = sendDeviceCommand(0x0f, 0x21, 1);
		} else {
			switch (u32DebugLevel) {
			case 0x08:
				ret = sendDeviceCommand(0x0f, 0x21, 0);
				break;
			case 0x38:
				gpstVisDriverStatus->u32Option |= BIT(16);
				break;
			case 0x48:
				gpstVisDriverStatus->u32Option &= ~BIT(16);
				break;
			case 0x58:
				gpstVisDriverStatus->u32Option |= BIT(17);
				break;
			case 0x68:
				gpstVisDriverStatus->u32Option &= ~BIT(17);
				break;
			case 0x78:
				gpstVisDriverStatus->u32Option |= (BIT(16) | BIT(17));
				break;
			case 0x88:
				gpstVisDriverStatus->u32Option &= ~(BIT(16) | BIT(17));
				break;
			default:
				break;
			}
		}

		if (debug_level <= 3)
			pr_info("[VIS_INFO]%s(%d)OPS: CrossCursor = %d, DebugNumber = %d\n",
				__func__, __LINE__,
				(gpstVisDriverStatus->u32Option >> 16) & 1,
				(gpstVisDriverStatus->u32Option >> 17) & 1);
	}

	return ret;
}

bool checkFileExist(const char *fileName)
{
	const struct firmware *fw = NULL;
	struct vis_spidev_data *pstSpiDevData;
	struct spi_device *spi;
	int err;

	if (!fileName) {
		if (debug_level <= 5)
			pr_err("[VIS_ERR]%s(%d)The file name string is null\n",
			       __func__, __LINE__);
		return false;
	}

	pstSpiDevData = getSpiDevData();
	if (!pstSpiDevData) {
		if (debug_level <= 5)
			pr_err("[VIS_ERR]%s(%d)There is no pstSpiDevData\n",
			       __func__, __LINE__);
		return false;
	}

	spin_lock_irq(&pstSpiDevData->spi_lock);
	spi = spi_dev_get(pstSpiDevData->spi);
	spin_unlock_irq(&pstSpiDevData->spi_lock);
	if (!spi) {
		if (debug_level <= 5)
			pr_err("[VIS_ERR]%s(%d)[checkFileExist] Cannot get pstSpiDevData->spi, spi is NULL !!\n",
			       __func__, __LINE__);
		return true; /* matches prebuilt msm_drm.ko 0x20bec0 */
	}

	err = request_firmware(&fw, fileName, &spi->dev);
	if (err < 0) {
		if (debug_level <= 5)
			pr_err("[VIS_ERR]%s(%d)It is failed to requset file code(%s), err = %d\n",
			       __func__, __LINE__, fileName, err);
		spi_dev_put(spi);
		return false;
	}

	if (debug_level <= 2)
		pr_info("[VIS_DETAIL]%s(%d)file(%s) exist\n",
			__func__, __LINE__, fileName);

	release_firmware(fw);
	spi_dev_put(spi);
	return true;
}

bool isFirmwareExist(u32 u32FwType)
{
	switch (u32FwType) {
	case 0:
		return checkFileExist("fastboot.bin");
	case 1:
		return checkFileExist("maincode.bin");
	default:
		if (debug_level <= 5)
			pr_err("[VIS_ERR]%s(%d)Invalid Firemware Type(%d)",
			       __func__, __LINE__, u32FwType);
		return false;
	}
}

/* Minimal stubs for ioctl_vis_display test commands */
long vis_test_boot_test(unsigned long arg) { return 0; }
long vis_test_base_test(unsigned long arg) { return 0; }
long vis_test_sequential_time_test(unsigned long arg) { return 0; }
long vis_test_sensor_test(unsigned long arg) { return 0; }
long vis_test_step_test(unsigned long arg) { return 0; }
long vis_test_pqTable_test(unsigned long arg) { return 0; }
long vis_test_sanity_test(unsigned long arg) { return 0; }
long vis_test_device_ops_test(unsigned long arg) { return 0; }
long vis_test_watchdog_test(unsigned long arg) { return 0; }
long vis_test_setGPIO(unsigned long arg) { return 0; }
long vis_test_setPower(unsigned long arg) { return 0; }
long vis_test_setMTTestMode(unsigned long arg) { return 0; }
long vis_test_partial_update(unsigned long arg) { return 0; }
