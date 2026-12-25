/* SPDX-License-Identifier: GPL-2.0-or-later */
/*
 * The handset's end of the AVM data channel, for the tests: hs_rx() takes the
 * base's octets, the answers lie in hs.tx. After [CR 7490/A-0029 §1.3-§1.5, §4].
 * Include it after check.h and vendor_avm_data.h.
 */
#include <string.h>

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
	int      bad_ok;		/* a frame with a wrong checksum may come */
	unsigned bad;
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
	if (hs.bad_ok && dect_avm_data_crc(f, n) != (f[n] << 8 | f[n + 1])) {
		hs.bad++;		/* as any receiver does */
		return;
	}
	CHECK_EQ(dect_avm_data_crc(f, n), (f[n] << 8 | f[n + 1]));
	if (f[5] & 0x40) {
		uint8_t a[10] = { 0, 0, f[0], f[1], 0, 0x48, 0x8a, 0xe9, 0xaa, 0x55 };

		hs.seq = 0x12FE;		/* not fixed ([CR 7490/A-0031 §A.3]) */
		a[0] = 0xFE;
		a[1] = 0x12;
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
