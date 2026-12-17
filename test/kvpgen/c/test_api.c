/*
 * test_api.c - exercises the C code kvpack generates from test/kvpgen/api.kvp:
 * the canonical replies shared with the Go and Harbour tests, built in an
 * arena, written and read back, plus missing fields, nulls and error replies.
 */
#define _CRT_SECURE_NO_WARNINGS     /* sprintf, for MSVC */

#include "api_kvp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond) \
    do { if (!(cond)) { failures++; printf("%s:%d: FAILED: %s\n", __FILE__, __LINE__, #cond); } } while (0)

/* text_is says whether a field holds that text, in the buffer it refers to. */
static int text_is(const kvp_buffer *b, const kvp_text_st *t, const char *s)
{
    const uint8_t *p = kvp_st_ptr(b, t);
    size_t n = strlen(s);
    return !t->null && t->size == n && (n == 0 || (p && memcmp(p, s, n) == 0));
}

static int utf8_is(const kvp_utf8 *t, const char *s)
{
    return t->len == strlen(s) && memcmp(t->p, s, t->len) == 0;
}

/* The canonical reply (see canonicalReplyHex in test/kvpgen/kvpgen_test.go). */
/* In pieces: C89 caps a string literal at 509 characters. */
static const char *const canonical_hex[] = {
    "4b56500201000000050000009001000078599d4c000000000100040003000000616e6e00000000000200030008000000",
    "00f153650000000005000600280000004b565002650000000100000010000000376ccbfd000000000100040002000000",
    "646900000000000004000600880000004b56500264000000050000007000000092b556d3000000000100010004000000",
    "07000000000000000200040001000000610000000000000007000600280000004b565002650000000100000010000000",
    "8a507458000000000100040002000000626f000000000000060001000400000001000000000000000600010004000000",
    "020000000000000004000600a80000004b5650026400000007000000900000001f0e9899000000000100010004000000",
    "080000000000000002000400010000006200000000000000030002000800000005000000000000000700060028000000",
    "4b565002650000000100000010000000e0f9d09000000000010004000200000063790000000000000800070001000000",
    "0100000000000000090008000800000000000000000004400a000900080000003230323631313131",
    NULL
};

static int nibble(char c)
{
    return c <= '9' ? c - '0' : c - 'a' + 10;
}

static size_t unhex(const char *const *parts, uint8_t *out)
{
    size_t n = 0;
    const char *s;
    for (; *parts; parts++)
        for (s = *parts; s[0] && s[1]; s += 2)
            out[n++] = (uint8_t)(nibble(s[0]) << 4 | nibble(s[1]));
    return n;
}

static void test_write_canonical(void)
{
    uint8_t want[512], *buf;
    size_t nwant = unhex(canonical_hex, want), len = 0, n;
    kvp_buffer a;
    api_login_reply r;
    api_event ev;

    /* everything of variable size goes into the arena; the structs are ours */
    kvp_buffer_init(&a, malloc, free, 0, 0);
    memset(&r, 0, sizeof r);
    CHECK(kvp_set_text(&a, &r.name, "ann") == KVP_OK);
    r.expires.value = 1700000000;
    kvp_set_text(&a, &r.owner.value.name, "di");
    r.owner.has = 1;

    /* a record element is a struct of its own, its lists filled before it is added */
    memset(&ev, 0, sizeof ev);
    ev.id.value = 7;
    kvp_set_text(&a, &ev.title, "a");
    kvp_set_text(&a, &ev.who.value.name, "bo");
    CHECK(api_event_add_codes(&a, &ev, 1) == KVP_OK);
    CHECK(api_event_add_codes(&a, &ev, 2) == KVP_OK);
    CHECK(ev.codes.count == 2);
    CHECK(api_login_reply_add_events(&a, &r, &ev) == KVP_OK);

    memset(&ev, 0, sizeof ev);
    ev.id.value = 8;
    kvp_set_text(&a, &ev.title, "b");
    ev.big.value = 5;
    kvp_set_text(&a, &ev.who.value.name, "cy");
    ev.active.value = 1;
    ev.score.value = 2.5;
    ev.day.value = 20261111;
    CHECK(api_login_reply_add_events(&a, &r, &ev) == KVP_OK);
    CHECK(r.events.count == 2);

    /* the size is known before the message is written: the buffer is exact */
    n = api_login_reply_size(&r, &a);
    CHECK(n == nwant);
    buf = (uint8_t *)malloc(n);
    CHECK(buf != NULL);
    if (buf) {
        CHECK(api_login_reply_encode(&r, &a, buf, n, &len) == KVP_OK);
        CHECK(len == nwant && memcmp(buf, want, nwant) == 0);
        CHECK(api_login_reply_encode(&r, &a, buf, n - 1, &len) == KVP_E_FULL);
        free(buf);
    }
    kvp_buffer_free(&a);
}

static void test_read_canonical(void)
{
    uint8_t bytes[512];
    size_t n = unhex(canonical_hex, bytes);
    kvp_buffer b;
    api_login_reply r;
    api_event ev;
    kvp_item it;
    int32_t code;
    int count = 0;

    /* the bytes received are the buffer: nothing is copied */
    kvp_buffer_wrap(&b, bytes, n);
    CHECK(api_login_reply_decode(&b, &r) == KVP_OK);
    CHECK(text_is(&b, &r.name, "ann"));
    CHECK(kvp_st_ptr(&b, &r.name) >= bytes && kvp_st_ptr(&b, &r.name) < bytes + n);
    CHECK(r.expires.value == 1700000000);
    CHECK(r.level.value == 0 && r.level.null == 0);
    CHECK(r.owner.has == 1 && r.owner.null == 0 && text_is(&b, &r.owner.value.name, "di"));
    CHECK(r.events.count == 2);

    memset(&it, 0, sizeof it);
    while (api_login_reply_events(&b, &r, &it, &ev) == KVP_OK) {
        count++;
        if (count == 1) {
            kvp_item ci;
            int ncodes = 0;
            CHECK(ev.id.value == 7 && text_is(&b, &ev.title, "a") && ev.big.value == 0);
            CHECK(text_is(&b, &ev.who.value.name, "bo"));
            CHECK(ev.blob.size == 0 && kvp_st_ptr(&b, &ev.blob) == NULL && ev.raw.size == 0);
            CHECK(ev.active.value == 0 && ev.score.value == 0 && ev.day.value == 0);
            CHECK(ev.codes.count == 2);
            memset(&ci, 0, sizeof ci);
            while (api_event_codes(&b, &ev, &ci, &code) == KVP_OK)
                CHECK(code == ++ncodes);
            CHECK(ncodes == 2);
        } else {
            CHECK(ev.id.value == 8 && text_is(&b, &ev.title, "b") && ev.big.value == 5);
            CHECK(text_is(&b, &ev.who.value.name, "cy"));
            CHECK(ev.active.value == 1 && ev.score.value == 2.5 && ev.day.value == 20261111);
            CHECK(ev.codes.count == 0);
        }
    }
    CHECK(count == 2);
}

/* The canonical query reply (see canonicalQueryHex in kvpgen_test.go): a
 * nullable field sent as a null, an optional nullable one that is null and
 * so left out, a record and a tupleset (id int32, name text) with the
 * tuples 1, "Ana" and 2, null. */
static const char *const query_hex[] = {
    "4b5650020300000006000000c00000001f313447000000000100010004000000070000000000000002000a00000000000400",
    "0600280000004b565002650000000100000010000000376ccbfd000000000100040002000000646900000000000005000b00",
    "2800000002000000000000000100020000000000696400000000000004000400000000006e616d650000000005000c002000",
    "0000010001000400000001000000000000000200040003000000416e61000000000005000c00180000000100010004000000",
    "020000000000000002000a0000000000",
    NULL
};

static void test_query(void)
{
    uint8_t want[256], buf[256];
    size_t nwant = unhex(query_hex, want), len = 0;
    kvp_buffer a, b;
    kvp_writer w, wdef;
    kvp_message m;
    kvp_tupledef def;
    api_query_reply r;
    kvp_field fd;
    kvp_item it, f;
    kvp_utf8 t;
    int32_t id = 0;
    int n = 0;

    /* build: the fields, and the tupleset straight on its member */
    kvp_buffer_init(&a, malloc, free, 0, 0);
    memset(&r, 0, sizeof r);
    r.code.value = 7;
    kvp_set_text(&a, &r.note, "ignored");
    r.note.null = 1;                            /* null wins over the value */
    r.limit.value = 5;
    r.limit.null = 1;                           /* optional nullable: a null is left out */
    kvp_set_text(&a, &r.author.value.name, "di");
    CHECK(kvp_tupleset_field(&a, &r.rows, KVP_INT32, "id", NULL, 0) == KVP_OK);
    CHECK(kvp_tupleset_field(&a, &r.rows, KVP_TEXT, "name", NULL, 0) == KVP_OK);
    CHECK(kvp_tupleset_begin(&a, &r.rows) == KVP_OK);
    kvp_tupleset_int32(&a, &r.rows, 1);
    kvp_tupleset_text(&a, &r.rows, "Ana");
    CHECK(kvp_tupleset_end(&a, &r.rows) == KVP_OK);
    CHECK(kvp_tupleset_begin(&a, &r.rows) == KVP_OK);
    kvp_tupleset_int32(&a, &r.rows, 2);
    kvp_tupleset_null(&a, &r.rows);
    CHECK(kvp_tupleset_end(&a, &r.rows) == KVP_OK);
    CHECK(r.rows.nfields == 2 && r.rows.ntuples == 2);
    CHECK(api_query_reply_size(&r, &a) == nwant);
    CHECK(api_query_reply_encode(&r, &a, buf, sizeof buf, &len) == KVP_OK);
    CHECK(len == nwant && memcmp(buf, want, nwant) == 0);

    /* the builder refuses what a reader would */
    CHECK(kvp_tupleset_field(&a, &r.rows, KVP_INT32, "late", NULL, 0) == KVP_E_FORMAT);  /* after a tuple */
    CHECK(kvp_tupleset_field(&a, &r.extra, KVP_TUPLE, "t", NULL, 0) == KVP_E_TYPE);
    CHECK(kvp_tupleset_field(&a, &r.extra, KVP_INT32, "", NULL, 0) == KVP_E_ARGUMENT);
    CHECK(kvp_tupleset_begin(&a, &r.extra) == KVP_OK);                                   /* no fields: a tuple of no values */
    CHECK(kvp_tupleset_begin(&a, &r.extra) == KVP_E_FORMAT);                             /* one is open already */
    CHECK(kvp_tupleset_null(&a, &r.extra) == KVP_E_FORMAT);                              /* it takes no value */
    CHECK(kvp_tupleset_end(&a, &r.extra) == KVP_E_FORMAT);
    memset(&r.extra, 0, sizeof r.extra);
    CHECK(kvp_tupleset_int32(&a, &r.rows, 1) == KVP_E_FORMAT);                           /* no tuple open */
    kvp_tupleset_begin(&a, &r.rows);
    CHECK(kvp_tupleset_text(&a, &r.rows, "x") == KVP_E_TYPE);                            /* a text for the int32 */
    CHECK(kvp_tupleset_int32(&a, &r.rows, 3) == KVP_E_TYPE);                             /* it stays failed */
    CHECK(kvp_tupleset_end(&a, &r.rows) == KVP_E_TYPE);
    kvp_tupleset_begin(&a, &r.rows);
    kvp_tupleset_int32(&a, &r.rows, 3);
    CHECK(kvp_tupleset_end(&a, &r.rows) == KVP_E_FORMAT);                                /* one value short */
    kvp_tupleset_begin(&a, &r.rows);
    kvp_tupleset_int32(&a, &r.rows, 3);
    kvp_tupleset_null(&a, &r.rows);
    CHECK(kvp_tupleset_null(&a, &r.rows) == KVP_E_FORMAT);                               /* one too many */
    CHECK(kvp_tupleset_end(&a, &r.rows) == KVP_E_FORMAT);
    kvp_tupleset_begin(&a, &r.rows);
    kvp_tupleset_int32(&a, &r.rows, 3);
    kvp_set_text(&a, &r.note, "in between");                                             /* something else got in */
    r.note.null = 1;
    CHECK(kvp_tupleset_null(&a, &r.rows) == KVP_E_FORMAT);
    CHECK(kvp_tupleset_end(&a, &r.rows) == KVP_E_FORMAT);
    CHECK(kvp_tupleset_field(&a, &r.extra, KVP_INT32, "n", NULL, 0) == KVP_OK);
    CHECK(kvp_tupleset_field(&a, &r.extra, KVP_TEXT, "n", NULL, 0) == KVP_E_ARGUMENT);   /* a repeated name */
    memset(&r.extra, 0, sizeof r.extra);
    /* the tuples that failed were dropped: the message is the same */
    CHECK(r.rows.ntuples == 2);
    CHECK(api_query_reply_encode(&r, &a, buf, sizeof buf, &len) == KVP_OK);
    CHECK(len == nwant && memcmp(buf, want, nwant) == 0);
    kvp_buffer_free(&a);

    /* read */
    kvp_buffer_wrap(&b, want, nwant);
    CHECK(api_query_reply_decode(&b, &r) == KVP_OK);
    CHECK(r.code.value == 7);
    CHECK(r.note.null == 1 && r.note.size == 0 && kvp_st_ptr(&b, &r.note) == NULL);
    CHECK(r.limit.null == 1 && r.limit.value == 0);     /* it did not arrive: null */
    CHECK(r.author.null == 0 && r.author.has == 1 && text_is(&b, &r.author.value.name, "di"));
    CHECK(r.rows.nfields == 2 && r.rows.ntuples == 2 && r.extra.nfields == 0);
    CHECK(kvp_tupleset_open(&b, &r.kvp, API_QUERY_REPLY_ROWS, &m, &def) == KVP_OK);
    CHECK(kvp_tupledef_field(&def, 1, &fd) == KVP_OK && fd.type == KVP_TEXT && utf8_is(&fd.name, "name"));
    for (it = def.item; kvp_tuple_next(&m, &it) == KVP_OK; ) {
        n++;
        CHECK(kvp_tuple_field(&def, &it, 0, &f) == KVP_OK && kvp_int32(&f, &id) == KVP_OK && id == n);
        CHECK(kvp_tuple_field(&def, &it, 1, &f) == KVP_OK);
        if (n == 1) {
            CHECK(kvp_item_utf8(&f, &t) == KVP_OK && utf8_is(&t, "Ana"));
        } else {
            CHECK(f.type == KVP_NULL);
        }
    }
    CHECK(n == 2);
    CHECK(kvp_tupleset_open(&b, &r.kvp, API_QUERY_REPLY_EXTRA, &m, &def) == KVP_E_NOT_FOUND);

    /* nulls where they may come; rows with no tuples; the optional tupleset */
    kvp_begin(&w, buf, sizeof buf, API_CMD_QUERY);
    kvp_add_int32(&w, API_QUERY_REPLY_CODE, 0);
    kvp_add_null(&w, API_QUERY_REPLY_NOTE);
    kvp_add_null(&w, API_QUERY_REPLY_LIMIT);
    kvp_add_null(&w, API_QUERY_REPLY_AUTHOR);
    kvp_begin_tupledef(&w, API_QUERY_REPLY_ROWS, &wdef);
    kvp_tupledef_add(&wdef, KVP_INT32, "n", NULL, 0);
    kvp_end_tupledef(&w, &wdef);
    kvp_begin_tupledef(&w, API_QUERY_REPLY_EXTRA, &wdef);
    kvp_tupledef_add(&wdef, KVP_TEXT, "x", NULL, 0);
    kvp_end_tupledef(&w, &wdef);
    CHECK(kvp_end(&w, &len) == KVP_OK);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_query_reply_decode(&b, &r) == KVP_OK);
    CHECK(r.note.null == 1 && r.limit.null == 1 && r.author.null == 1 && r.author.has == 0);
    CHECK(r.rows.nfields == 1 && r.rows.ntuples == 0 && r.extra.nfields == 1);
    CHECK(kvp_tupleset_open(&b, &r.kvp, API_QUERY_REPLY_ROWS, &m, &def) == KVP_OK);
    it = def.item;
    CHECK(kvp_tuple_next(&m, &it) == KVP_E_NOT_FOUND);

    /* an optional nullable that arrives, even as a zero, is not null */
    kvp_begin(&w, buf, sizeof buf, API_CMD_QUERY);
    kvp_add_int32(&w, API_QUERY_REPLY_CODE, 0);
    kvp_add_text(&w, API_QUERY_REPLY_NOTE, "");
    kvp_add_int32(&w, API_QUERY_REPLY_LIMIT, 0);
    kvp_add_null(&w, API_QUERY_REPLY_AUTHOR);
    kvp_begin_tupledef(&w, API_QUERY_REPLY_ROWS, &wdef);
    kvp_tupledef_add(&wdef, KVP_INT32, "n", NULL, 0);
    kvp_end_tupledef(&w, &wdef);
    CHECK(kvp_end(&w, &len) == KVP_OK);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_query_reply_decode(&b, &r) == KVP_OK);
    CHECK(r.note.null == 0 && r.note.size == 0 && r.limit.null == 0 && r.limit.value == 0);

    /* a struct at zero: nothing null, so the nullable ones go as empty
     * values -- the optional nullable too -- and the tupleset as a
     * definition of no fields; the optional tupleset is left out */
    memset(&r, 0, sizeof r);
    CHECK(api_query_reply_encode(&r, NULL, buf, sizeof buf, &len) == KVP_OK);
    CHECK(len == api_query_reply_size(&r, NULL));
    CHECK(kvp_parse(buf, len, &m) == KVP_OK && m.nitems == 5);
    CHECK(kvp_get_int32(&m, API_QUERY_REPLY_LIMIT, &id) == KVP_OK && id == 0);
    CHECK(kvp_get_utf8(&m, API_QUERY_REPLY_NOTE, &t) == KVP_OK && t.len == 0);
    CHECK(kvp_get_tupledef(&m, API_QUERY_REPLY_ROWS, &def) == KVP_OK && def.nfields == 0);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_query_reply_decode(&b, &r) == KVP_OK && r.rows.nfields == 0 && r.extra.nfields == 0);

    /* and with every null set: two nulls, and the optional one left out */
    memset(&r, 0, sizeof r);
    r.note.null = 1;
    r.limit.null = 1;
    r.author.null = 1;
    CHECK(api_query_reply_encode(&r, NULL, buf, sizeof buf, &len) == KVP_OK);
    CHECK(kvp_parse(buf, len, &m) == KVP_OK && m.nitems == 4);
    CHECK(kvp_is_null(&m, API_QUERY_REPLY_NOTE) == 1 && kvp_is_null(&m, API_QUERY_REPLY_AUTHOR) == 1);
    CHECK(kvp_find(&m, API_QUERY_REPLY_LIMIT, &it) == KVP_E_NOT_FOUND);

    /* what is not nullable refuses a null */
    kvp_begin(&w, buf, sizeof buf, API_CMD_QUERY);
    kvp_add_null(&w, API_QUERY_REPLY_CODE);
    CHECK(kvp_end(&w, &len) == KVP_OK);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_query_reply_decode(&b, &r) == KVP_E_MISSING);
}

