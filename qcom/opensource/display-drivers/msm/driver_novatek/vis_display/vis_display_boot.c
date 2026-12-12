// SPDX-License-Identifier: GPL-2.0-only
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/firmware.h>
#include <linux/ktime.h>
#include <linux/uaccess.h>
#include <linux/string.h>
#include <linux/spi/spi.h>

#include "vis_display_internal.h"

#define VIS_BOOTCODE_FILENAME		"fastboot.bin"
#define VIS_MAINCODE_FILENAME		"maincode.bin"
#define VIS_BOOT_INFO_LEN_ROMCODE	56
#define VIS_BOOT_INFO_LEN_BOOTCODE	48
#define VIS_CMD_ROM_CSUM_ONLY		0x72310000U
#define VIS_CMD_ROM_RUN_ONLY		0x72310008U
#define VIS_CMD_ROM_CSUM_RUN		0x72310010U
#define VIS_CMD_ROM_HW_CONFIG		0x72310020U
#define VIS_CMD_ROM_MAIN_CSUM		0x72310030U
#define VIS_CMD_ROM_MAIN_RUN		0x72310dd2U
#define VIS_ADDR_MAINCODE_ENTRY		0xa008c000U
#define VIS_CMD_BOOT_CSUM_ONLY		0x72310000U
#define VIS_CMD_BOOT_CSUM_RUN		0x72310001U
#define VIS_CMD_BOOT_RUN_ONLY		0x72310008U
#define VIS_VAL_BOOT_PWD_CFG		0x51000000U
#define VIS_ACK_CHECKSUM_OK		0x72310888U
#define VIS_ACK_MAINCODE_OK		0x72318888U
#define VIS_TIMESTAMP_MAGIC		0x5a550001U
#define VIS_DEFAULT_PANEL_ID		0x00000032U

static unsigned int (*get_lcm_id)(void);
static bool needUpdateLcmid;
static struct vis_code_info gstBootcodeInfo;
static struct vis_code_info gstMaincodeInfo;

void nvt_get_lcm_id_notify(unsigned int (*cb)(void))
{
	if (cb) {
		VIS_LOG_INFO("[nvt_get_lcm_id_notify] get lcm_id notify callback\n");
		get_lcm_id = cb;
		VIS_LOG_INFO("[nvt_get_lcm_id_notify] get_lcm_id = %p", get_lcm_id);
	} else {
		VIS_LOG_INFO("[nvt_get_lcm_id_notify] get_lcm_id is NULL.");
	}
}
EXPORT_SYMBOL(nvt_get_lcm_id_notify);

void vis_boot_setPanelId(unsigned int u32PanelId)
{
	VIS_LOG_DETAIL("[paneldata] set lcm_id(%x)", u32PanelId);
	gpstVisDriverStatus->u32PanelId = u32PanelId;
}

void vis_boot_update_lcmid(void)
{
	unsigned int lcm_id;

	if (needUpdateLcmid)
		return;

	if (get_lcm_id) {
		lcm_id = get_lcm_id();
		VIS_LOG_INFO("lcm_id = 0x%08x\n", lcm_id);
		vis_boot_setPanelId(lcm_id);
		needUpdateLcmid = true;
	} else {
		VIS_LOG_WARN("panel driver has not set lcm_id yet, set lcm_id default as 0x00000032\n");
		vis_boot_setPanelId(VIS_DEFAULT_PANEL_ID);
	}
}

int sendPQ(struct vis_usecase_info *pstUsecaseInfo)
{
	struct vis_spidev_data *pstSpiDevData;
	struct spi_device *spi;
	const struct firmware *fw = NULL;
	char filename[36] = { 0 };
	int err, ret;

	pstSpiDevData = getSpiDevData();
	if (!pstSpiDevData) {
		VIS_LOG_ERR("There is no pstSpiDevData\n");
		return VIS_ERROR_FAIL;
	}

	spin_lock_irq(&pstSpiDevData->spi_lock);
	spi = spi_dev_get(pstSpiDevData->spi);
	spin_unlock_irq(&pstSpiDevData->spi_lock);
	if (!spi) {
		VIS_LOG_ERR("There is no spi device\n");
		return VIS_ERROR_FAIL;
	}

	if (get_hw_country_version() == 0)
		sprintf(filename, "pq_%08x.bin", pstUsecaseInfo->u32PQID);
	else
		sprintf(filename, "pq_global_%08x.bin", pstUsecaseInfo->u32PQID);

	VIS_LOG_INFO("Read PQ file: %s, hw_country_ver:%d\n",
		     filename, get_hw_country_version());

	if (pstSpiDevData->suspended ||
	    (gpstVisDriverStatus && gpstVisDriverStatus->bPreloadProcess &&
	     atomic_read(&gpstVisDriverStatus->abort_preload))) {
		VIS_LOG_WARN("Aborted/suspended, skip PQ firmware load\n");
		spi_dev_put(spi);
		return VIS_ERROR_FAIL;
	}

	err = request_firmware(&fw, filename, &spi->dev);
	if (err < 0) {
		VIS_LOG_ERR("It is failed to read PQ bin file %s, err = %d\n", filename, err);
		spi_dev_put(spi);
		return VIS_ERROR_FILE;
	}

	if (!fw) {
		VIS_LOG_ERR("It is failed to read PQ bin file %s. fp is null\n", filename);
		spi_dev_put(spi);
		return VIS_ERROR_FILE;
	}

	ret = setDeviceRegisterWithLength(VIS_REG_PQ_DATA, fw->data, (int)fw->size);
	if (ret != 0) {
		VIS_LOG_ERR("It is failed to transfer 3DLUT9 Info");
		release_firmware(fw);
		spi_dev_put(spi);
		return VIS_ERROR_TRANSFER;
	}

	release_firmware(fw);
	spi_dev_put(spi);
	return VIS_SUCCESS;
}

