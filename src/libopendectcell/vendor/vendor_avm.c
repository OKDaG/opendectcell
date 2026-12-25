// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * AVM FRITZ!Fon handsets: a {CC-FACILITY} on the dummy transaction (TV 6)
 * with one <<ESCAPE-TO-PROPRIETARY>>, EMC 0x0B74, and in it sub-elements of
 * tag, length, value ([CR 7490/A-0022], [CR 7490/A-0024]).
 *
 *   0x88  handset: its start screen; repeated every 3 s until acknowledged
 *   0x83  either side: acknowledgement, the sequence number
 *   0x82  base: sequence number, 03H, the handset's name
 *   0x82  base: sequence number, 07H or 0BH: an answering machine, or none
 *   0x81  base: sequence number, 0, pairs of counter and count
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
#include "../dect_iwu.h"
#include "../dect_nwk.h"
#include "../dect_time.h"

#define AVM_TAG_VERSION		0x03u
#define AVM_TAG_BOOK_SUM	0x0Au
#define AVM_TAG_COUNTERS	0x81u
#define AVM_TAG_TEXT		0x82u
#define AVM_TAG_ACK		0x83u
#define AVM_TAG_TIME		0x84u
#define AVM_TAG_SYMBOLS		0x85u
#define AVM_TAG_START_SCREEN	0x88u
#define AVM_TAG_DIALLING	0x8Fu
#define AVM_TAG_EVENT		0x94u
/* in a service call, {CC-SETUP} and {CC-INFO} */
#define AVM_TAG_KEYS		0x1Au	/* base: keys the handset handles itself */
#define AVM_TAG_KEYS_WANTED	0x1Bu	/* base: keys it wants to hear of */
#define AVM_TAG_MODE		0x1Eu	/* base: 2 leaves the menu, 6 a call */
#define AVM_TAG_DISPLAY		0x23u	/* base: 1 for the door call, no more is known */
#define AVM_TAG_ACCEPTED	0x24u	/* base: 0, the call from the door is answered */
#define AVM_TAG_SOUND		0x22u	/* base: loudspeaker, earpiece, microphone on or off */
#define AVM_TAG_SELECTED	0x3Fu	/* handset: entry, check value, key, number */
#define AVM_TAG_SCREEN		0x80u
#define AVM_SCREEN_BOOK_CALL	0x27u	/* the phonebook key */
#define AVM_SCREEN_BOOK		0x45u	/* the handset shows its own copy */
#define AVM_SCREEN_DOOR		0x41u	/* a call from the door */
#define AVM_SCREEN_KEY		0x46u	/* a key in it */
#define AVM_KEY_CALL		0x80u
#define AVM_KEY_SPEAKER		0x8Bu
#define AVM_KEY_HEADSET		0x8Cu
#define AVM_DIGITS_MAX		22u
#define AVM_TEXT_HS_NAME	0x03u
#define AVM_TEXT_MAILBOX	0x07u	/* no text: an answering machine is on */
#define AVM_TEXT_NO_MAILBOX	0x0Bu
#define AVM_TEXT_NEWS		0x09u	/* no text: a counter is not 0 */
#define AVM_TEXT_NO_NEWS	0x0Au
#define AVM_SYMBOL_MAILBOX	0x01u	/* 0x02 alarm clock, 0x04 call diversion: not known here */
#define AVM_COUNT_MESSAGES	1u
#define AVM_COUNT_MISSED	2u
#define AVM_COUNTERS		9u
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

/* All nine counters, as after a location registration ([CR 7490/A-0026 §1]); we have two. */
static size_t avm_counters(const struct dect_vendor_hs *v, uint8_t *out,
			   size_t cap)
{
	uint8_t d[1u + 2u * AVM_COUNTERS] = { 0 };
	unsigned k;

	for (k = 1; k <= AVM_COUNTERS; k++) {
		unsigned n = k == AVM_COUNT_MESSAGES ? v->messages :
			     k == AVM_COUNT_MISSED ? v->missed : 0;

		d[2u * k - 1u] = (uint8_t)k;
		d[2u * k] = (uint8_t)(n > 255u ? 255u : n);
	}
	return build(out, cap, AVM_TAG_COUNTERS, v->seq, d, sizeof(d));
}

