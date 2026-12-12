// SPDX-License-Identifier: GPL-2.0-only
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/ktime.h>
#include <linux/of.h>
#include <linux/dma-mapping.h>
#include <linux/spi/spi.h>
#include <linux/string.h>

#include "vis_display_internal.h"

#define SPI_XFER_BUF_SIZE		4096
#define SPI_WRITE_LEN_32K		32768
#define SPI_WRITE_LEN_16K		16384
#define SPI_WRITE_LEN_4K		4096
#define SPI_WRITE_LEN_DMA_256K		262144

#define SPI_BUF_ALLOC_LEN(len)		((((len) + 5) / 4 + 1) * 4)

unsigned int vis_clock_rate = 24000000;
struct vis_spidev_data *spidev;

static unsigned char *gpu8SpiWriteBuffer;
static bool gs32SpiWriteBufferType;
static int gs32MemoryLength;
static dma_addr_t dma_addr;
static int gs32MemoryLengthRecursive;

static void initSpiWriteBufferMemory(void)
{
	struct spi_device *spi;
	static const int kzalloc_sizes[] = {
		SPI_WRITE_LEN_32K,
		SPI_WRITE_LEN_16K,
		SPI_WRITE_LEN_4K,
	};
	int i;

	if (!spidev) {
		VIS_LOG_ERR("There is no SpiDevData\n");
		return;
	}

	spin_lock_irq(&spidev->spi_lock);
	spi = spi_dev_get(spidev->spi);
	spin_unlock_irq(&spidev->spi_lock);
	if (!spi)
		return;

	for (i = 0; i < ARRAY_SIZE(kzalloc_sizes); i++) {
		gs32MemoryLength = kzalloc_sizes[i];
		gpu8SpiWriteBuffer = kzalloc(SPI_BUF_ALLOC_LEN(gs32MemoryLength),
					     GFP_KERNEL | GFP_DMA);
		if (gpu8SpiWriteBuffer) {
			VIS_LOG_INFO("kzalloc (%d) success\n", gs32MemoryLength);
			gs32SpiWriteBufferType = false;
			gs32MemoryLengthRecursive = gs32MemoryLength;
			VIS_LOG_INFO("gs32MemoryLength (%d), gs32MemoryLengthRecursive (%d)\n",
				     gs32MemoryLength, gs32MemoryLengthRecursive);
			break;
		}
		VIS_LOG_ERR("kzalloc (%d) fail\n", gs32MemoryLength);
	}

	if (!gpu8SpiWriteBuffer) {
		gs32MemoryLength = SPI_WRITE_LEN_DMA_256K;
		gpu8SpiWriteBuffer = dma_alloc_coherent(&spi->dev,
							SPI_BUF_ALLOC_LEN(gs32MemoryLength),
							&dma_addr,
							GFP_KERNEL | GFP_DMA);
		VIS_LOG_INFO("dma alloc coherent %d success\n", gs32MemoryLength);
		gs32SpiWriteBufferType = true;
	}
	spi_dev_put(spi);
}

int setSpiDev(struct spi_device *spi)
{
	spi->mode = SPI_MODE_0;
	spi->bits_per_word = 8;
	spi_setup(spi);

	if (of_property_read_u32(spi->dev.of_node, "spi-max-frequency", &vis_clock_rate) < 0)
		VIS_LOG_ERR("read spi-max-frequency failed,Use default vis_clock_rate= %d\n",
			    vis_clock_rate);
	else
		VIS_LOG_INFO("vis_clock_rate=%d\n", vis_clock_rate);

	if (!spidev) {
		spidev = kzalloc(sizeof(*spidev), GFP_KERNEL);
		if (!spidev) {
			VIS_LOG_ERR("kzalloc failed\n");
			return VIS_ERROR_MEMORY;
		}
	}

	spin_lock_init(&spidev->spi_lock);
	spidev->spi = spi;
	mutex_init(&spidev->RegisterAccessLock);
	mutex_init(&spidev->WriteReadAPILock);

	if (!spidev->tx_buffer) {
		spidev->tx_buffer = kmalloc(SPI_XFER_BUF_SIZE, GFP_KERNEL);
		if (!spidev->tx_buffer) {
			VIS_LOG_ERR("kzalloc tx_buffer failed\n");
			return VIS_ERROR_MEMORY;
		}
	}

	if (!spidev->rx_buffer) {
		spidev->rx_buffer = kmalloc(SPI_XFER_BUF_SIZE, GFP_KERNEL);
		if (!spidev->rx_buffer) {
			VIS_LOG_ERR("kzalloc rx_buffer failed\n");
			kfree(spidev->tx_buffer);
			spidev->tx_buffer = NULL;
			return VIS_ERROR_MEMORY;
		}
	}

	spidev->bResetNHigh = false;
	initSpiWriteBufferMemory();

	if (!gpu8SpiWriteBuffer) {
		VIS_LOG_ERR("gpu8SpiWriteBuffer initialization failed\n");
		return VIS_ERROR_MEMORY;
	}

	return VIS_SUCCESS;
}

