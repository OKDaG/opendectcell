// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * dect-stubd, the door's picture: while a door call (dect_base_door_call()) rings a FRITZ!Fon on
 * the main link, lane 0 carries the vendor's data channel instead of speech, and over it a JPEG
 * [CR 7490/A-0029]. The bind is the speech bind of a G.722 call with channel 15, "data", and
 * without 0x0251; the octets lie in the lane as G.722 octets do. When the call is answered the
 * channel goes first, then speech is bound as in every call.
 *
 * Only in a build with VENDOR=avm; without it these functions do nothing.
 */
#define _POSIX_C_SOURCE 200809L
#include "stubd_internal.h"

#include <sys/resource.h>
#include <sys/wait.h>

#ifdef DECT_WITH_VENDOR_AVM

#define DOOR_FLAGS	0x4Fu	/* 0x0230: channel 15, coded (long slot) */
/*
 * Its last octet: what the data are, 2 for pictures. With 1 to 3 the chip
 * tells the handset over the air to take the lane as data, with 0 it does not,
 * and the handset takes it for speech. The speech bind's 0 switches back
 * ([CR 7490/A-0031 §A.3]).
 */
#define DOOR_DATA	2u
#define DOOR_CONFIRM_MS	500u	/* as audio_connect_fallback() */
#define DOOR_CIPHER_MS	2000u	/* ... for the link to be ciphered */
#define DOOR_SETTLE_MS	1500u	/* ... for the handset's own change */
#define DOOR_GET_MS	8000u	/* for the program that fetches the picture */
#define DOOR_CLOSE_MS	100u	/* from 0x0233 to the speech bind; ours */

static void door_load(struct stubd *s)
{
	struct door *o = &s->door;
	FILE *f = s->audio.door_pic ? fopen(s->audio.door_pic, "rb") : NULL;

	o->len = 0;
	if (!f)
		return;
	o->len = fread(o->jpeg, 1, sizeof(o->jpeg), f);
	if (!feof(f) && fgetc(f) != EOF)
		o->len = 0;			/* larger than the handset takes */
	fclose(f);
	if (o->len < 4u || o->jpeg[0] != 0xFFu || o->jpeg[1] != 0xD8u)
		o->len = 0;
}

/*
 * The program that writes the picture (-a doorget=), started when the call
 * comes in: it has the time until the handset rings and the codec is changed.
 * It gets none of our descriptors.
 */
static void door_get(struct stubd *s, uint64_t now)
{
	struct door *o = &s->door;
	pid_t p;
	int fd;

	fflush(stdout);
	p = fork();
	if (p == 0) {
		fd = open("/dev/null", O_RDWR);
		if (fd >= 0)
			(void)dup2(fd, 0);
		for (fd = 3; fd < 256; fd++)
			(void)close(fd);
		/* the radio's blocks come first */
		(void)setpriority(PRIO_PROCESS, 0, 19);
		execl(s->audio.door_get, s->audio.door_get, s->audio.door_pic,
		      (char *)NULL);
		_exit(127);
	}
	if (p < 0) {
		printf("door: could not start %s\n", s->audio.door_get);
		return;
	}
	o->pid = p;
	o->pid_at = now;
}

/* 1: the picture's file is as current as it gets. */
static int door_got(struct stubd *s, const struct dect_base_call *c, uint64_t now)
{
	struct door *o = &s->door;
	int st;

	if (o->pid) {
		pid_t r = waitpid(o->pid, &st, WNOHANG);

		if (r == 0 && now - o->pid_at >= DOOR_GET_MS) {
			(void)kill(o->pid, SIGKILL);	/* reaped at the next tick */
			o->pid_at = now;
			return 0;
		}
		if (r == 0)
			return 0;
		o->got_ok = r == o->pid && WIFEXITED(st) && !WEXITSTATUS(st);
		printf("door: picture %s after %u ms\n",
		       o->got_ok ? "fetched" : "not fetched",
		       (unsigned)(now - o->pid_at));
		o->pid = 0;
	}
	if (!c)
		return 0;
	if (o->got != c->id) {
		o->got = c->id;
		o->got_ok = 1;
		if (s->audio.door_get && s->audio.door_pic) {
			/* the same call at another handset took over the ring */
			if (o->fetched && now - o->fetched < DOOR_GET_MS)
				return 1;
			o->fetched = now;
			o->got_ok = 0;
			door_get(s, now);
			return o->pid == 0;
		}
	}
	return 1;
}

