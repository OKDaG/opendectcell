// SPDX-License-Identifier: GPL-2.0-or-later
/* See vendor_avm_data.h. */
#include "vendor_avm_data.h"

#include <string.h>

#define FLAG		0x7Eu
#define ESC		0x7Du

#define F_SYNC		0x4000u
#define F_END		0x2000u
#define F_ACK		0x0800u		/* the second field is valid */
#define F_AGAIN		0x0200u

#define CMD_PICTURE	1u
#define CMD_STOCK	2u
#define CMD_STOCK_IS	3u
#define CMD_DELETE	4u
#define CMD_BUSY	5u		/* stops the vendor's 30 s, no more is known */
#define CMD_STATUS	6u
#define CMD_SPACE	7u
#define CMD_SPACE_IS	8u
#define CMD_MORE	0x1000u		/* a further frame of the same command */

#define ACK_LEN		6u
#define HEAD_LEN	12u
#define PIC_HEAD	20u
#define PIC_TEXT	2u		/* source and a second text, both empty */

#define SYNC_AGAIN_MS	150u	/* ours; the handset's switch to data takes its time */
#define SYNC_TRIES	40u
#define AGAIN_MS	500u
#define TRIES		7u
#define COMMAND_MS	30000u
#define KEEP		2u		/* earlier pictures that stay on the handset */

static const uint8_t sync_octets[4] = { 0x8A, 0xE9, 0xAA, 0x55 };

static void put16(uint8_t *p, unsigned v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
}

static unsigned get16(const uint8_t *p)
{
	return p[0] | (unsigned)p[1] << 8;
}

/* CRC-16, reflected 0x8408, over the inverted octets ([CR 7490/A-0029 §1.4]). */
uint16_t dect_avm_data_crc(const uint8_t *p, size_t n)
{
	unsigned crc = 0xFFFFu, k;

	while (n--) {
		crc ^= (uint8_t)~*p++;
		for (k = 0; k < 8u; k++)
			crc = crc & 1u ? crc >> 1 ^ 0x8408u : crc >> 1;
	}
	return (uint16_t)~crc;
}

static size_t stuff(uint8_t *out, size_t at, uint8_t c)
{
	if (c == FLAG || c == ESC || c == 0x11u || c == 0x13u) {
		out[at++] = ESC;
		c ^= 0x20u;
	}
	out[at++] = c;
	return at;
}

size_t dect_avm_data_frame(uint8_t *out, size_t cap, const uint8_t *p, size_t n)
{
	uint16_t crc = dect_avm_data_crc(p, n);
	size_t k, at = 0;

	if (cap < 2u * (n + 2u) + 2u)
		return 0;
	out[at++] = FLAG;
	for (k = 0; k < n; k++)
		at = stuff(out, at, p[k]);
	at = stuff(out, at, (uint8_t)(crc >> 8));
	at = stuff(out, at, (uint8_t)crc);
	out[at++] = FLAG;
	return at;
}

static void fail(struct dect_avm_data *d, const char *why)
{
	d->state = DECT_AVM_DATA_FAILED;
	d->why = why;
	d->unacked = 0;
}

static int running(const struct dect_avm_data *d)
{
	return d->state > DECT_AVM_DATA_CLOSED && d->state < DECT_AVM_DATA_DONE;
}

/* The payload of the picture command from `off`: its head, its texts, the JPEG. */
static void picture_part(const struct dect_avm_data *d, size_t off,
			 uint8_t *out, size_t n)
{
	uint8_t head[PIC_HEAD + PIC_TEXT] = { 0 };

	put16(head, d->pic.id);
	put16(head + 2, 1);			/* a JPEG */
	put16(head + 6, d->pic.width);
	put16(head + 8, d->pic.height);
	put16(head + 10, PIC_TEXT);
	put16(head + 12, (unsigned)d->pic.len);
	while (n && off < sizeof(head)) {
		*out++ = head[off++];
		n--;
	}
	if (n)
		memcpy(out, d->pic.jpeg + (off - sizeof(head)), n);
}

/* The frame on its way into `out`, again or for the first time. */
static void build(struct dect_avm_data *d)
{
	uint8_t f[HEAD_LEN + DECT_AVM_DATA_PAYLOAD];
	size_t n;

	put16(f, d->seq);
	put16(f + 2, 0);
	if (d->state == DECT_AVM_DATA_SYNC) {
		put16(f + 4, F_SYNC);
		memcpy(f + 6, sync_octets, sizeof(sync_octets));
		n = 6u + sizeof(sync_octets);
	} else {
		put16(f + 4, d->hs | (d->tries ? F_AGAIN : 0u));
		put16(f + 6, d->cmd | (d->off ? CMD_MORE : 0u));
		put16(f + 8, d->arg);
		put16(f + 10, (unsigned)d->total);
		if (d->chunk)
			picture_part(d, d->off, f + HEAD_LEN, d->chunk);
		n = HEAD_LEN + d->chunk;
	}
	d->out_n = dect_avm_data_frame(d->out, sizeof(d->out), f, n);
	d->out_at = 0;
	d->out_ack = 0;
	if (d->tries++)
		d->again++;
}

