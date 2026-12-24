// SPDX-License-Identifier: GPL-2.0-or-later
#include "dect_vendor.h"

const struct dect_vendor_ops *dect_vendor_ops_get(unsigned module)
{
	switch (module) {
#ifdef DECT_WITH_VENDOR_AVM
	case DECT_VENDOR_AVM:
		return &dect_vendor_avm;
#endif
	default:
		return NULL;
	}
}

void dect_vendor_restart(struct dect_vendor_hs *v, uint8_t due)
{
	v->current = 0;
	v->tries = 0;
	v->expect = 0;
	v->due = due;
}

int dect_vendor_busy(const struct dect_vendor_hs *v)
{
	return v->due || v->current || v->n_ack || v->expect;
}
