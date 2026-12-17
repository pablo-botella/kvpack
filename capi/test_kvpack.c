/*
 * test_kvpack.c — exercises the C writer and reader: the canonical
 * message shared with the Go and Harbour tests (same bytes), a round trip
 * with lists and nested messages, and every rejection. Exit code 0 when
 * all good; each failure prints its line.
 *   build.bat    (MSVC)   or   make    (gcc / MinGW)
 */
#include "kvpack.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond) do { if (!(cond)) { failures++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

/* The canonical message: command 7, int32 -2, int64 1234567890123,
 * ts 1700000000, text "héllo" (UTF-8), bin 00 ff 10, under keys 1..5. */
static const uint8_t canonical[] = {
    0x4b, 0x56, 0x50, 0x02, 0x07, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x50, 0x00, 0x00, 0x00,
    0x79, 0xef, 0x4d, 0x43, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x04, 0x00, 0x00, 0x00,
    0xfe, 0xff, 0xff, 0xff, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x02, 0x00, 0x08, 0x00, 0x00, 0x00,
    0xcb, 0x04, 0xfb, 0x71, 0x1f, 0x01, 0x00, 0x00, 0x03, 0x00, 0x03, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x00, 0xf1, 0x53, 0x65, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x04, 0x00, 0x06, 0x00, 0x00, 0x00,
    0x68, 0xc3, 0xa9, 0x6c, 0x6c, 0x6f, 0x00, 0x00, 0x05, 0x00, 0x05, 0x00, 0x03, 0x00, 0x00, 0x00,
    0x00, 0xff, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00
};

/* The second canonical message, the later types: command 8, bool true,
 * bool false, float64 1.5, ds "20261111", null ds (8 spaces), under keys 1..5. */
static const uint8_t canonical2[] = {
    0x4b, 0x56, 0x50, 0x02, 0x08, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x50, 0x00, 0x00, 0x00,
    0x4e, 0x31, 0x87, 0xf1, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x07, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x07, 0x00, 0x01, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x08, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f, 0x04, 0x00, 0x09, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x32, 0x30, 0x32, 0x36, 0x31, 0x31, 0x31, 0x31, 0x05, 0x00, 0x09, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20
};

static void reseal(uint8_t *b, size_t len);

static void test_canonical2(void)
{
    uint8_t buf[128], b[sizeof canonical2];
    kvp_writer w;
    kvp_message m;
    size_t len = 0;
    int bv = -1;
    double f = 0;
    int32_t ds = -1;

    kvp_begin(&w, buf, sizeof buf, 8);
    kvp_add_bool(&w, 1, 7);                   /* nonzero is true */
    kvp_add_bool(&w, 2, 0);
    kvp_add_float64(&w, 3, 1.5);
    kvp_add_ds(&w, 4, 20261111);
    kvp_add_ds(&w, 5, 0);
    CHECK(kvp_end(&w, &len) == KVP_OK);
    CHECK(len == sizeof canonical2);
    CHECK(memcmp(buf, canonical2, sizeof canonical2) == 0);

    CHECK(kvp_parse(canonical2, sizeof canonical2, &m) == KVP_OK);
    CHECK(kvp_get_bool(&m, 1, &bv) == KVP_OK && bv == 1);
    CHECK(kvp_get_bool(&m, 2, &bv) == KVP_OK && bv == 0);
    CHECK(kvp_get_float64(&m, 3, &f) == KVP_OK && f == 1.5);
    CHECK(kvp_get_ds(&m, 4, &ds) == KVP_OK && ds == 20261111);
    CHECK(kvp_get_ds(&m, 5, &ds) == KVP_OK && ds == 0);
    CHECK(kvp_get_bool(&m, 3, &bv) == KVP_E_TYPE);

    /* a bool other than 0/1 is refused */
    memcpy(b, canonical2, sizeof b);
    b[32] = 2;
    reseal(b, sizeof b);
    CHECK(kvp_parse(b, sizeof b, &m) == KVP_E_FORMAT);

    /* like SToD, a ds that is no real day reads as the null date: the value
     * of key 4 lies at 80..87 */
    {
        static const char *const bad[] = { "20260230", "20261311", "00000000", "2026111x", "2026    ", NULL };
        const char *const *s;
        for (s = bad; *s; s++) {
            memcpy(b, canonical2, sizeof b);
            memcpy(b + 80, *s, 8);
            reseal(b, sizeof b);
            ds = -1;
            CHECK(kvp_parse(b, sizeof b, &m) == KVP_OK);
            CHECK(kvp_get_ds(&m, 4, &ds) == KVP_OK && ds == 0);
        }
    }

    /* and what is no real day is written as the null date */
    {
        static const int32_t bad[] = { 20260230, 20261311, 20250229, 20260000, -1, 100000000 };
        size_t i;
        for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            kvp_begin(&w, buf, sizeof buf, 8);
            CHECK(kvp_add_ds(&w, 1, bad[i]) == KVP_OK);
            CHECK(memcmp(buf + KVP_HEADER_SIZE + KVP_ITEM_SIZE, "        ", 8) == 0);
        }
    }
    kvp_begin(&w, buf, sizeof buf, 8);
    CHECK(kvp_add_ds(&w, 1, 20240229) == KVP_OK && kvp_add_ds(&w, 2, 99991231) == KVP_OK
          && kvp_add_ds(&w, 3, 10101) == KVP_OK);
    CHECK(kvp_end(&w, &len) == KVP_OK && kvp_parse(buf, len, &m) == KVP_OK);
    CHECK(kvp_get_ds(&m, 1, &ds) == KVP_OK && ds == 20240229);
    CHECK(kvp_get_ds(&m, 3, &ds) == KVP_OK && ds == 10101);
}