void loadCodeInfo(struct vis_code_info *pstCodeInfo, const unsigned char *pu8Header)
{
	const u32 *hdr = (const u32 *)pu8Header;

	pstCodeInfo->u32ImageOffset   = hdr[0x10 / 4];
	pstCodeInfo->stImage.u32Addr  = hdr[0x18 / 4];
	pstCodeInfo->stImage.u32Size  = hdr[0x14 / 4];
	pstCodeInfo->stImage.u32CSum  = hdr[0x1c / 4];

	pstCodeInfo->u32Chunk0Offset  = hdr[0x20 / 4];
	pstCodeInfo->stChunk0.u32Addr = hdr[0x28 / 4];
	pstCodeInfo->stChunk0.u32Size = hdr[0x24 / 4];
	pstCodeInfo->stChunk0.u32CSum = hdr[0x2c / 4];

	pstCodeInfo->u32Chunk1Offset  = hdr[0x30 / 4];
	pstCodeInfo->stChunk1.u32Addr = hdr[0x38 / 4];
	pstCodeInfo->stChunk1.u32Size = hdr[0x34 / 4];
	pstCodeInfo->stChunk1.u32CSum = hdr[0x3c / 4];

	VIS_LOG_DETAIL("update firmware info\n");
}

void printCodeInfo(const struct vis_code_info *pstCodeInfo)
{
	VIS_LOG_DETAIL("ImageOffset   = 0x%08x(%u)\n",
		       pstCodeInfo->u32ImageOffset, pstCodeInfo->u32ImageOffset);
	VIS_LOG_DETAIL("ImageAddr     = 0x%08x(%u)\n",
		       pstCodeInfo->stImage.u32Addr, pstCodeInfo->stImage.u32Addr);
	VIS_LOG_DETAIL("ImageSize     = 0x%08x(%u)\n",
		       pstCodeInfo->stImage.u32Size, pstCodeInfo->stImage.u32Size);
	VIS_LOG_DETAIL("ImageCSum     = 0x%08x(%u)\n",
		       pstCodeInfo->stImage.u32CSum, pstCodeInfo->stImage.u32CSum);

	VIS_LOG_DETAIL("Chunk0_Offset = 0x%08x(%u)\n",
		       pstCodeInfo->u32Chunk0Offset, pstCodeInfo->u32Chunk0Offset);
	VIS_LOG_DETAIL("Chunk0_Addr   = 0x%08x(%u)\n",
		       pstCodeInfo->stChunk0.u32Addr, pstCodeInfo->stChunk0.u32Addr);
	VIS_LOG_DETAIL("Chunk0_Size   = 0x%08x(%u)\n",
		       pstCodeInfo->stChunk0.u32Size, pstCodeInfo->stChunk0.u32Size);
	VIS_LOG_DETAIL("Chunk0_CSum   = 0x%08x(%u)\n",
		       pstCodeInfo->stChunk0.u32CSum, pstCodeInfo->stChunk0.u32CSum);

	VIS_LOG_DETAIL("Chunk1_Offset = 0x%08x(%u)\n",
		       pstCodeInfo->u32Chunk1Offset, pstCodeInfo->u32Chunk1Offset);
	VIS_LOG_DETAIL("Chunk1_Addr   = 0x%08x(%u)\n",
		       pstCodeInfo->stChunk1.u32Addr, pstCodeInfo->stChunk1.u32Addr);
	VIS_LOG_DETAIL("Chunk1_Size   = 0x%08x(%u)\n",
		       pstCodeInfo->stChunk1.u32Size, pstCodeInfo->stChunk1.u32Size);
	VIS_LOG_DETAIL("Chunk1_CSum   = 0x%08x(%u)\n",
		       pstCodeInfo->stChunk1.u32CSum, pstCodeInfo->stChunk1.u32CSum);
}

