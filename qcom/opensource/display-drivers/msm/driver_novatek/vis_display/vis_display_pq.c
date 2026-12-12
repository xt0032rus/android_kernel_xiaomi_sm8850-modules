// SPDX-License-Identifier: GPL-2.0-only
#include <linux/firmware.h>
#include <linux/ktime.h>
#include <linux/slab.h>
#include <linux/spinlock.h>
#include <linux/spi/spi.h>
#include <linux/uaccess.h>
#include "vis_display_internal.h"


static inline void nvt_put_le16(u16 v, u8 *p)
{
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
}

static inline u32 nvt_get_le32(const u8 *p)
{
	return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

#define VIS_ERR_COPY_USER   ((long)(s32)0xdeadffff)
#define VIS_ERR_UNAVAILABLE ((long)(s32)0xdeadfffe)
#define VIS_ERR_XFER_FAIL   ((long)(s32)0xdeadfffb)
#define VIS_ERR_NOMEM       ((long)(s32)0xdeadfffa)
#define VIS_ERR_FW_FAIL     ((long)(s32)0xdeadfff9)

#define VIS_PQ_LVL_PE     1
#define VIS_PQ_LVL_DETAIL 2
#define VIS_PQ_LVL_INFO   3
#define VIS_PQ_LVL_WARN   4
#define VIS_PQ_LVL_ERR    5

#define VIS_PQ_GET_ADDR_BASE   0x8b800000U
#define VIS_PQ_ADDR_ID_3DLUT9  1
#define VIS_PQ_ADDR_ID_MEMC    3
#define VIS_PQ_ADDR_ID_SR      4
#define VIS_PQ_ADDR_ID_WB      5
#define VIS_PQ_ADDR_ID_HDR10   9

#define VIS_SRAM_PANEL_DATA    0x9f0a0300U
#define VIS_SRAM_PANEL_INFO2   0x9f0a0400U
#define VIS_SRAM_SR_FALLBACK   0x9f0a07c0U
#define VIS_SRAM_MEMC_FALLBACK 0x9f0a07c8U
#define VIS_SRAM_WB_FALLBACK   0x9f0a07d8U
#define VIS_SRAM_PANEL_VER     0x9f0a07f8U
#define VIS_SRAM_PCC_VER       0x9f0a07fcU
#define VIS_SRAM_PCC_DATA      0x9f0a0800U
#define VIS_SRAM_PANEL_INFO1   0x9f0a0898U
#define VIS_SRAM_HDR10_FALLBACK 0x9f0a0ac0U

struct vis_wb_xml_data {
	u16 u16RGain;
	u16 u16GGain;
	u16 u16BGain;
	u16 u16ROffset;
	u16 u16GOffset;
	u16 u16BOffset;
};

struct vis_sr_xml_data {
	u32 au32Data[2];
};

struct vis_memc_xml_data {
	u32 au32Data[4];
};

struct vis_wb_xml_data gstWBXmlData;
struct vis_sr_xml_data gstSRXmlData;
struct vis_memc_xml_data gstMEMCXmlData;

u32 getPQBufferAddr(u8 u8Type)
{
	u32 u32Cmd = VIS_PQ_GET_ADDR_BASE | u8Type;
	u32 u32Addr = 0;

	if (readAPICmd(u32Cmd, &u32Addr) != 0) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)readAPICmd fail Cmd:(0x%08x)\n",
			       __func__, __LINE__, u32Cmd);
		return 0xdeadfffeU;
	}
	return u32Addr;
}

