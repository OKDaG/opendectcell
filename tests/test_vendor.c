// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Tests for src/libopendectcell/vendor/: the AVM module's messages. The byte
 * strings are observed (the handset's) or follow [CR 7490/A-0022] and
 * [CR 7490/A-0024] (ours).
 */
#include "check.h"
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
	call[9] = 0x83;				/* a key we do not serve: back to its phonebook */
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
	return CHECK_DONE();
}