long loadBootCode(int enCodeType, bool bReloadCode)
{
	struct vis_spidev_data *pstSpiDevData;
	struct spi_device *spi;
	const struct firmware *pstFw = NULL;
	const unsigned char *pu8Data = NULL;
	struct vis_code_info *pstCodeInfo;
	ktime_t t_start, t_load, t_info, t_chunk;
	int err, ret = 0;

	t_start = ktime_get();

	pstSpiDevData = getSpiDevData();
	if (!pstSpiDevData) {
		VIS_LOG_ERR("There is no pstSpiDevData\n");
		return VIS_ERROR_FAIL;
	}

	spin_lock_irq(&pstSpiDevData->spi_lock);
	spi = spi_dev_get(pstSpiDevData->spi);
	spin_unlock_irq(&pstSpiDevData->spi_lock);
	if (!spi) {
		VIS_LOG_ERR("Cannot get pstSpiDevData->spi, spi is NULL !!\n");
		return VIS_ERROR_FAIL;
	}

	if (pstSpiDevData->suspended ||
	    (gpstVisDriverStatus && gpstVisDriverStatus->bPreloadProcess &&
	     atomic_read(&gpstVisDriverStatus->abort_preload))) {
		VIS_LOG_WARN("Aborted/suspended, skip firmware load (%d)\n", enCodeType);
		spi_dev_put(spi);
		return VIS_ERROR_FAIL;
	}

	t_load = ktime_get();
	VIS_LOG_INFO("boot enCodeType:%d bReloadCode:%d", enCodeType, bReloadCode);

	if (enCodeType == EN_CODE_TYPE_BOOTCODE) {
		pstCodeInfo = &gstBootcodeInfo;
		if (bReloadCode) {
			err = request_firmware(&pstFw, VIS_BOOTCODE_FILENAME, &spi->dev);
			if (err < 0) {
				VIS_LOG_ERR("It is failed to read boot code(%s), err = %d\n",
					    VIS_BOOTCODE_FILENAME, err);
				spi_dev_put(spi);
				return VIS_ERROR_FILE;
			}
			pu8Data = pstFw->data;
			loadCodeInfo(pstCodeInfo, pu8Data);
		}
	} else if (enCodeType == EN_CODE_TYPE_MAINCODE) {
		pstCodeInfo = &gstMaincodeInfo;
		if (bReloadCode) {
			err = request_firmware(&pstFw, VIS_MAINCODE_FILENAME, &spi->dev);
			if (err < 0) {
				VIS_LOG_ERR("It is failed to read main code(%s), err = %d\n",
					    VIS_MAINCODE_FILENAME, err);
				spi_dev_put(spi);
				return VIS_ERROR_FILE;
			}
			pu8Data = pstFw->data;
			loadCodeInfo(pstCodeInfo, pu8Data);
		}
	} else {
		VIS_LOG_ERR("Invalid Firmware Type(%d)", enCodeType);
		spi_dev_put(spi);
		return VIS_ERROR_PARAMETER;
	}

	VIS_LOG_PE("Load Content Info enCodeType (%d), delta_time = %llu",
		   enCodeType, (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_load)));

	printCodeInfo(pstCodeInfo);
	t_info = ktime_get();

	if (enCodeType == EN_CODE_TYPE_BOOTCODE) {
		ret = setDeviceRegisterWithLength(VIS_REG_ROM_CODE_INFO,
						  (const unsigned char *)&pstCodeInfo->stImage,
						  VIS_BOOT_INFO_LEN_ROMCODE);
	} else if (enCodeType == EN_CODE_TYPE_MAINCODE) {
		if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_BOOTCODE) {
			ret = setDeviceRegisterWithLength(VIS_REG_BOOT_CODE_INFO,
							  (const unsigned char *)&pstCodeInfo->stImage,
							  VIS_BOOT_INFO_LEN_BOOTCODE);
		} else if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_ROMCODE) {
			ret = setDeviceRegisterWithLength(VIS_REG_ROM_CODE_INFO,
							  (const unsigned char *)&pstCodeInfo->stImage,
							  VIS_BOOT_INFO_LEN_ROMCODE);
		}
	} else {
		VIS_LOG_ERR("Invalid Firmware Type(%d)", enCodeType);
		ret = -1;
	}

	if (ret != 0) {
		VIS_LOG_ERR("It is failed to transfer Firmware info to IC\n");
		release_firmware(pstFw);
		spi_dev_put(spi);
		return VIS_ERROR_TRANSFER;
	}

	VIS_LOG_PE("Transfer Content Info enCodeType (%d), delta_time = %llu",
		   enCodeType, (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_info)));

	if (bReloadCode) {
		u32 chunk0_end, chunk1_end;

		t_chunk = ktime_get();
		chunk0_end = pstCodeInfo->u32ImageOffset +
			     pstCodeInfo->u32Chunk0Offset +
			     pstCodeInfo->stChunk0.u32Size;
		if (pstFw->size < chunk0_end) {
			VIS_LOG_ERR("Protected. Firmware image_offset + chunk0_offset + chunk0_size is bigger than pstFw->size !!!\n");
			release_firmware(pstFw);
			spi_dev_put(spi);
			return VIS_ERROR_TRANSFER;
		}

		ret = setDeviceRegisterWithLength(pstCodeInfo->stChunk0.u32Addr,
						  pu8Data + pstCodeInfo->u32ImageOffset +
						  pstCodeInfo->u32Chunk0Offset,
						  (int)pstCodeInfo->stChunk0.u32Size);
		if (ret != 0) {
			VIS_LOG_ERR("It is failed to transfer chunk 0 to IC\n");
			release_firmware(pstFw);
			spi_dev_put(spi);
			return VIS_ERROR_TRANSFER;
		}

		chunk1_end = pstCodeInfo->u32ImageOffset +
			     pstCodeInfo->u32Chunk1Offset +
			     pstCodeInfo->stChunk1.u32Size;
		if (pstFw->size < chunk1_end) {
			VIS_LOG_ERR("Protected. Firmware image_offset + chunk1_offset + chunk1_size is bigger than pstFw->size !!!\n");
			release_firmware(pstFw);
			spi_dev_put(spi);
			return VIS_ERROR_TRANSFER;
		}

		ret = setDeviceRegisterWithLength(pstCodeInfo->stChunk1.u32Addr,
						  pu8Data + pstCodeInfo->u32ImageOffset +
						  pstCodeInfo->u32Chunk1Offset,
						  (int)pstCodeInfo->stChunk1.u32Size);
		if (ret != 0) {
			VIS_LOG_ERR("It is failed to transfer chunk 1 to IC\n");
			release_firmware(pstFw);
			spi_dev_put(spi);
			return VIS_ERROR_TRANSFER;
		}

		VIS_LOG_PE("Transfer Chunk enCodeType (%d), delta_time = %llu",
			   enCodeType, (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_chunk)));
	}

	if (pstFw) {
		release_firmware(pstFw);
		pstFw = NULL;
	}
	spi_dev_put(spi);

	VIS_LOG_PE("End enCodeType (%d), total_time = %llu",
		   enCodeType, (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_start)));
	return VIS_SUCCESS;
}