long vis_pq_setWhiteBalance(void)
{
	int ret;
	u32 u32Enable;

	if (gpstVisDriverStatus->enState != EN_DISPLAY_STATE_USECASE_READY) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)The device is not Ready.\n",
			       __func__, __LINE__);
		return VIS_ERR_UNAVAILABLE;
	}

	u32Enable = ((gstWBXmlData.u16RGain | gstWBXmlData.u16GGain |
		      gstWBXmlData.u16BGain) != 0) ? 1 : 0;

	ret = sendDeviceCommand(3, 0, u32Enable);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It is failed to set WB enable/disable.\n",
			       __func__, __LINE__);
		return ret;
	}

	ret = sendDeviceCommand(3, 1, gstWBXmlData.u16RGain);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It is failed to set WB R gain.\n",
			       __func__, __LINE__);
		return ret;
	}

	ret = sendDeviceCommand(3, 2, gstWBXmlData.u16GGain);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It is failed to set WB G gain.\n",
			       __func__, __LINE__);
		return ret;
	}

	ret = sendDeviceCommand(3, 3, gstWBXmlData.u16BGain);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It is failed to set WB B gain.\n",
			       __func__, __LINE__);
		return ret;
	}

	ret = sendDeviceCommand(3, 4, gstWBXmlData.u16ROffset);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It is failed to set WB R offset.\n",
			       __func__, __LINE__);
		return ret;
	}

	ret = sendDeviceCommand(3, 5, gstWBXmlData.u16GOffset);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It is failed to set WB G offset.\n",
			       __func__, __LINE__);
		return ret;
	}

	ret = sendDeviceCommand(3, 6, gstWBXmlData.u16BOffset);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It is failed to set WB B offset.\n",
			       __func__, __LINE__);
		return ret;
	}

	return 0;
}

void showXmlData(u32 u32BaseAddr, const void *pBuf, u32 u32Len)
{
	u32 i;
	const u8 *p = (const u8 *)pBuf;

	for (i = 0; i < u32Len; i += 4) {
		if (debug_level <= VIS_PQ_LVL_DETAIL)
			pr_info("[VIS_DETAIL]%s(%d)Address[0x%08X]:0x%08X\n",
				__func__, __LINE__, u32BaseAddr + i,
				nvt_get_le32(p + i));
	}
}

long vis_pq_sendSRInfo(void)
{
	u32 u32Addr;
	int ret;

	u32Addr = getPQBufferAddr(VIS_PQ_ADDR_ID_SR);
	if (debug_level <= VIS_PQ_LVL_DETAIL)
		pr_info("[VIS_DETAIL]%s(%d)PQ SR Buffer Address: 0x%08X\n",
			__func__, __LINE__, u32Addr);

	if ((u32Addr >> 24) != 0x9f) {
		u32Addr = VIS_SRAM_SR_FALLBACK;
		if (debug_level <= VIS_PQ_LVL_INFO)
			pr_info("[VIS_INFO]%s(%d)Conflict PQ SR Buffer Address: change address to 0x%08X\n",
				__func__, __LINE__, u32Addr);
	}

	showXmlData(u32Addr, &gstSRXmlData, sizeof(gstSRXmlData));

	ret = setDeviceRegisterWithLength(u32Addr, (const u8 *)&gstSRXmlData,
					  sizeof(gstSRXmlData));
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It is failed to transfer SR info\n",
			       __func__, __LINE__);
		return ret;
	}

	if ((gpstVisDriverStatus->enState & ~1U) == EN_DISPLAY_STATE_MAINCODE)
		sendDeviceCommand(0x0b, 0x81, gpstVisDriverStatus->u16XMLUpdateFlag);

	return ret;
}

long vis_pq_setSRXmlData(unsigned long arg)
{
	unsigned long missing;

	missing = copy_from_user(&gstSRXmlData, (const void __user *)arg,
				 sizeof(gstSRXmlData));
	if (missing) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)missing = %zu\n",
			       __func__, __LINE__, (size_t)missing);
		return VIS_ERR_COPY_USER;
	}

	gpstVisDriverStatus->u16XMLUpdateFlag |= BIT(3);
	if (gpstVisDriverStatus->enState <= EN_DISPLAY_STATE_STANDBY) {
		if (debug_level <= VIS_PQ_LVL_INFO)
			pr_info("[VIS_INFO]%s(%d)The device is inactive. -> keep value and wait update",
				__func__, __LINE__);
		return 0;
	}

	return vis_pq_sendSRInfo();
}