static void door_close(struct stubd *s, uint64_t now)
{
	struct door *o = &s->door;

	if (o->st == DOOR_BINDING || o->st == DOOR_SETTLING ||
	    o->st == DOOR_UP) {
		if (s->base.main_link.active)
			send_audio_disconnect(s, o->handle);
		o->st = DOOR_CLOSING;
		o->at = now;
	}
}

/* 0x022D, and with it our {IWU-INFO}: both sides have G.722. The handset answers when it has changed. */
static void door_path_on(struct stubd *s, uint64_t now, const char *why)
{
	struct door *o = &s->door;

	dect_base_audio_path(&s->base, o->handle);
	printf("door: 0x022D on handle %u, %s\n", o->handle, why);
	o->st = DOOR_SETTLING;
	o->at = now;
}

static void door_start(struct stubd *s, uint64_t now, const char *why)
{
	struct door *o = &s->door;
	struct dect_avm_picture pic = { 0 };

	pic.id = o->id;
	pic.width = 240;
	pic.height = 253;
	pic.jpeg = o->jpeg;
	pic.len = o->len;
	if (dect_avm_data_start(&o->data, (uint8_t)dect_base_party_slot(&s->base, -1),
				(uint16_t)now, &pic, now)) {
		door_close(s, now);
		return;
	}
	o->phase = o->parity = 0;
	o->locked = 0;
	o->rx_prev = 0xFFFFFFFFu;
	o->cur[0] = o->cur[1] = DECT_AVM_DATA_IDLE;
	o->words = o->live = 0;
	o->st = DOOR_UP;
	printf("door: data channel on (%s), picture %u, %zu octets\n",
	       why, o->id, o->len);
	fflush(stdout);
}

int door_confirmed(struct stubd *s, const struct dect_mail *m)
{
	struct door *o = &s->door;

	if (o->st != DOOR_BINDING || m->param_len < 4 || m->param[0] != o->handle)
		return 0;
	printf("door: 0x0242 {%02x %02x %02x %02x}\n", m->param[0], m->param[1],
	       m->param[2], m->param[3]);
	door_path_on(s, mono_ms(), "after 0x0242");
	return 1;
}

int door_busy(const struct stubd *s)
{
	return s->door.st == DOOR_BINDING || s->door.st == DOOR_SETTLING ||
	       s->door.st == DOOR_UP || s->door.st == DOOR_CLOSING ||
	       (s->door.st == DOOR_CODEC &&
		s->base.main_link.link.cc.state == DECT_CC_ST_RINGING);
}

int door_up(const struct stubd *s)
{
	return s->door.st == DOOR_UP;
}

/*
 * One frame of lane 0. A pair of octets lasts two frames; which one begins a
 * pair on the chip's side shows only when the handset sends something. Until
 * it does, every other synchronisation goes out a frame later.
 */
void door_frame(struct stubd *s, uint8_t *out, const uint8_t *in)
{
	struct door *o = &s->door;

	if (in) {
		uint32_t v = (uint32_t)in[0] | (uint32_t)in[1] << 8;

		if (!o->locked && v != o->rx_prev && lane_word_live(v) &&
		    lane_word_live(o->rx_prev)) {
			o->locked = 1;
			o->phase = 0;
		}
		if (lane_word_live(v))
			o->live++;
		o->rx_prev = v;
		if (o->phase)
			dect_avm_data_rx(&o->data, in, 2, o->now);
	}
	if (!o->phase) {
		if (!o->locked && o->data.state == DECT_AVM_DATA_SYNC &&
		    o->data.tries && (o->data.tries & 1u) != o->parity &&
		    o->data.out_at == o->data.out_n) {
			o->parity ^= 1u;	/* hold the flags one frame longer */
			goto out;
		}
		dect_avm_data_tx(&o->data, o->cur, 2, o->now);
		o->words++;
	}
	o->phase ^= 1u;
out:
	out[0] = o->cur[0];
	out[1] = o->cur[1];
}

static void door_report(const struct door *o)
{
	const struct dect_avm_data *d = &o->data;

	printf("door: picture %u %s%s%s: %u words out, %u live words in, phase %s, "
	       "%u frames in, %u bad, %u repeats, its space %u, %u pictures left, result %02x\n",
	       o->id, d->state == DECT_AVM_DATA_DONE ? "is on the handset" : "failed",
	       d->why ? ", " : "", d->why ? d->why : "", o->words, o->live,
	       o->locked ? "locked" : "not locked", d->rx_frames, d->rx_bad,
	       d->again, (unsigned)d->space, d->n_ids, d->result);
	fflush(stdout);
}