long setTimestamp(unsigned int u32Timestamp)
{
	unsigned int u32SettingValue;
	int ret;

	u32SettingValue = 0x0f280000U | ((u32Timestamp >> 16) & 0xffffU);
	VIS_LOG_DETAIL("Set Timestamp H-Value: u32SettingValue = (0x%08x)\n", u32SettingValue);
	ret = writeAPICmd(u32SettingValue);
	if (ret != 0) {
		VIS_LOG_ERR("writeAPICmd fail Cmd:(0x%08x)\n", u32SettingValue);
		return (long)ret;
	}

	u32SettingValue = 0x0f290000U | (u32Timestamp & 0xffffU);
	VIS_LOG_DETAIL("Set Timestamp L-Value: u32SettingValue = (0x%08x)\n", u32SettingValue);
	ret = writeAPICmd(u32SettingValue);
	if (ret != 0) {
		VIS_LOG_ERR("writeAPICmd fail Cmd:(0x%08x)\n", u32SettingValue);
		return (long)ret;
	}

	return VIS_SUCCESS;
}

long vis_boot_timestampInfo(unsigned long arg)
{
	unsigned int u32Timestamp = 0;
	unsigned long missing;
	long ret;

	missing = copy_from_user(&u32Timestamp, (const void __user *)arg, sizeof(u32Timestamp));
	if (missing != 0) {
		VIS_LOG_ERR("missing = %zu\n", missing);
		return VIS_ERROR_COPY_FROM_USER;
	}

	if (!vis_gpio_get_ready_status()) {
		VIS_LOG_INFO("Current Ready PIN is low -> keep value");
		return VIS_ERROR_FAIL;
	}

	if (!gpstVisDriverStatus->stUsecaseInfo.u8UsecaseID)
		return VIS_ERROR_FAIL;

	if (gpstVisDriverStatus->enState < EN_DISPLAY_STATE_BOOTCODE ||
	    gpstVisDriverStatus->enState > EN_DISPLAY_STATE_USECASE_READY) {
		VIS_LOG_INFO("Current Device IC State is %d -> keep value",
			     gpstVisDriverStatus->enState);
		return VIS_ERROR_FAIL;
	}

	ret = setTimestamp(u32Timestamp);
	if (ret != 0)
		VIS_LOG_ERR("It is failed to set Timestamp info.\n");

	return ret;
}