/* A tupleset of no fields is the empty one, and still takes tuples: each
 * of no values. Go and Harbour write and read the same. */
static void test_no_fields(void)
{
    uint8_t buf[256];
    size_t len = 0;
    kvp_buffer a, b;
    kvp_message m;
    kvp_tupledef def;
    api_query_reply r;
    kvp_item it;
    int n = 0;

    kvp_buffer_init(&a, malloc, free, 0, 0);
    memset(&r, 0, sizeof r);
    CHECK(kvp_tupleset_begin(&a, &r.rows) == KVP_OK);
    CHECK(kvp_tupleset_end(&a, &r.rows) == KVP_OK);
    CHECK(kvp_tupleset_begin(&a, &r.rows) == KVP_OK);
    CHECK(kvp_tupleset_end(&a, &r.rows) == KVP_OK);
    CHECK(r.rows.nfields == 0 && r.rows.ntuples == 2);
    CHECK(api_query_reply_encode(&r, &a, buf, sizeof buf, &len) == KVP_OK);
    CHECK(len == api_query_reply_size(&r, &a));
    kvp_buffer_free(&a);

    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_query_reply_decode(&b, &r) == KVP_OK);
    CHECK(r.rows.nfields == 0 && r.rows.ntuples == 2);
    CHECK(kvp_tupleset_open(&b, &r.kvp, API_QUERY_REPLY_ROWS, &m, &def) == KVP_OK && def.nfields == 0);
    for (it = def.item; kvp_tuple_next(&m, &it) == KVP_OK; n++)
        CHECK(it.size == 0);
    CHECK(n == 2);
}