void door_tick(struct stubd *s, uint64_t now)
{
	struct door *o = &s->door;
	const struct dect_base_call *c = dect_base_door_call(&s->base);
	struct dect_cc *cc = &s->base.main_link.link.cc;
	int rings = c && s->base.main_link.active && cc->incoming &&
		    cc->state == DECT_CC_ST_RINGING;

	int got = door_got(s, c, now);

	o->now = now;
	if (!rings && o->st != DOOR_OFF) {
		if (o->st == DOOR_UP && !o->shown)
			door_report(o);
		if (o->st == DOOR_CODEC)
			o->st = DOOR_OFF;	/* the change goes on, for the speech */
		door_close(s, now);
	}
	switch (o->st) {
	case DOOR_OFF:
		if (!rings || !got || o->call == c->id || s->base.main_link.bound)
			return;
		o->call = c->id;		/* once per call */
		o->len = 0;			/* never an old visitor */
		if (o->got_ok)
			door_load(s);
		if (!o->len) {
			printf("door: no picture to send\n");
			return;
		}
		o->id = o->id >= 0x7FFEu ? 1u : (uint16_t)(o->id + 1u);
		o->handle = s->base.main_link.handle;
		o->st = DOOR_CODEC;
		o->asked = 0;
		o->at = now;
		return;
	case DOOR_CODEC:
		/*
		 * The channel needs the long slot, so G.722 in force. A door
		 * call rings with it; one that does not changes first
		 * [CR 7490/A-0029 §1.1].
		 */
		if (!o->asked) {
			if (!s->base.main_link.link.mm.cipher_on &&
			    now - o->at < DOOR_CIPHER_MS)
				return;
			o->asked = 1;
			if (dect_cc_codec(cc) == DECT_CC_CODEC_G722)
				goto bind;
			if (dect_cc_change_codec(cc)) {
				printf("door: the codec change could not be asked for\n");
				o->st = DOOR_OFF;
			}
			return;
		}
		if (dect_cc_codec_change(cc) == 1)
			return;
		if (dect_cc_codec_change(cc) != 2) {
			printf("door: the handset did not change to G.722, no picture\n");
			o->st = DOOR_OFF;
			return;
		}
bind:
		o->st = DOOR_BINDING;
		o->at = now;
		chip_assign(s, o->handle, DOOR_FLAGS, s->audio.mask, 0, DOOR_DATA);
		printf("door: data channel: 0x0230 {%02x %04x 00 %02x}\n",
		       DOOR_FLAGS, s->audio.mask, DOOR_DATA);
		return;
	case DOOR_BINDING:
		if (now - o->at >= DOOR_CONFIRM_MS)
			door_path_on(s, now, "no 0x0242");
		return;
	case DOOR_SETTLING:
		if (!dect_cc_codec_change(cc))
			door_start(s, now, "in G.722 from the start");
		else if (dect_cc_codec_change(cc) == 4)
			door_start(s, now, "the handset changed to G.722");
		else if (now - o->at >= DOOR_SETTLE_MS)
			door_start(s, now, "no word of the handset's change");
		return;
	case DOOR_UP:
		o->id = o->data.pic.id;		/* the handset may have had that number */
		if (o->data.state != DECT_AVM_DATA_DONE &&
		    o->data.state != DECT_AVM_DATA_FAILED)
			return;
		if (o->data.state == DECT_AVM_DATA_DONE && !o->shown) {
			o->shown = 1;		/* its acknowledgement still goes out */
			o->at = now;
			door_report(o);
			dect_base_door_picture(&s->base, o->id, now);
			return;
		}
		if (o->data.state == DECT_AVM_DATA_FAILED)
			door_report(o);
		else if (now - o->at < DOOR_CLOSE_MS)
			return;
		o->shown = 0;
		door_close(s, now);
		return;
	case DOOR_CLOSING:
		if (now - o->at >= DOOR_CLOSE_MS) {
			o->st = DOOR_OFF;
			o->shown = 0;
		}
		return;
	}
}

#else

int door_confirmed(struct stubd *s, const struct dect_mail *m)
{
	(void)s;
	(void)m;
	return 0;
}

int door_busy(const struct stubd *s)
{
	(void)s;
	return 0;
}

int door_up(const struct stubd *s)
{
	(void)s;
	return 0;
}

void door_frame(struct stubd *s, uint8_t *out, const uint8_t *in)
{
	(void)s;
	(void)out;
	(void)in;
}

void door_tick(struct stubd *s, uint64_t now)
{
	(void)s;
	(void)now;
}

#endif
