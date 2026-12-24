// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * AVM FRITZ!Fon handsets: a {CC-FACILITY} on the dummy transaction (TV 6)
 * with one <<ESCAPE-TO-PROPRIETARY>>, EMC 0x0B74, and in it sub-elements of
 * tag, length, value ([CR 7490/A-0022], [CR 7490/A-0024]).
 *
 *   0x88  handset: its start screen; repeated every 3 s until acknowledged
 *   0x83  either side: acknowledgement, the sequence number
 *   0x82  base: sequence number, 03H, the handset's name
 *   0x84  base: sequence number, local time in seconds from 1970, LE32
 *   0x94  base: sequence number, a complete <<EVENTS-NOTIFICATION>>
 *   0x03  either side, in MM messages: hardware and firmware, LE16 each
 *   0x0A  handset, in MM messages: checksum of its phonebook copy
 *
 * One message of ours is under way at a time: the next one waits for the
 * acknowledgement. Without one it is repeated after 20 s, 4 times in all.
 */
#include "dect_vendor.h"

#include <string.h>

#include "../dect_contacts.h"
#include "../dect_nwk.h"
#include "../dect_time.h"

#define AVM_TAG_VERSION		0x03u
#define AVM_TAG_BOOK_SUM	0x0Au
#define AVM_TAG_TEXT		0x82u
#define AVM_TAG_ACK		0x83u
#define AVM_TAG_TIME		0x84u
#define AVM_TAG_START_SCREEN	0x88u
#define AVM_TAG_EVENT		0x94u
#define AVM_TEXT_HS_NAME	0x03u
#define AVM_NAME_MAX		19u
#define AVM_FW_LIST_ACCESS	0x0432u	/* older ones have no list access */
#define AVM_LIST_CONTACTS	5u
#define AVM_RETRY_MS		20000u
#define AVM_TRIES		4u

static const uint8_t avm_head[] = { 0x81, 0x0B, 0x74 };

/* {CC-FACILITY} with the one sub-element: tag, sequence number, n octets. */
static size_t build(uint8_t *out, size_t cap, uint8_t tag, uint8_t seq,
		    const uint8_t *data, size_t n)
{
	uint8_t ie[64];
	size_t off;

	if (n > sizeof(ie) - 6u)
		return 0;
	memcpy(ie, avm_head, sizeof(avm_head));
	ie[3] = tag;
	ie[4] = (uint8_t)(1u + n);
	ie[5] = seq;
	if (n)
		memcpy(ie + 6, data, n);
	off = dect_nwk_build_hdr(out, cap, DECT_PD_CC, DECT_TI_ORIGINATOR, 6u,
				 DECT_CC_FACILITY);
	return off ? dect_nwk_put_ie(out, cap, off,
				     DECT_IE_ESCAPE_TO_PROPRIETARY, ie, 6u + n)
		   : 0;
}

/* UTF-8 to ISO 8859-1, at most cap characters; '?' for what it has not. */
static size_t latin1(uint8_t *out, size_t cap, const char *s)
{
	const uint8_t *p = (const uint8_t *)s;
	size_t n = 0;

	while (*p && n < cap) {
		if (*p < 0x80u) {
			out[n++] = *p++;
			continue;
		}
		if ((*p == 0xC2u || *p == 0xC3u) && (p[1] & 0xC0u) == 0x80u)
			out[n++] = (uint8_t)((*p << 6) | (p[1] & 0x3Fu));
		else
			out[n++] = '?';
		do
			p++;
		while ((*p & 0xC0u) == 0x80u);
	}
	return n;
}

