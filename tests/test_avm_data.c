// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Tests for src/libopendectcell/vendor/vendor_avm_data.c. The frames are the
 * worked examples of [CR 7490/A-0029 §1.4]; the handset is played by
 * avm_handset.h, after the same record.
 */
#include "check.h"
#include "../src/libopendectcell/vendor/vendor_avm_data.h"

#include <stdlib.h>
#include <string.h>

#include "avm_handset.h"

static uint8_t jpeg[DECT_AVM_PICTURE_MAX];

static const struct dect_avm_picture pic = { 1, 240, 253, jpeg, 3000 };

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
	/* room enough: nothing goes, and a number it has is not used again */
	fresh();
	hs.n_ids = 2;
	hs.ids[0] = 5;
	hs.ids[1] = 1;
	CHECK_EQ(dect_avm_data_start(&d, 2, 0, &pic, 0), 0);
	(void)run(&d, 9000);
	CHECK_EQ(d.state, DECT_AVM_DATA_DONE);
	CHECK_EQ(hs.deletes, 0u);
	CHECK_EQ(d.pic.id, 2u);
	CHECK_EQ(hs.got[0], 2u);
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
	/* no one there: for 6 s, then no more */
	CHECK_EQ(dect_avm_data_start(&d, 2, 0, &pic, 0), 0);
	for (now = 0; now < 9000 && d.state == DECT_AVM_DATA_SYNC; now += 10)
		dect_avm_data_tx(&d, b, sizeof(b), now);
	CHECK_EQ(d.state, DECT_AVM_DATA_FAILED);
	CHECK(now >= 6000 && now < 6500);
	CHECK_EQ(d.tries, 40u);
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