static size_t avm_mailbox(const struct dect_vendor_hs *v, uint8_t *out,
			  size_t cap)
{
	uint8_t d = v->mailbox ? AVM_TEXT_MAILBOX : AVM_TEXT_NO_MAILBOX;

	return build(out, cap, AVM_TAG_TEXT, v->seq, &d, 1);
}

/* [CR 7490/A-0026 §1.5] */
static size_t avm_hint(const struct dect_vendor_hs *v, uint8_t *out, size_t cap)
{
	uint8_t d = v->missed || v->messages ? AVM_TEXT_NEWS : AVM_TEXT_NO_NEWS;

	return build(out, cap, AVM_TAG_TEXT, v->seq, &d, 1);
}

static size_t avm_symbols(const struct dect_vendor_hs *v, uint8_t *out,
			  size_t cap)
{
	uint8_t d[2] = { 0x08, v->mailbox ? AVM_SYMBOL_MAILBOX : 0 };

	return build(out, cap, AVM_TAG_SYMBOLS, v->seq, d, sizeof(d));
}

/*
 * Settings, then the prefix of an area code, the area code, the prefix of a
 * country code, the country code, each with a zero ([CR 7490/A-0030 §1.4]).
 * Germany, no area code, as a base has it whose user entered none.
 */
static size_t avm_dialling(const struct dect_vendor_hs *v, uint8_t *out,
			   size_t cap)
{
	static const uint8_t d[] = { 0x08, 0x03, '0', 0, 0, '0', '0', 0,
				     '4', '9', 0 };

	return build(out, cap, AVM_TAG_DIALLING, v->seq, d, sizeof(d));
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
	/* as after a location registration ([CR 7490/A-0024 §1.4]) */
	static const uint8_t order[] = {
		DECT_VENDOR_DUE_NAME, DECT_VENDOR_DUE_TIME,
		DECT_VENDOR_DUE_COUNTERS, DECT_VENDOR_DUE_MAILBOX,
		DECT_VENDOR_DUE_HINT, DECT_VENDOR_DUE_SYMBOLS,
		DECT_VENDOR_DUE_DIALLING,
		DECT_VENDOR_DUE_CONTACTS,
	};
	unsigned k;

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
		for (k = 0; k < sizeof(order) && !(v->due & order[k]); k++)
			;
		if (k == sizeof(order))
			return 0;
		v->current = order[k];
		v->due &= (uint8_t)~v->current;
		v->seq++;
	}
	v->tries++;
	v->sent_ms = now;
	switch (v->current) {
	case DECT_VENDOR_DUE_NAME:
		*what = "its name";
		return avm_name(v, out, cap);
	case DECT_VENDOR_DUE_TIME:
		*what = "the date and time";
		return avm_time(v, out, cap);
	case DECT_VENDOR_DUE_COUNTERS:
		*what = "the missed calls and messages";
		return avm_counters(v, out, cap);
	case DECT_VENDOR_DUE_MAILBOX:
		*what = v->mailbox ? "an answering machine is there" :
				     "no answering machine";
		return avm_mailbox(v, out, cap);
	case DECT_VENDOR_DUE_HINT:
		*what = v->missed || v->messages ? "there is something new" :
						   "nothing new";
		return avm_hint(v, out, cap);
	case DECT_VENDOR_DUE_SYMBOLS:
		*what = "the symbols";
		return avm_symbols(v, out, cap);
	case DECT_VENDOR_DUE_DIALLING:
		*what = "the country's prefixes";
		return avm_dialling(v, out, cap);
	default:
		*what = "the contacts changed";
		return avm_contacts(v, out, cap);
	}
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

