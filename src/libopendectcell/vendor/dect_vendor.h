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
#define DECT_VENDOR_DUE_TIME		0x04u
#define DECT_VENDOR_DUE_COUNTERS	0x08u
#define DECT_VENDOR_DUE_MAILBOX		0x10u
#define DECT_VENDOR_DUE_HINT		0x20u	/* something new, or nothing */
#define DECT_VENDOR_DUE_SYMBOLS		0x40u
#define DECT_VENDOR_DUE_DIALLING	0x80u	/* the prefixes and codes of the country */

#define DECT_VENDOR_ACKS	4u
#define DECT_VENDOR_NAME_MAX	64u

/* One handset's state. All zero: nothing said yet. */
struct dect_vendor_hs {
	/* set by the owner */
	uint8_t  due;			/* DECT_VENDOR_DUE_* */
	char     name[DECT_VENDOR_NAME_MAX];	/* UTF-8 */
	unsigned contacts;		/* numbers in its Contact List */
	unsigned missed, messages;	/* missed calls not seen yet, voice messages waiting */
	uint8_t  mailbox;		/* an account says how many messages wait */
	struct dect_calls *calls;	/* the call lists, NULL: none */
	uint8_t  tid;			/* its terminal id in them */
	uint32_t clock;			/* the wall clock, local time, seconds from 1970; 0: not known */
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
	uint8_t  speaker;		/* the call from its phonebook was dialled with the speaker key */
	uint8_t  screen;		/* the list we draw for it: DECT_CALLS_*, or the module's own; 0: none */
	uint8_t  from_inbox;		/* ... entered from the inbox */
	uint8_t  top, rows;		/* its first entry shown, from 1, and how many are */
	uint16_t marked;		/* its marked entry's identifier, in the inbox its row */
};

struct dect_calls;
struct dect_contact;
struct dect_contacts;
struct dect_iwu_service;

/* Stages of a door call (dect_vendor_ops.door) */
#define DECT_VENDOR_DOOR_RINGS		0u	/* the handset alerts */
#define DECT_VENDOR_DOOR_PICTURE	1u	/* it has picture `id` */
#define DECT_VENDOR_DOOR_TALK		2u	/* answered */
#define DECT_VENDOR_DOOR_SPEAKER	3u	/* ... hands-free */
#define DECT_VENDOR_DOOR_OPEN		4u	/* ... to open the door */
#define DECT_VENDOR_DOOR_END		5u	/* the handset hangs up; no stage to show */

struct dect_vendor_ops {
	const char *name;
	uint16_t emc;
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
	/*
	 * The contents of an <<ESCAPE-TO-PROPRIETARY>> for the {LOCATE-ACCEPT}:
	 * the base introduces itself as one of the vendor's (vendor.announce).
	 */
	size_t (*announce)(uint8_t *out, size_t cap);
	/*
	 * The same at the registration, a <<MODEL-IDENTIFIER>> for the
	 * {ACCESS-RIGHTS-ACCEPT}: what the handset remembers of its base.
	 */
	const uint8_t *model;
	size_t   n_model;
	/* struct dect_iwu.vendor_fields and .vendor_field, with vendor.announce */
	const uint8_t *fields;
	size_t   n_fields;
	size_t (*field)(const struct dect_contact *e, uint8_t field,
			uint8_t *props, uint8_t *out, size_t cap);
	/* The checksum of these contacts as the handset reports its copy's (book_sum). */
	void (*book_sum)(const struct dect_contacts *c, uint8_t sum[4]);
	/* struct dect_iwu.vendor_service, ctx is the struct dect_vendor_hs, with vendor.announce */
	int (*service)(void *ctx, const struct dect_contacts *c,
		       const uint8_t *esc, size_t n,
		       struct dect_iwu_service *act);
	/* struct dect_iwu.vendor_key, likewise */
	int (*service_key)(void *ctx, const struct dect_contacts *c, uint8_t key,
			   struct dect_iwu_service *act);
	/*
	 * A call from the door: the escape of our {CC-SETUP}, and what the
	 * handset is shown at each stage, as {CC-INFO}s in act; opener: a key
	 * opens the door.
	 */
	size_t (*door_escape)(uint8_t *out, size_t cap);
	void (*door)(unsigned stage, const char *name, uint16_t id, int opener,
		     struct dect_iwu_service *act);
	unsigned (*door_key)(uint8_t key);	/* what it asks for: a stage, or 0 */
	/* A proprietary list access command: struct dect_iwu.vendor_command, ctx is the struct dect_vendor_hs. */
	size_t (*list_command)(void *ctx, uint8_t cmd, const uint8_t *in,
			       size_t n, uint8_t *out, size_t cap);
};

/* The module with this number, NULL: none, or not in this build. */
const struct dect_vendor_ops *dect_vendor_ops_get(unsigned module);

/* The handset (re)located: it hears `due` anew. */
void dect_vendor_restart(struct dect_vendor_hs *v, uint8_t due);

/* Something to say, or an answer to wait for. */
int dect_vendor_busy(const struct dect_vendor_hs *v);

extern const struct dect_vendor_ops dect_vendor_avm;

#endif /* OPENDECTCELL_DECT_VENDOR_H */