long vis_pq_sendMEMCInfo(void)
{
	u32 u32Addr;
	int ret;

	u32Addr = getPQBufferAddr(VIS_PQ_ADDR_ID_MEMC);
	if (debug_level <= VIS_PQ_LVL_DETAIL)
		pr_info("[VIS_DETAIL]%s(%d)PQ MEMC Buffer Address: 0x%08X\n",
			__func__, __LINE__, u32Addr);

	if ((u32Addr >> 24) != 0x9f) {
		u32Addr = VIS_SRAM_MEMC_FALLBACK;
		if (debug_level <= VIS_PQ_LVL_INFO)
			pr_info("[VIS_INFO]%s(%d)Conflict PQ MEMC Buffer Address: change address to 0x%08X\n",
				__func__, __LINE__, u32Addr);
	}

	showXmlData(u32Addr, &gstMEMCXmlData, sizeof(gstMEMCXmlData));

	ret = setDeviceRegisterWithLength(u32Addr, (const u8 *)&gstMEMCXmlData,
					  sizeof(gstMEMCXmlData));
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It is failed to transfer MEMC info\n",
			       __func__, __LINE__);
		return ret;
	}

	if ((gpstVisDriverStatus->enState & ~1U) == EN_DISPLAY_STATE_MAINCODE)
		sendDeviceCommand(0x0b, 0x81, gpstVisDriverStatus->u16XMLUpdateFlag);

	return ret;
}

long vis_pq_setMEMCXmlData(unsigned long arg)
{
	unsigned long missing;

	missing = copy_from_user(&gstMEMCXmlData, (const void __user *)arg,
				 sizeof(gstMEMCXmlData));
	if (missing) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)missing = %zu\n",
			       __func__, __LINE__, (size_t)missing);
		return VIS_ERR_COPY_USER;
	}

	gpstVisDriverStatus->u16XMLUpdateFlag |= BIT(2);
	if (gpstVisDriverStatus->enState <= EN_DISPLAY_STATE_STANDBY) {
		if (debug_level <= VIS_PQ_LVL_INFO)
			pr_info("[VIS_INFO]%s(%d)The device is inactive. -> keep value and wait update",
				__func__, __LINE__);
		return 0;
	}

	return vis_pq_sendMEMCInfo();
}

long vis_pq_sendWBInfo(void)
{
	u32 u32Addr;
	int ret;

	u32Addr = getPQBufferAddr(VIS_PQ_ADDR_ID_WB);
	if (debug_level <= VIS_PQ_LVL_DETAIL)
		pr_info("[VIS_DETAIL]%s(%d)PQ WB Buffer Address: 0x%08X\n",
			__func__, __LINE__, u32Addr);

	if ((u32Addr >> 24) != 0x9f) {
		u32Addr = VIS_SRAM_WB_FALLBACK;
		if (debug_level <= VIS_PQ_LVL_INFO)
			pr_info("[VIS_INFO]%s(%d)Conflict PQ WB Buffer Address: change address to 0x%08X\n",
				__func__, __LINE__, u32Addr);
	}

	showXmlData(u32Addr, &gstWBXmlData, sizeof(gstWBXmlData));

	ret = setDeviceRegisterWithLength(u32Addr, (const u8 *)&gstWBXmlData,
					  sizeof(gstWBXmlData));
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It is failed to transfer WB info\n",
			       __func__, __LINE__);
		return ret;
	}

	if ((gpstVisDriverStatus->enState & ~1U) == EN_DISPLAY_STATE_MAINCODE)
		sendDeviceCommand(0x0b, 0x81, gpstVisDriverStatus->u16XMLUpdateFlag);

	return ret;
}

long vis_pq_setWBXmlData(unsigned long arg)
{
	unsigned long missing;

	missing = copy_from_user(&gstWBXmlData, (const void __user *)arg,
				 sizeof(gstWBXmlData));
	if (missing) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)missing = %zu\n",
			       __func__, __LINE__, (size_t)missing);
		return VIS_ERR_COPY_USER;
	}

	gpstVisDriverStatus->u16XMLUpdateFlag |= BIT(4);
	if (gpstVisDriverStatus->enState < EN_DISPLAY_STATE_ROMCODE) {
		if (debug_level <= VIS_PQ_LVL_INFO)
			pr_info("[VIS_INFO]%s(%d)The device is inactive. -> keep value and wait update",
				__func__, __LINE__);
		return 0;
	}

	if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_USECASE_READY)
		return vis_pq_setWhiteBalance();

	return vis_pq_sendWBInfo();
}

