/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The data channel over which an AVM base puts a picture on a FRITZ!Fon:
 * octets in the B-field of a long slot, framed as in HDLC, with sequence
 * numbers, acknowledgements and commands of the vendor's own
 * [CR 7490/A-0024 §4.3], [CR 7490/A-0029 §1.3-§1.5, §4]. Analysed, not yet
 * seen on the air.
 *
 * No I/O, no allocation. The owner opens the channel, moves its octets with
 * dect_avm_data_tx() and dect_avm_data_rx(), and looks at `state`.
 *
 * One frame at a time is on its way; the vendor's base has up to eight.
 */
#ifndef OPENDECTCELL_VENDOR_AVM_DATA_H
#define OPENDECTCELL_VENDOR_AVM_DATA_H

#include <stddef.h>
#include <stdint.h>

#define DECT_AVM_DATA_PAYLOAD	1012u		/* octets of payload in a frame */
#define DECT_AVM_DATA_FRAME	(12u + DECT_AVM_DATA_PAYLOAD + 2u)
#define DECT_AVM_DATA_IDLE	0x7Eu
#define DECT_AVM_PICTURE_MAX	15359u		/* octets of JPEG */
#define DECT_AVM_PICTURE_IDS	16u		/* of the pictures it holds we remember */

enum dect_avm_data_state {
	DECT_AVM_DATA_CLOSED,
	DECT_AVM_DATA_SYNC,		/* waiting for the handset's half of it */
	DECT_AVM_DATA_SPACE,		/* asked for its free space */
	DECT_AVM_DATA_STOCK,		/* asked which pictures it has */
	DECT_AVM_DATA_DELETE,		/* making room */
	DECT_AVM_DATA_PICTURE,		/* the picture is on its way */
	DECT_AVM_DATA_DONE,		/* it has the picture */
	DECT_AVM_DATA_FAILED,		/* see `why` */
};

/* One JPEG; the octets stay the owner's, until DONE or FAILED. */
struct dect_avm_picture {
	uint16_t id;			/* 1..0x7FFE, a new one for every picture */
	uint16_t width, height;
	const uint8_t *jpeg;
	size_t   len;
};

struct dect_avm_data {
	enum dect_avm_data_state state;
	const char *why;		/* FAILED: a word for the log */
	struct dect_avm_picture pic;
	uint8_t  hs;			/* the handset's internal number, in every command */
	uint32_t space;			/* its free octets, as it says */
	uint16_t ids[DECT_AVM_PICTURE_IDS];
	uint8_t  result;		/* the last command's, as the handset gave it */
	uint8_t  n_ids;
	uint64_t deadline;		/* of the command */

	/* sending */
	uint16_t seq;			/* of our last frame */
	uint16_t cmd;			/* of the command on its way, 0: the synchronisation */
	uint16_t arg;			/* its third field */
	size_t   total, off, chunk;	/* its payload: all, before this frame, in it */
	uint8_t  unacked;		/* the frame waits for its acknowledgement */
	uint8_t  tries;
	uint64_t sent_ms;		/* when its last octet went out */
	uint8_t  owe_ack;
	uint8_t  out[2u * DECT_AVM_DATA_FRAME + 2u];
	size_t   out_n, out_at;
	uint8_t  out_ack;		/* out is an acknowledgement */

	/* receiving */
	uint16_t peer;			/* the handset's last frame */
	uint8_t  in[DECT_AVM_DATA_FRAME];
	size_t   in_n;
	uint8_t  in_esc, in_bad;
	unsigned rx_frames, rx_bad, again;	/* for the log */
};

/* The channel is open: synchronise, make room, send the picture. 0, or -1 for one that cannot be sent. */
int dect_avm_data_start(struct dect_avm_data *d, uint8_t hs, uint16_t seq,
			const struct dect_avm_picture *pic, uint64_t now);

/* n octets for the channel: always filled, 0x7E when there is nothing to say. */
void dect_avm_data_tx(struct dect_avm_data *d, uint8_t *out, size_t n,
		      uint64_t now);

/* n octets from the channel. */
void dect_avm_data_rx(struct dect_avm_data *d, const uint8_t *in, size_t n,
		      uint64_t now);

/* The checksum: the frame's last two octets, high octet first. */
uint16_t dect_avm_data_crc(const uint8_t *p, size_t n);

/* A frame between its flags, n octets without the checksum. The length, 0 if it does not fit. */
size_t dect_avm_data_frame(uint8_t *out, size_t cap, const uint8_t *p, size_t n);

#endif /* OPENDECTCELL_VENDOR_AVM_DATA_H */