/* A result too big to guess: the arena grows (and moves) many times while
 * the tuples are added, and every offset still holds. */
static void test_big(void)
{
    kvp_buffer a, b;
    kvp_message m;
    kvp_tupledef def;
    api_query_reply r;
    kvp_field fd;
    kvp_item it, f;
    kvp_utf8 t;
    uint8_t *buf;
    char name[32];
    size_t n, len = 0;
    int32_t id = 0;
    int i, bad = 0, count = 0;

    kvp_buffer_init(&a, malloc, free, 0, 0);
    memset(&r, 0, sizeof r);
    r.code.value = 1;
    kvp_set_text(&a, &r.note, "a big one");
    kvp_set_text(&a, &r.author.value.name, "di");
    kvp_tupleset_field(&a, &r.rows, KVP_INT32, "id", NULL, 0);
    kvp_tupleset_field(&a, &r.rows, KVP_TEXT, "name", "meta", KVP_STRLEN);     /* a meta that is a string */
    kvp_tupleset_field(&a, &r.rows, KVP_FLOAT64, "x", "\x00\x01raw", 5);       /* and one that is not */
    for (i = 1; i <= 20000; i++) {
        sprintf(name, "name number %d", i);
        kvp_tupleset_begin(&a, &r.rows);
        kvp_tupleset_int32(&a, &r.rows, i);
        if (i % 7 == 0)
            kvp_tupleset_null(&a, &r.rows);
        else
            kvp_tupleset_text(&a, &r.rows, name);
        kvp_tupleset_float64(&a, &r.rows, i / 2.0);
        bad += kvp_tupleset_end(&a, &r.rows) != KVP_OK;
    }
    CHECK(bad == 0 && r.rows.ntuples == 20000);
    CHECK(text_is(&a, &r.note, "a big one"));           /* set before the arena moved */

    n = api_query_reply_size(&r, &a);
    buf = (uint8_t *)malloc(n);
    CHECK(buf != NULL);
    if (buf) {
        CHECK(api_query_reply_encode(&r, &a, buf, n, &len) == KVP_OK && len == n);
        kvp_buffer_free(&a);                            /* the message no longer needs it */

        kvp_buffer_wrap(&b, buf, len);
        CHECK(api_query_reply_decode(&b, &r) == KVP_OK);
        CHECK(r.rows.nfields == 3 && r.rows.ntuples == 20000 && text_is(&b, &r.note, "a big one"));
        CHECK(kvp_tupleset_open(&b, &r.kvp, API_QUERY_REPLY_ROWS, &m, &def) == KVP_OK);
        CHECK(kvp_tupledef_field(&def, 0, &fd) == KVP_OK && fd.meta.len == 0);
        CHECK(kvp_tupledef_field(&def, 1, &fd) == KVP_OK && fd.meta.len == 4 && memcmp(fd.meta.p, "meta", 4) == 0);
        CHECK(kvp_tupledef_field(&def, 2, &fd) == KVP_OK && fd.meta.len == 5 && memcmp(fd.meta.p, "\x00\x01raw", 5) == 0);
        for (it = def.item; kvp_tuple_next(&m, &it) == KVP_OK; ) {
            count++;
            sprintf(name, "name number %d", count);
            bad += kvp_tuple_field(&def, &it, 0, &f) != KVP_OK || kvp_int32(&f, &id) != KVP_OK || id != count;
            bad += kvp_tuple_field(&def, &it, 1, &f) != KVP_OK;
            if (count % 7 == 0)
                bad += f.type != KVP_NULL;
            else
                bad += kvp_item_utf8(&f, &t) != KVP_OK || !utf8_is(&t, name);
        }
        CHECK(count == 20000 && bad == 0);
        free(buf);
    } else {
        kvp_buffer_free(&a);
    }
}

static void *no_memory(size_t n)
{
    (void)n;
    return NULL;
}

static void test_errors(void)
{
    uint8_t buf[256], again[256];
    size_t len, len2 = 0;
    kvp_buffer a, b;
    kvp_writer w;
    kvp_message m;
    api_login l;
    api_login_reply r;
    kvp_text_st tag;
    kvp_utf8 t;
    kvp_item it;
    char text[32];
    int n = 0;

    /* password missing */
    kvp_begin(&w, buf, sizeof buf, API_CMD_LOGIN);
    kvp_add_text(&w, API_LOGIN_USER, "bob");
    kvp_end(&w, &len);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_login_decode(&b, &l) == KVP_E_MISSING);

    /* password of another type */
    kvp_begin(&w, buf, sizeof buf, API_CMD_LOGIN);
    kvp_add_text(&w, API_LOGIN_USER, "bob");
    kvp_add_int32(&w, API_LOGIN_PASSWORD, 5);
    kvp_end(&w, &len);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_login_decode(&b, &l) == KVP_E_MISSING);

    /* not a message, and no buffer */
    kvp_buffer_wrap(&b, "hello", 5);
    CHECK(api_login_decode(&b, &l) == KVP_E_TRUNCATED);
    CHECK(api_login_decode(NULL, &l) == KVP_E_ARGUMENT);

    /* optional left out, a list of texts, and the walk of what was decoded */
    kvp_buffer_init(&a, malloc, free, 0, 0);
    memset(&l, 0, sizeof l);
    kvp_set_text(&a, &l.user, "bob");
    kvp_set_text(&a, &l.password, "x");
    CHECK(api_login_size(&l, &a) == KVP_HEADER_SIZE + 2 * KVP_ITEM_SIZE + KVP_PAD(3) + KVP_PAD(1));
    t = kvp_utf8_of("one");
    CHECK(api_login_add_tags(&a, &l, &t) == KVP_OK);
    t = kvp_utf8_of("");
    CHECK(api_login_add_tags(&a, &l, &t) == KVP_OK);
    t = kvp_st_utf8(&a, &l.user);                       /* bytes that lie in the arena itself */
    CHECK(api_login_add_tags(&a, &l, &t) == KVP_OK);
    CHECK(l.tags.count == 3);
    CHECK(api_login_encode(&l, &a, buf, sizeof buf, &len) == KVP_OK);
    CHECK(len == api_login_size(&l, &a));
    CHECK(api_login_encode(&l, &a, again, 30, &len2) == KVP_E_FULL);   /* a buffer too small */
    kvp_buffer_free(&a);

    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_login_decode(&b, &l) == KVP_OK && l.when.value == 0 && text_is(&b, &l.user, "bob"));
    CHECK(l.tags.count == 3);
    memset(&it, 0, sizeof it);
    while (api_login_tags(&b, &l, &it, &tag) == KVP_OK) {
        n++;
        CHECK(text_is(&b, &tag, n == 1 ? "one" : n == 2 ? "" : "bob"));
    }
    CHECK(n == 3);
    /* a decoded struct is written again from its buffer, its lists as they arrived */
    CHECK(api_login_encode(&l, &b, again, sizeof again, &len2) == KVP_OK);
    CHECK(len2 == len && memcmp(again, buf, len) == 0 && kvp_parse(again, len2, &m) == KVP_OK);
    CHECK(kvp_get_utf8(&m, API_LOGIN_USER, &t) == KVP_OK && utf8_is(&t, "bob"));

    /* error reply */
    kvp_begin(&w, buf, sizeof buf, API_CMD_LOGIN);
    kvp_add_text(&w, KVP_KEY_ERROR, "wrong password");
    kvp_end(&w, &len);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_login_reply_decode(&b, &r) == KVP_E_REPLY);
    CHECK(kvp_span_message(&b, &r.kvp, &m) == KVP_OK);
    CHECK(kvp_error_text(&m, text, sizeof text) == KVP_OK && strcmp(text, "wrong password") == 0);

    /* no memory: nothing is set, and a struct that refers nowhere is not written */
    kvp_buffer_init(&a, no_memory, free, 0, 0);
    memset(&l, 0, sizeof l);
    CHECK(kvp_set_text(&a, &l.user, "bob") == KVP_E_FULL && l.user.size == 0);
    t = kvp_utf8_of("one");
    CHECK(api_login_add_tags(&a, &l, &t) == KVP_E_FULL && l.tags.count == 0);
    l.user.size = 3;
    l.user.off = 77;
    CHECK(api_login_encode(&l, &a, buf, sizeof buf, &len) == KVP_E_ARGUMENT);
    /* received bytes are not an arena: they do not grow */
    kvp_buffer_wrap(&b, buf, sizeof buf);
    memset(&l, 0, sizeof l);
    CHECK(kvp_set_text(&b, &l.user, "bob") == KVP_E_FULL);
}

/* --- command every ----------------------------------------------------------
 * Each type in each form a field can take: required (r_), optional (o_),
 * nullable (n_), optional nullable (on_) and list (l_), plus a required and
 * an optional tupleset. Three messages of it, the same in the Go test
 * (everyFullHex, everyNullsHex, everyZerosHex in kvpgen_test.go) and in the
 * Harbour one:
 *   full   every field with a value, two elements per list, a tupleset with
 *          a field of each type, one tuple with values and one all null
 *   zeros  what a struct nobody touched writes, the same in the three
 *          languages: every field that always travels as its empty value (a
 *          zero, no bytes, a message of command 0 and no items, a record of
 *          empty fields, a tuple definition of no fields), nothing of the
 *          optional fields nor the lists
 *   nulls  the same with every field that can be null set to null: the
 *          nullable ones go as nulls, the optional nullable ones are left out
 */