/* The whole name as the handset shows it, UTF-8; its length. */
#define AVM_FULL_NAME	(2u * DECT_CONTACT_NAME_MAX)
static size_t full_name(const struct dect_contact *e, char out[AVM_FULL_NAME])
{
	size_t f = strlen(e->first), n = strlen(e->name);

	memcpy(out, e->first, f);
	if (f && n)
		out[f++] = ' ';
	memcpy(out + f, e->name, n + 1u);
	return f + n;
}

/* Its number j as the handset counts them: not those that end in '*' ([CR 7490/A-0025 §3.3]). */
static const char *number(const struct dect_contact *e, unsigned j)
{
	unsigned k;

	for (k = 0; k < e->n_numbers; k++) {
		const char *d = e->numbers[k].digits;

		if (*d && d[strlen(d) - 1u] != '*' && !j--)
			return d;
	}
	return NULL;
}

/* The digits of it in field 0x81: at most 22, no '#' at the end (§4.2). */
static size_t shown_digits(const char *d)
{
	size_t n = strlen(d);

	if (n && d[n - 1u] == '#')
		n--;
	return n > AVM_DIGITS_MAX ? AVM_DIGITS_MAX : n;
}

/*
 * The Contact List's fields an AVM handset gets ([CR 7490/A-0024 §3.4],
 * [CR 7490/A-0025 §4]): the standard's name, first name, numbers and melody,
 * and two of the vendor's, the only ones a FRITZ!Fon C6 reads: 0x80, a
 * blank and the whole name, its properties say whether there is more than
 * one number; 0x81, all numbers, each with a zero after it.
 */
static const uint8_t avm_fields[] = { 0x01, 0x02, 0x03, 0x03, 0x03, 0x04,
				      0x80, 0x81 };

static size_t avm_field(const struct dect_contact *e, uint8_t field,
			uint8_t *props, uint8_t *out, size_t cap)
{
	char name[AVM_FULL_NAME];
	const char *d;
	size_t n = 0, k;
	unsigned j;

	switch (field) {
	case 0x04u:
		if (!e->melody || !cap)
			return 0;
		out[0] = e->melody;
		return 1;
	case 0x80u:
		n = full_name(e, name);
		if (n + 1u > cap)
			return 0;
		if (number(e, 1))
			*props = 0x60u;
		out[0] = ' ';
		memcpy(out + 1, name, n);
		return n + 1u;
	case 0x81u:
		for (j = 0; (d = number(e, j)); j++) {
			k = shown_digits(d);
			if (n + k + 1u > cap)
				break;
			memcpy(out + n, d, k);
			out[n + k] = 0;
			n += k + 1u;
		}
		return n;
	default:
		return 0;
	}
}

static uint32_t crc32_add(uint32_t crc, const void *p, size_t n)
{
	const uint8_t *s = p;
	unsigned k;

	while (n--) {
		crc ^= *s++;
		for (k = 0; k < 8u; k++)
			crc = crc >> 1 ^ (crc & 1u ? 0xEDB88320u : 0u);
	}
	return crc;
}

/* CRC-32 over names and numbers, as tag 0x0A has it ([CR 7490/A-0025 §4.4]). */
static void avm_book_sum(const struct dect_contacts *c, uint8_t sum[4])
{
	uint32_t crc = 0xFFFFFFFFu;
	unsigned i, j;

	for (i = 1; i <= c->n; i++) {
		const struct dect_contact *e = dect_contacts_at(c, i);
		char name[AVM_FULL_NAME];
		uint8_t l1[AVM_FULL_NAME], more;
		const char *d;

		if (!e)
			break;
		(void)full_name(e, name);
		crc = crc32_add(crc, l1, latin1(l1, sizeof(l1), name));
		more = number(e, 1) != NULL;
		crc = crc32_add(crc, &more, 1);
		for (j = 0; (d = number(e, j)); j++)
			crc = crc32_add(crc, d, shown_digits(d));
	}
	for (i = 0; i < 4u; i++)
		sum[i] = (uint8_t)(~crc >> (8u * i));
}