/* The third canonical message, the null type: command 9, int32 7, null,
 * an empty text, under keys 1..3. */
static const uint8_t canonical3[] = {
    0x4b, 0x56, 0x50, 0x02, 0x09, 0x00, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x20, 0x00, 0x00, 0x00,
    0x01, 0xca, 0xf6, 0xa3, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x04, 0x00, 0x00, 0x00,
    0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00
};

static void test_canonical3(void)
{
    uint8_t buf[64], b[sizeof canonical3];
    kvp_writer w;
    kvp_message m;
    kvp_item it;
    kvp_utf8 t;
    size_t len = 0;
    int32_t i32 = 0;

    kvp_begin(&w, buf, sizeof buf, 9);
    kvp_add_int32(&w, 1, 7);
    kvp_add_null(&w, 2);
    kvp_add_text(&w, 3, "");
    CHECK(kvp_end(&w, &len) == KVP_OK);
    CHECK(len == sizeof canonical3);
    CHECK(memcmp(buf, canonical3, sizeof canonical3) == 0);

    CHECK(kvp_parse(canonical3, sizeof canonical3, &m) == KVP_OK);
    CHECK(kvp_is_null(&m, 2) == 1);
    CHECK(kvp_is_null(&m, 1) == 0 && kvp_is_null(&m, 3) == 0);
    CHECK(kvp_is_null(&m, 9) == 0);                             /* absent is not null */
    CHECK(kvp_find(&m, 2, &it) == KVP_OK && it.type == KVP_NULL && it.size == 0);
    CHECK(kvp_get_int32(&m, 2, &i32) == KVP_E_TYPE);            /* never reinterpreted */
    CHECK(kvp_get_utf8(&m, 2, &t) == KVP_E_TYPE);
    CHECK(kvp_get_utf8(&m, 3, &t) == KVP_OK && t.len == 0);
    CHECK(strcmp(kvp_type_str(KVP_NULL), "null") == 0);

    /* a null carries no value: the size of key 2 lies at 44; the bytes it
     * claims are the header of the next item, so nitems drops to 2 */
    memcpy(b, canonical3, sizeof b);
    b[44] = 8;
    b[8] = 2;
    reseal(b, sizeof b);
    CHECK(kvp_parse(b, sizeof b, &m) == KVP_E_FORMAT);
    kvp_begin(&w, buf, sizeof buf, 9);
    CHECK(kvp_add(&w, 1, KVP_NULL, "x", 1) == KVP_E_TYPE);
}

/* The fourth canonical message, tuples: command 10. Under key 1 a
 * definition (id int32, name text with meta "len=40", born ds) and two
 * tuples: 1, "Ana", 1980-01-15 and 2, "Luis", null. Under key 2 a
 * definition (n int64) with no tuples. */
