// SPDX-License-Identifier: GPL-2.0-only

#include <linux/errno.h>
#include <linux/module.h>
#include <linux/skbuff.h>
#include <linux/string.h>
#include <net/genetlink.h>
#include <net/net_namespace.h>
#include "vis_display_internal.h"

static unsigned int nvt_event_seqnum;

static const struct genl_multicast_group nvt_event_mcgrps[] = {
	{ .name = NVT_NETLINK_MCAST_NAME, },
};

static struct genl_family nvt_event_genl_family = {
	.hdrsize  = 0,
	.name     = VIS_NETLINK_FAMILY_NAME,
	.version  = 1,
	.maxattr  = 1,
	.mcgrps   = nvt_event_mcgrps,
	.n_mcgrps = ARRAY_SIZE(nvt_event_mcgrps),
	.module   = THIS_MODULE,
};

int vis_notify_send_msg(const char *pbuf, u16 len)
{
	struct sk_buff *skb;
	void *msg_head;
	struct nlattr *nla;
	size_t size;
	int ret;

	VIS_LOG_INFO("send msg to user, pbuf = %s, len = %d\n", pbuf, len);

	if (!pbuf || len >= NVT_NETLINK_MSG_MAX_LEN) {
		VIS_LOG_ERR("pbuf is NULL or len is too large\n");
		return -EINVAL;
	}

	size = nla_total_size(NVT_NETLINK_MSG_MAX_LEN) + GENL_HDRLEN;
	VIS_LOG_DETAIL("size = %d\n", (int)size);

	skb = genlmsg_new(size, GFP_ATOMIC);
	if (!skb) {
		VIS_LOG_ERR("genlmsg_new failed\n");
		return -ENOMEM;
	}

	msg_head = genlmsg_put(skb, 0, nvt_event_seqnum++,
			       &nvt_event_genl_family, 0, NVT_NETLINK_CMD_NOTIFY);
	if (!msg_head) {
		VIS_LOG_ERR("genlmsg_put failed\n");
		nlmsg_free(skb);
		return -ENOMEM;
	}

	nla = nla_reserve(skb, NVT_NETLINK_ATTR_MSG, NVT_NETLINK_MSG_MAX_LEN);
	if (!nla) {
		VIS_LOG_ERR("nla_reserve failed\n");
		nlmsg_free(skb);
		return -EINVAL;
	}

	memset(nla_data(nla), 0, NVT_NETLINK_MSG_MAX_LEN);
	strscpy(nla_data(nla), pbuf, (u16)(len + 1));

	genlmsg_end(skb, msg_head);

	ret = genlmsg_unicast(&init_net, skb, NVT_NETLINK_USER_PORTID);
	if (ret < 0) {
		VIS_LOG_ERR("genlmsg_unicast failed, ret = %d\n", ret);
		return ret;
	}

	VIS_LOG_DETAIL("send msg to user end\n");
	return 0;
}

int vis_notify_init(void)
{
	int ret;

	ret = genl_register_family(&nvt_event_genl_family);
	if (ret)
		VIS_LOG_ERR("genl_register_family faield, ret = %d\n", ret);
	else
		VIS_LOG_INFO("nvt_netlink register success!!!\n");

	return ret;
}

void vis_notify_exit(void)
{
	genl_unregister_family(&nvt_event_genl_family);
	VIS_LOG_INFO("nvt_netlink unregister...\n");
}