int releaseSpiDev(void)
{
	struct spi_device *spi = NULL;

	if (spidev) {
		spin_lock_irq(&spidev->spi_lock);
		spi = spi_dev_get(spidev->spi);
		spin_unlock_irq(&spidev->spi_lock);
		if (!spi)
			VIS_LOG_ERR("spi is NULL.\n");
	}

	if (gpu8SpiWriteBuffer) {
		if (gs32SpiWriteBufferType) {
			if (spi)
				dma_free_coherent(&spi->dev,
						  SPI_BUF_ALLOC_LEN(gs32MemoryLength),
						  gpu8SpiWriteBuffer, dma_addr);
			else
				VIS_LOG_ERR("spi is NULL.\n");
		} else {
			kfree(gpu8SpiWriteBuffer);
		}
	}

	if (spi)
		spi_dev_put(spi);
	if (spidev) {
		if (spidev->rx_buffer) {
			kfree(spidev->rx_buffer);
			spidev->rx_buffer = NULL;
		}
		if (spidev->tx_buffer) {
			kfree(spidev->tx_buffer);
			spidev->tx_buffer = NULL;
		}
		kfree(spidev);
		spidev = NULL;
	}

	return VIS_SUCCESS;
}

struct vis_spidev_data *getSpiDevData(void)
{
	return spidev;
}

int setSpiClock(unsigned int u32ClockMhz)
{
	vis_clock_rate = u32ClockMhz * 1000000U;
	VIS_LOG_INFO("Set SPI speed %d Hz\n", vis_clock_rate);
	return VIS_SUCCESS;
}

unsigned int getSpiClock(void)
{
	VIS_LOG_INFO("Set SPI speed %d Hz\n", vis_clock_rate);
	return vis_clock_rate;
}

void spiDataTranfer(unsigned char *pu8WriteBuffer, int s32WriteBufferLength,
		    unsigned char *pu8ReadBuffer, int s32ReadBufferLength)
{
	struct spi_device *spi;
	struct spi_message msg;
	struct spi_transfer xfer;
	int status;

	if (!spidev || spidev->suspended) {
		VIS_LOG_WARN("SPI device unavailable or suspended, reject transfer\n");
		return;
	}

	memset(&msg, 0, sizeof(msg));
	memset(&xfer, 0, sizeof(xfer));
	spi_message_init(&msg);

	spin_lock_irq(&spidev->spi_lock);
	spi = spi_dev_get(spidev->spi);
	spin_unlock_irq(&spidev->spi_lock);
	if (!spi) {
		VIS_LOG_WARN("There is no SPI device\n");
		return;
	}

	xfer.tx_buf = pu8WriteBuffer;
	xfer.rx_buf = pu8ReadBuffer;
	xfer.len = (s32WriteBufferLength > s32ReadBufferLength) ?
		   s32WriteBufferLength : s32ReadBufferLength;
	xfer.tx_nbits = SPI_NBITS_SINGLE;
	xfer.rx_nbits = SPI_NBITS_SINGLE;
	xfer.bits_per_word = 8;
	xfer.speed_hz = vis_clock_rate;

	spi_message_add_tail(&xfer, &msg);
	status = spi_sync(spi, &msg);
	spi_dev_put(spi);
	VIS_LOG_PE("spi_sync status %d\n", status);
}

unsigned char getDeviceStatus(void)
{
	unsigned char tx[4] = { VIS_SPI_CMD_READ_DEV_STATUS, 0, 0, 0 };
	unsigned char rx[4] = { 0 };

	spiDataTranfer(tx, 4, rx, 4);
	return rx[1];
}

unsigned char getWriteStatus(void)
{
	unsigned char tx[4] = { VIS_SPI_CMD_READ_WRITE_STATUS, 0, 0, 0 };
	unsigned char rx[4] = { 0 };

	spiDataTranfer(tx, 4, rx, 4);
	return rx[1];
}

bool setDeviceUnlock(void)
{
	unsigned char tx[4] = { VIS_SPI_CMD_WRITE_ENABLE, 0, 0, 0 };

	VIS_LOG_DETAIL("START\n");
	spiDataTranfer(tx, 4, NULL, 0);

	tx[0] = VIS_SPI_CMD_WRITE_STATUS;
	tx[1] = 0x80;
	spiDataTranfer(tx, 4, NULL, 0);

	return true;
}