static long calculateBootcodeChecksum(void)
{
	setDeviceRegister(VIS_REG_ROM_PWD_STS, 0x00000000U);
	setDeviceRegister(VIS_REG_ROM_PWD_CMD, VIS_CMD_ROM_CSUM_ONLY);

	if (pollingRegister(VIS_REG_ROM_PWD_CMD, 0x00000000U, 0xffffffffU, 100) != 0) {
		VIS_LOG_ERR("It is failed to read expected value(0x00000000) from ROM_PWD_CMD_ADDR(0x%08X)\n",
			    VIS_REG_ROM_PWD_CMD);
		return VIS_ERROR_FAIL;
	}

	if (pollingRegister(VIS_REG_ROM_PWD_STS, VIS_ACK_CHECKSUM_OK, 0xffffffffU, 500) != 0) {
		VIS_LOG_ERR("It is failed to read expected value(0x72310888) from ROM_PWD_STS_ADDR(0x%08X)\n",
			    VIS_REG_ROM_PWD_STS);
		return VIS_ERROR_FAIL;
	}

	return VIS_SUCCESS;
}

long vis_boot_bootcodeChecksumRun(bool bChecksum, bool bRun)
{
	if (bChecksum && bRun) {
		if (setDeviceRegister(VIS_REG_ROM_PWD_CMD, VIS_CMD_ROM_CSUM_RUN)) {
			VIS_LOG_INFO("Bootcode checksum and run note success\n");
			return VIS_SUCCESS;
		}
		VIS_LOG_INFO("Bootcode checksum and run note fail\n");
		return VIS_ERROR_FAIL;
	}

	if (!bChecksum && bRun) {
		if (setDeviceRegister(VIS_REG_ROM_PWD_CMD, VIS_CMD_ROM_RUN_ONLY)) {
			VIS_LOG_INFO("Bootcode only run note success\n");
			return VIS_SUCCESS;
		}
		VIS_LOG_INFO("Bootcode only run note fail\n");
		return VIS_ERROR_FAIL;
	}

	if (bChecksum && !bRun) {
		if (calculateBootcodeChecksum() != 0) {
			VIS_LOG_INFO("Bootcode only checksum fail\n");
			return VIS_ERROR_FAIL;
		}
	}

	return VIS_SUCCESS;
}

long vis_boot_bootcode(bool bChecksum, bool bRun, struct vis_usecase_info *pstUsecaseInfo)
{
	ktime_t t_total, t_load, t_csum;
	int load_ms;
	bool bReload;
	long ret;

	t_total = ktime_get();
	t_load = ktime_get();

	gstBootcodeInfo.u32TimestampMagic = VIS_TIMESTAMP_MAGIC;
	gstBootcodeInfo.u32Timestamp = pstUsecaseInfo->u32SystemTimeMS;

	bReload = (gpstVisDriverStatus->u32Option & VIS_OPT_RELOAD_BOOTCODE) != 0;
	ret = loadBootCode(EN_CODE_TYPE_BOOTCODE, bReload);
	if (ret != 0) {
		VIS_LOG_ERR("It is failed to load Bootcode\n");
		return ret;
	}

	gpstVisDriverStatus->u32Option &= ~VIS_OPT_RELOAD_BOOTCODE;
	load_ms = (int)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_load));
	VIS_LOG_PE("load bootcode, delta_time = %d", load_ms);

	t_csum = ktime_get();
	ret = vis_boot_bootcodeChecksumRun(bChecksum, bRun);
	if (ret != 0) {
		VIS_LOG_ERR("It is failed to checksum and run Bootcode\n");
		return ret;
	}

	VIS_LOG_PE("bootcode checksum: %d, run: %d, delta_time = %llu",
		   bChecksum, bRun, (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_csum)));
	VIS_LOG_INFO("[VIS TIME] It takes %llu ms to fastboot flow, %d ms to load code.\n",
		     (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_total)), load_ms);

	return VIS_SUCCESS;
}