long sendHDR10HLGInfo(const struct vis_hdr10_hlg_info *pstInfo)
{
	u8 *pu8Buf;
	u32 u32Addr;
	long ret;

	pu8Buf = kzalloc(0x20, GFP_KERNEL | GFP_DMA);
	if (!pu8Buf) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It is failed to allocate HDR10HLG buffer\n",
			       __func__, __LINE__);
		return VIS_ERR_NOMEM;
	}

	u32Addr = getPQBufferAddr(VIS_PQ_ADDR_ID_HDR10);
	if (debug_level <= VIS_PQ_LVL_DETAIL)
		pr_info("[VIS_DETAIL]%s(%d)PQ HDR10HLG Buffer Address: 0x%08X\n",
			__func__, __LINE__, u32Addr);

	if ((u32Addr >> 24) != 0x9f) {
		u32Addr = VIS_SRAM_HDR10_FALLBACK;
		if (debug_level <= VIS_PQ_LVL_INFO)
			pr_info("[VIS_INFO]%s(%d)Conflict PQ HDR10HLG Buffer Address: change address to 0x%08X\n",
				__func__, __LINE__, u32Addr);
	}

	pu8Buf[0x00] = pstInfo->u8Enable;
	nvt_put_le16(pstInfo->u16Type, pu8Buf + 0x01);
	pu8Buf[0x03] = (u8)pstInfo->u32Param1;
	pu8Buf[0x04] = (u8)pstInfo->u32Param2;
	memcpy(pu8Buf + 0x05, pstInfo->u16PrimariesRG, 8);
	memcpy(pu8Buf + 0x0d, pstInfo->u16PrimariesBW, 8);
	memcpy(pu8Buf + 0x15, pstInfo->u16DisplayLum, 4);
	nvt_put_le16(pstInfo->u16MaxCLL, pu8Buf + 0x19);
	pu8Buf[0x1b] = (u8)(pstInfo->u16MaxFALL & 0xff);
	pu8Buf[0x1c] = (u8)((pstInfo->u16MaxFALL >> 8) & 0xff);
	pu8Buf[0x1d] = 0;

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)[sendHDR10HLGInfo]start transfer HDR10 info\n",
			__func__, __LINE__);

	ret = setDeviceRegisterWithLength(u32Addr, pu8Buf, 0x20);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)[sendHDR10HLGInfo]It is failed to transfer HDR10 info\n",
			       __func__, __LINE__);
	}

	sendDeviceCommand(0x0b, 0x81, 0x100);
	kfree(pu8Buf);
	return ret;
}

long setHDR10HLGInfo(unsigned long arg)
{
	struct vis_hdr10_hlg_info stInfo = { 0 };
	unsigned long missing;

	missing = copy_from_user(&stInfo, (const void __user *)arg, sizeof(stInfo));
	if (missing) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)missing = %zu\n",
			       __func__, __LINE__, (size_t)missing);
		return VIS_ERR_COPY_USER;
	}

	return sendHDR10HLGInfo(&stInfo);
}

long sendPCCInfo(const struct firmware *fw)
{
	const u8 *pData = fw->data;
	int ret;

	ret = setDeviceRegisterWithLength(VIS_SRAM_PCC_VER, pData, 4);
	if (ret && debug_level <= VIS_PQ_LVL_ERR)
		pr_err("[VIS_ERR]%s(%d)It is failed to transfer version info.\n",
		       __func__, __LINE__);

	ret = setDeviceRegisterWithLength(VIS_SRAM_PCC_DATA, pData + 4, 0x98);
	if (ret && debug_level <= VIS_PQ_LVL_ERR)
		pr_err("[VIS_ERR]%s(%d)It is failed to transfer pcc info.\n",
		       __func__, __LINE__);

	if (debug_level <= VIS_PQ_LVL_DETAIL)
		pr_info("[VIS_DETAIL]%s(%d)XMLData: PCC total size: %d\n",
			__func__, __LINE__, 0x9c);

	return ret;
}