/* The check value of a name in tag 0x3F ([CR 7490/A-0025 §3.2]). */
static uint16_t name_sum(const struct dect_contact *e)
{
	char name[AVM_FULL_NAME];
	uint8_t l1[AVM_FULL_NAME];
	uint16_t crc = 0;
	size_t n, i;
	unsigned k;

	(void)full_name(e, name);
	n = latin1(l1, sizeof(l1), name);
	for (i = 0; i < n; i++) {
		crc ^= (uint16_t)(l1[i] << 8);
		for (k = 0; k < 8u; k++)
			crc = (uint16_t)(crc << 1 ^ (crc & 0x8000u ? 0x0589u : 0u));
	}
	return crc ^ 1u;
}

/* A tag of our own in the escape: a new {CC-INFO}, or one more tag in the last. */
static void say_more(struct dect_iwu_service *act, uint8_t tag,
		     const uint8_t *d, uint8_t n)
{
	uint8_t *p = act->info[act->n_info - 1u];
	uint8_t *len = &act->info_len[act->n_info - 1u];

	p[*len] = tag;
	p[*len + 1u] = n;
	memcpy(p + *len + 2u, d, n);
	*len = (uint8_t)(*len + 2u + n);
	p[1] = (uint8_t)(*len - 2u);
}

static void say(struct dect_iwu_service *act, uint8_t tag, const uint8_t *d,
		uint8_t n)
{
	uint8_t *p = act->info[act->n_info];

	p[0] = DECT_IE_ESCAPE_TO_PROPRIETARY;
	memcpy(p + 2, avm_head, sizeof(avm_head));
	act->info_len[act->n_info++] = 2u + sizeof(avm_head);
	say_more(act, tag, d, n);
}

static void show(struct dect_iwu_service *act, const uint8_t *d, uint8_t n)
{
	uint8_t *p = act->info[act->n_info];

	p[0] = DECT_IE_MULTI_DISPLAY;
	p[1] = n;
	memcpy(p + 2, d, n);
	act->info_len[act->n_info++] = (uint8_t)(2u + n);
}

/* A picture the handset has itself, behind the text ([CR 7490/A-0027 §1]). */
static void show_picture(struct dect_iwu_service *act, uint8_t id)
{
	const uint8_t d[] = { 0x94, 0x07, id, 0xFF, 0, 0, 0, 0, 0 };

	show(act, d, sizeof(d));
}

/*
 * From the phonebook to the call ([CR 7490/A-0027 §1.1]): clear the display,
 * leave the menu, give the handset all its keys back, then whom we call.
 */
static void show_dialling(struct dect_iwu_service *act,
			  const struct dect_contact *e, const char *number)
{
	static const uint8_t clear = 0x0C, menu_left = 2u;
	static const uint8_t keys[] = {
		0x82, 0x83, 0x84, 0x85, 0x86, 0x8B, 0x88, 0x89, 0x87, 0x80,
		0x81, 0x9A, '0', '1', '2', '3', '4', '5', '6', '7', '8', '9',
		'*', '#'
	};
	uint8_t text[62] = { 0x0C, 0x0A, 0x0A, 0x0A };
	char name[AVM_FULL_NAME];
	size_t n = 4, k = strlen(number);

	show(act, &clear, 1);
	say(act, AVM_TAG_MODE, &menu_left, 1);
	say_more(act, AVM_TAG_KEYS, keys, sizeof(keys));
	show_picture(act, 0xFB);
	(void)full_name(e, name);
	n += latin1(text + n, 24, name);
	text[n++] = 0x0A;
	if (k > sizeof(text) - n)
		k = sizeof(text) - n;
	memcpy(text + n, number, k);
	show(act, text, (uint8_t)(n + k));
}