static const char *avm_rx(struct dect_vendor_hs *v, const uint8_t *msg,
			  size_t len)
{
	struct dect_nwk_hdr h;
	const uint8_t *ies, *p;
	const char *what = NULL;
	size_t ies_len, n;

	if (dect_nwk_parse(msg, len, &h, &ies, &ies_len) < 0)
		return NULL;
	if (h.pd == DECT_PD_CC ? h.ti_value != 6u ||
				 h.msg_type != DECT_CC_FACILITY
			       : h.pd != DECT_PD_MM)
		return NULL;
	p = dect_nwk_find_ie(ies, ies_len, DECT_IE_ESCAPE_TO_PROPRIETARY, &n);
	if (!p || n < sizeof(avm_head) || memcmp(p, avm_head, sizeof(avm_head)))
		return NULL;
	p += sizeof(avm_head);
	n -= sizeof(avm_head);
	while (n >= 2u && p[1] <= n - 2u) {
		const uint8_t *d = p + 2;
		size_t dl = p[1];

		if (h.pd == DECT_PD_CC && p[0] == AVM_TAG_START_SCREEN &&
		    dl >= 3u) {
			if (v->n_ack < DECT_VENDOR_ACKS)
				v->ack[v->n_ack++] = d[0];
			what = "start screen received";
		} else if (h.pd == DECT_PD_CC && p[0] == AVM_TAG_ACK && dl) {
			if (v->current && d[0] == v->seq) {
				v->expect = v->current == DECT_VENDOR_DUE_CONTACTS;
				v->current = 0;
				v->tries = 0;
				what = "acknowledged";
			} else {
				what = "acknowledged something else";
			}
		} else if (h.pd == DECT_PD_MM && p[0] == AVM_TAG_VERSION &&
			   dl >= 4u) {
			v->book_sum_known = 0;		/* follows, if it has a copy */
			v->hw = (uint16_t)(d[0] | d[1] << 8);
			v->fw = (uint16_t)(d[2] | d[3] << 8);
			what = "what it is";
		} else if (h.pd == DECT_PD_MM && p[0] == AVM_TAG_BOOK_SUM &&
			   dl >= 4u) {
			memcpy(v->book_sum, d, 4);
			v->book_sum_known = 1;
			what = "what it is";
		}
		n -= 2u + dl;
		p += 2u + dl;
	}
	return what;
}

static size_t avm_name(const struct dect_vendor_hs *v, uint8_t *out, size_t cap)
{
	uint8_t d[1u + AVM_NAME_MAX];

	d[0] = AVM_TEXT_HS_NAME;
	return build(out, cap, AVM_TAG_TEXT, v->seq, d,
		     1u + latin1(d + 1, AVM_NAME_MAX, v->name));
}

static size_t avm_time(const struct dect_vendor_hs *v, uint8_t *out, size_t cap)
{
	uint8_t d[4];
	unsigned k;

	for (k = 0; k < sizeof(d); k++)
		d[k] = (uint8_t)(v->clock >> (8u * k));
	return build(out, cap, AVM_TAG_TIME, v->seq, d, sizeof(d));
}

/* The standard's list change notice, in the vendor's envelope. */
static size_t avm_contacts(const struct dect_vendor_hs *v, uint8_t *out,
			   size_t cap)
{
	struct dect_event ev = { DECT_EVENT_LIST_CHANGE, AVM_LIST_CONTACTS,
				 v->contacts };
	uint8_t msg[32];
	size_t n = dect_events_build_facility(msg, sizeof(msg), &ev, 1,
					      DECT_EVENT_NO_LINE, 0);

	return n > 2u ? build(out, cap, AVM_TAG_EVENT, v->seq, msg + 2, n - 2u)
		      : 0;
}

