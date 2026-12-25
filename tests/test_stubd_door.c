// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * stubd_door.c: the daemon's files compiled in as for tests/test_stubd.c, a
 * door call set by hand, the chip by the mails the daemon sends, lane 0 by
 * door_frame() one frame at a time, the handset by avm_handset.h.
 *
 * The chip takes a pair of octets over two frames, the first octet in the
 * first; which frame that is, the daemon cannot know before it hears the
 * handset. Both cases are played.
 */
#define main stubd_main
#include "stubd_unit.h"
#undef main

#include "check.h"
#include "avm_handset.h"

uint64_t stubd_test_ms = 1000;
time_t stubd_test_wall = 1793350800;
int stubd_test_unsync;

static struct dect_mail mails[8];
static unsigned n_mails;

void stubd_test_sent(const struct dect_mail *m)
{
	(void)m;
}

int stubd_test_run(struct stubd *st)
{
	(void)st;
	return 0;
}

static int sent(void *ctx, const struct dect_mail *m)
{
	(void)ctx;
	if (n_mails < 8u)
		mails[n_mails++] = *m;
	return 0;
}

static const struct dect_base_ops door_ops = { .send = sent };
static struct stubd s;
static const char pic_file[] = "build/test_stubd_door.jpg";

static void write_picture(size_t n)
{
	FILE *f = fopen(pic_file, "wb");
	size_t k;

	CHECK(f != NULL);
	if (!f)
		return;
	for (k = 0; k < n; k++)
		fputc(k == 0 ? 0xff : k == 1 ? 0xd8 : (int)(k * 7u + (k >> 8)) & 0xff, f);
	fclose(f);
}

/* A door call rings on handle 2. */
static void ringing(void)
{
	memset(&s, 0, sizeof(s));
	memset(&hs, 0, sizeof(hs));
	hs.space = 60000;
	n_mails = 0;
	s.tx_slot = 15;
	s.slots = 16;
	s.audio.mask = 2;
	s.audio.door_pic = pic_file;
	dect_base_init(&s.base);
	s.base.ops = &door_ops;
	s.base.n_hs = 2;
	s.base.hs[0].slot = 1;
	s.base.hs[1].slot = 2;
	s.base.loaded[1] = 1;
	dect_base_load(&s.base, 1);
	dect_base_conn_up(&s.base, 2, stubd_test_ms);
	s.base.calls[0].id = 5;
	s.base.calls[0].party = -1;
	s.base.calls[0].door = 1;
	s.base.calls[0].target = 1;
	s.base.main_link.link.cc.incoming = 1;
	s.base.main_link.link.cc.service_out = 1;
	s.base.main_link.link.cc.peer_port_id_len = 7;
	s.base.main_link.link.mm.cipher_on = 1;
	s.base.main_link.link.cc.state = DECT_CC_ST_RINGING;
	n_mails = 0;
}

/* The change to G.722, which the handset accepts. */
static void changed(void)
{
	struct dect_cc *cc = &s.base.main_link.link.cc;

	door_tick(&s, stubd_test_ms);
	CHECK(door_busy(&s));
	door_tick(&s, stubd_test_ms);
	CHECK_EQ(cc->codec_change, 1u);
	door_tick(&s, stubd_test_ms);
	CHECK_EQ(n_mails, 0u);
	cc->codec_change = 2;
	door_tick(&s, stubd_test_ms);
}

static void confirm(void)
{
	struct dect_mail m = { 0 };

	m.prim = 0x0242;
	m.param_len = 4;
	m.param[0] = 2;
	m.param[1] = 0x0F;
	CHECK_EQ(door_confirmed(&s, &m), 1);
	CHECK(door_busy(&s) && !door_up(&s));
	door_tick(&s, stubd_test_ms);
	CHECK(!door_up(&s));
	s.base.main_link.link.cc.codec_change = 4;		/* the handset's {IWU-INFO} */
	door_tick(&s, stubd_test_ms);
}