/*
 * The far end answered ([CR 7490/A-0027 §1.2]). After the speaker key also
 * loudspeaker on, earpiece off, microphone on, as the vendor's host does when
 * a speech call is taken hands-free in another service ([CR 7490/A-0028
 * §1.2]). Its `22 01 02` before dialling left the C6 silent (observed
 * 2026-12-24).
 */
static void show_answered(struct dect_iwu_service *act, int speaker)
{
	static const uint8_t loud[] = { 0x02, 0x10, 0x22 };
	static const uint8_t in_call = 6u;
	static const uint8_t wanted[] = { 0x87, 0x89, 0x82, 0x8C, 0xA2 };
	static const uint8_t more[] = { 0x89, 0x8C };

	say(act, AVM_TAG_MODE, &in_call, 1);
	say(act, AVM_TAG_KEYS_WANTED, wanted, sizeof(wanted));
	say(act, AVM_TAG_KEYS_WANTED, more, sizeof(more));
	show_picture(act, 0xFC);
	if (speaker)
		say(act, AVM_TAG_SOUND, loud, sizeof(loud));
}

/*
 * The phonebook's service call ([CR 7490/A-0025 §1-3]). The handset draws its
 * own copy; it says so (0x45), is connected, and names the entry and the key
 * (0x3F, 0x46). Served: dialling. Every other key leads back to its phonebook.
 */
static int avm_service(void *ctx, const struct dect_contacts *c,
		       const uint8_t *esc, size_t n,
		       struct dect_iwu_service *act)
{
	static const uint8_t keys[] = { 0x8A, 0xA1 }, own_book = AVM_SCREEN_BOOK;
	struct dect_vendor_hs *v = ctx;
	const uint8_t *p, *sel = NULL;
	const struct dect_contact *e = NULL;
	const char *d;
	size_t sel_n = 0;
	unsigned i;
	int served = 0;

	if (!esc) {
		show_answered(act, v->speaker);
		return 1;
	}
	if (n < sizeof(avm_head) || memcmp(esc, avm_head, sizeof(avm_head)))
		return 0;
	for (p = esc + 3, n -= 3; n >= 2u && p[1] <= n - 2u;
	     n -= 2u + p[1], p += 2u + p[1]) {
		if (p[0] == AVM_TAG_SELECTED && p[1] >= 5u) {
			sel = p + 2;
			sel_n = p[1];
		}
		if (p[0] != AVM_TAG_SCREEN || p[1] != 1u)
			continue;
		if (p[2] == AVM_SCREEN_BOOK_CALL || p[2] == AVM_SCREEN_BOOK ||
		    p[2] == AVM_SCREEN_KEY)
			served = p[2];
	}
	if (served)
		v->speaker = 0;
	if (served == AVM_SCREEN_BOOK)
		act->connect = 1;
	if (served != AVM_SCREEN_KEY)
		return served != 0;

	say(act, AVM_TAG_KEYS, keys, sizeof(keys));
	if (sel && c) {
		uint16_t sum = (uint16_t)(sel[2] | sel[3] << 8);

		/* its place in the list, or wherever the name is now */
		e = dect_contacts_at(c, (sel[0] | (unsigned)sel[1] << 8) + 1u);
		if (e && name_sum(e) != sum)
			e = NULL;
		for (i = 1; !e && i <= c->n; i++) {
			e = dect_contacts_at(c, i);
			if (e && name_sum(e) != sum)
				e = NULL;
		}
		if (!e)
			v->due |= DECT_VENDOR_DUE_CONTACTS;	/* its copy is old */
	}
	if (e && (sel[4] == AVM_KEY_CALL || sel[4] == AVM_KEY_SPEAKER ||
		  sel[4] == AVM_KEY_HEADSET)) {
		d = number(e, sel_n >= 7u ? sel[5] | (unsigned)sel[6] << 8 : 0);
		if (d && strlen(d) < sizeof(act->number)) {
			strcpy(act->number, d);
			/*
			 * In G.726, which the service call has, the C6 stayed
			 * silent both ways; after the change to G.722 there is
			 * speech (observed 2026-12-24). It lists G.722 when it
			 * locates.
			 */
			act->wideband = 1;
			v->speaker = sel[4] == AVM_KEY_SPEAKER;
			show_dialling(act, e, d);
			return 1;
		}
	}
	say(act, AVM_TAG_SCREEN, &own_book, 1);
	return 1;
}

