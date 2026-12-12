/* SPDX-License-Identifier: GPL-2.0-only */
/*
 * Copyright (C) 2020 Novatek
 */

#ifndef __VIS_DISPLAY_H
#define __VIS_DISPLAY_H

#include <linux/types.h>
#include <linux/irqreturn.h>

struct dsi_display;
struct dsi_panel_cmd_set;
struct sde_connector;

enum EN_DSI_CMD {
	EN_DSI_CMD_POWER_ON = 0,
	EN_DSI_CMD_POWER_OFF = 1,
	EN_DSI_CMD_RESET = 2,
	EN_DSI_CMD_IS_DUAL = 3,
	EN_DSI_CMD_IS_MIPI_READY = 4,
	EN_DSI_CMD_IS_ANALOG_BYPASS = 5,
	EN_DSI_CMD_LOCK_USECASE = 6,
	EN_DSI_CMD_UNLOCK_USECASE = 7,
	EN_DSI_CMD_IS_USECASE_SETTING = 8,
	EN_DSI_CMD_PANEL_ID = 9,
	EN_DSI_CMD_DATARATE = 10,
	EN_DSI_CMD_SET_BACKLIGHT_ON = 11,
	EN_DSI_CMD_SET_BACKLIGHT_OFF = 12,
	EN_DSI_CMD_MAX,
};

int vis_display_host_init(void);
void vis_display_host_exit(void);

bool is_mi_dev_support_nova(void);
u32 vis_display_get_CurrentUsecaseID(void);
bool vis_is_analog_bypass(void);
bool vis_display_can_send_mipi_cmd(void);

int vis_dsi_cmd_send(enum EN_DSI_CMD enCmdType, unsigned int u32Length,
		     unsigned char *pu8Buffer);
int vis_dsi_cmd_recv(enum EN_DSI_CMD enCmdType, unsigned int u32Length,
		     unsigned char *pu8Buffer);
int vis_fps_notify(unsigned int u32Fps);
unsigned int vis_dis_get_fps(void);
int vis_dsi_rate_notify(unsigned int u32DataRate);
int vis_dsi_fps_switching_cmd(int s32Fps, bool bTrigger);

void vis_display_ops_send_mipi_cmd_notify(
	int (*cb)(struct dsi_display *display, struct dsi_panel_cmd_set *cmd_sets));
void vis_display_ops_update_sde_connector(struct sde_connector *conn);
void vis_display_ops_mipilock_notify(void (*cb)(int lock));
void vis_display_ops_set_idlemgr_notify(void (*cb)(int enable));
void vis_display_ops_set_pq_trigger_notify(void (*cb)(int enable));
void vis_ops_callback_notify(void *cb);

long vis_mi_esd_resetAB(void);
long vis_mi_esd_recover_usecase(void);
void vis_mi_esd_recover_handle_notify(irqreturn_t (*cb)(int irq, void *data));
void nvt_get_lcm_id_notify(unsigned int (*cb)(void));
int vis_ops_wait_handshaking_command(int cmd);
int dsi_panel_send_asic_hdr_light_plus_cmd(void);

#endif /* __VIS_DISPLAY_H */
