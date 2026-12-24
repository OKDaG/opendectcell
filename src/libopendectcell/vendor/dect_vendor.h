/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * Vendor modules (docs/vendor-specific-support.md §3, step C): what a
 * handset wants beyond the standards when it is a conversation and not a
 * value. One file per vendor; a handset gets one only by its profile
 * (vendor.module), and a build holds only those it was asked for
 * (make VENDOR=avm).
 *
 * A module reads the messages of its own handset and queues messages for it.
 * It has no access to keys, other handsets or the chip, and does no I/O.
 */
#ifndef OPENDECTCELL_DECT_VENDOR_H
#define OPENDECTCELL_DECT_VENDOR_H

#include <stddef.h>
#include <stdint.h>

/* struct dect_hs_profile.vendor_module */
#define DECT_VENDOR_NONE	0u
#define DECT_VENDOR_AVM		1u

/* what the handset is due to hear */
#define DECT_VENDOR_DUE_NAME		0x01u
#define DECT_VENDOR_DUE_CONTACTS	0x02u

#define DECT_VENDOR_ACKS	4u
#define DECT_VENDOR_NAME_MAX	64u

/* One handset's state. All zero: nothing said yet. */
struct dect_vendor_hs {
	/* set by the owner */
	uint8_t  due;			/* DECT_VENDOR_DUE_* */
	char     name[DECT_VENDOR_NAME_MAX];	/* UTF-8 */
	unsigned contacts;		/* numbers in its Contact List */
	/* the module's own */
	uint8_t  seq;			/* of our last message */
	uint8_t  current;		/* the DUE bit waiting for its acknowledgement */
	uint8_t  tries;
	uint8_t  expect;		/* the handset may now open a list session: keep the link */
	uint64_t sent_ms;
	uint8_t  ack[DECT_VENDOR_ACKS];	/* to acknowledge */
	uint8_t  n_ack;
	uint16_t hw, fw;		/* what it says it is, 0: not said */
	uint8_t  book_sum[4];		/* its phonebook copy's checksum */
	uint8_t  book_sum_known;
};

struct dect_vendor_ops {
	const char *name;
	/*
	 * A NWK message from the handset. Returns a word for the log when it
	 * was the module's, else NULL.
	 */
	const char *(*rx)(struct dect_vendor_hs *v, const uint8_t *msg,
			  size_t len);
	/*
	 * The next NWK message for the handset, 0: none now. acks_only: the
	 * link is in a call or its handset has not named itself, so nothing
	 * but answers. *what is a word for the log.
	 */
	size_t (*poll)(struct dect_vendor_hs *v, uint64_t now, int acks_only,
		       uint8_t *out, size_t cap, const char **what);
};

/* The module with this number, NULL: none, or not in this build. */
const struct dect_vendor_ops *dect_vendor_ops_get(unsigned module);

/* The handset (re)located: it hears `due` anew. */
void dect_vendor_restart(struct dect_vendor_hs *v, uint8_t due);

/* Something to say, or an answer to wait for. */
int dect_vendor_busy(const struct dect_vendor_hs *v);

extern const struct dect_vendor_ops dect_vendor_avm;

#endif /* OPENDECTCELL_DECT_VENDOR_H */