static const uint8_t canonical4[] = {
    0x4b, 0x56, 0x50, 0x02, 0x0a, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00, 0xd0, 0x00, 0x00, 0x00,
    0xf6, 0xa0, 0xc6, 0x1f, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x0b, 0x00, 0x40, 0x00, 0x00, 0x00,
    0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x69, 0x64, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x04, 0x00, 0x06, 0x00, 0x00, 0x00,
    0x6e, 0x61, 0x6d, 0x65, 0x00, 0x00, 0x00, 0x00, 0x6c, 0x65, 0x6e, 0x3d, 0x34, 0x30, 0x00, 0x00,
    0x09, 0x00, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x62, 0x6f, 0x72, 0x6e, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x0c, 0x00, 0x30, 0x00, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x04, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x04, 0x00, 0x03, 0x00, 0x00, 0x00,
    0x41, 0x6e, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00, 0x09, 0x00, 0x08, 0x00, 0x00, 0x00,
    0x31, 0x39, 0x38, 0x30, 0x30, 0x31, 0x31, 0x35, 0x01, 0x00, 0x0c, 0x00, 0x28, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x01, 0x00, 0x04, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x04, 0x00, 0x04, 0x00, 0x00, 0x00, 0x4c, 0x75, 0x69, 0x73, 0x00, 0x00, 0x00, 0x00,
    0x03, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x0b, 0x00, 0x18, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x6e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static int utf8_is(const kvp_utf8 *t, const char *s)
{
    return t->len == strlen(s) && memcmp(t->p, s, t->len) == 0;
}

static void test_canonical4(void)
{
    uint8_t buf[256];
    kvp_writer w, def, row;
    kvp_message m;
    kvp_tupledef d;
    kvp_field fd;
    kvp_item it, f;
    kvp_utf8 t;
    size_t len = 0;
    int32_t i32 = 0;
    int n = 0;

    kvp_begin(&w, buf, sizeof buf, 10);
    CHECK(kvp_begin_tupledef(&w, 1, &def) == KVP_OK);
    CHECK(kvp_tupledef_add(&def, KVP_INT32, "id", NULL, 0) == KVP_OK);
    CHECK(kvp_tupledef_add(&def, KVP_TEXT, "name", "len=40", KVP_STRLEN) == KVP_OK);   /* a meta that is a string */
    CHECK(kvp_tupledef_add(&def, KVP_DS, "born", NULL, KVP_STRLEN) == KVP_OK);         /* and none */
    CHECK(kvp_end_tupledef(&w, &def) == KVP_OK);

    CHECK(kvp_begin_tuple(&w, 1, &row) == KVP_OK);
    kvp_tuple_int32(&row, 1);
    kvp_tuple_text(&row, "Ana");
    kvp_tuple_ds(&row, 19800115);
    CHECK(kvp_end_tuple(&w, &row) == KVP_OK);

    CHECK(kvp_begin_tuple(&w, 1, &row) == KVP_OK);
    kvp_tuple_int32(&row, 2);
    t = kvp_utf8_of("Luis");
    kvp_tuple_utf8(&row, &t);
    kvp_tuple_null(&row);
    CHECK(kvp_end_tuple(&w, &row) == KVP_OK);

    CHECK(kvp_begin_tupledef(&w, 2, &def) == KVP_OK);
    CHECK(kvp_tupledef_add(&def, KVP_INT64, "n", NULL, 0) == KVP_OK);
    CHECK(kvp_end_tupledef(&w, &def) == KVP_OK);

    CHECK(kvp_end(&w, &len) == KVP_OK);
    CHECK(len == sizeof canonical4);
    CHECK(memcmp(buf, canonical4, sizeof canonical4) == 0);

    CHECK(kvp_parse(canonical4, sizeof canonical4, &m) == KVP_OK);
    CHECK(kvp_get_tupledef(&m, 1, &d) == KVP_OK && d.nfields == 3);
    CHECK(kvp_tupledef_field(&d, 0, &fd) == KVP_OK && fd.type == KVP_INT32 && utf8_is(&fd.name, "id") && fd.meta.len == 0);
    CHECK(kvp_tupledef_field(&d, 1, &fd) == KVP_OK && fd.type == KVP_TEXT && utf8_is(&fd.name, "name"));
    CHECK(fd.meta.len == 6 && memcmp(fd.meta.p, "len=40", 6) == 0);
    CHECK(kvp_tupledef_field(&d, 2, &fd) == KVP_OK && fd.type == KVP_DS && utf8_is(&fd.name, "born"));
    CHECK(kvp_tupledef_field(&d, 3, &fd) == KVP_E_NOT_FOUND);

    for (it = d.item; kvp_tuple_next(&m, &it) == KVP_OK; ) {
        n++;
        CHECK(kvp_tuple_field(&d, &it, 0, &f) == KVP_OK && f.key == 1 && kvp_int32(&f, &i32) == KVP_OK && i32 == n);
        CHECK(kvp_tuple_field(&d, &it, 1, &f) == KVP_OK && kvp_item_utf8(&f, &t) == KVP_OK);
        CHECK(utf8_is(&t, n == 1 ? "Ana" : "Luis"));
        CHECK(kvp_tuple_field(&d, &it, 2, &f) == KVP_OK);
        if (n == 1) {
            CHECK(f.type == KVP_DS && kvp_ds(&f, &i32) == KVP_OK && i32 == 19800115);
        } else {
            CHECK(f.type == KVP_NULL && f.size == 0);
            CHECK(kvp_ds(&f, &i32) == KVP_E_TYPE);              /* a null is never a value */
        }
        CHECK(kvp_tuple_field(&d, &it, 3, &f) == KVP_E_NOT_FOUND);
        CHECK(kvp_tuple_field(&d, &it, 0, &f) == KVP_OK && kvp_item_utf8(&f, &t) == KVP_E_TYPE);
    }
    CHECK(n == 2);

    /* the definition with no tuples */
    CHECK(kvp_get_tupledef(&m, 2, &d) == KVP_OK && d.nfields == 1);
    it = d.item;
    CHECK(kvp_tuple_next(&m, &it) == KVP_E_NOT_FOUND);
    CHECK(kvp_get_tupledef(&m, 9, &d) == KVP_E_NOT_FOUND);
    CHECK(strcmp(kvp_type_str(KVP_TUPLEDEF), "tupledef") == 0 && strcmp(kvp_type_str(KVP_TUPLE), "tuple") == 0);
}

/* put_def and put_row write, raw, a definition (n int32, s text) and one
 * tuple of it (1, "a"): the order tests below place them at will. */
static const uint8_t raw_def[] = {
    0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x01, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 'n', 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 's', 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};
static const uint8_t raw_row[] = {
    0x01, 0x00, 0x01, 0x00, 0x04, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x04, 0x00, 0x01, 0x00, 0x00, 0x00, 'a', 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00
};

static int parses(kvp_writer *w)
{
    kvp_message m;
    size_t len = 0;
    if (kvp_end(w, &len) != KVP_OK)
        return -100;
    return kvp_parse(w->buf, len, &m);
}

/* bad_row says how a message with raw_def and raw_row, changed at one
 * byte, parses; bad_def the same with the change in the definition. */
static int bad_row(size_t at, uint8_t v)
{
    uint8_t buf[256], r[sizeof raw_row];
    kvp_writer w;
    memcpy(r, raw_row, sizeof r);
    r[at] = v;
    kvp_begin(&w, buf, sizeof buf, 1);
    kvp_add(&w, 1, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    kvp_add(&w, 1, KVP_TUPLE, r, sizeof r);
    return parses(&w);
}

static int bad_def(size_t at, uint8_t v)
{
    uint8_t buf[256], d[sizeof raw_def];
    kvp_writer w;
    memcpy(d, raw_def, sizeof d);
    d[at] = v;
    kvp_begin(&w, buf, sizeof buf, 1);
    kvp_add(&w, 1, KVP_TUPLEDEF, d, sizeof d);
    return parses(&w);
}

static void test_tuple_order(void)
{
    uint8_t buf[512], d[sizeof raw_def + 1];
    kvp_writer w, def, row;
    int32_t one = 1;

    /* a reader holds tuples to their order */
    kvp_begin(&w, buf, sizeof buf, 1);
    kvp_add(&w, 1, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    kvp_add(&w, 1, KVP_TUPLE, raw_row, sizeof raw_row);
    kvp_add(&w, 1, KVP_TUPLE, raw_row, sizeof raw_row);
    kvp_add(&w, 2, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    kvp_add(&w, 2, KVP_TUPLE, raw_row, sizeof raw_row);
    kvp_add_int32(&w, 5, 1);
    CHECK(parses(&w) == KVP_OK);

    kvp_begin(&w, buf, sizeof buf, 1);                          /* no definition */
    kvp_add(&w, 1, KVP_TUPLE, raw_row, sizeof raw_row);
    CHECK(parses(&w) == KVP_E_FORMAT);

    kvp_begin(&w, buf, sizeof buf, 1);                          /* under another key */
    kvp_add(&w, 1, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    kvp_add(&w, 2, KVP_TUPLE, raw_row, sizeof raw_row);
    CHECK(parses(&w) == KVP_E_FORMAT);

    kvp_begin(&w, buf, sizeof buf, 1);                          /* an item in between */
    kvp_add(&w, 1, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    kvp_add_int32(&w, 5, 1);
    kvp_add(&w, 1, KVP_TUPLE, raw_row, sizeof raw_row);
    CHECK(parses(&w) == KVP_E_FORMAT);

    kvp_begin(&w, buf, sizeof buf, 1);                          /* two definitions under a key */
    kvp_add(&w, 1, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    kvp_add(&w, 2, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    kvp_add(&w, 1, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    CHECK(parses(&w) == KVP_E_FORMAT);

    kvp_begin(&w, buf, sizeof buf, 1);                          /* one field short */
    kvp_add(&w, 1, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    kvp_add(&w, 1, KVP_TUPLE, raw_row, 16);
    CHECK(parses(&w) == KVP_E_FORMAT);

    CHECK(bad_row(0, 1) == KVP_OK);                             /* the bytes as they are */
    CHECK(bad_row(4, 3) == KVP_E_FORMAT);                       /* an int32 field of 3 bytes */
    CHECK(bad_row(20, 9) == KVP_E_FORMAT);                      /* a field size past the end */
    CHECK(bad_row(2, KVP_TEXT) == KVP_E_FORMAT);                /* a field of another type than declared */
    CHECK(bad_row(2, KVP_NULL) == KVP_E_FORMAT);                /* a null that carries a value */
    CHECK(bad_row(0, 2) == KVP_E_FORMAT);                       /* a key that is not the position */
    CHECK(bad_row(16, 1) == KVP_E_FORMAT);
    CHECK(bad_row(12, 1) == KVP_E_FORMAT);                      /* padding that is not zeros */
    CHECK(bad_row(sizeof raw_row - 1, 1) == KVP_E_FORMAT);
    CHECK(bad_def(0, 2) == KVP_OK);
    CHECK(bad_def(4, 1) == KVP_E_FORMAT);                       /* reserved */
    CHECK(bad_def(0, 3) == KVP_E_FORMAT);                       /* more fields than there are */
    CHECK(bad_def(12, 1) == KVP_E_FORMAT);                      /* a meta that is not there */
    CHECK(bad_def(17, 1) == KVP_E_FORMAT);                      /* the padding of a name */

    kvp_begin(&w, buf, sizeof buf, 1);                          /* a null in each field is fine */
    kvp_add(&w, 1, KVP_TUPLEDEF, raw_def, sizeof raw_def);
    kvp_add(&w, 1, KVP_TUPLE, "\x01\x00\x0a\x00\x00\x00\x00\x00\x02\x00\x0a\x00\x00\x00\x00\x00", 16);
    CHECK(parses(&w) == KVP_OK);

    kvp_begin(&w, buf, sizeof buf, 1);                          /* a definition cut short */
    kvp_add(&w, 1, KVP_TUPLEDEF, raw_def, sizeof raw_def - 1);
    CHECK(parses(&w) == KVP_E_FORMAT);

    memcpy(d, raw_def, sizeof raw_def);                         /* with bytes left over */
    d[sizeof raw_def] = 0;
    kvp_begin(&w, buf, sizeof buf, 1);
    kvp_add(&w, 1, KVP_TUPLEDEF, d, sizeof d);
    CHECK(parses(&w) == KVP_E_FORMAT);

    memcpy(d, raw_def, sizeof raw_def);                         /* a repeated name */
    d[32] = 'n';
    kvp_begin(&w, buf, sizeof buf, 1);
    kvp_add(&w, 1, KVP_TUPLEDEF, d, sizeof raw_def);
    CHECK(parses(&w) == KVP_E_FORMAT);

    memcpy(d, raw_def, sizeof raw_def);                         /* null as a field type */
    d[24] = KVP_NULL;
    kvp_begin(&w, buf, sizeof buf, 1);
    kvp_add(&w, 1, KVP_TUPLEDEF, d, sizeof raw_def);
    CHECK(parses(&w) == KVP_E_FORMAT);

    /* and so does the writer */
    kvp_begin(&w, buf, sizeof buf, 1);
    CHECK(kvp_begin_tuple(&w, 1, &row) == KVP_E_FORMAT);        /* no definition */

    kvp_begin(&w, buf, sizeof buf, 1);
    kvp_begin_tupledef(&w, 1, &def);
    CHECK(kvp_tupledef_add(&def, KVP_INT32, "n", NULL, 0) == KVP_OK);
    CHECK(kvp_tupledef_add(&def, KVP_TEXT, "n", NULL, 0) == KVP_E_ARGUMENT);    /* repeated name */
    kvp_begin(&w, buf, sizeof buf, 1);
    kvp_begin_tupledef(&w, 1, &def);
    CHECK(kvp_tupledef_add(&def, KVP_INT32, "", NULL, 0) == KVP_E_ARGUMENT);
    kvp_begin(&w, buf, sizeof buf, 1);
    kvp_begin_tupledef(&w, 1, &def);
    CHECK(kvp_tupledef_add(&def, KVP_TUPLE, "t", NULL, 0) == KVP_E_TYPE);
    CHECK(kvp_end_tupledef(&w, &def) == KVP_E_TYPE);            /* the failure reaches the message */

#define OPEN_DEF() \
    kvp_begin(&w, buf, sizeof buf, 1); \
    kvp_begin_tupledef(&w, 1, &def); \
    kvp_tupledef_add(&def, KVP_INT32, "n", NULL, 0); \
    kvp_tupledef_add(&def, KVP_TEXT, "s", NULL, 0); \
    CHECK(kvp_end_tupledef(&w, &def) == KVP_OK)

    OPEN_DEF();
    CHECK(kvp_begin_tupledef(&w, 1, &def) == KVP_E_FORMAT);     /* a second definition */

    OPEN_DEF();
    CHECK(kvp_begin_tuple(&w, 2, &row) == KVP_E_FORMAT);        /* another key */

    OPEN_DEF();
    kvp_add_int32(&w, 5, one);
    CHECK(kvp_begin_tuple(&w, 1, &row) == KVP_E_FORMAT);        /* an item in between */

    OPEN_DEF();
    kvp_begin_tuple(&w, 1, &row);
    CHECK(kvp_tuple_text(&row, "x") == KVP_E_TYPE);             /* a text for the int32 */
    CHECK(kvp_end_tuple(&w, &row) == KVP_E_TYPE);

    OPEN_DEF();
    kvp_begin_tuple(&w, 1, &row);
    kvp_tuple_int32(&row, 1);
    CHECK(kvp_end_tuple(&w, &row) == KVP_E_FORMAT);             /* one value short */

    OPEN_DEF();
    kvp_begin_tuple(&w, 1, &row);
    kvp_tuple_int32(&row, 1);
    kvp_tuple_null(&row);
    CHECK(kvp_tuple_null(&row) == KVP_E_FORMAT);                /* one value too many */

    OPEN_DEF();                                                 /* two tuples, then the message */
    kvp_begin_tuple(&w, 1, &row);
    kvp_tuple_null(&row);
    kvp_tuple_text(&row, "");
    CHECK(kvp_end_tuple(&w, &row) == KVP_OK);
    kvp_begin_tuple(&w, 1, &row);
    kvp_tuple_int32(&row, 7);
    kvp_tuple_null(&row);
    CHECK(kvp_end_tuple(&w, &row) == KVP_OK);
    CHECK(parses(&w) == KVP_OK);
#undef OPEN_DEF

    /* a small buffer fails as any other add */
    kvp_begin(&w, buf, 56, 1);
    kvp_begin_tupledef(&w, 1, &def);
    CHECK(kvp_tupledef_add(&def, KVP_TEXT, "a_long_field_name", NULL, 0) == KVP_E_FULL);
    CHECK(kvp_end_tupledef(&w, &def) == KVP_E_FULL);
}

static void test_write_canonical(void)
{
    uint8_t buf[256];
    kvp_writer w;
    size_t len = 0;
    static const uint8_t three[] = { 0x00, 0xff, 0x10 };
    CHECK(kvp_begin(&w, buf, sizeof buf, 7) == KVP_OK);
    CHECK(kvp_add_int32(&w, 1, -2) == KVP_OK);
    CHECK(kvp_add_int64(&w, 2, (int64_t)1234567890 * 1000 + 123) == KVP_OK);
    CHECK(kvp_add_ts(&w, 3, (int64_t)1700000000) == KVP_OK);
    CHECK(kvp_add_text(&w, 4, "h\xc3\xa9llo") == KVP_OK);
    CHECK(kvp_add_bin(&w, 5, three, 3) == KVP_OK);
    CHECK(kvp_end(&w, &len) == KVP_OK);
    CHECK(len == sizeof canonical);
    CHECK(memcmp(buf, canonical, sizeof canonical) == 0);
    CHECK(kvp_room(5, 4 + 8 + 8 + 6 + 3) >= sizeof canonical);
}

static void test_read_canonical(void)
{
    kvp_message m;
    kvp_item it;
    int32_t i32 = 0;
    int64_t i64 = 0, ts = 0;
    char text[16];
    const void *bytes = NULL;
    uint32_t size = 0;
    int n = 0, rc;

    CHECK(kvp_parse(canonical, sizeof canonical, &m) == KVP_OK);
    CHECK(m.command == 7 && m.nitems == 5 && m.size == 80 && m.crc32 == 0x434def79u);
    CHECK(m.len == sizeof canonical);

    CHECK(kvp_get_int32(&m, 1, &i32) == KVP_OK && i32 == -2);
    CHECK(kvp_get_int64(&m, 2, &i64) == KVP_OK && i64 == (int64_t)1234567890 * 1000 + 123);
    CHECK(kvp_get_ts(&m, 3, &ts) == KVP_OK && ts == (int64_t)1700000000);
    CHECK(kvp_get_text(&m, 4, text, sizeof text) == KVP_OK && strcmp(text, "h\xc3\xa9llo") == 0);
    CHECK(kvp_get_bin(&m, 5, &bytes, &size) == KVP_OK && size == 3 && ((const uint8_t *)bytes)[1] == 0xff);

    /* wrong type, absent key, truncated text */
    CHECK(kvp_get_text(&m, 1, text, sizeof text) == KVP_E_TYPE);
    CHECK(kvp_get_int32(&m, 9, &i32) == KVP_E_NOT_FOUND);
    CHECK(kvp_get_text(&m, 4, text, 3) == KVP_E_FULL && strcmp(text, "h\xc3") == 0);
    CHECK(kvp_error_text(&m, text, sizeof text) == KVP_E_NOT_FOUND);

    /* the walk sees the five items in order */
    for (rc = kvp_first(&m, &it); rc == KVP_OK; rc = kvp_next(&m, &it)) {
        n++;
        CHECK(it.key == n && it.type == n);
    }
    CHECK(rc == KVP_E_NOT_FOUND && n == 5);

    /* header only */
    CHECK(kvp_header(canonical, KVP_HEADER_SIZE, &m) == KVP_OK && m.size == 80);
    CHECK(kvp_header(canonical, 10, &m) == KVP_E_TRUNCATED);
}

static void test_lists_and_nested(void)
{
    uint8_t row1[64], row2[64], buf[256];
    kvp_writer w;
    size_t l1, l2, len;
    kvp_message m, sub;
    kvp_item it;
    int32_t id = 0;
    char text[16];
    int n = 0, rc;

    CHECK(kvp_begin(&w, row1, sizeof row1, 100) == KVP_OK);
    CHECK(kvp_add_int32(&w, 1, 1) == KVP_OK);
    CHECK(kvp_add_text(&w, 2, "a") == KVP_OK);
    CHECK(kvp_end(&w, &l1) == KVP_OK);
    CHECK(kvp_begin(&w, row2, sizeof row2, 100) == KVP_OK);
    CHECK(kvp_add_int32(&w, 1, 2) == KVP_OK);
    CHECK(kvp_add_text(&w, 2, "b") == KVP_OK);
    CHECK(kvp_end(&w, &l2) == KVP_OK);

    CHECK(kvp_begin(&w, buf, sizeof buf, 5) == KVP_OK);
    CHECK(kvp_add_msg(&w, 1, row1, l1) == KVP_OK);
    CHECK(kvp_add_msg(&w, 1, row2, l2) == KVP_OK);
    CHECK(kvp_add_text(&w, 2, "tail") == KVP_OK);
    CHECK(kvp_end(&w, &len) == KVP_OK);

    CHECK(kvp_parse(buf, len, &m) == KVP_OK);
    for (rc = kvp_find(&m, 1, &it); rc == KVP_OK; rc = kvp_find_next(&m, &it)) {
        n++;
        CHECK(kvp_msg(&it, &sub) == KVP_OK && sub.command == 100);
        CHECK(kvp_get_int32(&sub, 1, &id) == KVP_OK && id == n);
    }
    CHECK(n == 2);
    CHECK(kvp_get_msg(&m, 1, &sub) == KVP_OK && kvp_get_text(&sub, 2, text, sizeof text) == KVP_OK && strcmp(text, "a") == 0);
    CHECK(kvp_get_msg(&m, 2, &sub) == KVP_E_TYPE);

    /* a corrupt nested message makes the parent unparsable */
    CHECK(kvp_begin(&w, buf, sizeof buf, 5) == KVP_OK);
    CHECK(kvp_add(&w, 1, KVP_MSG, "KVP\x02junk", 8) == KVP_OK);
    CHECK(kvp_end(&w, &len) == KVP_OK);
    CHECK(kvp_parse(buf, len, &m) == KVP_E_FORMAT);

    /* an error reply */
    CHECK(kvp_begin(&w, buf, sizeof buf, 9) == KVP_OK);
    CHECK(kvp_add_text(&w, KVP_KEY_ERROR, "no such user") == KVP_OK);
    CHECK(kvp_end(&w, &len) == KVP_OK);
    CHECK(kvp_parse(buf, len, &m) == KVP_OK);
    CHECK(kvp_error_text(&m, text, sizeof text) == KVP_OK && strcmp(text, "no such user") == 0);

    /* an empty message */
    CHECK(kvp_begin(&w, buf, sizeof buf, 3) == KVP_OK);
    CHECK(kvp_end(&w, &len) == KVP_OK && len == KVP_HEADER_SIZE);
    CHECK(kvp_parse(buf, len, &m) == KVP_OK && m.nitems == 0);
    CHECK(kvp_first(&m, &it) == KVP_E_NOT_FOUND);
}

static void test_writer_limits(void)
{
    uint8_t buf[48];
    kvp_writer w;
    size_t len;
    CHECK(kvp_begin(&w, buf, 10, 1) == KVP_E_FULL);
    CHECK(kvp_begin(&w, NULL, 100, 1) == KVP_E_ARGUMENT);
    CHECK(kvp_begin(&w, buf, sizeof buf, 1) == KVP_OK);
    CHECK(kvp_add_text(&w, 1, "0123456789ab") == KVP_OK);     /* 24 + 8 + 12 + 4 = 48 */
    CHECK(kvp_add_int32(&w, 2, 1) == KVP_E_FULL);
    CHECK(kvp_add_int32(&w, 3, 1) == KVP_E_FULL);              /* stays failed */
    CHECK(kvp_end(&w, &len) == KVP_E_FULL);
    CHECK(kvp_begin(&w, buf, sizeof buf, 1) == KVP_OK);
    CHECK(kvp_add(&w, 1, KVP_INT32, "abc", 3) == KVP_E_TYPE);
    CHECK(kvp_begin(&w, buf, sizeof buf, 1) == KVP_OK);
    CHECK(kvp_add(&w, 1, 99, "abc", 3) == KVP_E_TYPE);
    CHECK(kvp_begin(&w, buf, sizeof buf, 1) == KVP_OK);
    CHECK(kvp_add_text(&w, 1, NULL) == KVP_E_ARGUMENT);
}

/* reseal recomputes the crc after a deliberate corruption, so the
 * structural checks are what rejects it. */
static void reseal(uint8_t *b, size_t len)
{
    uint32_t crc = kvp_crc32(0, b + KVP_HEADER_SIZE, len - KVP_HEADER_SIZE);
    b[16] = (uint8_t)crc; b[17] = (uint8_t)(crc >> 8); b[18] = (uint8_t)(crc >> 16); b[19] = (uint8_t)(crc >> 24);
}

static void test_reader_rejects(void)
{
    uint8_t b[sizeof canonical + 1];
    kvp_message m;

    memcpy(b, canonical, sizeof canonical);
    b[0] ^= 0xff;
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_MAGIC);

    memcpy(b, canonical, sizeof canonical);
    b[3] = 1;
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_VERSION);

    CHECK(kvp_parse(canonical, 10, &m) == KVP_E_TRUNCATED);
    CHECK(kvp_parse(canonical, sizeof canonical - 1, &m) == KVP_E_TRUNCATED);
    memcpy(b, canonical, sizeof canonical);
    b[sizeof canonical] = 0;
    CHECK(kvp_parse(b, sizeof canonical + 1, &m) == KVP_E_FORMAT);

    memcpy(b, canonical, sizeof canonical);
    b[sizeof canonical - 1] ^= 0xff;
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_CRC);

    memcpy(b, canonical, sizeof canonical);
    b[8] = 6;                                   /* nitems too big */
    reseal(b, sizeof canonical);
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_FORMAT);

    memcpy(b, canonical, sizeof canonical);
    b[8] = 4;                                   /* nitems too small */
    reseal(b, sizeof canonical);
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_FORMAT);

    memcpy(b, canonical, sizeof canonical);
    b[28] = 3;                                  /* int32 with size 3 */
    reseal(b, sizeof canonical);
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_FORMAT);

    memcpy(b, canonical, sizeof canonical);
    b[26] = 99;                                 /* unknown type */
    reseal(b, sizeof canonical);
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_FORMAT);

    memcpy(b, canonical, sizeof canonical);
    b[92] = 200;                                /* last item's size past the end */
    reseal(b, sizeof canonical);
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_FORMAT);

    memcpy(b, canonical, sizeof canonical);
    b[92] = b[93] = b[94] = b[95] = 0xff;       /* the largest size there is, whose padding would wrap */
    reseal(b, sizeof canonical);
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_FORMAT);

    memcpy(b, canonical, sizeof canonical);
    b[36] = 1;                                  /* padding that is not zeros */
    reseal(b, sizeof canonical);
    CHECK(kvp_parse(b, sizeof canonical, &m) == KVP_E_FORMAT);

    memcpy(b, canonical, sizeof canonical);
    b[20] = 1;                                  /* reserved */
    CHECK(kvp_header(b, KVP_HEADER_SIZE, &m) == KVP_E_FORMAT);

    memcpy(b, canonical, sizeof canonical);
    b[12]--;                                    /* a size that is not a multiple of 8 */
    CHECK(kvp_header(b, KVP_HEADER_SIZE, &m) == KVP_E_FORMAT);

    CHECK(kvp_parse(NULL, 0, &m) == KVP_E_ARGUMENT);
    CHECK(strcmp(kvp_error_str(KVP_E_CRC), "crc32 mismatch") == 0);
    CHECK(strcmp(kvp_type_str(KVP_TS), "ts") == 0);
    CHECK(strcmp(kvp_type_str(KVP_MSG), "msg") == 0);
}

/* nest writes into b a message of levels messages one inside another, by
 * hand, and gives its length. */
static size_t nest(uint8_t *b, int levels)
{
    size_t len = KVP_HEADER_SIZE + (size_t)(levels - 1) * (KVP_ITEM_SIZE + KVP_HEADER_SIZE), at;
    int i;
    memset(b, 0, len);
    for (i = levels - 1; i >= 0; i--) {
        uint8_t *p;
        uint32_t size;
        at = (size_t)i * (KVP_ITEM_SIZE + KVP_HEADER_SIZE);
        p = b + at;
        size = (uint32_t)(len - at - KVP_HEADER_SIZE);
        memcpy(p, "KVP\x02\x01", 5);
        p[12] = (uint8_t)size; p[13] = (uint8_t)(size >> 8);
        if (size) {
            p[8] = 1;
            p[24] = 1;
            p[26] = KVP_MSG;
            size -= KVP_ITEM_SIZE;
            p[28] = (uint8_t)size; p[29] = (uint8_t)(size >> 8);
        }
        reseal(p, len - at);
    }
    return len;
}

/* KVP_MAX_DEPTH messages one inside another are read and written, one more
 * is neither. */
static void test_max_depth(void)
{
    static uint8_t b[(KVP_MAX_DEPTH + 1) * 32], buf[sizeof b + 256];
    static kvp_writer w[KVP_MAX_DEPTH + 1];
    kvp_writer def, row;
    kvp_message m;
    size_t len, n = 0;
    int i;

    CHECK(kvp_parse(b, nest(b, KVP_MAX_DEPTH), &m) == KVP_OK);
    CHECK(kvp_parse(b, nest(b, KVP_MAX_DEPTH + 1), &m) == KVP_E_FORMAT);

    kvp_begin(&w[0], buf, sizeof buf, 1);                       /* in place */
    for (i = 1; i < KVP_MAX_DEPTH; i++)
        CHECK(kvp_begin_msg(&w[i - 1], 1, &w[i], 1) == KVP_OK);
    CHECK(kvp_begin_msg(&w[i - 1], 1, &w[i], 1) == KVP_E_FORMAT);
    kvp_begin(&w[0], buf, sizeof buf, 1);
    for (i = 1; i < KVP_MAX_DEPTH; i++)
        kvp_begin_msg(&w[i - 1], 1, &w[i], 1);
    for (i = KVP_MAX_DEPTH - 1; i > 0; i--)
        CHECK(kvp_end_msg(&w[i - 1], &w[i]) == KVP_OK);
    CHECK(kvp_end(&w[0], &n) == KVP_OK && n == nest(b, KVP_MAX_DEPTH) && memcmp(buf, b, n) == 0);

    len = nest(b, KVP_MAX_DEPTH - 1);                           /* already built */
    kvp_begin(&w[0], buf, sizeof buf, 1);
    CHECK(kvp_add_msg(&w[0], 1, b, len) == KVP_OK);
    CHECK(kvp_end(&w[0], &n) == KVP_OK && kvp_parse(buf, n, &m) == KVP_OK);
    len = nest(b, KVP_MAX_DEPTH);
    kvp_begin(&w[0], buf, sizeof buf, 1);
    CHECK(kvp_add_msg(&w[0], 1, b, len) == KVP_E_FORMAT);

    for (i = 0; i < 2; i++) {                                   /* in a tuple, which adds no level */
        len = nest(b, KVP_MAX_DEPTH - 1 + i);
        kvp_begin(&w[0], buf, sizeof buf, 1);
        kvp_begin_tupledef(&w[0], 1, &def);
        kvp_tupledef_add(&def, KVP_MSG, "m", NULL, 0);
        kvp_end_tupledef(&w[0], &def);
        kvp_begin_tuple(&w[0], 1, &row);
        CHECK(kvp_tuple_msg(&row, b, len) == (i ? KVP_E_FORMAT : KVP_OK));
        kvp_end_tuple(&w[0], &row);
        CHECK(parses(&w[0]) == (i ? -100 : KVP_OK));
    }
}

int main(void)
{
    test_max_depth();
    test_write_canonical();
    test_read_canonical();
    test_lists_and_nested();
    test_writer_limits();
    test_reader_rejects();
    test_canonical2();
    test_canonical3();
    test_canonical4();
    test_tuple_order();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("kvpack C: all good (%u-bit)\n", (unsigned)(sizeof(void *) * 8));
    return 0;
}