long sendPanelInfo(const struct firmware *fw)
{
	const u8 *pData = fw->data;
	int ret;

	ret = setDeviceRegisterWithLength(VIS_SRAM_PANEL_VER, pData, 4);
	if (ret && debug_level <= VIS_PQ_LVL_ERR)
		pr_err("[VIS_ERR]%s(%d)It is failed to transfer version info.\n",
		       __func__, __LINE__);

	ret = setDeviceRegisterWithLength(VIS_SRAM_PANEL_INFO1, pData + 4, 0x228);
	if (ret && debug_level <= VIS_PQ_LVL_ERR)
		pr_err("[VIS_ERR]%s(%d)It is failed to transfer pcc info.\n",
		       __func__, __LINE__);

	ret = setDeviceRegisterWithLength(VIS_SRAM_PANEL_INFO2, pData + 0x22c, 0xc8);
	if (ret && debug_level <= VIS_PQ_LVL_ERR)
		pr_err("[VIS_ERR]%s(%d)It is failed to transfer pcc info.\n",
		       __func__, __LINE__);

	if (debug_level <= VIS_PQ_LVL_DETAIL)
		pr_info("[VIS_DETAIL]%s(%d)XMLData: PCC total size: %d\n",
			__func__, __LINE__, 0x2f4);

	return ret;
}

void vis_pq_init(void)
{
	memset(&gstSRXmlData, 0, sizeof(gstSRXmlData));
	memset(&gstMEMCXmlData, 0, sizeof(gstMEMCXmlData));
	memset(&gstWBXmlData, 0, sizeof(gstWBXmlData));
}

long send3DLUT9Info(const struct firmware *fw)
{
	const u8 *pData = fw->data;
	u32 u32Addr;
	u32 u32Size;
	int ret;

	u32Addr = getPQBufferAddr(VIS_PQ_ADDR_ID_3DLUT9);
	if ((u32Addr >> 24) != 0x9f) {
		u32Addr |= 0x80000000U;
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)Conflict PQ 3DLUT9 Buffer Address : change address (0x%08X)\n",
			       __func__, __LINE__, u32Addr);
	}

	u32Size = (u32)fw->size;
	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)start transfer 3DLUT9 info from 0x%08X, size = %u\n",
			__func__, __LINE__, u32Addr, u32Size);

	ret = setDeviceRegisterWithLengthRecursive(u32Addr, pData, u32Size);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It is failed to transfer 3DLUT9 Info",
			       __func__, __LINE__);
		return VIS_ERR_XFER_FAIL;
	}

	sendDeviceCommand(0x0b, 0x81, 1);
	sendDeviceCommand(0x0b, 0x40, 4);

	if (debug_level <= VIS_PQ_LVL_DETAIL)
		pr_info("[VIS_DETAIL]%s(%d)3DLUT9 total size: %d\n",
			__func__, __LINE__, u32Size);

	return 0;
}