bool setDeviceReady(unsigned int enType)
{
	unsigned char u8Status;
	int i;

	VIS_LOG_PE("Start");

	if (!spidev || spidev->suspended ||
	    (gpstVisDriverStatus && gpstVisDriverStatus->bPreloadProcess &&
	     atomic_read(&gpstVisDriverStatus->abort_preload))) {
		VIS_LOG_WARN("SPI device unavailable/suspended or preload aborted\n");
		return false;
	}

	if (!spidev->bResetNHigh && (gpstVisDriverStatus->u32Option & VIS_OPT_CHECK_RESET_PIN)) {
		VIS_LOG_WARN("ResetN is Low\n");
		return false;
	}

	if (enType <= VIS_SPI_READ) {
		u8Status = getWriteStatus();
		VIS_LOG_DETAIL("Device status 0x35 = 0x%02x\n", u8Status);
		if (u8Status == 0x83)
			return true;

		if (u8Status & 0x7c) {
			VIS_LOG_DETAIL("IC is protected\n");
			setDeviceUnlock();
		} else if (!(u8Status & 0x02)) {
			VIS_LOG_DETAIL("IC is read only\n");
			setDeviceUnlock();
		} else {
			if ((u8Status & 0x81) != 0x81)
				VIS_LOG_DETAIL("IC is busy\n");
		}

		for (i = 0; i < 500; i++) {
			if (spidev->suspended ||
			    (gpstVisDriverStatus && gpstVisDriverStatus->bPreloadProcess &&
			     atomic_read(&gpstVisDriverStatus->abort_preload))) {
				VIS_LOG_WARN("SPI suspended or preload aborted in setDeviceReady\n");
				return false;
			}
			if (!spidev->bResetNHigh &&
			    (gpstVisDriverStatus->u32Option & VIS_OPT_CHECK_RESET_PIN)) {
				VIS_LOG_WARN("ResetN is Low\n");
				return false;
			}
			u8Status = getWriteStatus();
			VIS_LOG_DETAIL("Device status 0x35 = 0x%02x\n", u8Status);
			if ((u8Status & 0x83) == 0x83)
				return true;
			usleep_range(1000, 1100);
		}
		VIS_LOG_DETAIL("Device final status 0x35 = 0x%02x\n", u8Status);
	}

	VIS_LOG_ERR("Device Ready Timeout \n");
	VIS_LOG_PE("End");
	return false;
}

static bool checkDeviceReady(unsigned int enType)
{
	if (!spidev || spidev->suspended) {
		VIS_LOG_WARN("SPI device unavailable or suspended, reject operation\n");
		return false;
	}

	if (!(gpstVisDriverStatus->u32Option & VIS_OPT_CHECK_DEVICE_READY)) {
		VIS_LOG_WARN("It is success to skip IC ready.\n");
		return true;
	}

	if (!setDeviceReady(enType)) {
		VIS_LOG_WARN("It is failed to make IC ready.\n");
		return false;
	}

	return true;
}

bool setDeviceRegister(unsigned int u32Addr, unsigned int u32Value)
{
	unsigned char tx[12] = { 0 };
	bool bRet;

	VIS_LOG_PE("Start: addr = 0x%08X, value = 0x%08X\n", u32Addr, u32Value);

	mutex_lock(&spidev->RegisterAccessLock);
	bRet = checkDeviceReady(VIS_SPI_WRITE);
	if (bRet) {
		tx[0] = VIS_SPI_CMD_REG_WRITE;
		tx[1] = (u32Addr >> 24) & 0xff;
		tx[2] = (u32Addr >> 16) & 0xff;
		tx[3] = (u32Addr >> 8) & 0xff;
		tx[4] = u32Addr & 0xff;
		tx[5] = u32Value & 0xff;
		tx[6] = (u32Value >> 8) & 0xff;
		tx[7] = (u32Value >> 16) & 0xff;
		tx[8] = (u32Value >> 24) & 0xff;
		tx[9] = 0;
		tx[10] = 0;
		tx[11] = 0;

		spiDataTranfer(tx, 12, NULL, 0);
		mutex_unlock(&spidev->RegisterAccessLock);
		VIS_LOG_PE("End");
	} else {
		mutex_unlock(&spidev->RegisterAccessLock);
	}

	return bRet;
}

