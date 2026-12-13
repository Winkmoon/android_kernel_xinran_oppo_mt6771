// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * XDP buff/frame lifetime helpers.
 *
 * This is a reduced backport of the 5.10 net/core/xdp.c: the page_pool
 * allocator is not part of this 4.14 tree, so MEM_TYPE_PAGE_POOL is not
 * accepted by the registration path, while the shared-page and order-0
 * page models (all that older drivers use) are fully supported.
 */
#include <linux/types.h>
#include <linux/kernel.h>
#include <linux/skbuff.h>
#include <linux/netdevice.h>
#include <net/xdp.h>

void xdp_warn(const char *msg, const char *func, const int line)
{
	WARN(1, "XDP_WARN: %s(line:%d): %s\n", func, line, msg);
}
EXPORT_SYMBOL_GPL(xdp_warn);

enum xdp_reg_state {
	XDP_REG_UNUSED = 0,
	XDP_REG_REGISTERED,
};

int xdp_rxq_info_reg(struct xdp_rxq_info *xdp_rxq,
		     struct net_device *dev, u32 queue_index)
{
	if (!dev)
		return -EINVAL;

	if (xdp_rxq->reg_state == XDP_REG_REGISTERED) {
		WARN(1, "Driver called xdp_rxq_info_reg for %s twice\n", dev->name);
		return -EINVAL;
	}

	xdp_rxq->dev = dev;
	xdp_rxq->queue_index = queue_index;
	xdp_rxq->reg_state = XDP_REG_REGISTERED;

	return 0;
}
EXPORT_SYMBOL_GPL(xdp_rxq_info_reg);

void xdp_rxq_info_unreg(struct xdp_rxq_info *xdp_rxq)
{
	xdp_rxq->reg_state = XDP_REG_UNUSED;
}
EXPORT_SYMBOL_GPL(xdp_rxq_info_unreg);

void xdp_rxq_info_unused(struct xdp_rxq_info *xdp_rxq)
{
	xdp_rxq->reg_state = XDP_REG_UNUSED;
}
EXPORT_SYMBOL_GPL(xdp_rxq_info_unused);

bool xdp_rxq_info_is_reg(struct xdp_rxq_info *xdp_rxq)
{
	return xdp_rxq->reg_state == XDP_REG_REGISTERED;
}
EXPORT_SYMBOL_GPL(xdp_rxq_info_is_reg);

int xdp_rxq_info_reg_mem_model(struct xdp_rxq_info *xdp_rxq,
			       enum xdp_mem_type type, void *allocator)
{
	if (!xdp_rxq_info_is_reg(xdp_rxq))
		return -EINVAL;

	if (type >= MEM_TYPE_MAX)
		return -EINVAL;

	/* page_pool is not available in this tree */
	if (type == MEM_TYPE_PAGE_POOL || allocator)
		return -EOPNOTSUPP;

	xdp_rxq->mem.type = type;
	xdp_rxq->mem.id = 0;

	return 0;
}
EXPORT_SYMBOL_GPL(xdp_rxq_info_reg_mem_model);

static void __xdp_return(void *data, struct xdp_mem_info *mem, bool napi_direct,
			 unsigned long handle)
{
	struct page *page;

	switch (mem->type) {
	case MEM_TYPE_PAGE_SHARED:
		page_frag_free(data);
		break;
	case MEM_TYPE_PAGE_ORDER0:
		page = virt_to_page(data); /* Assumes order0 page */
		put_page(page);
		break;
	case MEM_TYPE_PAGE_POOL:
		/* Should never be produced without page_pool support. */
		WARN_ON_ONCE(1);
		page = virt_to_page(data);
		put_page(page);
		break;
	case MEM_TYPE_ZERO_COPY:
		/* No zero-copy allocator in this tree. */
		break;
	default:
		WARN_ON_ONCE(1);
		break;
	}
}

void xdp_return_frame(struct xdp_frame *xdpf)
{
	__xdp_return(xdpf->data, &xdpf->mem, false, 0);
}
EXPORT_SYMBOL_GPL(xdp_return_frame);

void xdp_return_frame_rx_napi(struct xdp_frame *xdpf)
{
	__xdp_return(xdpf->data, &xdpf->mem, true, 0);
}
EXPORT_SYMBOL_GPL(xdp_return_frame_rx_napi);

void xdp_return_buff(struct xdp_buff *xdp)
{
	__xdp_return(xdp->data, &xdp->rxq->mem, true, xdp->handle);
}
EXPORT_SYMBOL_GPL(xdp_return_buff);

/* Only needed by page_pool users; nothing to release here. */
void __xdp_release_frame(void *data, struct xdp_mem_info *mem)
{
}
EXPORT_SYMBOL_GPL(__xdp_release_frame);