static long sendNNTable(const struct firmware *fw)
{
	u32 u32Size = (u32)fw->size;
	const u8 *pData = fw->data;
	u32 u32Offset = 0;
	long ret = 0;

	while (u32Offset < u32Size) {
		u32 u32Addr = nvt_get_le32(pData + u32Offset);
		u32 u32Len  = nvt_get_le32(pData + u32Offset + 4);
		u32 u32DataOff = u32Offset + 8;

		if (u32Len == 4) {
			u32 u32Val = nvt_get_le32(pData + u32DataOff);

			if (debug_level <= VIS_PQ_LVL_DETAIL)
				pr_info("[VIS_DETAIL]%s(%d)0x%08x::0x%08x\n",
					__func__, __LINE__, u32Addr, u32Val);

			u32Offset += 12;
			if (!setDeviceRegister(u32Addr, u32Val)) {
				if (debug_level <= VIS_PQ_LVL_ERR)
					pr_err("[VIS_ERR]%s(%d)It is failed to transfer NN.\n",
					       __func__, __LINE__);
				ret = VIS_ERR_XFER_FAIL;
				break;
			}
		} else {
			int err;

			if (debug_level <= VIS_PQ_LVL_DETAIL)
				pr_info("[VIS_DETAIL]%s(%d)addr: 0x%08x, length: 0x%08x\n",
					__func__, __LINE__, u32Addr, u32Len);

			err = setDeviceRegisterWithLengthRecursive(u32Addr,
								   pData + u32DataOff,
								   u32Len);
			if (err) {
				if (debug_level <= VIS_PQ_LVL_ERR)
					pr_err("[VIS_ERR]%s(%d)It is failed to transfer NN, error: %d.\n",
					       __func__, __LINE__, err);
				u32Offset = u32DataOff;
				ret = VIS_ERR_XFER_FAIL;
				break;
			}
			u32Offset = u32DataOff + u32Len;
		}
	}

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)NN Table total size: %d, expect size: %d\n",
			__func__, __LINE__, u32Offset, u32Size);

	return ret;
}

long vis_pq_sendTable(int i32Type, struct vis_usecase_info *pstUsecase)
{
	const struct firmware *fw = NULL;
	struct vis_spidev_data *pstSpiDevData;
	struct spi_device *spi;
	char acFileName[40] = { 0 };
	ktime_t start_time;
	long ret = 0;
	int err;

	start_time = ktime_get();

	pstSpiDevData = getSpiDevData();
	if (!pstSpiDevData) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)There is no pstSpiDevData\n",
			       __func__, __LINE__);
		return VIS_ERR_UNAVAILABLE;
	}

	spin_lock_irq(&pstSpiDevData->spi_lock);
	spi = spi_dev_get(pstSpiDevData->spi);
	spin_unlock_irq(&pstSpiDevData->spi_lock);
	if (!spi) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)There is no spi device\n",
			       __func__, __LINE__);
		return VIS_ERR_UNAVAILABLE;
	}

	switch (i32Type) {
	case 0:
		sprintf(acFileName, "nn_%08X.bin", pstUsecase->u32NNID);
		break;
	case 2:
		sprintf(acFileName, "3dlut9_%08X.bin", pstUsecase->u32LUTID);
		break;
	case 3:
		strscpy(acFileName, "asic_panel.bin", sizeof(acFileName));
		break;
	case 4:
		strscpy(acFileName, "asic_pcc.bin", sizeof(acFileName));
		break;
	case 5:
		sprintf(acFileName, "paneldata_0x%08X.bin", pstUsecase->u32PPSID);
		break;
	default:
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It doesn't support type: %d\n",
			       __func__, __LINE__, i32Type);
		return VIS_ERR_UNAVAILABLE;
	}

	if (debug_level <= VIS_PQ_LVL_DETAIL)
		pr_info("[VIS_DETAIL]%s(%d)read file: %s \n",
			__func__, __LINE__, acFileName);

	err = request_firmware(&fw, acFileName, &spi->dev);
	if (err < 0) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It is failed to read PQ bin file %s, err = %d\n",
			       __func__, __LINE__, acFileName, err);
		spi_dev_put(spi);
		return VIS_ERR_FW_FAIL;
	}
	if (!fw) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It is failed to read PQ bin file %s. fp is null\n",
			       __func__, __LINE__, acFileName);
		return VIS_ERR_FW_FAIL;
	}

	switch (i32Type) {
	case 0:
		ret = sendNNTable(fw);
		break;
	case 2:
		ret = send3DLUT9Info(fw);
		break;
	case 3:
		ret = sendPanelInfo(fw);
		break;
	case 4:
		ret = sendPCCInfo(fw);
		break;
	case 5:
		ret = setDeviceRegisterWithLength(VIS_SRAM_PANEL_DATA, fw->data,
						  (u32)fw->size);
		if (ret && debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It is failed to trasfer panel data\n",
			       __func__, __LINE__);
		break;
	default:
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It doesn't support type: %d\n",
			       __func__, __LINE__, i32Type);
		return VIS_ERR_UNAVAILABLE;
	}

	if (ret && debug_level <= VIS_PQ_LVL_ERR)
		pr_err("[VIS_ERR]%s(%d)It is failed to send file. ret = %ld \n",
		       __func__, __LINE__, ret);

	if (fw) {
		release_firmware(fw);
		fw = NULL;
	}
	spi_dev_put(spi);

	if (debug_level <= VIS_PQ_LVL_PE)
		pr_info("[VIS_PE]%s(%d)End. total time: %llu\n",
			__func__, __LINE__,
			(u64)ktime_ms_delta(ktime_get(), start_time));

	return ret;
}

