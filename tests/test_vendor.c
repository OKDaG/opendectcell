// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Tests for src/libopendectcell/vendor/: the AVM module's messages. The byte
 * strings are observed (the handset's) or follow [CR 7490/A-0022] and
 * [CR 7490/A-0024] (ours).
 */
#include "check.h"
#include "../src/libopendectcell/dect_contacts.h"
#include "../src/libopendectcell/vendor/dect_vendor.h"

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

static void test_contact_fields(void)
{
	static const uint8_t want[] = { 0x00, 'A', 'n', 'n', 'a', ' ', 'M', 'u', 's', 't', 'e', 'r' };
	static struct dect_contact e = { .name = "Muster", .first = "Anna" };
	uint8_t out[64];

	CHECK_EQ(avm->fields[avm->n_fields - 2u], 0x80u);
	CHECK_EQ(avm->field(&e, 0x80, out, sizeof(out)), sizeof(want));
	CHECK(memcmp(out, want, sizeof(want)) == 0);
	CHECK_EQ(avm->field(&e, 0x80, out, sizeof(want)), sizeof(want));
	CHECK_EQ(avm->field(&e, 0x80, out, sizeof(want) - 1u), 0u);	/* whole, or not at all */
	CHECK_EQ(avm->field(&e, 0x81, out, sizeof(out)), 0u);
	CHECK_EQ(avm->field(&e, 0x04, out, sizeof(out)), 0u);
	e.melody = 3;
	CHECK_EQ(avm->field(&e, 0x04, out, sizeof(out)), 1u);
	e.first[0] = '\0';
	CHECK_EQ(avm->field(&e, 0x80, out, sizeof(out)), 7u);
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
	test_time();
	test_contact_fields();
	return CHECK_DONE();
}
