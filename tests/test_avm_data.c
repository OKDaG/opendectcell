// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Tests for src/libopendectcell/vendor/vendor_avm_data.c. The frames are the
 * worked examples of [CR 7490/A-0029 §1.4]; the handset is played by the
 * test, after the same record.
 */
#include "check.h"
#include "../src/libopendectcell/vendor/vendor_avm_data.h"

#include <stdlib.h>
#include <string.h>

static uint8_t jpeg[DECT_AVM_PICTURE_MAX];

static const struct dect_avm_picture pic = { 1, 240, 253, jpeg, 3000 };

/* the test's handset */
static struct {
	uint8_t  in[4096];		/* a frame of the base, without its stuffing */
	size_t   n;
	int      esc;
	uint16_t seq, base;		/* its last frame, the base's */
	uint8_t  got[20000];		/* the picture command's payload */
	size_t   got_n, total;
	unsigned pictures, deletes, frames, drop;	/* drop: every n-th of the base's frames is lost */
	uint16_t space, ids[4], n_ids;
	uint8_t  verdict;
	uint8_t  tx[4096];
	size_t   tx_n;
} hs;

static void say(const uint8_t *p, size_t n)
{
	hs.tx_n += dect_avm_data_frame(hs.tx + hs.tx_n, sizeof(hs.tx) - hs.tx_n, p, n);
}

static void say_ack(void)
{
	uint8_t f[6] = { (uint8_t)hs.seq, (uint8_t)(hs.seq >> 8), (uint8_t)hs.base, (uint8_t)(hs.base >> 8), 0, 0x08 };

	say(f, sizeof(f));
}

static void say_cmd(uint8_t cmd, const uint8_t *p, size_t n)
{
	uint8_t f[64] = { 0 };

	hs.seq++;
	f[0] = (uint8_t)hs.seq;
	f[1] = (uint8_t)(hs.seq >> 8);
	f[6] = cmd;
	f[10] = (uint8_t)n;
	memcpy(f + 12, p, n);
	say(f, 12 + n);
}

static void hs_frame(void)
{
	const uint8_t *f = hs.in;
	uint16_t seq = (uint16_t)(f[0] | f[1] << 8);
	unsigned cmd = f[6] | f[7] << 8;
	size_t n = hs.n - 2;

	if (hs.n < 8 || (hs.drop && ++hs.frames % hs.drop == 0))
		return;
	CHECK_EQ(dect_avm_data_crc(f, n), (f[n] << 8 | f[n + 1]));
	if (f[5] & 0x40) {
		uint8_t a[10] = { 0, 0, f[0], f[1], 0, 0x48, 0x8a, 0xe9, 0xaa, 0x55 };

		hs.seq = 1;
		a[0] = 1;
		hs.base = seq;
		say(a, sizeof(a));
		return;
	}
	if (n < 12)
		return;
	if (seq != (uint16_t)(hs.base + 1)) {
		say_ack();
		return;
	}
	hs.base = seq;
	say_ack();
	CHECK_EQ(f[4], 2u);			/* its number, in every command */
	if ((cmd & 0xfff) == 1) {
		if (!(cmd & 0x1000)) {
			hs.got_n = 0;
			hs.total = (size_t)(f[10] | f[11] << 8);
			CHECK_EQ(f[8], 1u);
		}
		CHECK(n - 12 <= 1012);
		memcpy(hs.got + hs.got_n, f + 12, n - 12);
		hs.got_n += n - 12;
		if (hs.got_n == hs.total) {
			uint8_t st[6] = { 1, 0, hs.got[0], hs.got[1], hs.verdict, 0 };

			hs.pictures++;
			say_cmd(6, st, sizeof(st));
		}
	} else if (cmd == 7) {
		uint8_t sp[2] = { (uint8_t)hs.space, (uint8_t)(hs.space >> 8) };

		say_cmd(8, sp, 2);
	} else if (cmd == 2) {
		uint8_t l[8];
		unsigned k;

		for (k = 0; k < hs.n_ids; k++) {
			l[2 * k] = (uint8_t)hs.ids[k];
			l[2 * k + 1] = (uint8_t)(hs.ids[k] >> 8);
		}
		say_cmd(3, l, 2u * hs.n_ids);
	} else if (cmd == 4) {
		uint8_t st[6] = { 4, 0, f[8], f[9], 1, 0 };

		hs.deletes++;
		say_cmd(6, st, sizeof(st));
	} else {
		CHECK(0);
	}
}