static void build_ack(struct dect_avm_data *d)
{
	uint8_t f[ACK_LEN];

	/* our last frame that went out, not the one that waits */
	put16(f, d->unacked && !d->tries ? d->seq - 1u : d->seq);
	put16(f + 2, d->peer);
	put16(f + 4, F_ACK);
	d->out_n = dect_avm_data_frame(d->out, sizeof(d->out), f, sizeof(f));
	d->out_at = 0;
	d->out_ack = 1;
	d->owe_ack = 0;
}

static void next_frame(struct dect_avm_data *d)
{
	size_t left = d->total - d->off;

	d->chunk = left > DECT_AVM_DATA_PAYLOAD ? DECT_AVM_DATA_PAYLOAD : left;
	d->seq++;
	d->unacked = 1;
	d->tries = 0;
}

static void command(struct dect_avm_data *d, enum dect_avm_data_state state,
		    uint16_t cmd, uint16_t arg, size_t total, uint64_t now)
{
	d->state = state;
	d->cmd = cmd;
	d->arg = arg;
	d->total = total;
	d->off = 0;
	d->deadline = now + COMMAND_MS;
	next_frame(d);
}

/* Room for the picture, or the next one to delete for it. */
static void make_room(struct dect_avm_data *d, uint64_t now)
{
	size_t need = PIC_HEAD + PIC_TEXT + d->pic.len;
	unsigned k;

	/*
	 * A number it has already is refused, also right after it was deleted
	 * (observed on a FRITZ!Fon C6, 2026-12-25): take the next free one.
	 */
	for (k = 0; k < d->n_ids; k++)
		if (d->ids[k] == d->pic.id) {
			d->pic.id = d->pic.id >= 0x7FFEu ? 1u : (uint16_t)(d->pic.id + 1u);
			k = (unsigned)-1;	/* from the first again */
		}
	if (d->n_ids && (d->space < need || d->n_ids > KEEP)) {
		uint16_t id = d->ids[0];

		d->n_ids--;
		memmove(d->ids, d->ids + 1, d->n_ids * sizeof(d->ids[0]));
		command(d, DECT_AVM_DATA_DELETE, CMD_DELETE, id, 0, now);
		return;
	}
	/* deleted all we know of: what it said before no longer holds, so let it decide */
	command(d, DECT_AVM_DATA_PICTURE, CMD_PICTURE, 1, need, now);
}

int dect_avm_data_start(struct dect_avm_data *d, uint8_t hs, uint16_t seq,
			const struct dect_avm_picture *pic, uint64_t now)
{
	memset(d, 0, sizeof(*d));
	if (!pic->jpeg || !pic->len || pic->len > DECT_AVM_PICTURE_MAX ||
	    !pic->id || pic->id > 0x7FFEu)
		return -1;
	d->pic = *pic;
	d->hs = hs;
	d->seq = seq;
	d->state = DECT_AVM_DATA_SYNC;
	d->unacked = 1;
	d->deadline = now + COMMAND_MS;
	return 0;
}

/* The handset has our frame. */
static void acknowledged(struct dect_avm_data *d)
{
	d->unacked = 0;
	d->off += d->chunk;
	if (d->off < d->total)
		next_frame(d);
}

/* A whole command of the handset. */
static void answer(struct dect_avm_data *d, unsigned cmd, const uint8_t *p,
		   size_t n, uint64_t now)
{
	size_t k;

	switch (cmd) {
	case CMD_BUSY:
		d->deadline = now + COMMAND_MS;
		return;
	case CMD_SPACE_IS:
		if (d->state != DECT_AVM_DATA_SPACE || n < 2u)
			return;
		d->space = get16(p);
		command(d, DECT_AVM_DATA_STOCK, CMD_STOCK, 0, 0, now);
		return;
	case CMD_STOCK_IS:
		if (d->state != DECT_AVM_DATA_STOCK)
			return;
		for (k = 0; k + 1u < n && d->n_ids < DECT_AVM_PICTURE_IDS; k += 2) {
			unsigned id = get16(p + k);

			if (id && id <= 0x7FFEu)	/* above are the built-in ones */
				d->ids[d->n_ids++] = (uint16_t)id;
		}
		make_room(d, now);
		return;
	case CMD_STATUS:
		if (n < 5u || get16(p) != d->cmd)
			return;
		d->result = p[4];
		if (d->state == DECT_AVM_DATA_DELETE) {
			if ((p[4] & 0x0Fu) > 1u)
				fail(d, "it does not delete a picture");
			else
				make_room(d, now);
		} else if (d->state == DECT_AVM_DATA_PICTURE &&
			   get16(p + 2) == d->pic.id) {
			if (p[4] & 0x0Fu) {
				fail(d, "it refuses the picture");
			} else {
				d->state = DECT_AVM_DATA_DONE;
				d->unacked = 0;
			}
		}
		return;
	default:
		return;
	}
}

