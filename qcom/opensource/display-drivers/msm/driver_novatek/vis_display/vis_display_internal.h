/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef _VIS_DISPLAY_INTERNAL_H_
#define _VIS_DISPLAY_INTERNAL_H_

#include <linux/types.h>
#include <linux/atomic.h>
#include <linux/mutex.h>
#include <linux/spinlock.h>
#include <linux/list.h>
#include <linux/spi/spi.h>
#include <linux/clk.h>
#include <linux/regulator/consumer.h>
#include <linux/pinctrl/consumer.h>
#include <linux/fs.h>
#include <linux/irqreturn.h>
#include <linux/ioctl.h>

#include "../vis_display.h"

#define VIS_DRIVER_VERSION		0x25021405U

#define VIS_SUCCESS			0x00000000L
#define VIS_ERROR_COPY_FROM_USER	((long)(s32)0xdeadffff)
#define VIS_ERROR_FAIL			((long)(s32)0xdeadfffe)
#define VIS_ERROR_NOT_READY		((long)(s32)0xdeadfffd)
#define VIS_ERROR_PARAMETER		((long)(s32)0xdeadfffc)
#define VIS_ERROR_TRANSFER		((long)(s32)0xdeadfffb)
#define VIS_ERROR_MEMORY		((long)(s32)0xdeadfffa)
#define VIS_ERROR_FILE			((long)(s32)0xdeadfff9)
#define VIS_ERROR_BOOT_TIMEOUT		((long)(s32)0xdeadfff8)
#define VIS_ERROR_TIMEOUT		((long)(s32)0xdeadfff7)

extern int debug_level;