/* 8 frames a millisecond both ways until the picture is there or the time is up. */
static uint64_t play(unsigned offset, unsigned ms)
{
	uint64_t t0 = stubd_test_ms;
	unsigned f = 0;
	uint8_t down[2] = { 0x7e, 0x7e }, up[2] = { 0, 0 }, out[2];	/* the handset idles with zeros */

	while (stubd_test_ms - t0 < ms && door_up(&s) && !s.door.shown) {
		if ((f + offset) % 2u == 0) {		/* a new pair, both ways */
			up[0] = up[1] = 0;
			if (hs.tx_n) {
				size_t n = hs.tx_n < 2u ? hs.tx_n : 2u;

				memcpy(up, hs.tx, n);
				hs.tx_n -= n;
				memmove(hs.tx, hs.tx + n, hs.tx_n);
			}
		}
		door_frame(&s, out, up);
		if ((f + offset) % 2u == 0) {
			down[0] = out[0];
		} else {
			down[1] = out[1];
			hs_rx(down, 2);
		}
		if (++f % 8u == 0) {
			stubd_test_ms++;
			door_tick(&s, stubd_test_ms);
		}
	}
	return stubd_test_ms - t0;
}

static void test_picture_arrives(void)
{
	unsigned offset;

	for (offset = 0; offset < 2u; offset++) {
		write_picture(12000);
		ringing();
		changed();
		CHECK(door_busy(&s) && !door_up(&s));
		CHECK_EQ(n_mails, 1u);
		CHECK_EQ(mails[0].prim, 0x0230);
		CHECK_EQ(mails[0].param[0], 2u);
		CHECK_EQ(mails[0].param[1], 0x4Fu);
		CHECK_EQ(mails[0].param[2], 2u);
		CHECK_EQ(mails[0].param[5], 2u);
		hs.bad_ok = 1;
		confirm();
		CHECK_EQ(mails[1].prim, 0x022D);
		CHECK(door_up(&s));
		CHECK(play(offset, 9000) < 4000);
		CHECK_EQ(hs.pictures, 1u);
		CHECK_EQ(hs.got_n, 12022u);
		CHECK(hs.got[22] == 0xff && hs.got[23] == 0xd8);
		CHECK_EQ(s.door.locked, 1);
		CHECK_EQ(hs.bad, offset);	/* only the first synchronisation, a frame off */
		/* it is shown, then the channel goes, and speech may be bound */
		CHECK_EQ(s.door.shown, 1);
		door_tick(&s, stubd_test_ms += 200);
		CHECK_EQ(mails[n_mails - 1u].prim, 0x0233);
		CHECK(door_busy(&s) && !door_up(&s));
		door_tick(&s, stubd_test_ms += 200);
		CHECK(!door_busy(&s));
		n_mails = 0;
		door_tick(&s, stubd_test_ms += 200);		/* once per call */
		CHECK_EQ(n_mails, 0u);
	}
}

static void test_answered_meanwhile(void)
{
	ringing();
	changed();
	door_tick(&s, stubd_test_ms += 499);
	CHECK(!door_up(&s));
	door_tick(&s, stubd_test_ms += 1);			/* no 0x0242 */
	door_tick(&s, stubd_test_ms += 1499);
	CHECK(!door_up(&s));
	door_tick(&s, stubd_test_ms += 1);			/* no {IWU-INFO} */
	CHECK(door_up(&s));
	(void)play(0, 300);
	CHECK(door_up(&s));
	n_mails = 0;
	s.base.main_link.link.cc.state = DECT_CC_ST_ACTIVE;
	door_tick(&s, stubd_test_ms);
	CHECK_EQ(n_mails, 1u);
	CHECK_EQ(mails[0].prim, 0x0233);
	CHECK(door_busy(&s));					/* speech waits */
	door_tick(&s, stubd_test_ms += 100);
	CHECK(!door_busy(&s));
	CHECK_EQ(hs.pictures, 0u);
}

/* The call rings in G.722: no change, the channel at once. */
static void test_wideband(void)
{
	struct dect_mail m = { .prim = 0x0242, .param_len = 4, .param = { 2, 0x41, 2, 0 } };

	write_picture(5000);
	ringing();
	s.base.main_link.link.cc.chosen_codec = DECT_CC_CODEC_G722;
	door_tick(&s, stubd_test_ms);
	door_tick(&s, stubd_test_ms);
	CHECK_EQ(s.base.main_link.link.cc.codec_change, 0u);
	CHECK_EQ(n_mails, 1u);
	CHECK_EQ(mails[0].prim, 0x0230);
	CHECK_EQ(mails[0].param[5], 2u);
	CHECK_EQ(door_confirmed(&s, &m), 1);
	door_tick(&s, stubd_test_ms);
	CHECK(door_up(&s));
	hs.bad_ok = 1;
	CHECK(play(1, 9000) < 3000);
	CHECK_EQ(hs.pictures, 1u);
}