static long calculateMaincodeChecksum(void)
{
	setDeviceRegister(VIS_REG_BOOT_PWD_CFG, VIS_VAL_BOOT_PWD_CFG);
	setDeviceRegister(VIS_REG_BOOT_PWD_STS, 0x00000000U);
	setDeviceRegister(VIS_REG_BOOT_PWD_CMD, VIS_CMD_BOOT_CSUM_ONLY);

	if (pollingRegister(VIS_REG_BOOT_PWD_CMD, 0x00000000U, 0xffffffffU, 100) != 0)
		VIS_LOG_ERR("It is failed to read expected value(0x00000000) from BOOT_PWD_CMD_ADDR(0x%08x)\n",
			    VIS_REG_BOOT_PWD_CMD);

	if (pollingRegister(VIS_REG_BOOT_PWD_STS, VIS_ACK_CHECKSUM_OK, 0xffffffffU, 500) != 0) {
		VIS_LOG_ERR("It is failed to read expected value(0x72310888) from BOOT_PWD_STS_ADDR(0x%08X)\n",
			    VIS_REG_BOOT_PWD_STS);
		return VIS_ERROR_FAIL;
	}

	return VIS_SUCCESS;
}

long vis_boot_maincodeChecksumRunAtBootcode(bool bChecksum, bool bRun)
{
	int retry, ret;

	VIS_LOG_DETAIL("%s(%d) bChecksum:%d bRun:%d\n", __func__, __LINE__, bChecksum, bRun);

	if (bChecksum && bRun) {
		retry = 5;
		while (true) {
			setDeviceRegister(VIS_REG_BOOT_PWD_CMD, VIS_CMD_BOOT_CSUM_RUN);
			ret = pollingRegister(VIS_REG_BOOT_PWD_ACK, VIS_CMD_BOOT_CSUM_RUN,
					      0xffffffffU, 100);
			if (ret == 0)
				break;
			retry--;
			if (retry < -1) {
				VIS_LOG_ERR("It is failed to send checksum cmd\n");
				return (long)ret;
			}
			VIS_LOG_DETAIL("Reg(0x%08X): retry(%d)\n", VIS_REG_BOOT_PWD_ACK, retry);
		}

		if (pollingRegister(VIS_REG_BOOT_PWD_CMD, 0x00000000U, 0xffffffffU, 1000) != 0)
			VIS_LOG_ERR("It is failed to read expected value(0x00000000) from BOOT_PWD_CMD_ADDR(0x%08x)\n",
				    VIS_REG_BOOT_PWD_CMD);

		if (pollingRegister(VIS_REG_BOOT_PWD_STS, VIS_ACK_CHECKSUM_OK, 0xffffffffU, 500) != 0) {
			VIS_LOG_ERR("It is failed to read expected value(0x72310888) from BOOT_PWD_STS_ADDR(0x%08X)\n",
				    VIS_REG_BOOT_PWD_STS);
			return VIS_ERROR_BOOT_TIMEOUT;
		}

		VIS_LOG_DETAIL("maincode checksum and run note success\n");
		return VIS_SUCCESS;
	}

	if (!bChecksum && bRun) {
		setDeviceRegister(VIS_REG_BOOT_PWD_CFG, VIS_VAL_BOOT_PWD_CFG);
		if (setDeviceRegister(VIS_REG_BOOT_PWD_CMD, VIS_CMD_BOOT_RUN_ONLY)) {
			VIS_LOG_DETAIL("maincode only run note success\n");
			return VIS_SUCCESS;
		}
		VIS_LOG_INFO("maincode only run note fail\n");
		return VIS_ERROR_FAIL;
	}

	if (bChecksum && !bRun) {
		if (calculateMaincodeChecksum() != 0) {
			VIS_LOG_INFO("maincode only checksum fail\n");
			return VIS_ERROR_FAIL;
		}
	}

	return VIS_SUCCESS;
}

long vis_boot_maincodeChecksumRunAtRomcode(bool bChecksum, bool bRun)
{
	VIS_LOG_DETAIL("%s(%d) bChecksum:%d bRun:%d\n", __func__, __LINE__, bChecksum, bRun);

	if (bChecksum) {
		setDeviceRegister(VIS_REG_ROM_PWD_STS, 0x00000000U);
		setDeviceRegister(VIS_REG_ROM_PWD_CMD, VIS_CMD_ROM_MAIN_CSUM);
		if (pollingRegister(VIS_REG_ROM_PWD_STS, VIS_ACK_CHECKSUM_OK, 0xffffffffU, 500) != 0) {
			VIS_LOG_ERR("It is failed to read expected value(0x72310888) from BOOT_PWD_STS_ADDR(0x%08X)\n",
				    VIS_REG_BOOT_PWD_STS);
			return VIS_ERROR_BOOT_TIMEOUT;
		}
	}

	if (bRun) {
		setDeviceRegister(VIS_REG_ROM_JUMP_ADDR, VIS_ADDR_MAINCODE_ENTRY);
		setDeviceRegister(VIS_REG_ROM_PWD_CMD, VIS_CMD_ROM_MAIN_RUN);
		if (pollingRegister(VIS_REG_MAIN_CODE_STATUS, VIS_ACK_MAINCODE_OK, 0xffffffffU, 500) != 0) {
			VIS_LOG_ERR("It is failed to read expected value(0x72318888) from MAIN_CODE_STATUS_ADDR(0x%08X)\n",
				    VIS_REG_MAIN_CODE_STATUS);
			return VIS_ERROR_BOOT_TIMEOUT;
		}
	}

	return VIS_SUCCESS;
}

