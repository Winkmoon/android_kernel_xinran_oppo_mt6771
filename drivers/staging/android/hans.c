/***********************************************************
** Copyright (C), 2008-2019, OPPO Mobile Comm Corp., Ltd.
** VENDOR_EDIT
** File: hans.c
** Description: Add for hans freeze manager
**
** Version: 1.0
** Date : 2019/09/23
**
** ------------------ Revision History:------------------------
** <author>      <data>      <version >       <desc>
** Kun Zhou    2019/09/23      1.0       OPLUS_ARCH_EXTENDS
** Kun Zhou    2020/05/27      1.1       OPLUS_FEATURE_HANS_FREEZE
****************************************************************/

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/netlink.h>
#include <linux/skbuff.h>
#include <net/netlink.h>
#include <net/sock.h>
#include <linux/hans.h>

#define NETLINK_PORT_HANS        (0x15356)

/* Publish the port and wire format together, including across daemon restarts. */
#define HANS_PEER_PACT00 BIT_ULL(32)
static atomic64_t hans_peer = ATOMIC64_INIT(0);
static struct sock *sock_handle;

static int hans_send(u64 peer, enum message_type type, int caller_pid,
		     int caller_uid, int target_pid, int target_uid,
		     const char *rpc_name, int code)
{
	bool pact00 = peer & HANS_PEER_PACT00;
	u32 port = lower_32_bits(peer);
	struct hans_message *data;
	struct sk_buff *skb;
	struct nlmsghdr *nlh;
	int ret;

	if (!port || !sock_handle || (unsigned int)type >= TYPE_MAX)
		return HANS_ERROR;

	/* Never send CPUCTL events as a spurious PACT00 handshake. */
	if (pact00 && type > PKG && type != LOOP_BACK)
		return HANS_ERROR;

	skb = nlmsg_new(sizeof(*data), GFP_ATOMIC);
	if (!skb)
		return HANS_ERROR;

	nlh = nlmsg_put(skb, 0, 0, 0, sizeof(*data), 0);
	if (!nlh) {
		kfree_skb(skb);
		return HANS_ERROR;
	}

	data = nlmsg_data(nlh);
	data->type = pact00 && type == LOOP_BACK ? HANS_PACT00_LOOP_BACK : type;
	data->port = NETLINK_PORT_HANS;
	if (pact00) {
		data->pact00.caller_pid = caller_pid;
		data->pact00.target_uid = target_uid;
		data->pact00.pkg_cmd = -1;
		data->pact00.code = code;
		strscpy_pad(data->pact00.rpc_name, rpc_name,
			    sizeof(data->pact00.rpc_name));
	} else {
		data->cpuctl.caller_uid = caller_uid;
		data->cpuctl.caller_pid = caller_pid;
		data->cpuctl.target_pid = target_pid;
		data->cpuctl.target_uid = target_uid;
		data->cpuctl.pkg_cmd = -1;
		data->cpuctl.code = code;
		strscpy_pad(data->cpuctl.rpc_name, rpc_name,
			    sizeof(data->cpuctl.rpc_name));
	}
	nlmsg_end(skb, nlh);

	ret = nlmsg_unicast(sock_handle, skb, port);
	if (ret < 0) {
		pr_err_ratelimited("hans: unicast failed: %d\n", ret);
		return HANS_ERROR;
	}

	return HANS_NOERROR;
}

int hans_report(enum message_type type, int caller_pid, int caller_uid,
		int target_pid, int target_uid, const char *rpc_name, int code)
{
	return hans_send(atomic64_read(&hans_peer), type, caller_pid, caller_uid,
			 target_pid, target_uid, rpc_name, code);
}

static void hans_handler(struct sk_buff *skb)
{
	const struct hans_message *data;
	const struct nlmsghdr *nlh;
	int target_uid, pkg_cmd;
	bool pact00;
	u64 peer;

	if (!skb || NETLINK_CREDS(skb)->uid.val != HANS_SYSTEM_UID)
		return;

	nlh = nlmsg_hdr(skb);
	if (!nlmsg_ok(nlh, skb->len) || nlmsg_len(nlh) < sizeof(*data))
		return;

	data = nlmsg_data(nlh);
	if (data->port <= 0 || data->port != NETLINK_CB(skb).portid)
		return;

	if (data->type == HANS_PACT00_LOOP_BACK || data->type == LOOP_BACK) {
		pact00 = data->type == HANS_PACT00_LOOP_BACK;
		peer = data->port | (pact00 ? HANS_PEER_PACT00 : 0);
		atomic64_set(&hans_peer, peer);
		if (hans_send(peer, LOOP_BACK, -1, -1, -1, -1, "loop back",
			      pact00 ? -1 : CPUCTL_VERSION) != HANS_NOERROR) {
			atomic64_cmpxchg(&hans_peer, peer, 0);
			return;
		}
		pr_info("hans: LOOP_BACK type=%d port=%d\n", data->type, data->port);
		return;
	}

	peer = atomic64_read(&hans_peer);
	if (lower_32_bits(peer) != data->port)
		return;

	pact00 = peer & HANS_PEER_PACT00;
	target_uid = pact00 ? data->pact00.target_uid : data->cpuctl.target_uid;
	pkg_cmd = pact00 ? data->pact00.pkg_cmd : data->cpuctl.pkg_cmd;
	switch (data->type) {
	case PKG:
		hans_network_cmd_parse(target_uid, pkg_cmd);
		break;
	case FROZEN_TRANS:
	case CPUCTL_TRANS:
		if (!pact00 || data->type == FROZEN_TRANS)
			hans_check_frozen_transcation(target_uid, data->type);
		break;
	}
}

static int __init hans_core_init(void)
{
	struct netlink_kernel_cfg cfg = {
		.input = hans_handler,
	};

	BUILD_BUG_ON(NLMSG_LENGTH(sizeof(struct hans_message)) != 140);
	BUILD_BUG_ON(offsetof(struct hans_message, pact00.rpc_name) != 24);
	BUILD_BUG_ON(offsetof(struct hans_message, cpuctl.rpc_name) != 32);

	sock_handle = netlink_kernel_create(&init_net, NETLINK_OPPO_HANS, &cfg);
	if (!sock_handle) {
		pr_err("%s: create netlink socket failed!\n", __func__);
		return HANS_ERROR;
	}

	if (hans_netfilter_init() == HANS_ERROR) {
		pr_err("%s: netfilter init failed!\n", __func__);
		netlink_kernel_release(sock_handle);
		sock_handle = NULL;
		return HANS_ERROR;
	}

	printk(KERN_INFO "%s: -\n", __func__);
	return HANS_NOERROR;
}

static void __exit hans_core_exit(void)
{
	if (sock_handle)
		netlink_kernel_release(sock_handle);

	hans_netfilter_deinit();
	printk(KERN_INFO "%s: -\n", __func__);
}

module_init(hans_core_init);
module_exit(hans_core_exit);

MODULE_LICENSE("GPL");