long vis_pq_sendDisplayNNTable(struct vis_usecase_info *pstUsecase)
{
	ktime_t start_time;
	long ret;

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)vis_pq_sendDisplayNNTable",
			__func__, __LINE__);

	start_time = ktime_get();
	ret = vis_pq_sendTable(0, pstUsecase);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It is fail to send Display NN Table: %d\n",
			       __func__, __LINE__, pstUsecase->u32NNID);
		return ret;
	}

	gpstVisDriverStatus->u32PrevNNID = pstUsecase->u32NNID;

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)[PE_sendNN]End, total_time = %lld",
			__func__, __LINE__,
			ktime_ms_delta(ktime_get(), start_time));

	return 0;
}

long vis_pq_sendXMLData(struct vis_usecase_info *pstUsecase)
{
	ktime_t start_time;
	long ret;

	start_time = ktime_get();

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)gpstVisDriverStatus->u16XMLUpdateFlag:%d",
			__func__, __LINE__, gpstVisDriverStatus->u16XMLUpdateFlag);

	if (gpstVisDriverStatus->u16XMLUpdateFlag & BIT(3)) {
		ret = vis_pq_sendSRInfo();
		if (ret) {
			if (debug_level <= VIS_PQ_LVL_WARN)
				pr_err("[VIS_WARN]%s(%d)It is failed to send SR Info\n",
				       __func__, __LINE__);
			return ret;
		}
	}

	if (gpstVisDriverStatus->u16XMLUpdateFlag & BIT(2)) {
		ret = vis_pq_sendMEMCInfo();
		if (ret) {
			if (debug_level <= VIS_PQ_LVL_WARN)
				pr_err("[VIS_WARN]%s(%d)It is failed to send MEMC Info\n",
				       __func__, __LINE__);
			return ret;
		}
	}

	if (gpstVisDriverStatus->u16XMLUpdateFlag & BIT(4)) {
		ret = vis_pq_sendWBInfo();
		if (ret) {
			if (debug_level <= VIS_PQ_LVL_WARN)
				pr_err("[VIS_WARN]%s(%d)It is failed to send WB Info\n",
				       __func__, __LINE__);
			return ret;
		}
	}

	if (gpstVisDriverStatus->u16XMLUpdateFlag & BIT(1)) {
		ret = vis_pq_sendTable(4, pstUsecase);
		if (ret) {
			if (debug_level <= VIS_PQ_LVL_WARN)
				pr_err("[VIS_WARN]%s(%d)It is failed to send pcc Table\n",
				       __func__, __LINE__);
			return ret;
		}
	}

	if (gpstVisDriverStatus->u16XMLUpdateFlag & 0xe0) {
		ret = vis_pq_sendTable(3, pstUsecase);
		if (ret) {
			if (debug_level <= VIS_PQ_LVL_WARN)
				pr_err("[VIS_WARN]%s(%d)It is failed to send panel Table\n",
				       __func__, __LINE__);
			return ret;
		}
	}

	if ((gpstVisDriverStatus->enState & ~1U) == EN_DISPLAY_STATE_MAINCODE) {
		sendDeviceCommand(0x0b, 0x81, gpstVisDriverStatus->u16XMLUpdateFlag);
	} else {
		setDeviceRegister(VIS_REG_CONFIG_READY,
				  0x5a000000U | gpstVisDriverStatus->u16XMLUpdateFlag);
	}

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)total_time = %lld",
			__func__, __LINE__,
			ktime_ms_delta(ktime_get(), start_time));

	return 0;
}