int setDeviceRegisterWithLength(unsigned int u32Addr, const unsigned char *pu8WriteData,
				int s32WriteDataLengthinByte)
{
	ktime_t t_start, t_p0, t_p1, t_x0, t_x1;
	int s32SetZeroLength;
	int s32RemainderLength = s32WriteDataLengthinByte;
	int s32Offset = 0;
	int spi_protocol_time_sum = 0;
	int spi_transfer_time_sum = 0;

	if (!gpu8SpiWriteBuffer) {
		VIS_LOG_ERR("SPI Write Buffer is NULL.\n");
		return VIS_ERROR_MEMORY;
	}

	VIS_LOG_PE("Start, s32WriteDataLengthinByte = %d", s32WriteDataLengthinByte);
	t_start = ktime_get();

	s32SetZeroLength = SPI_BUF_ALLOC_LEN(min(gs32MemoryLength, s32WriteDataLengthinByte));
	VIS_LOG_PE("s32SetZeroLength = %d", s32SetZeroLength);

	while (s32RemainderLength > 0) {
		int s32TransferLength = min(s32RemainderLength, gs32MemoryLength);
		int s32AlignedLen = (s32TransferLength & 3) ?
				    ((s32TransferLength / 4) + 1) * 4 : s32TransferLength;
		int s32SpiWriteBufferLength = SPI_BUF_ALLOC_LEN(s32AlignedLen);

		VIS_LOG_PE("s32RemainderLength = %d, s32TransferLength = %d, s32SpiWriteBufferLength = %d\n",
			   s32RemainderLength, s32TransferLength, s32SpiWriteBufferLength);

		gpu8SpiWriteBuffer[0] = VIS_SPI_CMD_REG_WRITE;
		gpu8SpiWriteBuffer[1] = (u32Addr >> 24) & 0xff;
		gpu8SpiWriteBuffer[2] = (u32Addr >> 16) & 0xff;
		gpu8SpiWriteBuffer[3] = (u32Addr >> 8) & 0xff;
		gpu8SpiWriteBuffer[4] = u32Addr & 0xff;

		VIS_LOG_PE("memory copy");
		memcpy(gpu8SpiWriteBuffer + 5, pu8WriteData + s32Offset, s32TransferLength);

		VIS_LOG_PE("spi data tranfer start");
		mutex_lock(&spidev->RegisterAccessLock);
		t_p0 = ktime_get();
		if (!checkDeviceReady(VIS_SPI_WRITE)) {
			mutex_unlock(&spidev->RegisterAccessLock);
			memset(gpu8SpiWriteBuffer, 0, s32SetZeroLength);
			return VIS_ERROR_NOT_READY;
		}
		t_p1 = ktime_get();
		t_x0 = ktime_get();
		spiDataTranfer(gpu8SpiWriteBuffer, s32SpiWriteBufferLength, NULL, 0);
		t_x1 = ktime_get();
		mutex_unlock(&spidev->RegisterAccessLock);
		VIS_LOG_PE("spi data tranfer end");

		spi_protocol_time_sum += (int)(ktime_to_ms(t_p1) - ktime_to_ms(t_p0));
		spi_transfer_time_sum += (int)(ktime_to_ms(t_x1) - ktime_to_ms(t_x0));

		s32RemainderLength -= s32TransferLength;
		s32Offset += s32TransferLength;
		u32Addr += s32TransferLength;
	}

	memset(gpu8SpiWriteBuffer, 0, s32SetZeroLength);
	VIS_LOG_PE("spi_protocol_time_sum = %d, spi_transfer_time_sum = %d",
		   spi_protocol_time_sum, spi_transfer_time_sum);
	VIS_LOG_PE("End, delta = %llu", (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_start)));

	return VIS_SUCCESS;
}

int setDeviceRegisterWithLengthRecursive(unsigned int u32Addr, const unsigned char *pu8WriteData,
					 int s32WriteDataLengthinByte)
{
	ktime_t t_start, t_p0, t_p1, t_x0, t_x1;
	int s32SetZeroLength;
	int s32RemainderLength = s32WriteDataLengthinByte;
	int s32Offset = 0;
	int spi_protocol_time_sum = 0;
	int spi_transfer_time_sum = 0;

	if (!gpu8SpiWriteBuffer) {
		VIS_LOG_ERR("SPI Write Buffer is NULL.\n");
		return VIS_ERROR_MEMORY;
	}

	VIS_LOG_PE("Start, s32WriteDataLengthinByte = %d", s32WriteDataLengthinByte);
	t_start = ktime_get();

	s32SetZeroLength = SPI_BUF_ALLOC_LEN(min(gs32MemoryLengthRecursive, s32WriteDataLengthinByte));
	VIS_LOG_PE("s32SetZeroLength = %d", s32SetZeroLength);

	while (s32RemainderLength > 0) {
		int s32TransferLength = min(s32RemainderLength, gs32MemoryLengthRecursive);
		int s32AlignedLen = (s32TransferLength & 3) ?
				    ((s32TransferLength / 4) + 1) * 4 : s32TransferLength;
		int s32SpiWriteBufferLength = SPI_BUF_ALLOC_LEN(s32AlignedLen);

		VIS_LOG_PE("s32RemainderLength = %d, s32TransferLength = %d, s32SpiWriteBufferLength = %d\n",
			   s32RemainderLength, s32TransferLength, s32SpiWriteBufferLength);

		gpu8SpiWriteBuffer[0] = VIS_SPI_CMD_REG_WRITE_RECURSIVE;
		gpu8SpiWriteBuffer[1] = (u32Addr >> 24) & 0xff;
		gpu8SpiWriteBuffer[2] = (u32Addr >> 16) & 0xff;
		gpu8SpiWriteBuffer[3] = (u32Addr >> 8) & 0xff;
		gpu8SpiWriteBuffer[4] = u32Addr & 0xff;

		VIS_LOG_PE("memory copy");
		memcpy(gpu8SpiWriteBuffer + 5, pu8WriteData + s32Offset, s32TransferLength);

		VIS_LOG_PE("spi data tranfer start");
		mutex_lock(&spidev->RegisterAccessLock);
		t_p0 = ktime_get();
		if (!checkDeviceReady(VIS_SPI_WRITE)) {
			mutex_unlock(&spidev->RegisterAccessLock);
			memset(gpu8SpiWriteBuffer, 0, s32SetZeroLength);
			return VIS_ERROR_NOT_READY;
		}
		t_p1 = ktime_get();
		t_x0 = ktime_get();
		spiDataTranfer(gpu8SpiWriteBuffer, s32SpiWriteBufferLength, NULL, 0);
		t_x1 = ktime_get();
		mutex_unlock(&spidev->RegisterAccessLock);
		VIS_LOG_PE("spi data tranfer end");

		spi_protocol_time_sum += (int)(ktime_to_ms(t_p1) - ktime_to_ms(t_p0));
		spi_transfer_time_sum += (int)(ktime_to_ms(t_x1) - ktime_to_ms(t_x0));

		s32RemainderLength -= s32TransferLength;
		s32Offset += s32TransferLength;
		u32Addr += s32TransferLength;
	}

	memset(gpu8SpiWriteBuffer, 0, s32SetZeroLength);
	VIS_LOG_PE("spi_protocol_time_sum = %d, spi_transfer_time_sum = %d",
		   spi_protocol_time_sum, spi_transfer_time_sum);
	VIS_LOG_PE("End, delta = %llu", (u64)(ktime_to_ms(ktime_get()) - ktime_to_ms(t_start)));

	return VIS_SUCCESS;
}