static void frame_in(struct dect_avm_data *d, uint64_t now)
{
	const uint8_t *f = d->in;
	size_t n = d->in_n;
	unsigned flags;

	if (n < ACK_LEN + 2u)
		return;				/* between two flags: nothing */
	n -= 2u;
	if (dect_avm_data_crc(f, n) != (f[n] << 8 | f[n + 1u])) {
		d->rx_bad++;
		return;
	}
	d->rx_frames++;
	flags = get16(f + 4);
	if (flags & F_SYNC) {
		/* without an acknowledgement it is ignored ([CR 7490/A-0029 §1.4]) */
		if (!(flags & F_ACK) || get16(f + 2) != d->seq ||
		    n < 6u + sizeof(sync_octets) ||
		    memcmp(f + 6, sync_octets, sizeof(sync_octets)))
			return;
		if (d->state == DECT_AVM_DATA_SYNC) {
			d->peer = (uint16_t)get16(f);
			d->owe_ack = 1;
			command(d, DECT_AVM_DATA_SPACE, CMD_SPACE, 0, 0, now);
		}
		return;
	}
	if (d->state == DECT_AVM_DATA_SYNC)
		return;
	if (flags & F_END) {
		fail(d, "it closed the channel");
		return;
	}
	if (flags & F_ACK && d->unacked && d->tries && get16(f + 2) == d->seq)
		acknowledged(d);
	if (n < HEAD_LEN)
		return;
	/* a command, or a further frame of one: in sequence, or it comes again */
	d->owe_ack = 1;
	if (get16(f) != (uint16_t)(d->peer + 1u))
		return;
	d->peer++;
	if (!(get16(f + 6) & CMD_MORE))
		answer(d, get16(f + 6), f + HEAD_LEN, n - HEAD_LEN, now);
}

void dect_avm_data_rx(struct dect_avm_data *d, const uint8_t *in, size_t n,
		      uint64_t now)
{
	while (n-- && running(d)) {
		uint8_t c = *in++;

		if (c == FLAG) {
			if (!d->in_bad && !d->in_esc)
				frame_in(d, now);
			d->in_n = 0;
			d->in_bad = d->in_esc = 0;
		} else if (c == ESC) {
			d->in_esc = 1;
		} else if (d->in_n >= sizeof(d->in)) {
			d->in_bad = 1;
		} else {
			d->in[d->in_n++] = d->in_esc ? c ^ 0x20u : c;
			d->in_esc = 0;
		}
	}
}

/* What goes out next, if anything. */
static void next_out(struct dect_avm_data *d, uint64_t now)
{
	d->out_n = d->out_at = 0;
	if (d->owe_ack) {
		build_ack(d);
		return;
	}
	if (!running(d))
		return;
	if (now >= d->deadline) {
		fail(d, d->state == DECT_AVM_DATA_SYNC ? "no answer at all" :
						 "a command without an answer");
		return;
	}
	if (!d->unacked)
		return;
	if (d->tries) {
		uint64_t wait = d->state == DECT_AVM_DATA_SYNC ? SYNC_AGAIN_MS
							       : AGAIN_MS;

		if (now - d->sent_ms < wait)
			return;
		if (d->tries >= (d->state == DECT_AVM_DATA_SYNC ? SYNC_TRIES
								: TRIES)) {
			fail(d, d->state == DECT_AVM_DATA_SYNC ?
				"no answer at all" : "a frame not acknowledged");
			return;
		}
	}
	build(d);
}

void dect_avm_data_tx(struct dect_avm_data *d, uint8_t *out, size_t n,
		      uint64_t now)
{
	size_t k = 0;

	while (k < n) {
		size_t part;

		if (d->out_at == d->out_n)
			next_out(d, now);
		if (d->out_at == d->out_n) {
			memset(out + k, DECT_AVM_DATA_IDLE, n - k);
			return;
		}
		part = d->out_n - d->out_at;
		if (part > n - k)
			part = n - k;
		memcpy(out + k, d->out + d->out_at, part);
		k += part;
		d->out_at += part;
		if (d->out_at == d->out_n && !d->out_ack)
			d->sent_ms = now;
	}
}