long vis_boot_maincode(bool bChecksum, bool bRun, struct vis_usecase_info *pstUsecaseInfo)
{
	ktime_t t_total, t_load, t_csum;
	int load_ms, retry = 5;
	bool bReload;
	long ret;

	t_total = ktime_get();

	if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_ROMCODE &&
	    (bChecksum || (gpstVisDriverStatus->u32Option & VIS_OPT_RELOAD_MAINCODE))) {
		setDeviceRegister(VIS_REG_ROM_PWD_CMD, VIS_CMD_ROM_HW_CONFIG);
		if (pollingRegister(VIS_REG_BOOT_HW_CONFIG, 0x2U, 0xffffffffU, 5000) != 0) {
			VIS_LOG_ERR("BOOT_HW_CONFIG_ADDR error.");
			return VIS_ERROR_BOOT_TIMEOUT;
		}

		if (gpstVisDriverStatus->u32Option & VIS_OPT_LOAD_PQ) {
			int pq_ret = sendPQ(pstUsecaseInfo);

			if (pq_ret != 0) {
				VIS_LOG_ERR("It is failed to send PQ. id: %d\n",
					    pstUsecaseInfo->u32PQID);
				return (long)pq_ret;
			}
		}
	}

	t_load = ktime_get();
	gstMaincodeInfo.u32TimestampMagic = VIS_TIMESTAMP_MAGIC;
	gstMaincodeInfo.u32Timestamp = pstUsecaseInfo->u32SystemTimeMS;

	bReload = (gpstVisDriverStatus->u32Option & VIS_OPT_RELOAD_MAINCODE) != 0;
	ret = loadBootCode(EN_CODE_TYPE_MAINCODE, bReload);
	if (ret != 0) {
		VIS_LOG_ERR("It is failed to load Maincode\n");
		return ret;
	}

	load_ms = (int)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_load));
	VIS_LOG_PE("load Maincode, delta_time = %d", load_ms);

	t_csum = ktime_get();
	while (true) {
		if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_BOOTCODE)
			ret = vis_boot_maincodeChecksumRunAtBootcode(bChecksum, bRun);
		else if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_ROMCODE)
			ret = vis_boot_maincodeChecksumRunAtRomcode(bChecksum, bRun);
		else
			break;

		if (ret == 0)
			break;

		if (retry < 0) {
			VIS_LOG_ERR("It is failed to checksum and jump\n");
			return ret;
		}

		retry--;
		VIS_LOG_DETAIL("retry(%d)\n", retry);

		ret = loadBootCode(EN_CODE_TYPE_MAINCODE, true);
		if (ret != 0) {
			VIS_LOG_ERR("It is failed to load Maincode\n");
			return ret;
		}
	}

	gpstVisDriverStatus->u32Option &= ~VIS_OPT_RELOAD_MAINCODE;
	VIS_LOG_PE("Maincode checksum: %d, run: %d, total_time = %llu",
		   bChecksum, bRun, (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_csum)));
	VIS_LOG_INFO("[VIS TIME] It takes %llu ms to Maincode flow, %d ms to load code.\n",
		     (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_total)), load_ms);

	return VIS_SUCCESS;
}