bool setDeviceRegisterBit(unsigned int u32Addr, unsigned int u32StartBit,
			  unsigned int u32EndBit, unsigned int u32Value)
{
	unsigned int reg_val = 0;
	unsigned int high_mask, low_mask, mask, new_val;

	if (!getDeviceRegister(u32Addr, &reg_val)) {
		VIS_LOG_ERR("fail to get reg(0x%08X)\n", u32Addr);
		return false;
	}

	high_mask = (u32EndBit >= 31) ? 0U : (~0U << (u32EndBit + 1));
	low_mask = (u32StartBit == 0) ? 0U : (~0U >> (32 - u32StartBit));
	mask = high_mask | low_mask;

	VIS_LOG_PE("reg (%08x) value (%08x) start bit %d end bit %d value(%08x) mask (%08x)\n",
		   u32Addr, reg_val, u32StartBit, u32EndBit, u32Value, mask);

	new_val = (reg_val & mask) | (u32Value << u32StartBit);
	VIS_LOG_PE("set reg (%08x) value (%08x)\n", u32Addr, new_val);
	setDeviceRegister(u32Addr, new_val);

	return true;
}

bool getDeviceRegister(unsigned int u32Addr, unsigned int *pu32Value)
{
	unsigned char tx_req[8] = { VIS_SPI_CMD_REG_READ_REQ, 0, 0, 0, 0, 0, 0, 0 };
	unsigned char tx_read[8] = { 0 };
	unsigned char rx_data[8] = { 0 };

	VIS_LOG_PE("Start reg(0x%08X)\n", u32Addr);

	mutex_lock(&spidev->RegisterAccessLock);
	if (!checkDeviceReady(VIS_SPI_READ)) {
		mutex_unlock(&spidev->RegisterAccessLock);
		return false;
	}

	tx_req[1] = (u32Addr >> 24) & 0xff;
	tx_req[2] = (u32Addr >> 16) & 0xff;
	tx_req[3] = (u32Addr >> 8) & 0xff;
	tx_req[4] = u32Addr & 0xff;
	spiDataTranfer(tx_req, 8, NULL, 0);

	if (!checkDeviceReady(VIS_SPI_READ)) {
		mutex_unlock(&spidev->RegisterAccessLock);
		return false;
	}

	tx_read[0] = VIS_SPI_CMD_REG_READ_DATA;
	spiDataTranfer(tx_read, 8, rx_data, 8);

	*pu32Value = (u32)rx_data[1] |
		     ((u32)rx_data[2] << 8) |
		     ((u32)rx_data[3] << 16) |
		     ((u32)rx_data[4] << 24);

	mutex_unlock(&spidev->RegisterAccessLock);
	VIS_LOG_PE("End reg(0x%08X) val(0x%08X)\n", u32Addr, *pu32Value);

	return true;
}

int getDeviceRegisterWithLength(unsigned char *pu8WriteBuffer, int s32WriteBufferLength,
				unsigned char *pu8ReadBuffer, int s32ReadBufferLength)
{
	VIS_LOG_PE("Start s32WriteBufferLength(%d) s32ReadBufferLength(%d)\n",
		   s32WriteBufferLength, s32ReadBufferLength);

	mutex_lock(&spidev->RegisterAccessLock);
	if (checkDeviceReady(VIS_SPI_READ)) {
		spiDataTranfer(pu8WriteBuffer, s32WriteBufferLength,
			       pu8ReadBuffer, s32ReadBufferLength);
		mutex_unlock(&spidev->RegisterAccessLock);
		VIS_LOG_PE("End\n");
	} else {
		mutex_unlock(&spidev->RegisterAccessLock);
	}

	return VIS_SUCCESS;
}

