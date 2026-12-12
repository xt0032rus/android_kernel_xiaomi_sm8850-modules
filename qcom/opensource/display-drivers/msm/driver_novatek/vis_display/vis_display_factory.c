// SPDX-License-Identifier: GPL-2.0-only
#include "vis_display_internal.h"

static u32 gu32FactoryModeIndex = 0x1c;

int vis_factory_mode_spi(struct vis_factory_cmd *pstFactory)
{
	u32 u32SPITestValue = 0;
	bool bReadOk;
	int ret;

	bReadOk = getDeviceRegister(0xc00c002cU, &u32SPITestValue);
	if (!bReadOk)
		ret = (int)0xdeadfffe;
	else if ((u32SPITestValue & 0xfffff000U) == 0x72336000U)
		ret = 0;
	else
		ret = (int)0xdeadfffc;

	if (debug_level <= 3)
		pr_info("[VIS_INFO]%s(%d)%s(%d) u32SPITestValue = (0x%8x), ret(0x%8x)\n",
			__func__, __LINE__, __func__, __LINE__,
			u32SPITestValue, ret);

	pstFactory->u32SpiTestResult =
		(bReadOk && ((u32SPITestValue & 0xfffff000U) == 0x72336000U)) ? 1 : 0;

	return ret;
}

bool vis_factory_set_pwd(void)
{
	u32 u32Pwd;

	if (debug_level <= 3)
		pr_info("[VIS_INFO]%s(%d)gu32FactoryModeIndex(%u)\n",
			__func__, __LINE__, gu32FactoryModeIndex);

	switch (gu32FactoryModeIndex) {
	case 1:
	case 12:
	case 23:
		u32Pwd = 0x5a550101U;
		break;
	case 24:
		u32Pwd = 0x5a550102U;
		break;
	case 25:
		u32Pwd = 0x5a550103U;
		break;
	case 26:
		u32Pwd = 0x5a550104U;
		break;
	case 27:
		u32Pwd = 0x5a550105U;
		break;
	default:
		u32Pwd = 0x5a550100U;
		break;
	}

	if (debug_level <= 3)
		pr_info("[VIS_INFO]%s(%d)Use internal TE (0x%08x)\n",
			__func__, __LINE__, u32Pwd);

	if (gpstVisDriverStatus->u8TESource == 0x0f) {
		u32Pwd |= 0x80U;
		if (debug_level <= 3)
			pr_info("[VIS_INFO]%s(%d)Use internal TE (0x%08x)\n",
				__func__, __LINE__, u32Pwd);
	}

	return setDeviceRegister(0x9f0a017cU, u32Pwd);
}

long vis_factory_set_factory_mode(unsigned long arg)
{
	return 0;
}