static size_t avm_poll(struct dect_vendor_hs *v, uint64_t now, int acks_only,
		       uint8_t *out, size_t cap, const char **what)
{
	if (v->n_ack) {
		uint8_t seq = v->ack[0];

		v->n_ack--;
		memmove(v->ack, v->ack + 1, v->n_ack);
		*what = "acknowledgement";
		return build(out, cap, AVM_TAG_ACK, seq, NULL, 0);
	}
	if (acks_only)
		return 0;
	if (v->fw && v->fw < AVM_FW_LIST_ACCESS)
		v->due &= (uint8_t)~DECT_VENDOR_DUE_CONTACTS;
	if (!v->clock) {			/* a wrong clock is worse than none */
		v->due &= (uint8_t)~DECT_VENDOR_DUE_TIME;
		if (v->current == DECT_VENDOR_DUE_TIME)
			v->current = v->tries = 0;
	}
	if (v->current) {
		if (now - v->sent_ms < AVM_RETRY_MS)
			return 0;
		if (v->tries >= AVM_TRIES) {	/* it does not want this one */
			v->current = 0;
			v->tries = 0;
		}
	}
	if (!v->current) {
		if (!v->due)
			return 0;
		v->current = v->due & DECT_VENDOR_DUE_NAME ? DECT_VENDOR_DUE_NAME :
			     v->due & DECT_VENDOR_DUE_TIME ? DECT_VENDOR_DUE_TIME :
			     DECT_VENDOR_DUE_CONTACTS;
		v->due &= (uint8_t)~v->current;
		v->seq++;
	}
	v->tries++;
	v->sent_ms = now;
	if (v->current == DECT_VENDOR_DUE_NAME) {
		*what = "its name";
		return avm_name(v, out, cap);
	}
	if (v->current == DECT_VENDOR_DUE_TIME) {
		*what = "the date and time";
		return avm_time(v, out, cap);
	}
	*what = "the contacts changed";
	return avm_contacts(v, out, cap);
}

/*
 * What the vendor's 7490 host puts into its {LOCATE-ACCEPT}
 * ([CR 7490/A-0024 §1.2]). Without it a FRITZ!Fon C6 refuses its phonebook:
 * "Funktion benoetigt aktuelle FRITZ!Box".
 */
static size_t avm_announce(uint8_t *out, size_t cap)
{
	static const uint8_t d[] = { 0x81, 0x0B, 0x74, AVM_TAG_VERSION, 0x04,
				     0xB9, 0x00, 0x37, 0x06 };

	if (cap < sizeof(d))
		return 0;
	memcpy(out, d, sizeof(d));
	return sizeof(d);
}

/*
 * Command 0x80 with the session identifier: a FRITZ!Fon C6 sends it after it
 * has read the names, and without an answer ends the session after 3 s and
 * starts over. Observed: it shows what follows the session identifier in our
 * 0x81 as the phonebook's title, one octet per character up to a zero; without
 * the zero, what its memory holds behind it too.
 */
static size_t avm_list_command(void *ctx, uint8_t cmd, const uint8_t *in,
			       size_t n, uint8_t *out, size_t cap)
{
	static const char title[] = "Telefonbuch";
	size_t len = sizeof(title);

	(void)ctx;
	if (cmd != 0x80u || n != 1u || cap < 2u + len)
		return 0;
	out[0] = 0x81u;
	out[1] = in[0];
	memcpy(out + 2, title, len);
	return 2u + len;
}

/*
 * The Contact List's fields an AVM handset gets ([CR 7490/A-0024 §3.4]): the
 * standard's name, first name, numbers and melody, and two of the vendor's.
 * A FRITZ!Fon C6 reads only those two. Observed: it shows the text of 0x80
 * from the second octet on; what the first one says is not known, we send 0.
 * 0x81 is not known either, we send it empty.
 */
static const uint8_t avm_fields[] = { 0x01, 0x02, 0x03, 0x03, 0x03, 0x04,
				      0x80, 0x81 };

static size_t avm_field(const struct dect_contact *e, uint8_t field,
			uint8_t *out, size_t cap)
{
	size_t f = strlen(e->first), n = strlen(e->name);

	if (field == 0x04u && e->melody && cap) {
		out[0] = e->melody;
		return 1;
	}
	if (field != 0x80u || f + n + 2u > cap)
		return 0;
	*out++ = 0x00;
	memcpy(out, e->first, f);
	if (f && n)
		out[f++] = ' ';
	memcpy(out + f, e->name, n);
	return 1u + f + n;
}

const struct dect_vendor_ops dect_vendor_avm = {
	.name = "avm",
	.emc = 0x0B74u,
	.rx = avm_rx,
	.poll = avm_poll,
	.announce = avm_announce,
	.list_command = avm_list_command,
	.fields = avm_fields,
	.n_fields = sizeof(avm_fields),
	.field = avm_field,
};