int pollingRegister(unsigned int u32Addr, unsigned int u32ExpectVal,
		    unsigned int u32Mask, unsigned int u32TimeoutMs)
{
	unsigned int reg_val = 0;
	ktime_t t_start = ktime_get();
	s64 start_ms = ktime_to_ms(t_start);
	s64 deadline_ms = start_ms + u32TimeoutMs;
	int i;

	for (i = 0; i < 334; i++) {
		if ((spidev && spidev->suspended) ||
		    (gpstVisDriverStatus && gpstVisDriverStatus->bPreloadProcess &&
		     atomic_read(&gpstVisDriverStatus->abort_preload))) {
			VIS_LOG_WARN("Aborted/suspended during polling reg(0x%08X)\n", u32Addr);
			return VIS_ERROR_FAIL;
		}
		VIS_LOG_PE("polling");
		if (!getDeviceRegister(u32Addr, &reg_val)) {
			VIS_LOG_WARN("It is failed to read reg(0x%08X)\n", u32Addr);
			return VIS_ERROR_FAIL;
		}
		if ((reg_val & u32Mask) == u32ExpectVal) {
			VIS_LOG_DETAIL("success polling time %llu ms reg(0x%08X) = 0x%08X mask(0x%08X) expect(0x%08X)\n",
				       (u64)(ktime_to_ms(ktime_get()) - start_ms),
				       u32Addr, reg_val, u32Mask, u32ExpectVal);
			return VIS_SUCCESS;
		}
		if (ktime_to_ms(ktime_get()) > deadline_ms)
			break;
		usleep_range(3000, 3100);
	}

	VIS_LOG_WARN("Timeout(%llu ms) : reg(0x%08X) = 0x%08X mask(0x%08X) expect(0x%08X)\n",
		     (u64)(ktime_to_ms(ktime_get()) - start_ms),
		     u32Addr, reg_val, u32Mask, u32ExpectVal);
	return VIS_ERROR_TIMEOUT;
}

int isAPIQueueEmpty(void)
{
	return pollingRegister(VIS_REG_API_QUEUE_STATUS, 0x1, 0x1, 300);
}

int isAPIQueueNotFull(void)
{
	return pollingRegister(VIS_REG_API_QUEUE_STATUS, 0x0, 0x2, 300);
}

int isAPIQueueNotEmpty(void)
{
	return pollingRegister(VIS_REG_API_QUEUE_STATUS, 0x0, 0x1, 300);
}

int isAPICommandRegReady(void)
{
	return pollingRegister(VIS_REG_API_CMD, 0xffffffff, 0xffffffff, 300);
}

int writeAPICmd_with_noclean(unsigned int u32CmdValue)
{
	int ret;

	mutex_lock(&spidev->WriteReadAPILock);
	VIS_LOG_PE("check command register ready before write API Queue\n");
	ret = isAPICommandRegReady();
	if (ret != 0) {
		VIS_LOG_ERR("command register not ready before write API Queue\n");
		mutex_unlock(&spidev->WriteReadAPILock);
		return ret;
	}

	VIS_LOG_PE("start write CMD to command register\n");
	if (!setDeviceRegister(VIS_REG_API_CMD, u32CmdValue)) {
		VIS_LOG_ERR("It is failed to write u32CmdValue(0x%08X) to API Queue\n", u32CmdValue);
		mutex_unlock(&spidev->WriteReadAPILock);
		return VIS_ERROR_FAIL;
	}

	mutex_unlock(&spidev->WriteReadAPILock);
	VIS_LOG_PE("no need clean API Queue\n");
	return VIS_SUCCESS;
}

int writeAPICmd(unsigned int u32CmdValue)
{
	int ret;

	mutex_lock(&spidev->WriteReadAPILock);
	VIS_LOG_PE("check command register ready before write API Queue\n");
	ret = isAPICommandRegReady();
	if (ret != 0) {
		VIS_LOG_ERR("command register not ready before write API Queue\n");
		goto out;
	}

	VIS_LOG_PE("start write CMD to command register\n");
	if (!setDeviceRegister(VIS_REG_API_CMD, u32CmdValue)) {
		VIS_LOG_ERR("It is failed to write u32CmdValue(0x%08X) to API Queue\n", u32CmdValue);
		ret = VIS_ERROR_FAIL;
		goto out;
	}

	VIS_LOG_PE("start check API Queue Empty\n");
	ret = isAPIQueueEmpty();
	if (ret != 0)
		VIS_LOG_ERR("IC is busy to clean API Queue\n");

out:
	mutex_unlock(&spidev->WriteReadAPILock);
	return ret;
}