/* A call from the door ([CR 7490/A-0029 §3]), analysed. */
static size_t avm_door_escape(uint8_t *out, size_t cap)
{
	static const uint8_t d[] = { 0x81, 0x0B, 0x74, AVM_TAG_SCREEN, 0x01,
				     AVM_SCREEN_DOOR };

	if (cap < sizeof(d))
		return 0;
	memcpy(out, d, sizeof(d));
	return sizeof(d);
}

/* A line of text at a place of its own: the title, or a key's label. */
static size_t door_text(uint8_t *d, uint8_t place, const char *s)
{
	size_t n = latin1(d + 4, 16, s);

	d[0] = 0x90;
	d[1] = (uint8_t)(2u + n);
	d[2] = place;
	d[3] = 0x1A;
	return 4u + n;
}

/* [CR 7490/A-0029 §3.3] */
static unsigned avm_door_key(uint8_t key)
{
	return key == 0x89u ? DECT_VENDOR_DOOR_OPEN :
	       key == 0x88u || key == AVM_KEY_SPEAKER ? DECT_VENDOR_DOOR_SPEAKER : 0;
}

static void avm_door(unsigned stage, const char *name, uint16_t id, int opener,
		     struct dect_iwu_service *act)
{
	static const uint8_t keys[] = { 0x8A, 0xA1, 0x8F }, on = 1u, off = 0,
			     clear = 0x0C;
	static const uint8_t talk_keys[] = { 0x84, 0x85, 0x9B, 0x9C, 0xA5,
					     0xA6, 0xA7, 0xA8 };
	static const uint8_t earpiece[] = { 0x01, 0x13, 0x23 }, loud[] = { 0x03, 0x11, 0x23 };
	static const char open_it[] = "T\303\274r \303\266ffnen";
	uint8_t d[62] = { 0x92, 0x02, 0xFF, 0x02 };
	size_t n = 4;

	if (stage == DECT_VENDOR_DOOR_SPEAKER) {
		say(act, AVM_TAG_SOUND, loud, sizeof(loud));
		return;
	}
	if (stage == DECT_VENDOR_DOOR_TALK) {
		/* and one more zero behind the element, as the vendor's host has it */
		say(act, AVM_TAG_ACCEPTED, &off, 1);
		act->info[act->n_info - 1u][act->info_len[act->n_info - 1u]++] = 0;
		show_picture(act, 0xFC);
		if (opener)
			show(act, d, (uint8_t)door_text(d, 0x0C, open_it));
		say(act, AVM_TAG_SOUND, earpiece, sizeof(earpiece));
		say(act, AVM_TAG_KEYS, talk_keys, sizeof(talk_keys));
		return;
	}
	if (stage == DECT_VENDOR_DOOR_RINGS) {
		say(act, AVM_TAG_KEYS, keys, sizeof(keys));
		say(act, AVM_TAG_DISPLAY, &on, 1);
		show(act, &clear, 1);
		id = 0xFFFEu;			/* the placeholder it has */
	}
	n += door_text(d + n, 0x06, name && *name ? name : "T\303\274r");
	d[n++] = 0x94;
	d[n++] = 0x07;
	d[n++] = (uint8_t)id;
	d[n++] = (uint8_t)(id >> 8);
	memset(d + n, 0, 5);
	n += 5u;
	n += door_text(d + n, 0x08, "Annehmen");
	if (opener)
		n += door_text(d + n, 0x0C, open_it);
	show(act, d, (uint8_t)n);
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
	.book_sum = avm_book_sum,
	.service = avm_service,
	.door_escape = avm_door_escape,
	.door = avm_door,
	.door_key = avm_door_key,
};