long vis_boot_bootingInfo(void)
{
	struct vis_spidev_data *pstSpiDevData;
	struct spi_device *spi;
	const struct firmware *pstFw = NULL;
	char filename[36] = { 0 };
	ktime_t t_start;
	int err, ret;

	t_start = ktime_get();
	vis_boot_update_lcmid();

	if (gpstVisDriverStatus->u32PanelId == 0xffffffffU) {
		VIS_LOG_INFO("return parse paneldata id: 0x%08X\n", 0xffffffffU);
		return VIS_SUCCESS;
	}

	pstSpiDevData = getSpiDevData();
	if (!pstSpiDevData) {
		VIS_LOG_ERR("There is no pstSpiDevData\n");
		return VIS_ERROR_FAIL;
	}

	spin_lock_irq(&pstSpiDevData->spi_lock);
	spi = spi_dev_get(pstSpiDevData->spi);
	spin_unlock_irq(&pstSpiDevData->spi_lock);
	if (!spi) {
		VIS_LOG_ERR("Cannot get pstSpiDevData->spi, spi is NULL !!\n");
		return VIS_ERROR_FAIL;
	}

	sprintf(filename, "paneldata_0x%08x.bin", gpstVisDriverStatus->u32PanelId);
	VIS_LOG_INFO("filename(%s)", filename);

	err = request_firmware(&pstFw, filename, &spi->dev);
	if (err < 0) {
		spi_dev_put(spi);
		VIS_LOG_ERR("It is failed to read panel data(%s), err = %d\n", filename, err);
		return VIS_ERROR_FILE;
	}

	ret = setDeviceRegisterWithLength(VIS_REG_PANEL_DATA, pstFw->data, (int)pstFw->size);
	if (ret != 0)
		VIS_LOG_ERR("It is failed to trasfer panel data\n");

	release_firmware(pstFw);
	spi_dev_put(spi);
	VIS_LOG_PE("total_time = %llu", (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_start)));
	return (long)ret;
}

static bool vis_boot_should_abort_preload(void)
{
	if (!gpstVisDriverStatus)
		return true;
	if (atomic_read(&gpstVisDriverStatus->abort_preload))
		return true;
	if (spidev && spidev->suspended)
		return true;
	return false;
}

long vis_boot_preloadCode(void)
{
	struct vis_usecase_info stUsecaseInfo = { 0 };
	long ret = VIS_SUCCESS;
	bool booted = false;
	int attempt;

	stUsecaseInfo.u32SystemTimeMS = (u32)ktime_to_ms(ktime_get());

	for (attempt = 0; attempt < 2; attempt++) {
		if (vis_boot_should_abort_preload()) {
			ret = VIS_ERROR_FAIL;
			break;
		}

		ret = vis_power_sendCommand(EN_POWER_CMD_BOOTUP);
		if (ret != 0) {
			VIS_LOG_ERR("PowerCommand: bootup is failed.\n");
			break;
		}
		booted = true;

		if (gpstVisDriverStatus->u32Option & VIS_OPT_PRELOAD_BOOTCODE) {
			int poll_ret;

			if (vis_boot_should_abort_preload()) {
				ret = VIS_ERROR_FAIL;
				break;
			}

			ret = vis_boot_bootcode(true, true, &stUsecaseInfo);
			if (ret != 0) {
				VIS_LOG_ERR("load bootcode fail ret: %ld\n", ret);
				continue;
			}

			poll_ret = pollingRegister(VIS_REG_BOOT_HW_CONFIG, 0x2U, 0xffffffffU, 200);
			if (poll_ret != 0) {
				VIS_LOG_ERR("It is failed to NAON on\n");
				ret = (long)poll_ret;
				break;
			}

			gpstVisDriverStatus->enState = EN_DISPLAY_STATE_BOOTCODE;
		}

		if (gpstVisDriverStatus->u32Option & VIS_OPT_PRELOAD_MAINCODE) {
			if (vis_boot_should_abort_preload()) {
				ret = VIS_ERROR_FAIL;
				break;
			}

			ret = vis_boot_maincode(true, false, &stUsecaseInfo);
			if (ret != 0) {
				VIS_LOG_ERR("load maincode fail ret: %ld\n", ret);
				continue;
			}
		}

		ret = vis_power_sendCommand(EN_POWER_CMD_SHUTDOWN);
		if (ret != 0) {
			VIS_LOG_ERR("PowerCommand: Shutdown is failed.\n");
			continue;
		}
		booted = false;

		return VIS_SUCCESS;
	}

	if (booted)
		vis_power_sendCommand(EN_POWER_CMD_SHUTDOWN);

	return ret;
}

int vis_boot_preloadCodeThread(void *data)
{
	ktime_t t_start = ktime_get();

	mutex_lock(&gpstVisDriverStatus->stSetUsecaseLock);

	if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_STANDBY &&
	    !vis_boot_should_abort_preload()) {
		gpstVisDriverStatus->bPreloadProcess = true;
		if (vis_boot_preloadCode() != 0)
			VIS_LOG_WARN("preload fail.");
		gpstVisDriverStatus->bPreloadProcess = false;
	} else {
		VIS_LOG_WARN("Skip preload in State: %d (abort=%d)\n",
			     gpstVisDriverStatus->enState,
			     atomic_read(&gpstVisDriverStatus->abort_preload));
	}

	mutex_unlock(&gpstVisDriverStatus->stSetUsecaseLock);

	VIS_LOG_PE("total_time = %llu", (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_start)));
	return 0;
}