int readAPICmd(unsigned int u32CmdValue, unsigned int *pu32ReadValue)
{
	int ret;

	mutex_lock(&spidev->WriteReadAPILock);

	VIS_LOG_PE("check command register ready before write API Queue\n");
	ret = isAPICommandRegReady();
	if (ret != 0) {
		VIS_LOG_ERR("command register not ready before write API Queue\n");
		goto out;
	}

	VIS_LOG_PE("check API Queue Empty before write API Queue\n");
	ret = isAPIQueueEmpty();
	if (ret != 0) {
		VIS_LOG_ERR("IC is busy to clean API Queue,can't read data from IC\n");
		goto out;
	}

	VIS_LOG_PE("start write CMD to command register\n");
	if (!setDeviceRegister(VIS_REG_API_CMD, u32CmdValue)) {
		VIS_LOG_ERR("It is failed to write u32CmdValue(0x%08X) to API Queue\n", u32CmdValue);
		ret = VIS_ERROR_FAIL;
		goto out;
	}

	VIS_LOG_PE("check command register ready before read data from IC\n");
	ret = isAPICommandRegReady();
	if (ret != 0) {
		VIS_LOG_ERR("command register not ready before read data from IC\n");
		goto out;
	}

	VIS_LOG_PE("check API Queue Empty before read data from IC\n");
	ret = isAPIQueueEmpty();
	if (ret != 0)
		VIS_LOG_ERR("IC is busy to clean API Queue,can't read data from IC\n");

	VIS_LOG_PE("start read data from IC\n");
	if (!getDeviceRegister(VIS_REG_API_READ_DATA, pu32ReadValue)) {
		VIS_LOG_ERR("It is failed to read register(0x%08X)\n", VIS_REG_API_READ_DATA);
		ret = VIS_ERROR_FAIL;
	}

out:
	mutex_unlock(&spidev->WriteReadAPILock);
	return ret;
}

long vis_spi_refreshDisplayState(void)
{
	unsigned int val = 0;
	long ret = VIS_SUCCESS;

	if (getDeviceRegister(VIS_REG_DEVICE_STATE, &val)) {
		switch (val) {
		case VIS_SIG_MAINCODE_ACTIVE:
			gpstVisDriverStatus->enState = EN_DISPLAY_STATE_MAINCODE;
			break;
		case VIS_SIG_ROMCODE_ACTIVE:
			gpstVisDriverStatus->enState = EN_DISPLAY_STATE_ROMCODE;
			break;
		case VIS_SIG_BOOTCODE_ACTIVE:
			gpstVisDriverStatus->enState = EN_DISPLAY_STATE_BOOTCODE;
			break;
		default:
			VIS_LOG_ERR("It is failed to read device state: 0x%08X\n", val);
			gpstVisDriverStatus->enState = EN_DISPLAY_STATE_ERROR;
			ret = VIS_ERROR_NOT_READY;
			break;
		}
	}

	VIS_LOG_INFO("The device state: 0x%08X\n", val);

	if (gpstVisDriverStatus->enState == EN_DISPLAY_STATE_MAINCODE) {
		if (getDeviceRegister(VIS_REG_USECASE_SYS, &val) &&
		    ((val >> 16) == (VIS_SIG_USECASE_READY >> 16)))
			gpstVisDriverStatus->enState = EN_DISPLAY_STATE_USECASE_READY;
	}

	VIS_LOG_INFO("The display state: %d\n", gpstVisDriverStatus->enState);
	return ret;
}

int sendDeviceCommand(unsigned char u8Type, unsigned char u8SubType, unsigned short u16Value)
{
	unsigned char cmd[4];
	int ret;

	cmd[0] = u16Value & 0xff;
	cmd[1] = (u16Value >> 8) & 0xff;
	cmd[2] = u8SubType;
	cmd[3] = u8Type;

	VIS_LOG_PE("Start");

	if (gpstVisDriverStatus->enState != EN_DISPLAY_STATE_MAINCODE &&
	    gpstVisDriverStatus->enState != EN_DISPLAY_STATE_USECASE_READY) {
		VIS_LOG_WARN("The Device is not ready, state: %d\n",
			     gpstVisDriverStatus->enState);
		return VIS_ERROR_NOT_READY;
	}

	mutex_lock(&spidev->WriteReadAPILock);
	ret = isAPICommandRegReady();
	if (ret != 0) {
		VIS_LOG_ERR("command register not ready before write API Queue\n");
		mutex_unlock(&spidev->WriteReadAPILock);
		return ret;
	}

	VIS_LOG_INFO("CMD: type = %u, sub type = %u, value = %u, MailboxAPI=%08X\n",
		     u8Type, u8SubType, u16Value,
		     ((u32)u8Type << 24) | ((u32)u8SubType << 16) | (u32)u16Value);

	setDeviceRegisterWithLength(VIS_REG_API_CMD, cmd, 4);

	ret = isAPIQueueEmpty();
	if (ret != 0)
		VIS_LOG_ERR("The device is busy to clean API Queue.\n");

	mutex_unlock(&spidev->WriteReadAPILock);
	VIS_LOG_PE("End");
	return ret;
}