long vis_pq_sendPPSTable(struct vis_usecase_info *pstUsecase)
{
	ktime_t start_time;
	long ret;

	start_time = ktime_get();
	ret = vis_pq_sendTable(5, pstUsecase);
	if (ret) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It is fail to send PPS: 0x%08x\n",
			       __func__, __LINE__, pstUsecase->u32PPSID);
		return ret;
	}

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)[PE_sendNN]End, total_time = %lld",
			__func__, __LINE__,
			ktime_ms_delta(ktime_get(), start_time));

	return 0;
}

long vis_pq_send3DLUT9Info(u32 u32LutId)
{
	const struct firmware *fw = NULL;
	struct vis_spidev_data *pstSpiDevData;
	struct spi_device *spi;
	char acFileName[40] = { 0 };
	ktime_t start_time;
	u32 u32Addr;
	u32 u32Size;
	int err;

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)3DLUT9 ID: 0x%08X \n",
			__func__, __LINE__, u32LutId);

	if (((gpstVisDriverStatus->stUsecaseInfo.u32PQOption1 & 0x8000U) | u32LutId) == 0) {
		if (debug_level <= VIS_PQ_LVL_WARN)
			pr_err("[VIS_WARN]%s(%d)It does not require updating 3DLUT9.\n",
			       __func__, __LINE__);
		return 0;
	}

	pstSpiDevData = getSpiDevData();
	if (!pstSpiDevData) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)There is no pstSpiDevData\n",
			       __func__, __LINE__);
		return VIS_ERR_UNAVAILABLE;
	}

	spin_lock_irq(&pstSpiDevData->spi_lock);
	spi = spi_dev_get(pstSpiDevData->spi);
	spin_unlock_irq(&pstSpiDevData->spi_lock);

	sprintf(acFileName, "3dlut9_%08x.bin", u32LutId);
	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)read PQ bin file \"%s\"\n",
			__func__, __LINE__, acFileName);

	err = request_firmware(&fw, acFileName, spi ? &spi->dev : NULL);
	if (err < 0) {
		if (debug_level <= VIS_PQ_LVL_ERR)
			pr_err("[VIS_ERR]%s(%d)It is failed to read PQ bin file %s, err = %d\n",
			       __func__, __LINE__, acFileName, err);
		spi_dev_put(spi);
		return VIS_ERR_FW_FAIL;
	}

	start_time = ktime_get();
	u32Size = (u32)fw->size;

	u32Addr = getPQBufferAddr(VIS_PQ_ADDR_ID_3DLUT9);
	if ((u32Addr >> 24) != 0x9f) {
		u32Addr |= 0x80000000U;
		if (debug_level <= VIS_PQ_LVL_INFO)
			pr_info("[VIS_INFO]%s(%d)Conflict PQ 3DLUT9 Buffer Address : change address (0x%08x)\n",
				__func__, __LINE__, u32Addr);
	}

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)[send3DLUT9Info] start transfer 3DLUT9 info from 0x%08x, size = %u\n",
			__func__, __LINE__, u32Addr, u32Size);

	err = setDeviceRegisterWithLengthRecursive(u32Addr, fw->data, u32Size);
	if (err) {
		if (debug_level <= VIS_PQ_LVL_INFO)
			pr_info("[VIS_INFO]%s(%d)[send3DLUT9Info] It is failed to transfer 3DLUT9 Info",
				__func__, __LINE__);
		if (fw)
			release_firmware(fw);
		return VIS_ERR_XFER_FAIL;
	}

	sendDeviceCommand(0x0b, 0x81, 1);
	sendDeviceCommand(0x0b, 0x40, 4);

	if (fw) {
		release_firmware(fw);
		fw = NULL;
	}
	spi_dev_put(spi);

	if (debug_level <= VIS_PQ_LVL_INFO)
		pr_info("[VIS_INFO]%s(%d)[PE_sendTable]End, total_time = %lld",
			__func__, __LINE__,
			ktime_ms_delta(ktime_get(), start_time));

	return 0;
}