static const char *const every_full_hex[] = {
    "4b5650020400000040000000900600007a411f24000000000100010004000000ffffffff0000000002000200080000000000",
    "000000010000030003000800000000f15365000000000400040004000000746578740000000005000500030000000001ff00",
    "0000000006000700010000000100000000000000070008000800000000000000000004400800090008000000323032363131",
    "313209000600180000004b56500209000000000000000000000000000000000000000a000600280000004b56500265000000",
    "01000000100000005d8faf2e00000000010004000100000072000000000000000b000100040000000b000000000000000c00",
    "0200080000000c000000000000000d000300080000000df15365000000000e000400010000006f000000000000000f000500",
    "010000000f000000000000001000070001000000010000000000000011000800080000000000000000803140120009000800",
    "0000323032363031313813000600180000004b56500213000000000000000000000000000000000000001400060028000000",
    "4b565002650000000100000010000000a7ab11c90000000001000400010000006f0000000000000015000100040000001500",
    "00000000000016000200080000001600000000000000170003000800000017f153650000000018000400010000006e000000",
    "00000000190005000100000019000000000000001a0007000100000001000000000000001b00080008000000000000000080",
    "3b401c0009000800000032303236303132381d000600180000004b5650021d00000000000000000000000000000000000000",
    "1e000600280000004b56500265000000010000001000000039abbb050000000001000400010000006e000000000000001f00",
    "0100040000001f0000000000000020000200080000002000000000000000210003000800000021f153650000000022000400",
    "020000006f6e0000000000002300050001000000230000000000000024000700010000000100000000000000250008000800",
    "00000000000000c042402600090008000000323032363032313827000600180000004b565002270000000000000000000000",
    "000000000000000028000600280000004b565002650000000100000010000000ef4e06650000000001000400020000006f6e",
    "000000000000290001000400000001000000000000002900010004000000feffffff000000002a0002000800000003000000",
    "000000002a00020008000000fcffffffffffffff2b000300080000002bf15365000000002b00030008000000000000000000",
    "00002c0004000100000061000000000000002c000400000000002d0005000200000001020000000000002d00050000000000",
    "2e0007000100000001000000000000002e0007000100000000000000000000002f00080008000000000000000000e03f2f00",
    "080008000000000000000000f8bf300009000800000032303236303130313000090008000000202020202020202031000600",
    "180000004b565002010000000000000000000000000000000000000031000600180000004b56500202000000000000000000",
    "0000000000000000000032000600280000004b56500265000000010000001000000095936fbf000000000100040001000000",
    "780000000000000032000600280000004b5650026500000001000000100000000b93c5730000000001000400010000007900",
    "00000000000033000b00a000000009000000000000000100010000000000690000000000000002000100000000006a000000",
    "0000000003000100000000007400000000000000040001000600000073000000000000006c656e3d34300000050001000000",
    "0000620000000000000006000100000000006d0000000000000007000100000000006b000000000000000800010000000000",
    "66000000000000000900010000000000640000000000000033000c00a0000000010001000400000001000000000000000200",
    "0200080000000200000000000000030003000800000003f15365000000000400040003000000416e61000000000005000500",
    "01000000040000000000000006000600180000004b5650020500000000000000000000000000000000000000070007000100",
    "0000010000000000000008000800080000000000000000001a400900090008000000323032363037303733000c0048000000",
    "01000a000000000002000a000000000003000a000000000004000a000000000005000a000000000006000a00000000000700",
    "0a000000000008000a000000000009000a000000000034000b0018000000010000000000000001000100000000006e000000",
    "00000000",
    NULL
};

static const char *const every_nulls_hex[] = {
    "4b565002040000001500000018010000fcf21500000000000100010004000000000000000000000002000200080000000000",
    "0000000000000300030008000000000000000000000004000400000000000500050000000000060007000100000000000000",
    "00000000070008000800000000000000000000000800090008000000202020202020202009000600180000004b5650020000",
    "0000000000000000000000000000000000000a000600200000004b565002650000000100000008000000e19d193200000000",
    "010004000000000015000a000000000016000a000000000017000a000000000018000a000000000019000a00000000001a00",
    "0a00000000001b000a00000000001c000a00000000001d000a00000000001e000a000000000033000b000800000000000000",
    "00000000",
    NULL
};

static const char *const every_zeros_hex[] = {
    "4b565002040000001f000000380200000530a671000000000100010004000000000000000000000002000200080000000000",
    "0000000000000300030008000000000000000000000004000400000000000500050000000000060007000100000000000000",
    "00000000070008000800000000000000000000000800090008000000202020202020202009000600180000004b5650020000",
    "0000000000000000000000000000000000000a000600200000004b565002650000000100000008000000e19d193200000000",
    "0100040000000000150001000400000000000000000000001600020008000000000000000000000017000300080000000000",
    "000000000000180004000000000019000500000000001a0007000100000000000000000000001b0008000800000000000000",
    "000000001c0009000800000020202020202020201d000600180000004b565002000000000000000000000000000000000000",
    "00001e000600200000004b565002650000000100000008000000e19d19320000000001000400000000001f00010004000000",
    "0000000000000000200002000800000000000000000000002100030008000000000000000000000022000400000000002300",
    "0500000000002400070001000000000000000000000025000800080000000000000000000000260009000800000020202020",
    "2020202027000600180000004b565002000000000000000000000000000000000000000028000600200000004b5650026500",
    "00000100000008000000e19d193200000000010004000000000033000b00080000000000000000000000",
    NULL
};

#define OK(call) CHECK((call) == KVP_OK)

/* empty_msg writes a message with no items, of that command, into the
 * KVP_HEADER_SIZE bytes of p. */
static void empty_msg(uint8_t *p, uint32_t command)
{
    kvp_writer w;
    size_t len = 0;
    kvp_begin(&w, p, KVP_HEADER_SIZE, command);
    kvp_end(&w, &len);
}

static int set_msg(kvp_buffer *a, kvp_msg_st *f, uint32_t command)
{
    uint8_t p[KVP_HEADER_SIZE];
    empty_msg(p, command);
    return kvp_set_bytes(a, f, p, KVP_HEADER_SIZE);
}

/* msg_command is the command of the message a msg field holds, -1 for none. */
static long msg_command(const kvp_buffer *b, const kvp_msg_st *f)
{
    kvp_message m;
    return kvp_st_msg(b, f, &m) == KVP_OK ? (long)m.command : -1;
}

static int bin_is(const kvp_buffer *b, const kvp_bin_st *f, const uint8_t *bytes, uint32_t n)
{
    const uint8_t *p = kvp_st_ptr(b, f);
    return !f->null && f->size == n && (n == 0 || (p && memcmp(p, bytes, n) == 0));
}

static const uint8_t r_bin[] = { 0, 1, 255 }, o_bin[] = { 15 }, n_bin[] = { 25 }, on_bin[] = { 35 };
static const uint8_t l_bin[] = { 1, 2 }, t_bin[] = { 4 };

static void every_full(kvp_buffer *a, api_every *e)
{
    uint8_t sub[KVP_HEADER_SIZE];
    kvp_message m;
    kvp_utf8 t;
    kvp_bytes bytes;
    api_person p;
    int i;

    memset(e, 0, sizeof *e);

    /* required */
    e->r_int32.value = -1;
    e->r_int64.value = (int64_t)1 << 40;
    e->r_ts.value = 1700000000;
    OK(kvp_set_text(a, &e->r_text, "text"));
    OK(kvp_set_bytes(a, &e->r_bin, r_bin, 3));
    e->r_bool.value = 1;
    e->r_float64.value = 2.5;
    e->r_ds.value = 20261112;
    OK(set_msg(a, &e->r_msg, 9));
    OK(kvp_set_text(a, &e->r_rec.value.name, "r"));

    /* optional: an optional record is there when its has says so */
    e->o_int32.value = 11;
    e->o_int64.value = 12;
    e->o_ts.value = 1700000013;
    OK(kvp_set_text(a, &e->o_text, "o"));
    OK(kvp_set_bytes(a, &e->o_bin, o_bin, 1));
    e->o_bool.value = 1;
    e->o_float64.value = 17.5;
    e->o_ds.value = 20260118;
    OK(set_msg(a, &e->o_msg, 19));
    OK(kvp_set_text(a, &e->o_rec.value.name, "o"));
    e->o_rec.has = 1;

    /* nullable */
    e->n_int32.value = 21;
    e->n_int64.value = 22;
    e->n_ts.value = 1700000023;
    OK(kvp_set_text(a, &e->n_text, "n"));
    OK(kvp_set_bytes(a, &e->n_bin, n_bin, 1));
    e->n_bool.value = 1;
    e->n_float64.value = 27.5;
    e->n_ds.value = 20260128;
    OK(set_msg(a, &e->n_msg, 29));
    OK(kvp_set_text(a, &e->n_rec.value.name, "n"));

    /* optional nullable */
    e->on_int32.value = 31;
    e->on_int64.value = 32;
    e->on_ts.value = 1700000033;
    OK(kvp_set_text(a, &e->on_text, "on"));
    OK(kvp_set_bytes(a, &e->on_bin, on_bin, 1));
    e->on_bool.value = 1;
    e->on_float64.value = 37.5;
    e->on_ds.value = 20260218;
    OK(set_msg(a, &e->on_msg, 39));
    OK(kvp_set_text(a, &e->on_rec.value.name, "on"));

    /* lists: two elements each, the second one empty where the type has an empty */
    OK(api_every_add_l_int32(a, e, 1));
    OK(api_every_add_l_int32(a, e, -2));
    OK(api_every_add_l_int64(a, e, 3));
    OK(api_every_add_l_int64(a, e, -4));
    OK(api_every_add_l_ts(a, e, 1700000043));
    OK(api_every_add_l_ts(a, e, 0));
    t = kvp_utf8_of("a");
    OK(api_every_add_l_text(a, e, &t));
    t = kvp_utf8_of("");
    OK(api_every_add_l_text(a, e, &t));
    bytes.p = l_bin;
    bytes.len = 2;
    OK(api_every_add_l_bin(a, e, &bytes));
    bytes.len = 0;
    OK(api_every_add_l_bin(a, e, &bytes));
    OK(api_every_add_l_bool(a, e, 1));
    OK(api_every_add_l_bool(a, e, 0));
    OK(api_every_add_l_float64(a, e, 0.5));
    OK(api_every_add_l_float64(a, e, -1.5));
    OK(api_every_add_l_ds(a, e, 20260101));
    OK(api_every_add_l_ds(a, e, 0));
    for (i = 1; i <= 2; i++) {
        empty_msg(sub, (uint32_t)i);
        OK(kvp_parse(sub, sizeof sub, &m));
        OK(api_every_add_l_msg(a, e, &m));
    }
    memset(&p, 0, sizeof p);
    OK(kvp_set_text(a, &p.name, "x"));
    OK(api_every_add_l_rec(a, e, &p));
    memset(&p, 0, sizeof p);
    OK(kvp_set_text(a, &p.name, "y"));
    OK(api_every_add_l_rec(a, e, &p));

    /* a tupleset with a field of each type: a tuple with values, one all null */
    OK(kvp_tupleset_field(a, &e->r_set, KVP_INT32, "i", NULL, 0));
    OK(kvp_tupleset_field(a, &e->r_set, KVP_INT64, "j", NULL, 0));
    OK(kvp_tupleset_field(a, &e->r_set, KVP_TS, "t", NULL, 0));
    OK(kvp_tupleset_field(a, &e->r_set, KVP_TEXT, "s", "len=40", KVP_STRLEN));
    OK(kvp_tupleset_field(a, &e->r_set, KVP_BIN, "b", NULL, 0));
    OK(kvp_tupleset_field(a, &e->r_set, KVP_MSG, "m", NULL, 0));
    OK(kvp_tupleset_field(a, &e->r_set, KVP_BOOL, "k", NULL, 0));
    OK(kvp_tupleset_field(a, &e->r_set, KVP_FLOAT64, "f", NULL, 0));
    OK(kvp_tupleset_field(a, &e->r_set, KVP_DS, "d", NULL, 0));
    empty_msg(sub, 5);
    OK(kvp_tupleset_begin(a, &e->r_set));
    OK(kvp_tupleset_int32(a, &e->r_set, 1));
    OK(kvp_tupleset_int64(a, &e->r_set, 2));
    OK(kvp_tupleset_ts(a, &e->r_set, 1700000003));
    OK(kvp_tupleset_text(a, &e->r_set, "Ana"));
    OK(kvp_tupleset_bin(a, &e->r_set, t_bin, 1));
    OK(kvp_tupleset_msg(a, &e->r_set, sub, sizeof sub));
    OK(kvp_tupleset_bool(a, &e->r_set, 1));
    OK(kvp_tupleset_float64(a, &e->r_set, 6.5));
    OK(kvp_tupleset_ds(a, &e->r_set, 20260707));
    OK(kvp_tupleset_end(a, &e->r_set));
    OK(kvp_tupleset_begin(a, &e->r_set));
    for (i = 0; i < 9; i++)
        OK(kvp_tupleset_null(a, &e->r_set));
    OK(kvp_tupleset_end(a, &e->r_set));

    OK(kvp_tupleset_field(a, &e->o_set, KVP_INT32, "n", NULL, 0));
}