int sendDeviceBurstCommand(int s32DataLength, const unsigned char *pu8Data)
{
	int ret;

	if (s32DataLength <= 0 || s32DataLength > VIS_BURST_CMD_MAX_SIZE || !pu8Data) {
		VIS_LOG_WARN("It is failed to make IC ready\n");
		return VIS_ERROR_PARAMETER;
	}

	VIS_LOG_PE("Start\n");
	VIS_LOG_INFO("BURST_CMD_SIZE_PART1:%d BURST_CMD_SIZE_PART2:%d\n",
		     VIS_BURST_CMD_SIZE_PART1, VIS_BURST_CMD_SIZE_PART2);

	ret = setDeviceRegisterWithLength(VIS_REG_BURST_CMD_PART1,
					  pu8Data, VIS_BURST_CMD_SIZE_PART1);
	VIS_LOG_INFO("ret:%d\n", ret);

	ret = setDeviceRegisterWithLength(VIS_REG_BURST_CMD_PART2,
					  pu8Data + VIS_BURST_CMD_SIZE_PART1,
					  VIS_BURST_CMD_SIZE_PART2);
	VIS_LOG_INFO("ret:%d\n", ret);

	VIS_LOG_PE("End");
	return ret;
}

int readAmountData(unsigned int u32Addr, unsigned int u32Length, unsigned char *pu8ReadData)
{
	unsigned char cmd[8] = { 0 };
	unsigned char *tx_buf, *rx_buf;
	unsigned int buf_len = (((u32Length + 5) / 4) + 1) * 4;

	tx_buf = kzalloc(buf_len, GFP_KERNEL | GFP_DMA);
	if (!tx_buf) {
		VIS_LOG_ERR("It is failed to allocate memroy\n");
		return VIS_ERROR_MEMORY;
	}

	rx_buf = kzalloc(buf_len, GFP_KERNEL | GFP_DMA);
	if (!rx_buf) {
		kfree(tx_buf);
		VIS_LOG_ERR("It is failed to allocate memroy\n");
		return VIS_ERROR_MEMORY;
	}

	memset(pu8ReadData, 0, u32Length);
	VIS_LOG_PE("Start reg(0x%08X)\n", u32Addr);

	mutex_lock(&spidev->RegisterAccessLock);
	if (!checkDeviceReady(VIS_SPI_READ)) {
		VIS_LOG_WARN("IC is not ready\n");
		mutex_unlock(&spidev->RegisterAccessLock);
		kfree(tx_buf);
		kfree(rx_buf);
		return VIS_ERROR_FAIL;
	}

	cmd[0] = VIS_SPI_CMD_REG_READ_REQ;
	cmd[1] = (u32Addr >> 24) & 0xff;
	cmd[2] = (u32Addr >> 16) & 0xff;
	cmd[3] = (u32Addr >> 8) & 0xff;
	cmd[4] = u32Addr & 0xff;
	cmd[5] = (u32Length >> 2) & 0xff;
	spiDataTranfer(cmd, 8, NULL, 0);

	if (!checkDeviceReady(VIS_SPI_READ)) {
		VIS_LOG_WARN("IC is not ready\n");
		mutex_unlock(&spidev->RegisterAccessLock);
		kfree(tx_buf);
		kfree(rx_buf);
		return VIS_ERROR_FAIL;
	}

	tx_buf[0] = VIS_SPI_CMD_REG_READ_DATA;
	spiDataTranfer(tx_buf, buf_len, rx_buf, buf_len);
	mutex_unlock(&spidev->RegisterAccessLock);

	memcpy(pu8ReadData, rx_buf + 1, u32Length);
	kfree(tx_buf);
	kfree(rx_buf);
	return VIS_SUCCESS;
}

int reinitSpiWriteBufferMemory(int s32Type, int s32Length)
{
	switch (s32Type) {
	case 0:
		gs32MemoryLength = s32Length;
		VIS_LOG_INFO("gs32MemoryLength = %d\n", gs32MemoryLength);
		kfree(gpu8SpiWriteBuffer);
		gpu8SpiWriteBuffer = kzalloc(SPI_BUF_ALLOC_LEN(gs32MemoryLength),
					     GFP_KERNEL | GFP_DMA);
		if (!gpu8SpiWriteBuffer) {
			VIS_LOG_ERR("kzalloc (%d) fail\n", gs32MemoryLength);
			return VIS_ERROR_FAIL;
		}
		break;
	case 1:
		gs32MemoryLengthRecursive = s32Length;
		VIS_LOG_INFO("gs32MemoryLengthRecursive = %d\n", gs32MemoryLengthRecursive);
		break;
	default:
		VIS_LOG_INFO("unknown type = %d\n", s32Type);
		break;
	}

	return VIS_SUCCESS;
}

long sendUsecaseInfo(void)
{
	u32 usecase_info[17] = {
		0x0f000005,
		0x04ec0af0, /* (1260 x 2800) */
		0x04ec0af0, /* (1260 x 2800) */
		0x00000400,
		0x01018241,
		0x00000000,
		0x00000000,
		0x02000080,
	};
	int ret;

	ret = sendDeviceBurstCommand(sizeof(usecase_info), (unsigned char *)usecase_info);
	if (ret != 0)
		VIS_LOG_ERR("It is failed to send burst command.\n");

	return (long)ret;
}