#define VIS_LOG_PE(fmt, ...) \
	do { \
		if (debug_level <= 1) \
			printk(KERN_INFO "[VIS_PE]%s(%d)" fmt, __func__, __LINE__, ##__VA_ARGS__); \
	} while (0)

#define VIS_LOG_DETAIL(fmt, ...) \
	do { \
		if (debug_level <= 2) \
			printk(KERN_INFO "[VIS_DETAIL]%s(%d)" fmt, __func__, __LINE__, ##__VA_ARGS__); \
	} while (0)

#define VIS_LOG_INFO(fmt, ...) \
	do { \
		if (debug_level <= 3) \
			printk(KERN_INFO "[VIS_INFO]%s(%d)" fmt, __func__, __LINE__, ##__VA_ARGS__); \
	} while (0)

#define VIS_LOG_WARN(fmt, ...) \
	do { \
		if (debug_level <= 4) \
			printk(KERN_ERR "[VIS_WARN]%s(%d)" fmt, __func__, __LINE__, ##__VA_ARGS__); \
	} while (0)

#define VIS_LOG_ERR(fmt, ...) \
	do { \
		if (debug_level <= 5) \
			printk(KERN_ERR "[VIS_ERR]%s(%d)" fmt, __func__, __LINE__, ##__VA_ARGS__); \
	} while (0)

#define VIS_ATRACE_BEGIN(name)		do { } while (0)
#define VIS_ATRACE_END(name)		do { } while (0)

enum EN_DISPLAY_STATE {
	EN_DISPLAY_STATE_INACTIVE	= 0,
	EN_DISPLAY_STATE_STANDBY	= 1,
	EN_DISPLAY_STATE_ROMCODE	= 2,
	EN_DISPLAY_STATE_BOOTCODE	= 3,
	EN_DISPLAY_STATE_MAINCODE	= 4,
	EN_DISPLAY_STATE_USECASE_READY	= 5,
	EN_DISPLAY_STATE_FORCE_AB	= 6,
	EN_DISPLAY_STATE_ERROR		= 7,
};

enum EN_USECASE_ID {
	EN_USECASE_ID_ANALOG_BYPASS	= 0,
	EN_USECASE_ID_DB2		= 1,
	EN_USECASE_ID_DB3		= 2,
	EN_USECASE_ID_D2		= 5,
	EN_USECASE_ID_UNKNOWN		= 10,
};

enum EN_POWER_CMD {
	EN_POWER_CMD_POWER_ON		= 0,
	EN_POWER_CMD_POWER_OFF		= 1,
	EN_POWER_CMD_BOOTUP		= 2,
	EN_POWER_CMD_SHUTDOWN		= 3,
	EN_POWER_CMD_RESET		= 4,
	EN_POWER_CMD_RECOVERY		= 5,
};

enum EN_PANEL_FPS_IDX {
	EN_PANEL_FPS_60			= 2,
	EN_PANEL_FPS_90			= 3,
	EN_PANEL_FPS_120		= 4,
	EN_PANEL_FPS_144		= 5,
};

enum EN_VIS_GPIO_PIN {
	EN_PIN_ALWAYSON08		= 0,
	EN_PIN_VSEL			= 1,
	EN_PIN_ALWAYSON18		= 2,
	EN_PIN_ALWAYSON12		= 3,
	EN_PIN_RESETN			= 4,
	EN_PIN_RESETN_OLD		= 5,
	EN_PIN_RESERVED6		= 6,
	EN_PIN_FRC_CLK			= 7,
	EN_PIN_XTAL_EN			= 8,
	EN_PIN_NOP			= 9,
};

enum vis_spi_rw_type {
	VIS_SPI_WRITE			= 0,
	VIS_SPI_READ			= 1,
};

enum vis_code_type {
	EN_CODE_TYPE_BOOTCODE		= 0,
	EN_CODE_TYPE_MAINCODE		= 1,
};

enum vis_firmware_table_type {
	FW_TABLE_NN			= 0,
	FW_TABLE_3DLUT			= 2,
	FW_TABLE_ASIC_PANEL		= 3,
	FW_TABLE_ASIC_PCC		= 4,
	FW_TABLE_PANEL_DATA		= 5,
};

enum EN_HANDSHAKING_CMD {
	EN_HANDSHAKE_FPS_START		= 0,
	EN_HANDSHAKE_FPS_STOP		= 1,
	EN_HANDSHAKE_SCENE_1		= 2,
	EN_HANDSHAKE_SCENE_2		= 3,
	EN_HANDSHAKE_NOOP_4		= 4,
	EN_HANDSHAKE_NOOP_5		= 5,
};

#define VIS_IOC_MAGIC			'n'

#define NVT_IOC_WR_USECASE		_IOW(VIS_IOC_MAGIC, 0x01, u32)
#define NVT_IOC_WR_TRIGGER		_IOW(VIS_IOC_MAGIC, 0x02, u32)
#define NVT_IOC_WR_API_CMD		_IOW(VIS_IOC_MAGIC, 0x03, u32)
#define NVT_IOC_WR_POWER		_IOW(VIS_IOC_MAGIC, 0x05, u32)
#define NVT_IOC_WR_RESET		_IOW(VIS_IOC_MAGIC, 0x07, u32)
#define NVT_IOC_WR_FRC_STATUS		_IOW(VIS_IOC_MAGIC, 0x08, u32)
#define NVT_IOC_RD_ABNORMAL_STATUS	_IOW(VIS_IOC_MAGIC, 0x0d, u32)
#define NVT_IOC_RD_READY_STATUS		_IOW(VIS_IOC_MAGIC, 0x0f, u32)
#define NVT_IOC_WR_DSI_CLOCK_SWITCH	_IOW(VIS_IOC_MAGIC, 0x11, u32)
#define NVT_IOC_WR_ESD			_IOW(VIS_IOC_MAGIC, 0x12, u32)
#define NVT_IOC_WR_TIMESTAMP		_IOW(VIS_IOC_MAGIC, 0x13, u32)
#define NVT_IOC_RD_REGISTER		_IOW(VIS_IOC_MAGIC, 0x14, u32)
#define NVT_IOC_WR_USE_CASE_READY	_IOW(VIS_IOC_MAGIC, 0x1e, u32)
#define NVT_IOC_WR_DEBUG		_IOW(VIS_IOC_MAGIC, 0x64, u32)
#define NVT_IOC_WR_STEP_TEST		_IOW(VIS_IOC_MAGIC, 0x65, u32)
#define NVT_IOC_WR_SPI			_IOW(VIS_IOC_MAGIC, 0x66, u32)
#define NVT_IOC_WR_BOOT			_IOW(VIS_IOC_MAGIC, 0x67, u32)
#define NVT_IOC_WR_BASETEST		_IOW(VIS_IOC_MAGIC, 0x68, u32)
#define NVT_IOC_WR_S_TIME		_IOW(VIS_IOC_MAGIC, 0x6b, u32)
#define NVT_IOC_WR_SENSOR		_IOW(VIS_IOC_MAGIC, 0x70, u32)
#define NVT_IOC_WR_WATCHDOG		_IOW(VIS_IOC_MAGIC, 0x71, u32)
#define NVT_IOC_WR_FACTORY		_IOW(VIS_IOC_MAGIC, 0x72, u32)
#define NVT_IOC_RD_ASIC			_IOW(VIS_IOC_MAGIC, 0x73, u32)
#define NVT_IOC_WR_DSI			_IOW(VIS_IOC_MAGIC, 0x75, u32)
#define NVT_IOC_WR_SEND_PQ_TABLE	_IOW(VIS_IOC_MAGIC, 0x76, u32)
#define NVT_IOC_WR_SANITY_TEST		_IOW(VIS_IOC_MAGIC, 0x77, u32)
#define NVT_IOC_WR_DEVICE_OPS		_IOW(VIS_IOC_MAGIC, 0x7c, u32)
#define NVT_IOC_WR_HDR10HLG_METADATA	_IOW(VIS_IOC_MAGIC, 0x7e, u32)
#define NVT_IOC_WR_HDR_LIGHT_PLUS	_IOW(VIS_IOC_MAGIC, 0x7f, u32)
#define NVT_IOC_WR_SEND_3DLUT		_IOW(VIS_IOC_MAGIC, 0x80, u32)
#define NVT_IOC_WR_PARTIAL_UPDATE	_IOW(VIS_IOC_MAGIC, 0x83, u32)
#define NVT_IOC_WR_TOUCHINFO		_IOW(VIS_IOC_MAGIC, 0x84, struct vis_touch_info)
#define NVT_IOC_WR_ASIC_DEBUG_MESSAGE	_IOW(VIS_IOC_MAGIC, 0x85, u32)
#define NVT_IOC_WR_GPIO			_IOW(VIS_IOC_MAGIC, 0x86, u32)
#define NVT_IOC_RD_PANEL_FPS		_IOW(VIS_IOC_MAGIC, 0x87, u32)
#define NVT_IOC_RD_PANEL_LCM_ID		_IOW(VIS_IOC_MAGIC, 0x88, u32)
#define NVT_IOC_WR_LIGHTPLUS_ON_PARAM	_IOW(VIS_IOC_MAGIC, 0x89, u32)
#define NVT_IOC_WR_ORIENTATION		_IOW(VIS_IOC_MAGIC, 0xc8, u32)

#define VIS_SPI_CMD_WRITE_STATUS	0x01
#define VIS_SPI_CMD_READ_DEV_STATUS	0x05
#define VIS_SPI_CMD_WRITE_ENABLE	0x06
#define VIS_SPI_CMD_READ_WRITE_STATUS	0x35
#define VIS_SPI_CMD_REG_WRITE		0x42
#define VIS_SPI_CMD_REG_READ_REQ	0x43
#define VIS_SPI_CMD_REG_READ_DATA	0x44
#define VIS_SPI_CMD_REG_WRITE_RECURSIVE	0x62

#define VIS_REG_ROM_PWD_CMD		0x9f0a0000U
#define VIS_REG_ROM_PWD_STS		0x9f0a0004U
#define VIS_REG_ROM_JUMP_ADDR		0x9f0a0008U
#define VIS_REG_DEVICE_STATE		0x9f0a000cU
#define VIS_REG_ROM_CODE_INFO		0x9f0a0020U
#define VIS_REG_BOOT_PWD_CMD		0x9f0a0080U
#define VIS_REG_BOOT_PWD_STS		0x9f0a0084U
#define VIS_REG_BOOT_PWD_ACK		0x9f0a0088U
#define VIS_REG_BOOT_PWD_CFG		0x9f0a0090U
#define VIS_REG_BOOT_HW_CONFIG		0x9f0a009cU
#define VIS_REG_BOOT_CODE_INFO		0x9f0a00a0U
#define VIS_REG_USECASE_SYS		0x9f0a00d0U
#define VIS_REG_CONFIG_READY		0x9f0a00f8U
#define VIS_REG_HEARTBEAT_TX		0x9f0a0110U
#define VIS_REG_HEARTBEAT_RX		0x9f0a0114U
#define VIS_REG_MAIN_CODE_STATUS	0x9f0a011cU
#define VIS_REG_API_CMD			0x9f0a0120U
#define VIS_REG_API_QUEUE_STATUS	0x9f0a0124U
#define VIS_REG_API_READ_DATA		0x9f0a0128U
#define VIS_REG_BURST_CMD_PART1		0x9f0a0140U
#define VIS_REG_HANDSHAKE_SCENE		0x9f0a0170U
#define VIS_REG_HANDSHAKE_FPS		0x9f0a0174U
#define VIS_REG_FACTORY_PWD		0x9f0a017cU
#define VIS_REG_BURST_CMD_PART2		0x9f0a019cU
#define VIS_BURST_CMD_SIZE_PART1	60
#define VIS_BURST_CMD_SIZE_PART2	8
#define VIS_BURST_CMD_MAX_SIZE		(256 * 1024)
#define VIS_REG_PANEL_ESD		0x9f0a01c4U
#define VIS_REG_ASIC_DEBUG_LVL		0x9f0a0200U
#define VIS_REG_FORCE_AB		0x9f0a0208U
#define VIS_REG_DEBUG_EN		0x9f0a020cU
#define VIS_REG_GEX_EXT			0x9f0a0210U
#define VIS_REG_PANEL_DATA		0x9f0a0300U
#define VIS_REG_ABNORMAL_PIN_CTRL	0xd00d0004U
#define VIS_REG_PQ_DATA			0x9f066000U

#define VIS_SIG_MAINCODE_ACTIVE		0x72316666U
#define VIS_SIG_BOOTCODE_ACTIVE		0x72317777U
#define VIS_SIG_ROMCODE_ACTIVE		0x72318888U
#define VIS_SIG_USECASE_READY		0x5a210000U
#define VIS_SIG_BULLET_CHAT_RUN		0x5a220000U
#define VIS_SIG_NN_READY		0x5a310000U
#define VIS_SIG_READY_TO_SEND		0x5a330000U
#define VIS_SIG_FORCE_AB_REQ		0x5a004321U
#define VIS_SIG_FORCE_AB_ACK		0x5a000000U

#define VIS_OPT_RELOAD_BOOTCODE		BIT(0)
#define VIS_OPT_RELOAD_MAINCODE		BIT(1)
#define VIS_OPT_PRELOAD_BOOTCODE	BIT(2)
#define VIS_OPT_PRELOAD_MAINCODE	BIT(3)
#define VIS_OPT_NEW_RESET_N_GPIO	BIT(5)
#define VIS_OPT_ALWAYS_ON_1P2V		BIT(6)
#define VIS_OPT_CHECK_READY_PIN		BIT(7)
#define VIS_OPT_CHECK_RESET_PIN		BIT(8)
#define VIS_OPT_FORCE_SET_POWER		BIT(9)
#define VIS_OPT_CHECK_ROMCODE_READY	BIT(10)
#define VIS_OPT_CHECK_DEVICE_READY	BIT(11)
#define VIS_OPT_CHECK_FPS_MATCH		BIT(12)
#define VIS_OPT_CHECK_USECASE_READY	BIT(13)
#define VIS_OPT_MIPI_LOAD_MAINCODE	BIT(14)
#define VIS_OPT_RESET_IC_ON_FAIL	BIT(15)
#define VIS_OPT_CROSS_CURSOR		BIT(16)
#define VIS_OPT_DEBUG_NUMBER		BIT(17)
#define VIS_OPT_BOOT_BOOTCODE		BIT(18)
#define VIS_OPT_FACTORY_ENV		BIT(19)
#define VIS_OPT_FACTORY_STOP_PWR	BIT(20)
#define VIS_OPT_KEEP_FACTORY_ENV	BIT(21)
#define VIS_OPT_FACTORY_FLAG22		BIT(22)
#define VIS_OPT_CHECKSUM_BOOTCODE	BIT(23)
#define VIS_OPT_CHECKSUM_MAINCODE	BIT(24)
#define VIS_OPT_LOAD_PQ			BIT(25)

#define VIS_FLOW_CHECK_FPS_MATCH	BIT(0)
#define VIS_FLOW_POWER_BOOTUP		BIT(1)
#define VIS_FLOW_BURST_CMD		BIT(2)
#define VIS_FLOW_BOOTING_INFO		BIT(3)
#define VIS_FLOW_SEND_XML		BIT(4)
#define VIS_FLOW_BOOTCODE		BIT(6)
#define VIS_FLOW_MAINCODE		BIT(7)
#define VIS_FLOW_NN_TABLE		BIT(8)
#define VIS_FLOW_BURST_NOTIFY		BIT(9)
#define VIS_FLOW_TE_SETUP		BIT(10)
#define VIS_FLOW_WAIT_READY_TO_SEND	BIT(11)
#define VIS_FLOW_PPS_TABLE		BIT(12)
#define VIS_FLOW_USECASE_READY		BIT(13)
#define VIS_FLOW_POWER_STANDBY		BIT(14)
#define VIS_FLOW_CUR_FPS_CHANGE		BIT(15)
#define VIS_FLOW_PRE_FPS_CHANGE		BIT(16)

#define VIS_NETLINK_FAMILY_NAME		"nvt_family"
#define NVT_NETLINK_MCAST_NAME		"nvt_mc_group"
#define NVT_NETLINK_USER_PORTID		100
#define NVT_NETLINK_MSG_MAX_LEN		128
#define NVT_NETLINK_CMD_NOTIFY		1
#define NVT_NETLINK_ATTR_MSG		1

struct vis_usecase_info {
	union {
		u32 raw[24];
		struct {
			u8  u8UsecaseID;
			u8  u8Rsv01[2]; 
			u8  u8UsecaseDefault3; /* (reset=15) */
			u32 u32Rx0;
			u32 u32Tx0;
			u8  u8RxTxFmt0;
			u8  u8Tx0FpsIdx;       /* (2=60,3=90,4=120,5=144) */
			u16 u16RxTxFmtHi;
			u32 u32PQOption1;
			u32 u32ImageOption;
			u16 u16RxDataRate;
			u16 u16TxDataRate;
			u16 u16PQOption2Lo;
			u8  u8PQOption2Byte2;  /* (reset=80) */
			u8  u8PQOption2Byte3;  /* (b0=cursor, b3=DSC, b4=bulletchat) */
			u32 u32PQOption3;
			u32 u32GEXSize;
			u32 u32MD1;
			u32 u32MD2;
			u32 u32MDMV1;
			u32 u32MDMV2;
			u32 u32MDUIFlag;
			u32 u32Customization;
			u32 u32GEXOption;
			u32 u32SystemTimeMS;
			u32 u32PQID;
			u32 u32NNID;
			u32 u32LUTID;
			u32 u32PPSID;
			u32 u32Reserved58;
			u32 u32LightPlusRate;
		};
	};
};
static_assert(sizeof(struct vis_usecase_info) == 0x60);

struct vis_api_cmd {
	u16 u16Value;
	u8  u8SubType;
	u8  u8MainType;
};
static_assert(sizeof(struct vis_api_cmd) == 4);

struct vis_frc_status {
	u32 enState;
	u8  bMipiBusReady;
	u8  u8Pad[3];
};
static_assert(sizeof(struct vis_frc_status) == 8);

struct vis_read_reg {
	u32 u32Address;
	u32 u32Value;
};
static_assert(sizeof(struct vis_read_reg) == 8);

struct vis_spi_setting {
	u32 u32Type;
	u32 u32Value;
};
static_assert(sizeof(struct vis_spi_setting) == 8);

struct vis_light_plus_param {
	u16 u16Mode;
	u16 u16SDRMaxNits;
	u32 u32Reserved[2];
};
static_assert(sizeof(struct vis_light_plus_param) == 12);

struct vis_touch_info {
	u8  enabled;
	u8  gameType;
	u8  uiShift;
	u8  orientation;
	u16 reserved;
	u8  eventFlag;
	u8  direction;
	u16 positionX;
	u16 positionY;
	u32 pad;
	u64 touchInfoTime;
};
static_assert(sizeof(struct vis_touch_info) == 24);

struct vis_hdr10_hlg_info {
	u8  u8Enable;
	u8  u8Pad;
	u16 u16Type;
	u32 u32Param1;
	u32 u32Param2;
	u16 u16PrimariesRG[4];
	u16 u16PrimariesBW[4];
	u16 u16DisplayLum[2];
	u16 u16MaxCLL;
	u16 u16MaxFALL;
};
static_assert(sizeof(struct vis_hdr10_hlg_info) == 0x24);

struct vis_factory_cmd {
	u32 cmd_id;
	u32 arg1;
	u32 arg2;
	u32 u32SpiTestResult;
	u32 arg4;
	u32 pad[11];
	u32 out_status1;
	u32 out_status2;
};

struct vis_code_chunk {
	u32 u32Addr;
	u32 u32Size;
	u32 u32CSum;
	u32 u32Reserved;
};

struct vis_code_info {
	u32 u32ImageOffset;
	u32 u32Chunk0Offset;
	u32 u32Chunk1Offset;
	struct vis_code_chunk stImage;
	struct vis_code_chunk stChunk0;
	struct vis_code_chunk stChunk1;
	u32 u32TimestampMagic;
	u32 u32Timestamp;
};

struct vis_dsi_status {
	unsigned int u32PanelFps;
	struct mutex stVisDsiCmdSendLock;
	unsigned int u32DataRate;
};

struct vis_spidev_data {
	dev_t			devt;
	spinlock_t		spi_lock;
	struct spi_device	*spi;
	struct list_head	device_entry;
	unsigned int		users;
	u8			*tx_buffer;
	u8			*rx_buffer;
	int			gpio_alwaysOn08;
	int			gpio_vsel;
	int			gpio_alwaysOn18;
	int			gpio_alwaysOn12;
	struct regulator	*regulator_ason_1p8;
	struct regulator	*regulator_ason_1p2;
	int			gpio_resetN;
	int			gpio_resetNold;
	int			gpio_abnormal;
	int			abnormal_irq;
	int			gpio_ready;
	int			gpio_xtal_en;
	struct fasync_struct	*async_queue;
	struct clk		*clk;
	bool			bResetNHigh;
	struct mutex		RegisterAccessLock;
	struct mutex		WriteReadAPILock;
	int			suspended;
	atomic_t		abnormal_irq_enabled;
};

struct vis_driver_status {
	struct mutex stIoctlLock;
	struct mutex stSetUsecaseLock;
	struct mutex st3DlutLock;
	enum EN_DISPLAY_STATE enState;
	struct vis_usecase_info stUsecaseInfo;
	u32 u32Option;
	u32 u32Flow;
	u16 u16XMLUpdateFlag;
	u8  u8TESource;
	u32 u32PrevNNID;
	u32 u32PanelId;
	u32 u32Prev3DLutId;
	u32 u32SpiBufMode;
	u32 u32SpiDebugFlags;
	u32 u32SpiBurstParam;
	u8  bDataRateDiff;
	u8  bDscEnable;
	u16 u16Mode;
	u16 u16SDRMaxNits;
	u16 u16HDRMaxNits;
	u16 u16SDR2HDRThreshold;
	u16 u16HDRThreshold;
	u16 u16LightPlusReserved;
	u16 u16HDRLightPlusSdr2hdrRate;
	u16 u16HDRLightPlusSdr2hdrThresholdRate;
	u16 u16LastHDRMaxNits;
	u16 u16PrevHDRMaxNits;
	u16 u16HDRLightPlusGradientOnParam;
	u8  bHDRLightPlusChange;
	u8  bGradientReset;
	u8  bGradientDone;
	u8  bMipilock;
	u8  bESDCheckEnable;
	u8  bNeedRecovery;
	struct sde_connector *pstSdeConnector;
	u8  bPreloadProcess;
	atomic_t abort_preload;
	struct mutex stClockLock;
	u8  bClockEnabled;
};

extern unsigned int vis_clock_rate;
extern struct vis_spidev_data *spidev;
extern struct vis_spidev_data *gpstSpiDevData;
extern struct vis_dsi_status *gpstVisDsiStatus;
extern struct vis_driver_status *gpstVisDriverStatus;

extern char gstrICSwitchToAB[32];
extern char gstrAPPowerOn[32];
extern char gstrAPPowerOff[32];
extern char gstrFPSswitchto144[32];
extern char gstrFPSswitchto120[32];
extern char gstrFPSswitchto90[32];
extern char gstrFPSswitchto60[32];
extern char gstrFPSswitch_end[32];
extern char gstrSetBacklightOn[32];
extern char gstrLoadBootComplete[32];
extern char gstrLoadMainComplete[32];
extern char gstrReadyToSend[32];
extern char gstrForceToAB[32];
extern char gstrESD_ResetAB[32];
extern char gstrESD_Recover_Usecase[32];

extern const char *product_name_get(void);
extern uint32_t get_hw_country_version(void);

/* SPI layer */
int setSpiDev(struct spi_device *spi);
int releaseSpiDev(void);
struct vis_spidev_data *getSpiDevData(void);
int setSpiClock(unsigned int u32ClockMhz);
unsigned int getSpiClock(void);
void spiDataTranfer(unsigned char *pu8WriteBuffer, int s32WriteBufferLength,
		    unsigned char *pu8ReadBuffer, int s32ReadBufferLength);
unsigned char getDeviceStatus(void);
unsigned char getWriteStatus(void);
bool setDeviceUnlock(void);
bool setDeviceReady(unsigned int enType);
bool setDeviceRegister(unsigned int u32Addr, unsigned int u32Value);
int setDeviceRegisterWithLength(unsigned int u32Addr, const unsigned char *pu8WriteData,
				int s32WriteDataLengthinByte);
int setDeviceRegisterWithLengthRecursive(unsigned int u32Addr, const unsigned char *pu8WriteData,
					 int s32WriteDataLengthinByte);
bool setDeviceRegisterBit(unsigned int u32Addr, unsigned int u32StartBit,
			  unsigned int u32EndBit, unsigned int u32Value);
bool getDeviceRegister(unsigned int u32Addr, unsigned int *pu32Value);
int getDeviceRegisterWithLength(unsigned char *pu8WriteBuffer, int s32WriteBufferLength,
				unsigned char *pu8ReadBuffer, int s32ReadBufferLength);
int pollingRegister(unsigned int u32Addr, unsigned int u32ExpectVal,
		    unsigned int u32Mask, unsigned int u32TimeoutMs);
int isAPIQueueEmpty(void);
int isAPIQueueNotFull(void);
int isAPIQueueNotEmpty(void);
int isAPICommandRegReady(void);
int writeAPICmd_with_noclean(unsigned int u32CmdValue);
int writeAPICmd(unsigned int u32CmdValue);
int readAPICmd(unsigned int u32CmdValue, unsigned int *pu32ReadValue);
long vis_spi_refreshDisplayState(void);
int sendDeviceCommand(unsigned char u8Type, unsigned char u8SubType, unsigned short u16Value);
int sendDeviceBurstCommand(int s32DataLength, const unsigned char *pu8Data);
int readAmountData(unsigned int u32Addr, unsigned int u32Length, unsigned char *pu8ReadData);
int reinitSpiWriteBufferMemory(int s32Type, int s32Length);
long sendUsecaseInfo(void);

/* Boot layer */
void vis_boot_update_lcmid(void);
void vis_boot_setPanelId(unsigned int u32PanelId);
int sendPQ(struct vis_usecase_info *pstUsecaseInfo);
void loadCodeInfo(struct vis_code_info *pstCodeInfo, const unsigned char *pu8Header);
void printCodeInfo(const struct vis_code_info *pstCodeInfo);
long loadBootCode(int enCodeType, bool bReloadCode);
long setTimestamp(unsigned int u32Timestamp);
long vis_boot_timestampInfo(unsigned long arg);
long vis_boot_bootcodeChecksumRun(bool bChecksum, bool bRun);
long vis_boot_bootcode(bool bChecksum, bool bRun, struct vis_usecase_info *pstUsecaseInfo);
long vis_boot_maincodeChecksumRunAtBootcode(bool bChecksum, bool bRun);
long vis_boot_maincodeChecksumRunAtRomcode(bool bChecksum, bool bRun);
long vis_boot_maincode(bool bChecksum, bool bRun, struct vis_usecase_info *pstUsecaseInfo);
long vis_boot_bootingInfo(void);
long vis_boot_preloadCode(void);
int vis_boot_preloadCodeThread(void *data);

/* GPIO & Power */
int vis_gpio_set_pin(enum EN_VIS_GPIO_PIN enPinType, int enLevel);
long vis_gpio_shutdown(void);
long vis_gpio_reset(void);
long vis_gpio_power_off(void);
long vis_gpio_bootup(void);
long vis_gpio_power_on(void);
long vis_gpio_set_frc_reset_by_user(void);
int vis_gpio_get_ready_status(void);
long vis_gpio_get_ready_status_from_user(unsigned long arg);
int vis_gpio_get_abnormal_status(void);
void vis_gpio_enable_abnormal_irq(void);
void vis_gpio_disable_abnormal_irq(void);
int vis_gpio_init(struct spi_device *spi);

long vis_power_powerOff(void);
long vis_power_sendCommand(enum EN_POWER_CMD enCmd);

/* Notify layer */
int vis_notify_send_msg(const char *pbuf, u16 len);
int vis_notify_init(void);
void vis_notify_exit(void);

/* DSI layer */
long vis_dsi_initVisDsiStatus(void);
bool vis_dsi_isPanelFpsMatch(int s32SettingFps);
long vis_dsi_switchDsiClock(unsigned long arg);
bool vis_dsi_isMipiBusReady(void);
long vis_dsi_sendDsiCmd(unsigned long arg);
int vis_dsi_getDateRate(unsigned int *pu32DataRateKHz);
void vis_dsi_fps_update(int s32Fps);

/* PQ layer */
void vis_pq_init(void);
u32 getPQBufferAddr(u8 u8Type);
long vis_pq_setWhiteBalance(void);
long vis_pq_sendSRInfo(void);
long vis_pq_setSRXmlData(unsigned long arg);
long vis_pq_sendMEMCInfo(void);
long vis_pq_setMEMCXmlData(unsigned long arg);
long vis_pq_sendWBInfo(void);
long vis_pq_setWBXmlData(unsigned long arg);
long sendHDR10HLGInfo(const struct vis_hdr10_hlg_info *pstInfo);
long setHDR10HLGInfo(unsigned long arg);
long vis_pq_sendTable(int i32Type, struct vis_usecase_info *pstUsecase);
long vis_pq_sendDisplayNNTable(struct vis_usecase_info *pstUsecase);
long vis_pq_sendXMLData(struct vis_usecase_info *pstUsecase);
long vis_pq_sendPPSTable(struct vis_usecase_info *pstUsecase);
long vis_pq_send3DLUT9Info(u32 u32LutId);

/* Ops layer */
void vis_ops_EnableMipilock(void);
void vis_ops_DisableMipilock(void);
void vis_ops_cancel_heartbeat_work(void);
void vis_ops_resetUsecaseCmd(struct vis_usecase_info *pstUsecaseInfo);
void vis_ops_resetIC(void);
void vis_display_reset_LightPlus_param(void);
long vis_ops_setSceneMode(struct vis_usecase_info *pstUsecaseInfo);
int vis_ops_forceAB(void);
long vis_ops_setSceneTrigger(struct vis_usecase_info *pstUsecaseInfo);
int vis_ops_set_light_plus(unsigned long arg);
int vis_dsi_send_touch_info(struct vis_touch_info *info);

/* Factory & Test layer */
int vis_factory_mode_spi(struct vis_factory_cmd *pstFactory);
bool vis_factory_set_pwd(void);
long vis_factory_set_factory_mode(unsigned long arg);

int vis_test_setDebugLevel(unsigned long u32DebugLevel);
bool checkFileExist(const char *fileName);
bool isFirmwareExist(u32 u32FwType);
long vis_test_boot_test(unsigned long arg);
long vis_test_base_test(unsigned long arg);
long vis_test_sequential_time_test(unsigned long arg);
long vis_test_sensor_test(unsigned long arg);
long vis_test_step_test(unsigned long arg);
long vis_test_pqTable_test(unsigned long arg);
long vis_test_sanity_test(unsigned long arg);
long vis_test_device_ops_test(unsigned long arg);
long vis_test_watchdog_test(unsigned long arg);
long vis_test_setGPIO(unsigned long arg);
long vis_test_setPower(unsigned long arg);
long vis_test_setMTTestMode(unsigned long arg);
long vis_test_partial_update(unsigned long arg);

#endif /* _VIS_DISPLAY_INTERNAL_H_ */