/* every_zeros: a struct nobody touched. Nothing null, everything empty. */
static void every_zeros(api_every *e)
{
    memset(e, 0, sizeof *e);
}

/* every_nulls: every_zeros with every field that can be null set to null. */
static void every_nulls(api_every *e)
{
    every_zeros(e);
    e->n_int32.null = e->n_int64.null = e->n_ts.null = e->n_text.null = e->n_bin.null = 1;
    e->n_bool.null = e->n_float64.null = e->n_ds.null = e->n_msg.null = e->n_rec.null = 1;
    e->on_int32.null = e->on_int64.null = e->on_ts.null = e->on_text.null = e->on_bin.null = 1;
    e->on_bool.null = e->on_float64.null = e->on_ds.null = e->on_msg.null = e->on_rec.null = 1;
}

#define EVERY_MAX 2048      /* room for the biggest of the three messages */

/* keys_are says whether the message carries exactly those keys, in order,
 * a null given as the negative of its key. */
static int keys_are(const uint8_t *buf, size_t len, const int *want, int nwant)
{
    kvp_message m;
    kvp_item it;
    int rc, n = 0;
    if (kvp_parse(buf, len, &m) != KVP_OK)
        return 0;
    for (rc = kvp_first(&m, &it); rc == KVP_OK; rc = kvp_next(&m, &it), n++)
        if (n >= nwant || want[n] != (it.type == KVP_NULL ? -(int)it.key : (int)it.key))
            return 0;
    return n == nwant;
}

static int span(int *keys, int n, int from, int to, int sign)
{
    for (; from <= to; from++)
        keys[n++] = sign * from;
    return n;
}

/* The three messages are written as the Go and Harbour code writes them,
 * and each carries the keys the rule of its form says. */
static void test_every_write(void)
{
    static uint8_t want[EVERY_MAX], buf[EVERY_MAX];
    int keys[80], n, k;
    size_t nwant, len = 0;
    kvp_buffer a;
    api_every e;

    /* full: everything, two elements per list, a definition and two tuples, a definition */
    kvp_buffer_init(&a, malloc, free, 0, 0);
    every_full(&a, &e);
    nwant = unhex(every_full_hex, want);
    CHECK(api_every_size(&e, &a) == nwant);
    OK(api_every_encode(&e, &a, buf, sizeof buf, &len));
    CHECK(len == nwant && memcmp(buf, want, nwant) == 0);
    n = span(keys, 0, 1, 40, 1);
    for (k = 41; k <= 50; k++) {
        keys[n++] = k;
        keys[n++] = k;
    }
    keys[n++] = 51;
    keys[n++] = 51;
    keys[n++] = 51;
    keys[n++] = 52;
    CHECK(keys_are(buf, len, keys, n));
    kvp_buffer_free(&a);

    /* nulls: the required fields, the nullable ones as nulls, and nothing
     * of the optional, the optional nullable nor the lists */
    kvp_buffer_init(&a, malloc, free, 0, 0);
    every_nulls(&e);
    nwant = unhex(every_nulls_hex, want);
    CHECK(api_every_size(&e, &a) == nwant);
    OK(api_every_encode(&e, &a, buf, sizeof buf, &len));
    CHECK(len == nwant && memcmp(buf, want, nwant) == 0);
    n = span(keys, 0, 1, 10, 1);
    n = span(keys, n, 21, 30, -1);
    keys[n++] = 51;
    CHECK(keys_are(buf, len, keys, n));
    kvp_buffer_free(&a);

    /* zeros: a struct at zero needs no arena. An optional field at zero is
     * left out; a nullable one and an optional nullable one at zero are
     * values, and travel */
    every_zeros(&e);
    nwant = unhex(every_zeros_hex, want);
    CHECK(api_every_size(&e, NULL) == nwant);
    OK(api_every_encode(&e, NULL, buf, sizeof buf, &len));
    CHECK(len == nwant && memcmp(buf, want, nwant) == 0);
    n = span(keys, 0, 1, 10, 1);
    n = span(keys, n, 21, 40, 1);
    keys[n++] = 51;
    CHECK(keys_are(buf, len, keys, n));

    /* the same message with the messages given by hand, as the empty one:
     * no bytes and the empty message are one thing */
    kvp_buffer_init(&a, malloc, free, 0, 0);
    every_zeros(&e);
    OK(set_msg(&a, &e.r_msg, 0));
    OK(set_msg(&a, &e.n_msg, 0));
    OK(set_msg(&a, &e.on_msg, 0));
    e.r_rec.has = e.n_rec.has = e.on_rec.has = 1;
    len = 0;
    OK(api_every_encode(&e, &a, buf, sizeof buf, &len));
    CHECK(len == nwant && memcmp(buf, want, nwant) == 0);
    kvp_buffer_free(&a);
}