/* Not ciphered yet: it waits. The change refused: no channel. Answered during the change: the speech has it. */
static void test_codec_change(void)
{
	struct dect_cc *cc = &s.base.main_link.link.cc;

	write_picture(100);
	ringing();
	s.base.main_link.link.mm.cipher_on = 0;
	door_tick(&s, stubd_test_ms);
	door_tick(&s, stubd_test_ms += 1000);
	CHECK_EQ(cc->codec_change, 0u);
	s.base.main_link.link.mm.cipher_on = 1;
	door_tick(&s, stubd_test_ms);
	CHECK_EQ(cc->codec_change, 1u);
	cc->codec_change = 0;
	door_tick(&s, stubd_test_ms);
	CHECK(!door_busy(&s));
	CHECK_EQ(n_mails, 0u);

	ringing();
	door_tick(&s, stubd_test_ms);
	door_tick(&s, stubd_test_ms);
	CHECK(door_busy(&s));
	cc->state = DECT_CC_ST_ACTIVE;
	CHECK(!door_busy(&s));
	door_tick(&s, stubd_test_ms);
	CHECK_EQ(cc->codec_change, 1u);
	CHECK_EQ(n_mails, 0u);
}

static void test_no_picture(void)
{
	/* none, too large, not a JPEG: the call rings without */
	unsigned k;

	for (k = 0; k < 3u; k++) {
		unlink(pic_file);
		if (k == 1u)
			write_picture(DECT_AVM_PICTURE_MAX + 1u);
		if (k == 2u) {
			FILE *f = fopen(pic_file, "wb");

			CHECK(f != NULL && fputs("<html>", f) >= 0);
			if (f)
				fclose(f);
		}
		ringing();
		door_tick(&s, stubd_test_ms);
		CHECK(!door_busy(&s));
		CHECK_EQ(n_mails, 0u);
	}
	/* no door call: nothing */
	write_picture(100);
	ringing();
	s.base.calls[0].door = 0;
	door_tick(&s, stubd_test_ms);
	CHECK(!door_busy(&s));
	unlink(pic_file);
}

/* -a doorget=: the program runs once for the call, its picture is sent; it fails, or hangs: no picture, and never the last one. */
static void test_fetch(void)
{
	static const char prog[] = "build/test_stubd_door.sh";
	static const char *const what[] = { "printf '\\377\\330new' > \"$1\"", "exit 1", "exec sleep 60" };
	unsigned k, i;

	for (k = 0; k < 3u; k++) {
		FILE *f = fopen(prog, "w");

		CHECK(f != NULL);
		if (!f)
			return;
		fprintf(f, "#!/bin/sh\n%s\n", what[k]);
		fclose(f);
		CHECK_EQ(chmod(prog, 0700), 0);
		write_picture(100);
		ringing();
		s.audio.door_get = prog;
		s.base.main_link.link.cc.state = DECT_CC_ST_CALL_PRESENT;	/* it does not ring yet */
		door_tick(&s, stubd_test_ms);
		CHECK(s.door.pid > 0);
		s.base.main_link.link.cc.state = DECT_CC_ST_RINGING;
		door_tick(&s, stubd_test_ms);
		for (i = 0; k < 2u && s.door.pid && i < 500u; i++) {
			(void)poll(NULL, 0, 10);
			door_tick(&s, stubd_test_ms);
		}
		if (k == 2u) {
			door_tick(&s, stubd_test_ms += 7999);
			CHECK(s.door.pid > 0);
			door_tick(&s, stubd_test_ms += 1);
			for (i = 0; s.door.pid && i < 500u; i++) {
				(void)poll(NULL, 0, 10);
				door_tick(&s, stubd_test_ms);
			}
		}
		CHECK_EQ(s.door.pid, 0);
		door_tick(&s, stubd_test_ms);
		CHECK_EQ(s.door.len, k ? 0u : 5u);
		CHECK_EQ(door_busy(&s), k == 0);
		if (k == 2u)
			continue;	/* 8 s on, it would be fetched anew */
		/* the same call, answered by the other handset: not fetched again */
		s.base.calls[0].id = 6;
		door_tick(&s, stubd_test_ms);
		CHECK_EQ(s.door.pid, 0);
	}
	unlink(prog);
	unlink(pic_file);
}

int main(void)
{
	test_picture_arrives();
	test_answered_meanwhile();
	test_codec_change();
	test_no_picture();
	test_fetch();
	test_wideband();
	return CHECK_DONE();
}
