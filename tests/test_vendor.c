// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Tests for src/libopendectcell/vendor/: the AVM module's messages. The byte
 * strings are observed (the handset's) or follow [CR 7490/A-0022] and
 * [CR 7490/A-0024] (ours).
 */
#include "check.h"
#include "../src/libopendectcell/dect_calls.h"
#include "../src/libopendectcell/dect_contacts.h"
#include "../src/libopendectcell/dect_iwu.h"
#include "../src/libopendectcell/vendor/dect_vendor.h"

#include <stdlib.h>
#include <string.h>

static const struct dect_vendor_ops *avm;

static size_t poll_at(struct dect_vendor_hs *v, uint64_t now, int acks, uint8_t *out)
{
	const char *what = NULL;
	size_t n = avm->poll(v, now, acks, out, 64, &what);

	CHECK((n != 0) == (what != NULL));
	return n;
}

/* the handset acknowledges our message `seq` */
static const char *ack(struct dect_vendor_hs *v, uint8_t seq)
{
	uint8_t m[] = { 0x63, 0x62, 0x7b, 0x06, 0x81, 0x0b, 0x74, 0x83, 0x01, seq };

	return avm->rx(v, m, sizeof(m));
}

static void test_registry(void)
{
	uint8_t d[16];

	CHECK(dect_vendor_ops_get(DECT_VENDOR_NONE) == NULL);
	CHECK(dect_vendor_ops_get(99) == NULL);
	avm = dect_vendor_ops_get(DECT_VENDOR_AVM);
	CHECK(avm == &dect_vendor_avm);
	CHECK_EQ(avm->announce(d, sizeof(d)), 9u);
	CHECK_EQ(avm->announce(d, 8), 0u);
}

static void test_start_screen_is_acknowledged(void)
{
	static const uint8_t in[] = { 0x63, 0x62, 0x7b, 0x08, 0x81, 0x0b, 0x74, 0x88, 0x03, 0xdf, 0x06, 0x00 };
	static const uint8_t want[] = { 0x63, 0x62, 0x7b, 0x06, 0x81, 0x0b, 0x74, 0x83, 0x01, 0xdf };
	struct dect_vendor_hs v;
	uint8_t out[64], m[sizeof(in)];
	unsigned i;

	memset(&v, 0, sizeof(v));
	v.due = DECT_VENDOR_DUE_NAME;
	CHECK(avm->rx(&v, in, sizeof(in)) != NULL);
	CHECK_EQ(poll_at(&v, 0, 1, out), sizeof(want));
	CHECK(memcmp(out, want, sizeof(want)) == 0);
	CHECK_EQ(poll_at(&v, 0, 1, out), 0u);		/* the name is not for this link */
	CHECK_EQ(v.due, DECT_VENDOR_DUE_NAME);
	/* more than the queue holds */
	for (i = 0; i < 10u; i++)
		(void)avm->rx(&v, in, sizeof(in));
	CHECK_EQ(v.n_ack, DECT_VENDOR_ACKS);
	/* another vendor's, a call's, a cut one */
	memset(&v, 0, sizeof(v));
	memcpy(m, in, sizeof(in));
	m[6] = 0x75;
	CHECK(avm->rx(&v, m, sizeof(m)) == NULL);
	memcpy(m, in, sizeof(in));
	m[0] = 0x03;
	CHECK(avm->rx(&v, m, sizeof(m)) == NULL);
	for (i = 0; i < sizeof(in); i++)
		(void)avm->rx(&v, in, i);
	CHECK_EQ(v.n_ack, 0u);
}

static void test_name_waits_for_its_acknowledgement(void)
{
	static const uint8_t want[] = { 0x63, 0x62, 0x7b, 0x0b, 0x81, 0x0b, 0x74, 0x82, 0x06, 0x01, 0x03, 'T', 'e', 's', 't' };
	static const uint8_t book[] = { 0x63, 0x62, 0x7b, 0x0c, 0x81, 0x0b, 0x74, 0x94, 0x07, 0x02, 0x7d, 0x04, 0x03, 0x85, 0x01, 0xac };
	struct dect_vendor_hs v;
	uint8_t out[64];

	memset(&v, 0, sizeof(v));
	strcpy(v.name, "Test");
	v.contacts = 172;
	dect_vendor_restart(&v, DECT_VENDOR_DUE_NAME | DECT_VENDOR_DUE_CONTACTS);
	CHECK_EQ(poll_at(&v, 0, 0, out), sizeof(want));
	CHECK(memcmp(out, want, sizeof(want)) == 0);
	CHECK_EQ(poll_at(&v, 19999, 0, out), 0u);
	CHECK(ack(&v, 0x55) != NULL);			/* not ours: still waiting */
	CHECK_EQ(poll_at(&v, 19999, 0, out), 0u);
	CHECK_EQ(poll_at(&v, 20000, 0, out), sizeof(want));	/* again, the same number */
	CHECK(memcmp(out, want, sizeof(want)) == 0);
	CHECK(ack(&v, 1) != NULL);
	CHECK_EQ(poll_at(&v, 20001, 0, out), sizeof(book));
	CHECK(memcmp(out, book, sizeof(book)) == 0);
	CHECK_EQ(dect_vendor_busy(&v), 1);
	CHECK_EQ(v.expect, 0u);
	(void)ack(&v, 2);
	CHECK_EQ(v.expect, 1u);				/* the handset may read the list now */
	CHECK_EQ(dect_vendor_busy(&v), 1);
	v.expect = 0;
	CHECK_EQ(dect_vendor_busy(&v), 0);
	CHECK_EQ(poll_at(&v, 90000, 0, out), 0u);
}

static void test_gives_up_after_four(void)
{
	struct dect_vendor_hs v;
	uint8_t out[64];
	unsigned i, sent = 0;

	memset(&v, 0, sizeof(v));
	dect_vendor_restart(&v, DECT_VENDOR_DUE_NAME);
	for (i = 0; i < 20u; i++)
		sent += poll_at(&v, i * 20000u, 0, out) != 0;
	CHECK_EQ(sent, 4u);
	CHECK_EQ(dect_vendor_busy(&v), 0);
}

static void test_name_is_latin1_and_19_long(void)
{
	static const uint8_t umlaut[] = { 0x03, 'K', 0xfc, 'c', 'h', 'e', ' ', '?', '!' };
	struct dect_vendor_hs v;
	uint8_t out[64];

	memset(&v, 0, sizeof(v));
	strcpy(v.name, "K\xc3\xbc" "che \xe2\x82\xac!");
	v.due = DECT_VENDOR_DUE_NAME;
	CHECK_EQ(poll_at(&v, 0, 0, out), 10u + sizeof(umlaut));
	CHECK(memcmp(out + 10, umlaut, sizeof(umlaut)) == 0);
	memset(&v, 0, sizeof(v));
	strcpy(v.name, "123456789012345678901234567890");
	v.due = DECT_VENDOR_DUE_NAME;
	CHECK_EQ(poll_at(&v, 0, 0, out), 10u + 1u + 19u);
}

static void test_counters_and_mailbox(void)
{
	static const uint8_t want[] = { 0x63, 0x62, 0x7b, 0x19, 0x81, 0x0b, 0x74, 0x81, 0x14, 0x01, 0x00, 0x01, 0x02, 0x02, 0xff,
		0x03, 0x00, 0x04, 0x00, 0x05, 0x00, 0x06, 0x00, 0x07, 0x00, 0x08, 0x00, 0x09, 0x00 };
	static const uint8_t none[] = { 0x63, 0x62, 0x7b, 0x07, 0x81, 0x0b, 0x74, 0x82, 0x02, 0x02, 0x0b };
	struct dect_vendor_hs v;
	uint8_t out[64];

	memset(&v, 0, sizeof(v));
	v.messages = 2;
	v.missed = 300;
	v.contacts = 1;
	dect_vendor_restart(&v, DECT_VENDOR_DUE_CONTACTS | DECT_VENDOR_DUE_MAILBOX | DECT_VENDOR_DUE_COUNTERS);
	CHECK_EQ(poll_at(&v, 0, 0, out), sizeof(want));
	CHECK(memcmp(out, want, sizeof(want)) == 0);
	(void)ack(&v, 1);
	CHECK_EQ(poll_at(&v, 1, 0, out), sizeof(none));
	CHECK(memcmp(out, none, sizeof(none)) == 0);
	v.mailbox = 1;
	CHECK_EQ(poll_at(&v, 20001, 0, out), sizeof(none));	/* again, with what is true now */
	CHECK_EQ(out[10], 0x07u);
	(void)ack(&v, 2);
	CHECK_EQ(v.due, DECT_VENDOR_DUE_CONTACTS);
}

static void test_hint_and_symbols(void)
{
	static const uint8_t news[] = { 0x63, 0x62, 0x7b, 0x07, 0x81, 0x0b, 0x74, 0x82, 0x02, 0x01, 0x09 };
	static const uint8_t symbols[] = { 0x63, 0x62, 0x7b, 0x08, 0x81, 0x0b, 0x74, 0x85, 0x03, 0x02, 0x08, 0x00 };
	struct dect_vendor_hs v;
	uint8_t out[64];

	memset(&v, 0, sizeof(v));
	v.missed = 1;
	dect_vendor_restart(&v, DECT_VENDOR_DUE_SYMBOLS | DECT_VENDOR_DUE_HINT);
	CHECK_EQ(poll_at(&v, 0, 0, out), sizeof(news));
	CHECK(memcmp(out, news, sizeof(news)) == 0);
	v.missed = 0;
	CHECK_EQ(poll_at(&v, 20000, 0, out), sizeof(news));	/* again, with what is true now */
	CHECK_EQ(out[10], 0x0au);
	(void)ack(&v, 1);
	CHECK_EQ(poll_at(&v, 20001, 0, out), sizeof(symbols));
	CHECK(memcmp(out, symbols, sizeof(symbols)) == 0);
	v.mailbox = 1;
	CHECK_EQ(poll_at(&v, 40001, 0, out), sizeof(symbols));
	CHECK_EQ(out[11], 0x01u);
	(void)ack(&v, 2);
	CHECK_EQ(dect_vendor_busy(&v), 0);
}

static void test_time(void)
{
	/* 2026-12-24 18:14:13 */
	static const uint8_t want[] = { 0x63, 0x62, 0x7b, 0x0a, 0x81, 0x0b, 0x74, 0x84, 0x05, 0x01, 0xf5, 0x60, 0x2d, 0x6b };
	struct dect_vendor_hs v;
	uint8_t out[64];

	memset(&v, 0, sizeof(v));
	dect_vendor_restart(&v, DECT_VENDOR_DUE_TIME);
	CHECK_EQ(poll_at(&v, 0, 0, out), 0u);		/* not known: not said */
	CHECK_EQ(dect_vendor_busy(&v), 0);
	v.due = DECT_VENDOR_DUE_TIME;
	v.clock = 0x6b2d60f5u;
	CHECK_EQ(poll_at(&v, 0, 0, out), sizeof(want));
	CHECK(memcmp(out, want, sizeof(want)) == 0);
}

/* the three contacts whose checksums [CR 7490/A-0025] works out */
static const struct dect_contacts *three(const char *annas)
{
	static struct dect_contacts c;
	static const char *const who[][2] = {
		{ "\303\204rmel", "\303\234te" }, { "Beispiel", "Bernd" }, { "Muster", "Anna" },
	};
	unsigned i;

	dect_contacts_init(&c);
	for (i = 0; i < 3u; i++) {
		strcpy(c.e[i].name, who[i][0]);
		strcpy(c.e[i].first, who[i][1]);
		c.order[i] = (uint16_t)i;
	}
	c.n = 3;
	if (annas) {
		c.e[2].n_numbers = 1;
		strcpy(c.e[2].numbers[0].digits, annas);
	}
	return &c;
}

static void test_book_sum(void)
{
	static const uint8_t none[] = { 0xce, 0x01, 0xd0, 0xc2 }, one[] = { 0x2a, 0x21, 0xf5, 0xf8 };
	uint8_t sum[4];

	avm->book_sum(three(NULL), sum);
	CHECK(memcmp(sum, none, 4) == 0);
	avm->book_sum(three("0301234567"), sum);
	CHECK(memcmp(sum, one, 4) == 0);
	avm->book_sum(three("0301234567#"), sum);
	CHECK(memcmp(sum, one, 4) == 0);
}

static int serve(struct dect_vendor_hs *v, const struct dect_contacts *c, const uint8_t *in, size_t n,
		 struct dect_iwu_service *act)
{
	memset(act, 0, sizeof(*act));
	return avm->service(v, c, in, n, act);
}

static void test_phonebook_service(void)
{
	static const uint8_t open[] = { 0x81, 0x0b, 0x74, 0x80, 0x01, 0x27 };
	static const uint8_t book[] = { 0x81, 0x0b, 0x74, 0x01, 0x03, 0x01, 0x01, 0x06, 0x80, 0x01, 0x45 };
	static const uint8_t other[] = { 0x81, 0x0b, 0x74, 0x04, 0x01, 0x00 };
	static const uint8_t keys[] = { 0x7b, 0x07, 0x81, 0x0b, 0x74, 0x1a, 0x02, 0x8a, 0xa1 };
	static const uint8_t leave[] = { 0x7b, 0x20, 0x81, 0x0b, 0x74, 0x1e, 0x01, 0x02, 0x1a, 0x18,
		0x82, 0x83, 0x84, 0x85, 0x86, 0x8b, 0x88, 0x89, 0x87, 0x80, 0x81, 0x9a, 0x30, 0x31, 0x32, 0x33,
		0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x2a, 0x23 };
	static const uint8_t whom[] = "\x28\x1a\x0c\x0a\x0a\x0a" "Anna Muster\x0a" "0301234567";
	static const uint8_t wanted[] = { 0x7b, 0x0a, 0x81, 0x0b, 0x74, 0x1b, 0x05, 0x87, 0x89, 0x82, 0x8c, 0xa2 };
	static const uint8_t back[] = { 0x7b, 0x06, 0x81, 0x0b, 0x74, 0x80, 0x01, 0x45 };
	uint8_t call[] = { 0x81, 0x0b, 0x74, 0x3f, 0x05, 0x02, 0x00, 0x30, 0x94, 0x80, 0x80, 0x01, 0x46 };
	uint8_t second[] = { 0x81, 0x0b, 0x74, 0x3f, 0x07, 0x02, 0x00, 0x30, 0x94, 0x80, 0x01, 0x00, 0x80, 0x01, 0x46 };
	const struct dect_contacts *c = three("0301234567");
	struct dect_vendor_hs v;
	struct dect_iwu_service act;
	size_t n;

	memset(&v, 0, sizeof(v));
	CHECK_EQ(serve(&v, c, open, sizeof(open), &act), 1);
	CHECK(!act.connect && !act.n_info && !act.number[0]);
	CHECK_EQ(serve(&v, c, book, sizeof(book), &act), 1);
	CHECK_EQ(act.connect, 1u);
	CHECK_EQ(serve(&v, c, other, sizeof(other), &act), 0);
	CHECK_EQ(serve(&v, c, call, sizeof(call), &act), 1);
	CHECK(strcmp(act.number, "0301234567") == 0);
	CHECK_EQ(act.n_info, 5u);
	CHECK(act.info_len[1] == 3u && memcmp(act.info[1], "\x28\x01\x0c", 3) == 0);
	CHECK(act.info_len[2] == sizeof(leave) && memcmp(act.info[2], leave, sizeof(leave)) == 0);
	CHECK(act.info_len[3] == 11u && act.info[3][4] == 0xfbu);
	CHECK(act.info_len[4] == sizeof(whom) - 1u && memcmp(act.info[4], whom, sizeof(whom) - 1u) == 0);
	CHECK(act.info_len[0] == sizeof(keys) && memcmp(act.info[0], keys, sizeof(keys)) == 0);
	call[5] = 0;				/* another place in the list: the name counts */
	CHECK_EQ(serve(&v, c, call, sizeof(call), &act), 1);
	CHECK(strcmp(act.number, "0301234567") == 0);
	CHECK_EQ(serve(&v, c, second, sizeof(second), &act), 1);	/* it has one number only */
	CHECK_EQ(act.number[0], 0);
	CHECK_EQ(v.due, 0u);
	call[9] = 0x86;				/* a key we do not serve: back to its phonebook */
	CHECK_EQ(serve(&v, c, call, sizeof(call), &act), 1);
	CHECK(!act.number[0] && act.n_info == 2u);
	CHECK(act.info_len[1] == sizeof(back) && memcmp(act.info[1], back, sizeof(back)) == 0);
	call[9] = 0x80;
	call[7] = 0x31;				/* nobody of that name: it has to read the list again */
	CHECK_EQ(serve(&v, c, call, sizeof(call), &act), 1);
	CHECK(!act.number[0] && act.n_info == 2u);
	CHECK_EQ(v.due, DECT_VENDOR_DUE_CONTACTS);
	CHECK_EQ(serve(&v, c, NULL, 0, &act), 1);	/* the far end answered */
	CHECK_EQ(act.n_info, 4u);
	CHECK(act.info_len[0] == 8u && act.info[0][5] == 0x1eu && act.info[0][7] == 6u);
	CHECK(act.info_len[1] == sizeof(wanted) && memcmp(act.info[1], wanted, sizeof(wanted)) == 0);
	call[7] = 0x30;
	call[9] = 0x8b;				/* its speaker key: the loudspeaker on once the far end answers */
	CHECK_EQ(serve(&v, c, call, sizeof(call), &act), 1);
	CHECK(act.n_info == 5u && act.number[0] && act.wideband);
	CHECK_EQ(serve(&v, c, NULL, 0, &act), 1);
	CHECK(act.n_info == 5u && act.info_len[4] == 10u);
	CHECK(memcmp(act.info[4], "\x7b\x08\x81\x0b\x74\x22\x03\x02\x10\x22", 10) == 0);
	call[9] = 0x80;
	call[7] = 0x31;
	CHECK_EQ(serve(&v, NULL, call, sizeof(call), &act), 1);
	CHECK_EQ(act.number[0], 0);
	for (n = 0; n < sizeof(call); n++) {	/* cut short: never read beyond */
		uint8_t *cut = malloc(n + 1u);

		memcpy(cut, call, n);
		(void)serve(&v, c, cut, n, &act);
		CHECK_EQ(act.number[0], 0);
		free(cut);
	}
}

static void test_contact_fields(void)
{
	static const uint8_t want[] = { ' ', 'A', 'n', 'n', 'a', ' ', 'M', 'u', 's', 't', 'e', 'r' };
	static const uint8_t numbers[] = { '0', '1', 0, '0', '2', 0 };
	static struct dect_contact e = { .name = "Muster", .first = "Anna", .n_numbers = 3,
		.numbers = { { 0, "01" }, { 0, "03*" }, { 0, "02#" } } };
	uint8_t out[64], props = 0x40;

	CHECK_EQ(avm->fields[avm->n_fields - 2u], 0x80u);
	CHECK_EQ(avm->field(&e, 0x81, &props, out, sizeof(out)), sizeof(numbers));
	CHECK(memcmp(out, numbers, sizeof(numbers)) == 0);
	CHECK_EQ(props, 0x40u);
	CHECK_EQ(avm->field(&e, 0x80, &props, out, sizeof(out)), sizeof(want));
	CHECK(memcmp(out, want, sizeof(want)) == 0);
	CHECK_EQ(props, 0x60u);					/* more than one number */
	e.n_numbers = 1;
	props = 0x40;
	CHECK_EQ(avm->field(&e, 0x80, &props, out, sizeof(want)), sizeof(want));
	CHECK_EQ(props, 0x40u);
	CHECK_EQ(avm->field(&e, 0x80, &props, out, sizeof(want) - 1u), 0u);	/* whole, or not at all */
	e.n_numbers = 0;
	CHECK_EQ(avm->field(&e, 0x81, &props, out, sizeof(out)), 0u);
	CHECK_EQ(avm->field(&e, 0x04, &props, out, sizeof(out)), 0u);
	e.melody = 3;
	CHECK_EQ(avm->field(&e, 0x04, &props, out, sizeof(out)), 1u);
	e.first[0] = '\0';
	CHECK_EQ(avm->field(&e, 0x80, &props, out, sizeof(out)), 7u);
	CHECK(memcmp(out + 1, "Muster", 6) == 0);
}

static void test_list_command_answers_with_a_title(void)
{
	static const uint8_t session[] = { 0x81 };
	static const uint8_t want[] = { 0x81, 0x81, 'T', 'e', 'l', 'e', 'f', 'o', 'n', 'b', 'u', 'c', 'h', 0 };
	struct dect_vendor_hs v;
	uint8_t out[32];

	memset(&v, 0, sizeof(v));
	CHECK_EQ(avm->list_command(&v, 0x80, session, 1, out, sizeof(out)), sizeof(want));
	CHECK(memcmp(out, want, sizeof(want)) == 0);
	CHECK_EQ(avm->list_command(&v, 0x82, session, 1, out, sizeof(out)), 0u);
	CHECK_EQ(avm->list_command(&v, 0x80, session, 0, out, sizeof(out)), 0u);
	CHECK_EQ(avm->list_command(&v, 0x80, session, 1, out, sizeof(want) - 1u), 0u);
}

static void test_locate_says_what_it_is(void)
{
	/* {LOCATE-REQUEST} with the C6's escape; the identity is made up */
	static const uint8_t in[] = {
		0x05, 0x54, 0x05, 0x07, 0x80, 0xa8, 0x03, 0x11, 0x22, 0x33, 0x44,
		0x7b, 0x19, 0x81, 0x0b, 0x74, 0x03, 0x04, 0x03, 0x08, 0x5e, 0x04, 0x01, 0x04, 0x01, 0x01,
		0x06, 0x04, 0x06, 0x02, 0x06, 0x00, 0x0a, 0x04, 0x01, 0x02, 0x03, 0x04,
	};
	struct dect_vendor_hs v;
	uint8_t out[64];

	memset(&v, 0, sizeof(v));
	CHECK(avm->rx(&v, in, sizeof(in)) != NULL);
	CHECK_EQ(v.hw, 0x0803u);
	CHECK_EQ(v.fw, 0x045eu);
	CHECK_EQ(v.book_sum_known, 1u);
	CHECK_EQ(v.book_sum[3], 4u);
	/* an old one has no list access: no notice */
	v.fw = 0x0431u;
	v.due = DECT_VENDOR_DUE_CONTACTS;
	CHECK_EQ(poll_at(&v, 0, 0, out), 0u);
	CHECK_EQ(dect_vendor_busy(&v), 0);
}

/* All display data of an action, one after the other; every message is whole and short enough. */
static size_t screen(const struct dect_iwu_service *act, uint8_t *out, size_t cap)
{
	size_t n = 0;
	unsigned i;

	for (i = 0; i < act->n_info; i++) {
		if (act->info[i][0] != 0x28)
			continue;
		CHECK(act->info[i][1] <= 59u && act->info_len[i] == act->info[i][1] + 2u);
		CHECK(n + act->info[i][1] <= cap);
		memcpy(out + n, act->info[i] + 2, act->info[i][1]);
		n += act->info[i][1];
	}
	return n;
}

static int has(const uint8_t *p, size_t n, const void *what, size_t k)
{
	size_t i;

	for (i = 0; i + k <= n; i++)
		if (!memcmp(p + i, what, k))
			return 1;
	return 0;
}

static int press(struct dect_vendor_hs *v, uint8_t key, struct dect_iwu_service *act)
{
	memset(act, 0, sizeof(*act));
	return avm->service_key(v, NULL, key, act);
}

/* The numbers of an entry of its phonebook, to choose one from. */
static void test_numbers_of_an_entry(void)
{
	uint8_t key[] = { 0x81, 0x0b, 0x74, 0x3f, 0x05, 0x00, 0x00, 0, 0, 0x83, 0x80, 0x01, 0x46 };
	static const uint8_t back[] = { 0x7b, 0x06, 0x81, 0x0b, 0x74, 0x80, 0x01, 0x45 };
	static const uint8_t opens[] = { 0x83, 0x89, 0x9a };
	static struct dect_contacts c;
	struct dect_contact e;
	struct dect_vendor_hs v;
	struct dect_iwu_service act;
	uint8_t scr[512];
	size_t n;
	unsigned i;

	dect_contacts_init(&c);
	memset(&e, 0, sizeof(e));
	strcpy(e.name, "Muster");
	strcpy(e.first, "Anna");
	e.n_numbers = 3;
	strcpy(e.numbers[0].digits, "0301234567");
	e.numbers[0].props = DECT_CONTACT_FIXED;
	strcpy(e.numbers[1].digits, "01701234567");
	e.numbers[1].props = DECT_CONTACT_MOBILE;
	strcpy(e.numbers[2].digits, "0307654321");
	e.numbers[2].props = DECT_CONTACT_WORK;
	CHECK(dect_contacts_put(&c, 0, &e) != 0);
	key[7] = 0x30;				/* "Anna Muster" */
	key[8] = 0x94;
	memset(&v, 0, sizeof(v));

	for (i = 0; i < sizeof(opens); i++) {	/* right, the key below the display, OK */
		key[9] = opens[i];
		CHECK_EQ(serve(&v, &c, key, sizeof(key), &act), 1);
		CHECK_EQ(act.number[0], 0);
		CHECK(v.screen && v.rows == 3u && v.top == 1u);
	}
	CHECK(has(act.info[1], act.info_len[1], "\x1e\x01\x07", 3));	/* every key to us */
	n = screen(&act, scr, sizeof(scr));
	CHECK(has(scr, n, "Anna Muster", 11));
	CHECK(has(scr, n, "\x01Privat 0301234567\x0d\x0a", 20));
	CHECK(has(scr, n, "\x01Mobil 01701234567\x0d\x0a", 20));
	CHECK(has(scr, n, "\x01" "Arbeit 0307654321\x0d\x0a", 20));
	CHECK(has(scr, n, "\x92\x02\x00\x0c\x92\x02\x01\x08\x92\x02\x02\x08", 12));
	CHECK(has(scr, n, "Anrufen", 7));

#define PRESS(k) (memset(&act, 0, sizeof(act)), avm->service_key(&v, &c, (k), &act))
	CHECK_EQ(PRESS(0x84), 1);		/* already the first */
	CHECK_EQ(act.n_info, 0u);
	CHECK_EQ(PRESS(0x85), 1);
	n = screen(&act, scr, sizeof(scr));
	CHECK(n == 8u && !memcmp(scr, "\x92\x02\x00\x08\x92\x02\x01\x0c", 8));
	CHECK_EQ(PRESS(0x85), 1);
	CHECK_EQ(PRESS(0x85), 1);		/* the last */
	CHECK_EQ(act.n_info, 0u);
	CHECK_EQ(PRESS(0x84), 1);
	CHECK_EQ(PRESS(0x80), 1);
	CHECK(!strcmp(act.number, "01701234567") && act.wideband && !v.screen);

	CHECK_EQ(serve(&v, &c, key, sizeof(key), &act), 1);
	CHECK_EQ(PRESS(0x88), 1);		/* back to its phonebook */
	CHECK(!v.screen && !act.release && act.n_info == 1u);
	CHECK(act.info_len[0] == sizeof(back) && !memcmp(act.info[0], back, sizeof(back)));
	CHECK_EQ(PRESS(0x88), 0);

	CHECK_EQ(serve(&v, &c, key, sizeof(key), &act), 1);
	CHECK_EQ(PRESS(0x81), 1);		/* on-hook */
	CHECK(act.release && !v.screen);

	CHECK_EQ(serve(&v, &c, key, sizeof(key), &act), 1);
	CHECK_EQ(dect_contacts_del(&c, v.marked), 0);	/* gone meanwhile */
	CHECK_EQ(PRESS(0x80), 1);
	CHECK(!act.number[0] && !v.screen && act.n_info == 1u);
#undef PRESS
}

/* The lists behind the keys for calls and messages ([CR 7490/A-0030 §2, §3]). */
static void test_call_lists(void)
{
	static const uint8_t all[] = { 0x81, 0x0b, 0x74, 0x01, 0x03, 0x01, 0x01, 0x06, 0x80, 0x01, 0x29 };
	static const uint8_t inbox[] = { 0x81, 0x0b, 0x74, 0x80, 0x01, 0x03 };
	static const uint8_t book[] = { 0x81, 0x0b, 0x74, 0x80, 0x01, 0x45 };
	static const uint8_t menu[] = { 0x81, 0x0b, 0x74, 0x1e, 0x01, 0x07, 0x1a, 0x02, 0x8a, 0xa1 };
	/* one missed call, today 14:05 */
	static const uint8_t one[] = "\x92\x02\xff\x02\x90\x12\x06\x1aHeute, 14:05 Uhr\x0c\x92\x02\x00\x0c"
				     "\x90\x0e\x01\x1b\x0a" "Anna Muster\x0d\x0a\x02"
				     "\x90\x08\x08\x1aZur\xfc" "ck\x90\x09\x0c\x1a" "Anrufen";
	static const uint8_t moved[] = "\x92\x02\x00\x08\x92\x02\x01\x0c\x92\x02\xff\x02\x90\x14\x06\x1aGestern, 09:07 Uhr";
	static struct dect_calls calls;
	uint8_t line[DECT_CALLS_TERMINALS] = { 0 }, out[600];
	struct dect_time t = { .year = 26, .month = 12, .day = 25, .hour = 14, .minute = 5 };
	struct dect_vendor_hs v;
	struct dect_iwu_service act;
	size_t n;
	unsigned i;

	memset(&v, 0, sizeof(v));
	CHECK_EQ(press(&v, 0x85, &act), 0);		/* no list: not ours */
	dect_calls_init(&calls);
	line[2] = 1;
	v.calls = &calls;
	v.tid = 2;
	v.clock = dect_time_seconds(&t) + 60u;

	/* nothing yet */
	CHECK_EQ(serve(&v, NULL, all, sizeof(all), &act), 1);
	CHECK(act.connect && act.connect_esc_len == sizeof(menu) && !memcmp(act.connect_esc, menu, sizeof(menu)));
	n = screen(&act, out, sizeof(out));
	CHECK(has(out, n, "\x90\x0d\x02Keine Anrufe\x0d\x0a", 17));
	CHECK(press(&v, 0x85, &act) == 1 && !act.n_info);
	CHECK(press(&v, 0x80, &act) == 1 && !act.number[0]);
	CHECK(press(&v, 0x88, &act) == 1 && act.release == 1u);
	CHECK_EQ(press(&v, 0x88, &act), 0);

	CHECK(dect_calls_add(&calls, DECT_CALLS_MISSED, "0301234567", "Anna Muster", &t, line));
	v.missed = 1;
	CHECK_EQ(serve(&v, NULL, all, sizeof(all), &act), 1);
	n = screen(&act, out, sizeof(out));
	CHECK(n == sizeof(one) - 1u && !memcmp(out, one, n));
	CHECK_EQ(dect_calls_missed_unread(&calls, 2, 1), 0u);	/* seen */
	CHECK_EQ(calls.missed_changed, 1u);
	CHECK(press(&v, 0x8b, &act) == 1 && !strcmp(act.number, "0301234567"));
	CHECK(act.wideband && v.speaker == 1u);
	CHECK_EQ(press(&v, 0x85, &act), 0);		/* a call now */

	/* eleven: the newest first, the marked line moves, then the list does */
	t.day = 24;
	t.hour = 9;
	t.minute = 7;
	dect_calls_init(&calls);
	for (i = 0; i < 10u; i++) {
		char nr[8] = "0300", name[33] = "Ein sehr langer Name, Nummer 0";

		nr[4] = (char)('0' + i);
		name[29] = nr[4];
		CHECK(dect_calls_add(&calls, 1u + i % 3u, nr, i % 2u ? name : "", &t, line));
	}
	t.day = 25;
	CHECK(dect_calls_add(&calls, DECT_CALLS_ACCEPTED, "110", "", &t, line));
	CHECK_EQ(serve(&v, NULL, all, sizeof(all), &act), 1);
	CHECK(act.n_info < DECT_IWU_SERVICE_INFO);
	CHECK_EQ(v.rows, 7u);
	CHECK(press(&v, 0x84, &act) == 1 && !act.n_info);	/* at the top */
	CHECK_EQ(press(&v, 0x85, &act), 1);
	n = screen(&act, out, sizeof(out));
	CHECK(n == sizeof(moved) - 1u && !memcmp(out, moved, n));
	for (i = 0; i < 5u; i++)
		CHECK_EQ(press(&v, 0x85, &act), 1);
	CHECK_EQ(v.top, 1u);
	CHECK_EQ(press(&v, 0x9c, &act), 1);			/* the eighth */
	CHECK_EQ(v.top, 2u);
	n = screen(&act, out, sizeof(out));
	CHECK(has(out, n, "\x0c\x92\x02\x00\x08", 5) && has(out, n, "\x92\x02\x06\x0c", 4));
	/* a call comes in above: the marked one stays the one that is dialled */
	i = v.marked;
	CHECK(dect_calls_add(&calls, DECT_CALLS_MISSED, "112", "", &t, line));
	CHECK(press(&v, 0x89, &act) == 1 && act.number[0]);
	CHECK(!strcmp(act.number, dect_calls_at(&calls, DECT_CALLS_ALL, 2, dect_calls_index(&calls, DECT_CALLS_ALL, 2, i))->number));
	/* gone meanwhile: from the first again */
	CHECK_EQ(serve(&v, NULL, all, sizeof(all), &act), 1);
	dect_calls_clear(&calls, DECT_CALLS_ALL, 2);
	CHECK(press(&v, 0x80, &act) == 1 && !act.number[0]);
	CHECK_EQ(press(&v, 0x85, &act), 1);
	n = screen(&act, out, sizeof(out));
	CHECK(has(out, n, "Keine Anrufe", 12));

	/* the inbox: straight to the missed calls, or a line for each kind */
	CHECK(dect_calls_add(&calls, DECT_CALLS_MISSED, "112", "", &t, line));
	v.missed = 1;
	v.messages = 0;
	CHECK_EQ(serve(&v, NULL, inbox, sizeof(inbox), &act), 1);
	CHECK_EQ(v.screen, DECT_CALLS_MISSED);
	CHECK(press(&v, 0x88, &act) == 1 && act.release);
	v.messages = 12;
	CHECK_EQ(serve(&v, NULL, inbox, sizeof(inbox), &act), 1);
	n = screen(&act, out, sizeof(out));
	CHECK(has(out, n, "Eingang", 7) && has(out, n, "Entgangene Rufe (1)", 19) && has(out, n, "Nachrichten (12)", 16));
	CHECK(press(&v, 0x85, &act) == 1 && act.n_info);
	CHECK(press(&v, 0x89, &act) == 1 && !act.n_info);		/* messages: nothing to show */
	CHECK(press(&v, 0x84, &act) == 1 && act.n_info);
	CHECK_EQ(press(&v, 0x9a, &act), 1);
	CHECK_EQ(v.screen, DECT_CALLS_MISSED);
	CHECK(press(&v, 0x88, &act) == 1 && !act.release && act.n_info);	/* one level up */
	CHECK(press(&v, 0x81, &act) == 1 && act.release);
	v.missed = v.messages = 0;
	CHECK_EQ(serve(&v, NULL, inbox, sizeof(inbox), &act), 1);
	n = screen(&act, out, sizeof(out));
	CHECK(has(out, n, "Keine neuen Ereignisse", 22));
	/* the phonebook over it: its keys are the handset's own */
	CHECK_EQ(serve(&v, NULL, book, sizeof(book), &act), 1);
	CHECK_EQ(press(&v, 0x85, &act), 0);
	v.calls = NULL;
	CHECK_EQ(serve(&v, NULL, all, sizeof(all), &act), 1);
	CHECK(press(&v, 0x85, &act) == 1 && press(&v, 0x89, &act) == 1);
}

int main(void)
{
	test_registry();
	test_start_screen_is_acknowledged();
	test_name_waits_for_its_acknowledgement();
	test_gives_up_after_four();
	test_name_is_latin1_and_19_long();
	test_locate_says_what_it_is();
	test_list_command_answers_with_a_title();
	test_hint_and_symbols();
	test_time();
	test_counters_and_mailbox();
	test_contact_fields();
	test_book_sum();
	test_phonebook_service();
	test_numbers_of_an_entry();
	test_call_lists();
	return CHECK_DONE();
}