/* The three messages are read and every field looked at. */
static void test_every_read(void)
{
    static uint8_t bytes[EVERY_MAX], again[EVERY_MAX];
    size_t n, len = 0;
    kvp_buffer b;
    kvp_message m;
    kvp_tupledef def;
    kvp_field fd;
    kvp_item it, f;
    kvp_utf8 t;
    kvp_text_st text;
    kvp_bin_st bin;
    kvp_msg_st msg;
    api_every e;
    api_person p;
    const void *ptr;
    uint32_t size;
    int32_t i32 = 0;
    int64_t i64 = 0;
    double d = 0;
    int flag = 0, count, i;

    /* full */
    n = unhex(every_full_hex, bytes);
    kvp_buffer_wrap(&b, bytes, n);
    OK(api_every_decode(&b, &e));

    CHECK(e.r_int32.value == -1 && e.r_int64.value == (int64_t)1 << 40 && e.r_ts.value == 1700000000);
    CHECK(text_is(&b, &e.r_text, "text") && bin_is(&b, &e.r_bin, r_bin, 3));
    CHECK(e.r_bool.value == 1 && e.r_float64.value == 2.5 && e.r_ds.value == 20261112);
    CHECK(msg_command(&b, &e.r_msg) == 9 && e.r_rec.has == 1 && text_is(&b, &e.r_rec.value.name, "r"));

    CHECK(e.o_int32.value == 11 && e.o_int64.value == 12 && e.o_ts.value == 1700000013);
    CHECK(text_is(&b, &e.o_text, "o") && bin_is(&b, &e.o_bin, o_bin, 1));
    CHECK(e.o_bool.value == 1 && e.o_float64.value == 17.5 && e.o_ds.value == 20260118);
    CHECK(msg_command(&b, &e.o_msg) == 19 && e.o_rec.has == 1 && text_is(&b, &e.o_rec.value.name, "o"));

    CHECK(e.n_int32.value == 21 && e.n_int64.value == 22 && e.n_ts.value == 1700000023);
    CHECK(text_is(&b, &e.n_text, "n") && bin_is(&b, &e.n_bin, n_bin, 1));
    CHECK(e.n_bool.value == 1 && e.n_float64.value == 27.5 && e.n_ds.value == 20260128);
    CHECK(msg_command(&b, &e.n_msg) == 29 && e.n_rec.has == 1 && text_is(&b, &e.n_rec.value.name, "n"));
    CHECK(!e.n_int32.null && !e.n_int64.null && !e.n_ts.null && !e.n_text.null && !e.n_bin.null);
    CHECK(!e.n_bool.null && !e.n_float64.null && !e.n_ds.null && !e.n_msg.null && !e.n_rec.null);

    CHECK(e.on_int32.value == 31 && e.on_int64.value == 32 && e.on_ts.value == 1700000033);
    CHECK(text_is(&b, &e.on_text, "on") && bin_is(&b, &e.on_bin, on_bin, 1));
    CHECK(e.on_bool.value == 1 && e.on_float64.value == 37.5 && e.on_ds.value == 20260218);
    CHECK(msg_command(&b, &e.on_msg) == 39 && e.on_rec.has == 1 && text_is(&b, &e.on_rec.value.name, "on"));
    CHECK(!e.on_int32.null && !e.on_int64.null && !e.on_ts.null && !e.on_text.null && !e.on_bin.null);
    CHECK(!e.on_bool.null && !e.on_float64.null && !e.on_ds.null && !e.on_msg.null && !e.on_rec.null);

    /* the lists: counted when decoded, walked over the message */
    CHECK(e.l_int32.count == 2 && e.l_int64.count == 2 && e.l_ts.count == 2 && e.l_text.count == 2);
    CHECK(e.l_bin.count == 2 && e.l_bool.count == 2 && e.l_float64.count == 2 && e.l_ds.count == 2);
    CHECK(e.l_msg.count == 2 && e.l_rec.count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_int32(&b, &e, &it, &i32) == KVP_OK; count++)
        CHECK(i32 == (count == 0 ? 1 : -2));
    CHECK(count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_int64(&b, &e, &it, &i64) == KVP_OK; count++)
        CHECK(i64 == (count == 0 ? 3 : -4));
    CHECK(count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_ts(&b, &e, &it, &i64) == KVP_OK; count++)
        CHECK(i64 == (count == 0 ? 1700000043 : 0));
    CHECK(count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_text(&b, &e, &it, &text) == KVP_OK; count++)
        CHECK(text_is(&b, &text, count == 0 ? "a" : ""));
    CHECK(count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_bin(&b, &e, &it, &bin) == KVP_OK; count++)
        CHECK(bin_is(&b, &bin, l_bin, count == 0 ? 2 : 0));
    CHECK(count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_bool(&b, &e, &it, &flag) == KVP_OK; count++)
        CHECK(flag == (count == 0));
    CHECK(count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_float64(&b, &e, &it, &d) == KVP_OK; count++)
        CHECK(d == (count == 0 ? 0.5 : -1.5));
    CHECK(count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_ds(&b, &e, &it, &i32) == KVP_OK; count++)
        CHECK(i32 == (count == 0 ? 20260101 : 0));
    CHECK(count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_msg(&b, &e, &it, &msg) == KVP_OK; count++)
        CHECK(msg_command(&b, &msg) == count + 1);
    CHECK(count == 2);
    memset(&it, 0, sizeof it);
    for (count = 0; api_every_l_rec(&b, &e, &it, &p) == KVP_OK; count++)
        CHECK(text_is(&b, &p.name, count == 0 ? "x" : "y"));
    CHECK(count == 2);

    /* the tuplesets: a field of each type, a tuple with values and one all null */
    CHECK(e.r_set.nfields == 9 && e.r_set.ntuples == 2 && e.o_set.nfields == 1 && e.o_set.ntuples == 0);
    OK(kvp_tupleset_open(&b, &e.kvp, API_EVERY_R_SET, &m, &def));
    CHECK(kvp_tupledef_field(&def, 3, &fd) == KVP_OK && fd.type == KVP_TEXT && utf8_is(&fd.name, "s"));
    CHECK(fd.meta.len == 6 && memcmp(fd.meta.p, "len=40", 6) == 0);
    it = def.item;
    OK(kvp_tuple_next(&m, &it));
    CHECK(kvp_tuple_field(&def, &it, 0, &f) == KVP_OK && kvp_int32(&f, &i32) == KVP_OK && i32 == 1);
    CHECK(kvp_tuple_field(&def, &it, 1, &f) == KVP_OK && kvp_int64(&f, &i64) == KVP_OK && i64 == 2);
    CHECK(kvp_tuple_field(&def, &it, 2, &f) == KVP_OK && kvp_ts(&f, &i64) == KVP_OK && i64 == 1700000003);
    CHECK(kvp_tuple_field(&def, &it, 3, &f) == KVP_OK && kvp_item_utf8(&f, &t) == KVP_OK && utf8_is(&t, "Ana"));
    CHECK(kvp_tuple_field(&def, &it, 4, &f) == KVP_OK && kvp_bin(&f, &ptr, &size) == KVP_OK && size == 1 && *(const uint8_t *)ptr == 4);
    CHECK(kvp_tuple_field(&def, &it, 5, &f) == KVP_OK && kvp_msg(&f, &m) == KVP_OK && m.command == 5);
    OK(kvp_span_message(&b, &e.kvp, &m));
    CHECK(kvp_tuple_field(&def, &it, 6, &f) == KVP_OK && kvp_bool(&f, &flag) == KVP_OK && flag == 1);
    CHECK(kvp_tuple_field(&def, &it, 7, &f) == KVP_OK && kvp_float64(&f, &d) == KVP_OK && d == 6.5);
    CHECK(kvp_tuple_field(&def, &it, 8, &f) == KVP_OK && kvp_ds(&f, &i32) == KVP_OK && i32 == 20260707);
    OK(kvp_tuple_next(&m, &it));
    for (i = 0; i < 9; i++)
        CHECK(kvp_tuple_field(&def, &it, (uint32_t)i, &f) == KVP_OK && f.type == KVP_NULL && f.size == 0);
    CHECK(kvp_tuple_next(&m, &it) == KVP_E_NOT_FOUND);
    OK(kvp_tupleset_open(&b, &e.kvp, API_EVERY_O_SET, &m, &def));
    CHECK(def.nfields == 1);

    /* what was read writes the same bytes again, lists and tuplesets too,
     * with the buffer it was read from */
    CHECK(api_every_size(&e, &b) == n);
    OK(api_every_encode(&e, &b, again, sizeof again, &len));
    CHECK(len == n && memcmp(again, bytes, n) == 0);

    /* nulls: an optional field that did not arrive reads empty; a nullable
     * one that came as a null and an optional nullable one that did not
     * arrive read null */
    n = unhex(every_nulls_hex, bytes);
    kvp_buffer_wrap(&b, bytes, n);
    OK(api_every_decode(&b, &e));
    CHECK(e.r_int32.value == 0 && e.r_int64.value == 0 && e.r_ts.value == 0 && text_is(&b, &e.r_text, ""));
    CHECK(e.r_bin.size == 0 && e.r_bool.value == 0 && e.r_float64.value == 0 && e.r_ds.value == 0);
    CHECK(msg_command(&b, &e.r_msg) == 0 && e.r_rec.has == 1 && text_is(&b, &e.r_rec.value.name, ""));
    CHECK(e.o_int32.value == 0 && e.o_int64.value == 0 && e.o_ts.value == 0 && e.o_text.size == 0 && e.o_bin.size == 0);
    CHECK(e.o_bool.value == 0 && e.o_float64.value == 0 && e.o_ds.value == 0 && e.o_msg.size == 0 && e.o_rec.has == 0);
    CHECK(!e.o_int32.null && !e.o_text.null && !e.o_msg.null && !e.o_rec.null);
    CHECK(e.n_int32.null && e.n_int64.null && e.n_ts.null && e.n_text.null && e.n_bin.null);
    CHECK(e.n_bool.null && e.n_float64.null && e.n_ds.null && e.n_msg.null && e.n_rec.null && e.n_rec.has == 0);
    CHECK(e.on_int32.null && e.on_int64.null && e.on_ts.null && e.on_text.null && e.on_bin.null);
    CHECK(e.on_bool.null && e.on_float64.null && e.on_ds.null && e.on_msg.null && e.on_rec.null && e.on_rec.has == 0);
    CHECK(e.l_int32.count == 0 && e.l_int64.count == 0 && e.l_ts.count == 0 && e.l_text.count == 0 && e.l_bin.count == 0);
    CHECK(e.l_bool.count == 0 && e.l_float64.count == 0 && e.l_ds.count == 0 && e.l_msg.count == 0 && e.l_rec.count == 0);
    memset(&it, 0, sizeof it);
    CHECK(api_every_l_int32(&b, &e, &it, &i32) == KVP_E_NOT_FOUND);
    /* the tupleset of no fields arrived; the optional one did not, and reads the same */
    CHECK(e.r_set.nfields == 0 && e.r_set.ntuples == 0 && e.o_set.nfields == 0 && e.o_set.ntuples == 0);
    CHECK(kvp_tupleset_open(&b, &e.kvp, API_EVERY_R_SET, &m, &def) == KVP_OK && def.nfields == 0);
    CHECK(kvp_tupleset_open(&b, &e.kvp, API_EVERY_O_SET, &m, &def) == KVP_E_NOT_FOUND);
    OK(api_every_encode(&e, &b, again, sizeof again, &len));
    CHECK(len == n && memcmp(again, bytes, n) == 0);

    /* zeros: a zero that arrives is a value, not a null */
    n = unhex(every_zeros_hex, bytes);
    kvp_buffer_wrap(&b, bytes, n);
    OK(api_every_decode(&b, &e));
    CHECK(!e.n_int32.null && !e.n_int64.null && !e.n_ts.null && !e.n_text.null && !e.n_bin.null);
    CHECK(!e.n_bool.null && !e.n_float64.null && !e.n_ds.null && !e.n_msg.null && !e.n_rec.null && e.n_rec.has == 1);
    CHECK(!e.on_int32.null && !e.on_int64.null && !e.on_ts.null && !e.on_text.null && !e.on_bin.null);
    CHECK(!e.on_bool.null && !e.on_float64.null && !e.on_ds.null && !e.on_msg.null && !e.on_rec.null && e.on_rec.has == 1);
    CHECK(e.n_int32.value == 0 && e.n_text.size == 0 && e.n_ds.value == 0 && msg_command(&b, &e.n_msg) == 0);
    CHECK(e.on_int32.value == 0 && e.on_text.size == 0 && e.on_ds.value == 0 && msg_command(&b, &e.on_msg) == 0);
    OK(api_every_encode(&e, &b, again, sizeof again, &len));
    CHECK(len == n && memcmp(again, bytes, n) == 0);
}

/* How test_every_key_by_key changes one key of the full message. */
#define DROP_KEY  0     /* the key does not arrive */
#define NULL_KEY  1     /* it arrives as a null */
#define OTHER_KEY 2     /* it arrives with another type */

/* change copies a message with the items of key dropped, or the first of
 * them replaced by a null or by a value of another type. */