static void hs_rx(const uint8_t *p, size_t n)
{
	while (n--) {
		uint8_t c = *p++;

		if (c == 0x7e) {
			if (hs.n)
				hs_frame();
			hs.n = 0;
			hs.esc = 0;
		} else if (c == 0x7d) {
			hs.esc = 1;
		} else {
			CHECK(c != 0x11 && c != 0x13);
			CHECK(hs.n < sizeof(hs.in));
			hs.in[hs.n++] = hs.esc ? c ^ 0x20 : c;
			hs.esc = 0;
		}
	}
}

/* 64 kbit/s both ways, 10 ms at a time. The time it took. */
static uint64_t run(struct dect_avm_data *d, uint64_t limit)
{
	uint64_t now;
	uint8_t b[80];

	for (now = 0; now < limit && d->state != DECT_AVM_DATA_DONE && d->state != DECT_AVM_DATA_FAILED; now += 10) {
		size_t n = hs.tx_n < sizeof(b) ? hs.tx_n : sizeof(b);

		dect_avm_data_tx(d, b, sizeof(b), now);
		hs_rx(b, sizeof(b));
		memset(b, 0x7e, sizeof(b));
		memcpy(b, hs.tx, n);
		hs.tx_n -= n;
		memmove(hs.tx, hs.tx + n, hs.tx_n);
		dect_avm_data_rx(d, b, sizeof(b), now);
	}
	return now;
}

static void test_examples(void)
{
	static const uint8_t sync[] = { 0x7e, 0, 0, 0, 0, 0, 0x40, 0x8a, 0xe9, 0xaa, 0x55, 0x8a, 0x60, 0x7e };
	static const uint8_t reply[] = { 0x7e, 1, 0, 0, 0, 0, 0x48, 0x8a, 0xe9, 0xaa, 0x55, 0xfc, 0x67, 0x7e };
	static const uint8_t then[] = { 0x7e, 0, 0, 1, 0, 0, 8, 0x9c, 0x95, 0x7e,
		0x7e, 1, 0, 0, 0, 1, 0, 7, 0, 0, 0, 0, 0, 0xfc, 0x26, 0x7e, 0x7e };
	struct dect_avm_data d;
	uint8_t b[64];

	CHECK_EQ(dect_avm_data_crc((const uint8_t *)"123456789", 9), 0xab3au);
	CHECK_EQ(dect_avm_data_start(&d, 1, 0, &pic, 0), 0);
	dect_avm_data_tx(&d, b, sizeof(sync), 0);
	CHECK(memcmp(b, sync, sizeof(sync)) == 0);
	dect_avm_data_tx(&d, b, 8, 100);		/* nothing to say: flags */
	CHECK(b[0] == 0x7e && b[7] == 0x7e);
	dect_avm_data_rx(&d, reply, sizeof(reply), 110);
	CHECK_EQ(d.state, DECT_AVM_DATA_SPACE);
	dect_avm_data_tx(&d, b, sizeof(then), 120);
	CHECK(memcmp(b, then, sizeof(then)) == 0);
}

static void test_refuses_what_cannot_be_sent(void)
{
	struct dect_avm_picture p = pic;
	struct dect_avm_data d;

	p.len = DECT_AVM_PICTURE_MAX + 1u;
	CHECK_EQ(dect_avm_data_start(&d, 1, 0, &p, 0), -1);
	CHECK_EQ(d.state, DECT_AVM_DATA_CLOSED);
	p = pic;
	p.id = 0x8000;
	CHECK_EQ(dect_avm_data_start(&d, 1, 0, &p, 0), -1);
}

static void fresh(void)
{
	memset(&hs, 0, sizeof(hs));
	hs.space = 60000;
}

static void test_picture(void)
{
	static const uint8_t head[22] = { 1, 0, 1, 0, 0, 0, 0xf0, 0, 0xfd, 0, 2, 0, 0xb8, 0x0b };
	struct dect_avm_data d;

	fresh();
	CHECK_EQ(dect_avm_data_start(&d, 2, 0xfffe, &pic, 0), 0);	/* the numbers wrap */
	CHECK(run(&d, 5000) < 1000);
	CHECK_EQ(d.state, DECT_AVM_DATA_DONE);
	CHECK_EQ(hs.pictures, 1u);
	CHECK_EQ(hs.deletes, 0u);
	CHECK_EQ(hs.got_n, 3022u);
	CHECK(memcmp(hs.got, head, sizeof(head)) == 0);
	CHECK(memcmp(hs.got + 22, jpeg, pic.len) == 0);
	CHECK_EQ(d.again, 0u);
}