static size_t change(const uint8_t *src, size_t n, uint16_t key, int how, uint8_t *out, size_t cap)
{
    kvp_message m;
    kvp_writer w;
    kvp_item it;
    size_t len = 0;
    int rc, done = 0;

    if (kvp_parse(src, n, &m) != KVP_OK || kvp_begin(&w, out, cap, m.command) != KVP_OK)
        return 0;
    for (rc = kvp_first(&m, &it); rc == KVP_OK; rc = kvp_next(&m, &it)) {
        if (it.key != key) {
            kvp_add(&w, it.key, it.type, it.value, it.size);
            continue;
        }
        if (!done && how == NULL_KEY)
            kvp_add_null(&w, key);
        if (!done && how == OTHER_KEY) {
            if (it.type == KVP_TEXT)
                kvp_add_int32(&w, key, 1);
            else
                kvp_add_text(&w, key, "x");
        }
        done = 1;
    }
    return kvp_end(&w, &len) == KVP_OK ? len : 0;
}

#define FAILS   0       /* the message is refused */
#define EMPTY   1       /* read, and the field is not written again */
#define IS_NULL 2       /* read, and the field is written again as a null */

/* Takes the full message and, key by key, drops it, sends it as a null and
 * sends it with another type: per form, whether the message is still read
 * and what the field then holds, seen by writing again what was read. */
static void test_every_key_by_key(void)
{
    static const struct {
        int from, to;
        int want[3];            /* dropped, null, of another type */
    } forms[] = {
        {  1, 10, { FAILS, FAILS, FAILS } },        /* required */
        { 11, 20, { EMPTY, EMPTY, EMPTY } },        /* optional */
        { 21, 30, { FAILS, IS_NULL, FAILS } },      /* nullable */
        { 31, 40, { EMPTY, EMPTY, EMPTY } },        /* optional nullable: it reads null, and that null is not written */
        { 41, 50, { EMPTY, EMPTY, EMPTY } },        /* list */
        { 51, 51, { FAILS, FAILS, FAILS } },        /* tupleset */
        { 52, 52, { EMPTY, EMPTY, EMPTY } }         /* optional tupleset */
    };
    static uint8_t full[EVERY_MAX], bytes[EVERY_MAX], again[EVERY_MAX];
    size_t nfull = unhex(every_full_hex, full), n, len;
    kvp_buffer b;
    kvp_message m;
    kvp_item it;
    api_every e;
    const kvp_list_st *lists[10];
    const int *on_null[10];
    int form, key, how, want, rc, bad = 0;

    on_null[0] = &e.on_int32.null;
    on_null[1] = &e.on_int64.null;
    on_null[2] = &e.on_ts.null;
    on_null[3] = &e.on_text.null;
    on_null[4] = &e.on_bin.null;
    on_null[5] = &e.on_bool.null;
    on_null[6] = &e.on_float64.null;
    on_null[7] = &e.on_ds.null;
    on_null[8] = &e.on_msg.null;
    on_null[9] = &e.on_rec.null;
    lists[0] = &e.l_int32;
    lists[1] = &e.l_int64;
    lists[2] = &e.l_ts;
    lists[3] = &e.l_text;
    lists[4] = &e.l_bin;
    lists[5] = &e.l_bool;
    lists[6] = &e.l_float64;
    lists[7] = &e.l_ds;
    lists[8] = &e.l_msg;
    lists[9] = &e.l_rec;

    for (form = 0; form < (int)(sizeof forms / sizeof forms[0]); form++) {
        for (key = forms[form].from; key <= forms[form].to; key++) {
            for (how = DROP_KEY; how <= OTHER_KEY; how++) {
                want = forms[form].want[how];
                n = change(full, nfull, (uint16_t)key, how, bytes, sizeof bytes);
                kvp_buffer_wrap(&b, bytes, n);
                rc = api_every_decode(&b, &e);
                if (want == FAILS) {
                    if (rc != KVP_E_MISSING) {
                        bad++;
                        printf("key %d, case %d: read (%d), want it refused\n", key, how, rc);
                    }
                    continue;
                }
                if (rc != KVP_OK) {
                    bad++;
                    printf("key %d, case %d: refused (%d)\n", key, how, rc);
                    continue;
                }
                if (key >= 41 && key <= 50)             /* a list: nothing of it is left */
                    bad += lists[key - 41]->count != 0;
                if (key == 52)
                    bad += e.o_set.nfields != 0;
                /* what was read, written again */
                len = 0;
                if (api_every_encode(&e, &b, again, sizeof again, &len) != KVP_OK || kvp_parse(again, len, &m) != KVP_OK) {
                    bad++;
                    printf("key %d, case %d: not written again\n", key, how);
                    continue;
                }
                rc = kvp_find(&m, (uint16_t)key, &it);
                if (want == EMPTY && rc != KVP_E_NOT_FOUND) {
                    bad++;
                    printf("key %d, case %d: the field holds something\n", key, how);
                }
                if (want == IS_NULL && kvp_is_null(&m, (uint16_t)key) != 1) {
                    bad++;
                    printf("key %d, case %d: the field is not null\n", key, how);
                }
                /* the null of an optional nullable field is there to see */
                if (key >= 31 && key <= 40 && !*on_null[key - 31]) {
                    bad++;
                    printf("key %d, case %d: its null is not set\n", key, how);
                }
            }
        }
    }
    CHECK(bad == 0);
}

/* --- the server side -----------------------------------------------------------
 * The multiplexer generated from api.kvp (api_dispatch), with no transport:
 * a handler of the application, the message it gets for each call, and a
 * context the multiplexer only passes on. Here the context is where the
 * handler leaves the bytes of what it replies, and app counts the calls.
 */
typedef struct {
    uint8_t reply[256];
    size_t  len;
} call_ctx;

static void on_login(void *app, api_login_msg *msg, void *ctx)
{
    call_ctx *c = (call_ctx *)ctx;
    kvp_buffer a;
    kvp_writer w;
    ++*(int *)app;
    if (!text_is(msg->b, &msg->request.password, "secret")) {
        /* an error reply is the handler's to send */
        kvp_begin(&w, c->reply, sizeof c->reply, API_CMD_LOGIN);
        kvp_add_text(&w, KVP_KEY_ERROR, "wrong password");
        kvp_end(&w, &c->len);
        return;
    }
    /* the reply is there, at zero: just fill it, with an arena of our own */
    kvp_buffer_init(&a, malloc, free, 0, 0);
    kvp_set_text(&a, &msg->reply.name, "BOB");
    msg->reply.expires.value = 1700000000;
    api_login_reply_encode(&msg->reply, &a, c->reply, sizeof c->reply, &c->len);
    kvp_buffer_free(&a);
}

static void on_ping(void *app, api_ping_msg *msg, void *ctx)
{
    call_ctx *c = (call_ctx *)ctx;
    kvp_writer w;
    (void)msg;
    ++*(int *)app;
    kvp_begin(&w, c->reply, sizeof c->reply, API_CMD_PING);   /* no reply declared: an empty message */
    kvp_end(&w, &c->len);
}

static void on_query(void *app, api_query_msg *msg, void *ctx)
{
    call_ctx *c = (call_ctx *)ctx;
    kvp_buffer a;
    ++*(int *)app;
    kvp_buffer_init(&a, malloc, free, 0, 0);
    msg->reply.code.value = (int32_t)msg->request.sql.size;
    kvp_tupleset_field(&a, &msg->reply.rows, KVP_INT32, "n", NULL, 0);
    kvp_tupleset_begin(&a, &msg->reply.rows);
    kvp_tupleset_int32(&a, &msg->reply.rows, 1);
    kvp_tupleset_end(&a, &msg->reply.rows);
    api_query_reply_encode(&msg->reply, &a, c->reply, sizeof c->reply, &c->len);
    kvp_buffer_free(&a);
}

static void test_server(void)
{
    uint8_t buf[256];
    size_t len = 0;
    kvp_buffer a, b;
    kvp_writer w;
    kvp_message m;
    kvp_tupledef def;
    api_handler h;
    api_login l;
    api_query q;
    api_login_reply lr;
    api_query_reply qr;
    call_ctx ctx;
    char text[32];
    int calls = 0;

    h.on_login = on_login;
    h.on_ping = on_ping;
    h.on_query = on_query;
    h.on_every = NULL;                                  /* a command nobody serves */

    /* a call: the request is decoded into the message, the handler fills the reply */
    kvp_buffer_init(&a, malloc, free, 0, 0);
    memset(&l, 0, sizeof l);
    kvp_set_text(&a, &l.user, "bob");
    kvp_set_text(&a, &l.password, "secret");
    OK(api_login_encode(&l, &a, buf, sizeof buf, &len));
    kvp_buffer_wrap(&b, buf, len);
    memset(&ctx, 0, sizeof ctx);
    CHECK(api_dispatch(&h, &calls, &b, &ctx) == KVP_OK && calls == 1);
    kvp_buffer_wrap(&b, ctx.reply, ctx.len);
    CHECK(api_login_reply_decode(&b, &lr) == KVP_OK && text_is(&b, &lr.name, "BOB") && lr.expires.value == 1700000000);
    CHECK(lr.events.count == 0 && lr.owner.has == 0);   /* what the handler did not touch is empty */

    /* an error reply */
    kvp_set_text(&a, &l.password, "no");
    OK(api_login_encode(&l, &a, buf, sizeof buf, &len));
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_dispatch(&h, &calls, &b, &ctx) == KVP_OK && calls == 2);
    kvp_buffer_wrap(&b, ctx.reply, ctx.len);
    CHECK(api_login_reply_decode(&b, &lr) == KVP_E_REPLY);
    CHECK(kvp_span_message(&b, &lr.kvp, &m) == KVP_OK);
    CHECK(kvp_error_text(&m, text, sizeof text) == KVP_OK && strcmp(text, "wrong password") == 0);

    /* a command with no reply */
    kvp_begin(&w, buf, sizeof buf, API_CMD_PING);
    kvp_end(&w, &len);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_dispatch(&h, &calls, &b, &ctx) == KVP_OK && calls == 3);
    CHECK(kvp_parse(ctx.reply, ctx.len, &m) == KVP_OK && m.command == API_CMD_PING && m.nitems == 0);

    /* a reply with a tupleset */
    memset(&q, 0, sizeof q);
    kvp_set_text(&a, &q.sql, "select");
    OK(api_query_encode(&q, &a, buf, sizeof buf, &len));
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_dispatch(&h, &calls, &b, &ctx) == KVP_OK && calls == 4);
    kvp_buffer_wrap(&b, ctx.reply, ctx.len);
    CHECK(api_query_reply_decode(&b, &qr) == KVP_OK && qr.code.value == 6 && qr.rows.nfields == 1 && qr.rows.ntuples == 1);
    CHECK(kvp_tupleset_open(&b, &qr.kvp, API_QUERY_REPLY_ROWS, &m, &def) == KVP_OK);
    kvp_buffer_free(&a);

    /* nobody is called: a command that is none of these, one whose function
     * is NULL, a request with a required field missing, bytes that are no
     * message, and no handler */
    kvp_begin(&w, buf, sizeof buf, 99);
    kvp_end(&w, &len);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_dispatch(&h, &calls, &b, &ctx) == KVP_E_NOT_FOUND);
    kvp_begin(&w, buf, sizeof buf, API_CMD_EVERY);
    kvp_end(&w, &len);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_dispatch(&h, &calls, &b, &ctx) == KVP_E_NOT_FOUND);
    kvp_begin(&w, buf, sizeof buf, API_CMD_LOGIN);
    kvp_add_text(&w, API_LOGIN_USER, "bob");
    kvp_end(&w, &len);
    kvp_buffer_wrap(&b, buf, len);
    CHECK(api_dispatch(&h, &calls, &b, &ctx) == KVP_E_MISSING);
    kvp_buffer_wrap(&b, "hello", 5);
    CHECK(api_dispatch(&h, &calls, &b, &ctx) == KVP_E_TRUNCATED);
    CHECK(api_dispatch(NULL, &calls, &b, &ctx) == KVP_E_ARGUMENT);
    CHECK(api_dispatch(&h, &calls, NULL, &ctx) == KVP_E_ARGUMENT);
    CHECK(calls == 4);
}

/* --- the client side -----------------------------------------------------------
 * The calls generated from api.kvp (api_call_login...), over a transport
 * that is none: it hands the request straight to the multiplexer, in memory,
 * so the two generated sides run against each other.
 */
typedef struct {
    const api_handler *h;
    int *calls;
} loop;

static int loop_call(void *transport, kvp_buffer *io)
{
    loop *l = (loop *)transport;
    call_ctx ctx;
    kvp_buffer b;
    kvp_buffer_wrap(&b, io->data, io->size);            /* the request, as it would arrive */
    memset(&ctx, 0, sizeof ctx);
    if (api_dispatch(l->h, l->calls, &b, &ctx) != KVP_OK)
        return 1;
    io->size = 0;                                       /* and the reply in its place */
    return kvp_buffer_append(io, ctx.reply, ctx.len);
}

static void test_client(void)
{
    kvp_buffer a, io;
    kvp_message m;
    api_handler h;
    api_client c;
    loop l;
    api_login req;
    api_login_reply reply;
    api_query q;
    api_query_reply qr;
    api_heartbeat ping;                                 /* the request of ping, as the declaration names it */
    api_every every;
    char text[32];
    int calls = 0;

    h.on_login = on_login;
    h.on_ping = on_ping;
    h.on_query = on_query;
    h.on_every = NULL;
    l.h = &h;
    l.calls = &calls;
    memset(&c, 0xEE, sizeof c);
    api_client_init(&c, loop_call, &l);
    CHECK(c.call == loop_call && c.transport == &l && c.service == API_SERVICE_ID);
    api_client_init(NULL, loop_call, &l);               /* nothing to fill */
    kvp_buffer_init(&a, malloc, free, 0, 0);            /* what the requests hold */
    kvp_buffer_init(&io, malloc, free, 0, 0);           /* the request out and the reply back */

    /* a call: the request out, the reply back, both as structs */
    memset(&req, 0, sizeof req);
    kvp_set_text(&a, &req.user, "bob");
    kvp_set_text(&a, &req.password, "secret");
    CHECK(api_call_login(&c, &req, &a, &io, &reply) == KVP_OK && calls == 1);
    CHECK(text_is(&io, &reply.name, "BOB") && reply.expires.value == 1700000000);

    /* an error reply: its text is in io */
    kvp_set_text(&a, &req.password, "no");
    CHECK(api_call_login(&c, &req, &a, &io, &reply) == KVP_E_REPLY);
    CHECK(kvp_parse(io.data, io.size, &m) == KVP_OK);
    CHECK(kvp_error_text(&m, text, sizeof text) == KVP_OK && strcmp(text, "wrong password") == 0);

    /* a command with no reply takes no reply argument */
    memset(&ping, 0, sizeof ping);
    CHECK(api_call_ping(&c, &ping, NULL, &io) == KVP_OK && calls == 3);

    /* a reply with a tupleset */
    memset(&q, 0, sizeof q);
    kvp_set_text(&a, &q.sql, "select");
    CHECK(api_call_query(&c, &q, &a, &io, &qr) == KVP_OK && qr.code.value == 6 && qr.rows.ntuples == 1);

    /* the transport could not: here nobody serves every */
    memset(&every, 0, sizeof every);
    CHECK(api_call_every(&c, &every, NULL, &io) == KVP_E_CALL);

    /* arguments */
    CHECK(api_call_login(NULL, &req, &a, &io, &reply) == KVP_E_ARGUMENT);
    CHECK(api_call_login(&c, &req, &a, NULL, &reply) == KVP_E_ARGUMENT);
    CHECK(api_call_login(&c, &req, &a, &io, NULL) == KVP_E_ARGUMENT);
    c.call = NULL;
    CHECK(api_call_login(&c, &req, &a, &io, &reply) == KVP_E_ARGUMENT);
    CHECK(calls == 4);

    kvp_buffer_free(&io);
    kvp_buffer_free(&a);
}

/* --- the id of the service ------------------------------------------------------
 * The command of a call carries the id of its service in the high 16 bits.
 * This transport is what serves several services: it reads the id, takes it
 * out and hands the message to the multiplexer of the service.
 */
typedef struct {
    loop l;
    unsigned seen;          /* the id of the last request */
    unsigned long command;  /* and its whole command */
} id_loop;

static int id_call(void *transport, kvp_buffer *io)
{
    id_loop *t = (id_loop *)transport;
    kvp_message m;
    if (kvp_header(io->data, io->size, &m) != KVP_OK)
        return 1;
    t->command = (unsigned long)m.command;
    t->seen = kvp_service(io->data);
    kvp_set_service(io->data, 0);
    return loop_call(&t->l, io);
}

static void test_service_id(void)
{
    kvp_buffer io;
    kvp_message m;
    api_handler h;
    api_client c;
    id_loop t;
    api_heartbeat ping;
    uint8_t buf[KVP_HEADER_SIZE];
    kvp_writer w;
    size_t len = 0;
    int calls = 0;
    uint32_t full = 0x00F00007ul;                       /* in variables: no constant conditions */
    unsigned id = API_SERVICE_ID, hi = 0xFFFF;

    /* the declaration of the tests names no id */
    CHECK(id == 0);
    CHECK(KVP_SERVICE(full) == 0x00F0 && KVP_NUMBER(full) == 7);
    CHECK(KVP_COMMAND(KVP_SERVICE(full), KVP_NUMBER(full)) == full && KVP_COMMAND(hi, hi) == 0xFFFFFFFFul);

    /* the id in the bytes of a message: written and read, and the message still valid */
    kvp_begin(&w, buf, sizeof buf, 7);
    CHECK(kvp_end(&w, &len) == KVP_OK && len == KVP_HEADER_SIZE);
    CHECK(kvp_service(buf) == 0);
    kvp_set_service(buf, 0x00F0);
    CHECK(kvp_service(buf) == 0x00F0 && buf[4] == 7 && buf[5] == 0 && buf[6] == 0xF0 && buf[7] == 0);
    CHECK(kvp_parse(buf, len, &m) == KVP_OK && m.command == 0x00F00007ul);
    kvp_set_service(buf, 0xFFFF);
    CHECK(kvp_parse(buf, len, &m) == KVP_OK && m.command == 0xFFFF0007ul && kvp_service(buf) == 0xFFFF);
    kvp_set_service(buf, 0);
    CHECK(kvp_parse(buf, len, &m) == KVP_OK && m.command == 7);
    CHECK(kvp_service(NULL) == 0);
    kvp_set_service(NULL, 1);

    memset(&h, 0, sizeof h);
    h.on_ping = on_ping;
    t.l.h = &h;
    t.l.calls = &calls;
    t.seen = 99;
    t.command = 0;
    api_client_init(&c, id_call, &t);
    kvp_buffer_init(&io, malloc, free, 0, 0);
    memset(&ping, 0, sizeof ping);

    /* a call carries the id of the client: the one of the declaration... */
    CHECK(api_call_ping(&c, &ping, NULL, &io) == KVP_OK && calls == 1);
    CHECK(t.seen == 0 && t.command == API_CMD_PING);
    /* ...or the one the client was given, when the server has the service under another */
    c.service = 0x00F0;
    CHECK(api_call_ping(&c, &ping, NULL, &io) == KVP_OK && calls == 2);
    CHECK(t.seen == 0x00F0 && t.command == (0x00F00000ul | API_CMD_PING));
    c.service = 0xFFFF;
    CHECK(api_call_ping(&c, &ping, NULL, &io) == KVP_OK && calls == 3);
    CHECK(t.seen == 0xFFFF && t.command == (0xFFFF0000ul | API_CMD_PING));

    /* the multiplexer knows a command by its number alone: with the id still
     * in it the command is none of the service */
    c.call = loop_call;
    c.transport = &t.l;
    CHECK(api_call_ping(&c, &ping, NULL, &io) == KVP_E_CALL && calls == 3);

    kvp_buffer_free(&io);
}

int main(void)
{
    test_write_canonical();
    test_read_canonical();
    test_query();
    test_big();
    test_no_fields();
    test_errors();
    test_every_write();
    test_every_read();
    test_every_key_by_key();
    test_server();
    test_client();
    test_service_id();
    if (failures) {
        printf("kvpack generated C: %d failure(s)\n", failures);
        return 1;
    }
    printf("kvpack generated C: all good (%d-bit)\n", (int)(sizeof(void *) * 8));
    return 0;
}