static void test_loss(void)
{
	struct dect_avm_picture p = pic;
	struct dect_avm_data d;

	fresh();
	hs.drop = 4;
	p.len = DECT_AVM_PICTURE_MAX;
	CHECK_EQ(dect_avm_data_start(&d, 2, 7, &p, 0), 0);
	(void)run(&d, 60000);
	CHECK_EQ(d.state, DECT_AVM_DATA_DONE);
	CHECK(d.again > 0);
	CHECK_EQ(hs.pictures, 1u);
	CHECK_EQ(hs.got_n, 22u + p.len);
	CHECK(memcmp(hs.got + 22, jpeg, p.len) == 0);
}

static void test_makes_room(void)
{
	struct dect_avm_data d;

	fresh();
	hs.space = 100;
	hs.n_ids = 3;
	hs.ids[0] = 5;
	hs.ids[1] = 0xfffa;			/* built in: stays */
	hs.ids[2] = 6;
	CHECK_EQ(dect_avm_data_start(&d, 2, 0, &pic, 0), 0);
	(void)run(&d, 9000);
	CHECK_EQ(d.state, DECT_AVM_DATA_DONE);
	CHECK_EQ(hs.deletes, 2u);
	/* room enough: only the one with our number goes */
	fresh();
	hs.n_ids = 2;
	hs.ids[0] = 5;
	hs.ids[1] = 1;
	CHECK_EQ(dect_avm_data_start(&d, 2, 0, &pic, 0), 0);
	(void)run(&d, 9000);
	CHECK_EQ(d.state, DECT_AVM_DATA_DONE);
	CHECK_EQ(hs.deletes, 1u);
}

static void test_failures(void)
{
	struct dect_avm_data d;
	uint64_t now;
	uint8_t b[80];

	fresh();
	hs.verdict = 3;
	CHECK_EQ(dect_avm_data_start(&d, 2, 0, &pic, 0), 0);
	(void)run(&d, 9000);
	CHECK_EQ(d.state, DECT_AVM_DATA_FAILED);
	CHECK(d.why != NULL);
	/* no one there: seven times, then no more */
	CHECK_EQ(dect_avm_data_start(&d, 2, 0, &pic, 0), 0);
	for (now = 0; now < 5000 && d.state == DECT_AVM_DATA_SYNC; now += 10)
		dect_avm_data_tx(&d, b, sizeof(b), now);
	CHECK_EQ(d.state, DECT_AVM_DATA_FAILED);
	CHECK(now >= 1750 && now < 2000);
	CHECK_EQ(d.tries, 7u);
}

/* The other side is radio: anything may come. */
static void test_noise(void)
{
	struct dect_avm_data d;
	unsigned k, i;
	uint8_t b[256];

	srand(7490);
	for (k = 0; k < 3000; k++) {
		if (k % 50 == 0) {
			CHECK_EQ(dect_avm_data_start(&d, 2, 0, &pic, k), 0);
			d.state = (enum dect_avm_data_state)(DECT_AVM_DATA_SYNC + k / 50 % 5);
		}
		if (k & 1) {			/* a sound frame around nonsense */
			uint8_t f[100];
			size_t n = (size_t)(rand() % (int)sizeof(f));

			for (i = 0; i < n; i++)
				f[i] = (uint8_t)(rand() % 9);
			if (n > 1) {
				f[0] = (uint8_t)(d.peer + 1u);
				f[1] = (uint8_t)((d.peer + 1u) >> 8);
			}
			n = dect_avm_data_frame(b, sizeof(b), f, n);
			dect_avm_data_rx(&d, b, n, k);
		} else {
			for (i = 0; i < sizeof(b); i++)
				b[i] = rand() % 20 ? (uint8_t)rand() : 0x7e;
			dect_avm_data_rx(&d, b, sizeof(b), k);
		}
		dect_avm_data_tx(&d, b, sizeof(b), k);
	}
	for (k = 0; k < 40; k++) {		/* a frame without an end */
		memset(b, 0x55, sizeof(b));
		dect_avm_data_rx(&d, b, sizeof(b), 9000);
	}
	CHECK(d.in_n <= sizeof(d.in));
}

int main(void)
{
	size_t k;

	for (k = 0; k < sizeof(jpeg); k++)
		jpeg[k] = (uint8_t)(k * 7u + (k >> 8));
	test_examples();
	test_refuses_what_cannot_be_sent();
	test_picture();
	test_loss();
	test_makes_room();
	test_failures();
	test_noise();
	return CHECK_DONE();
}
