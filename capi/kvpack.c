/*
 * kvpack.c — writer and reader for kvpack messages. See kvpack.h.
 */
#include "kvpack.h"

#include <string.h>

/* --- little-endian helpers ----------------------------------------------- */

static void wr16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void wr64(uint8_t *p, uint64_t v)
{
    wr32(p, (uint32_t)v);
    wr32(p + 4, (uint32_t)(v >> 32));
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const uint8_t *p)
{
    return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32);
}

/* --- alignment ----------------------------------------------------------- */

/* fits says whether head bytes, a value of size bytes and its padding fit
 * in room bytes. */
static int fits(size_t room, size_t head, uint32_t size)
{
    return room >= head && size <= room - head && KVP_PADDING(size) <= room - head - size;
}

/* put_value writes a value and its padding. */
static void put_value(uint8_t *p, const void *value, uint32_t size)
{
    if (size)
        memcpy(p, value, size);
    memset(p + size, 0, KVP_PADDING(size));
}

/* padded says whether a value of size bytes and its padding lie in the
 * room bytes at p, and the padding is zeros. */
static int padded(const uint8_t *p, size_t room, uint32_t size)
{
    size_t i, n = KVP_PADDING(size);
    if (!fits(room, 0, size))
        return 0;
    for (i = 0; i < n; i++)
        if (p[size + i])
            return 0;
    return 1;
}

/* --- crc32 (IEEE) --------------------------------------------------------- */

static uint32_t crc_table[256];
static int crc_ready;

static void crc_init(void)
{
    uint32_t i, j, c;
    for (i = 0; i < 256; i++) {
        c = i;
        for (j = 0; j < 8; j++)
            c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_table[i] = c;
    }
    crc_ready = 1;
}

uint32_t kvp_crc32(uint32_t crc, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    if (!crc_ready)
        crc_init();
    crc = ~crc;
    while (len--)
        crc = crc_table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

/* --- types --------------------------------------------------------------- */

#define SIZE_ANY     (-1)
#define SIZE_UNKNOWN (-2)

/* fixed_size is the value size a type demands; SIZE_ANY when any size is
 * valid; SIZE_UNKNOWN for an unknown type. */
static int fixed_size(uint16_t type)
{
    switch (type) {
    case KVP_INT32: return 4;
    case KVP_INT64: return 8;
    case KVP_TS:    return 8;
    case KVP_TEXT:  return SIZE_ANY;
    case KVP_BIN:   return SIZE_ANY;
    case KVP_MSG:   return SIZE_ANY;
    case KVP_BOOL:  return 1;
    case KVP_FLOAT64: return 8;
    case KVP_DS:    return 8;
    case KVP_NULL:  return 0;
    case KVP_TUPLEDEF: return SIZE_ANY;
    case KVP_TUPLE: return SIZE_ANY;
    }
    return SIZE_UNKNOWN;
}

/* field_type_ok says whether a tuple field may be of that type: the value
 * types, not null (any field can be null) nor tuples themselves. */
static int field_type_ok(uint16_t type)
{
    return type >= KVP_INT32 && type <= KVP_DS;
}

static int days_in_month(int32_t y, int32_t m)
{
    static const int days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0))
        return 29;
    return days[m - 1];
}

/* ds_valid says whether yyyymmdd is a calendar day of the years 1..9999. */
static int ds_valid(int32_t ymd)
{
    int32_t y = ymd / 10000, m = ymd / 100 % 100, d = ymd % 100;
    return ymd > 0 && y >= 1 && y <= 9999 && m >= 1 && m <= 12 && d >= 1 && d <= days_in_month(y, m);
}

/* ds_read reads a ds value as Harbour's SToD does: yyyymmdd for 8 digits
 * of a real day, 0 (the null date) for anything else -- 8 spaces,
 * "00000000", a 30th of February. */
static int32_t ds_read(const uint8_t *v)
{
    int32_t n = 0;
    int i;
    for (i = 0; i < 8; i++) {
        if (v[i] < '0' || v[i] > '9')
            return 0;
        n = n * 10 + (v[i] - '0');
    }
    return ds_valid(n) ? n : 0;
}

/* valid_value checks what a fixed size alone does not: a bool is 0 or 1.
 * A ds is never refused: what is not a real day reads as the null date. */
static int valid_value(uint16_t type, const uint8_t *v)
{
    if (type == KVP_BOOL)
        return v[0] <= 1;
    return 1;
}

/* deeper says whether the message of size bytes at p holds more than max
 * messages one inside another, itself counted. Items that are not well
 * formed end the walk: a reader refuses them anyway. */
static int deeper(const uint8_t *p, uint32_t size, int max)
{
    uint32_t pos = KVP_HEADER_SIZE, n;
    uint16_t type;
    if (max < 1)
        return 1;
    while (pos < size && size - pos >= KVP_ITEM_SIZE) {
        type = rd16(p + pos + 2);
        n = rd32(p + pos + 4);
        pos += KVP_ITEM_SIZE;
        if (type == KVP_TUPLE)
            continue;                   /* its fields are items too */
        if (!fits(size - pos, 0, n))
            return 0;
        if (type == KVP_MSG && deeper(p + pos, n, max - 1))
            return 1;
        pos += (uint32_t)KVP_PAD(n);
    }
    return 0;
}

/* --- writing ------------------------------------------------------------- */

size_t kvp_room(uint32_t nitems, size_t value_bytes)
{
    return KVP_HEADER_SIZE + (size_t)nitems * (KVP_ITEM_SIZE + KVP_ALIGN - 1) + value_bytes;
}

int kvp_begin(kvp_writer *w, void *buf, size_t cap, uint32_t command)
{
    if (!w)
        return KVP_E_ARGUMENT;
    memset(w, 0, sizeof *w);
    if (!buf || cap < KVP_HEADER_SIZE) {
        w->error = buf ? KVP_E_FULL : KVP_E_ARGUMENT;
        return w->error;
    }
    w->buf = (uint8_t *)buf;
    w->cap = cap;
    w->len = KVP_HEADER_SIZE;
    w->depth = 1;
    w->buf[0] = 'K';
    w->buf[1] = 'V';
    w->buf[2] = 'P';
    w->buf[3] = KVP_VERSION;
    wr32(w->buf + 4, command);
    wr32(w->buf + 8, 0);
    wr32(w->buf + 12, 0);
    wr32(w->buf + 16, 0);
    wr32(w->buf + 20, 0);           /* reserved */
    return KVP_OK;
}

static int fail(kvp_writer *w, int error)
{
    if (w->error == KVP_OK)
        w->error = error;
    return error;
}

int kvp_add(kvp_writer *w, uint16_t key, uint16_t type, const void *value, uint32_t size)
{
    int need;
    uint8_t *p;
    if (!w)
        return KVP_E_ARGUMENT;
    if (w->error)
        return w->error;
    if (!value && size)
        return fail(w, KVP_E_ARGUMENT);
    need = fixed_size(type);
    if (need == SIZE_UNKNOWN || (need >= 0 && (uint32_t)need != size))
        return fail(w, KVP_E_TYPE);
    if (need > 0 && !valid_value(type, (const uint8_t *)value))
        return fail(w, KVP_E_ARGUMENT);
    if (type == KVP_MSG && deeper((const uint8_t *)value, size, KVP_MAX_DEPTH - w->depth))
        return fail(w, KVP_E_FORMAT);
    if (!fits(w->cap - w->len, KVP_ITEM_SIZE, size))
        return fail(w, KVP_E_FULL);
    w->def = NULL;                  /* tuples come right after their definition */
    p = w->buf + w->len;
    wr16(p, key);
    wr16(p + 2, type);
    wr32(p + 4, size);
    put_value(p + KVP_ITEM_SIZE, value, size);
    w->len += KVP_ITEM_SIZE + KVP_PAD(size);
    w->nitems++;
    return KVP_OK;
}

int kvp_add_int32(kvp_writer *w, uint16_t key, int32_t v)
{
    uint8_t b[4];
    wr32(b, (uint32_t)v);
    return kvp_add(w, key, KVP_INT32, b, 4);
}

int kvp_add_int64(kvp_writer *w, uint16_t key, int64_t v)
{
    uint8_t b[8];
    wr64(b, (uint64_t)v);
    return kvp_add(w, key, KVP_INT64, b, 8);
}

int kvp_add_ts(kvp_writer *w, uint16_t key, int64_t unix_seconds)
{
    uint8_t b[8];
    wr64(b, (uint64_t)unix_seconds);
    return kvp_add(w, key, KVP_TS, b, 8);
}

int kvp_add_text(kvp_writer *w, uint16_t key, const char *utf8)
{
    size_t n;
    if (!utf8)
        return w ? fail(w, KVP_E_ARGUMENT) : KVP_E_ARGUMENT;
    n = strlen(utf8);
    if (n > 0xFFFFFFFFu)
        return fail(w, KVP_E_FULL);
    return kvp_add(w, key, KVP_TEXT, utf8, (uint32_t)n);
}

int kvp_add_bin(kvp_writer *w, uint16_t key, const void *bytes, uint32_t size)
{
    return kvp_add(w, key, KVP_BIN, bytes, size);
}

int kvp_add_msg(kvp_writer *w, uint16_t key, const void *msg, size_t len)
{
    if (len > 0xFFFFFFFFu)
        return w ? fail(w, KVP_E_FULL) : KVP_E_ARGUMENT;
    return kvp_add(w, key, KVP_MSG, msg, (uint32_t)len);
}

int kvp_add_bool(kvp_writer *w, uint16_t key, int v)
{
    uint8_t b = (uint8_t)(v != 0);
    return kvp_add(w, key, KVP_BOOL, &b, 1);
}

int kvp_add_float64(kvp_writer *w, uint16_t key, double v)
{
    uint64_t bits;
    uint8_t b[8];
    memcpy(&bits, &v, 8);           /* IEEE 754 double, as on every target */
    wr64(b, bits);
    return kvp_add(w, key, KVP_FLOAT64, b, 8);
}

/* ds_write writes yyyymmdd as a ds value: 8 digits, or 8 spaces (the null
 * date) for 0 or anything that is no real day. */
static void ds_write(uint8_t *b, int32_t yyyymmdd)
{
    int i;
    if (!ds_valid(yyyymmdd)) {
        memset(b, ' ', 8);
    } else {
        for (i = 7; i >= 0; i--) {
            b[i] = (uint8_t)('0' + yyyymmdd % 10);
            yyyymmdd /= 10;
        }
    }
}

int kvp_add_ds(kvp_writer *w, uint16_t key, int32_t yyyymmdd)
{
    uint8_t b[8];
    ds_write(b, yyyymmdd);
    return kvp_add(w, key, KVP_DS, b, 8);
}

int kvp_add_null(kvp_writer *w, uint16_t key)
{
    return kvp_add(w, key, KVP_NULL, NULL, 0);
}

kvp_utf8 kvp_utf8_of(const char *s)
{
    kvp_utf8 t;
    t.p = s;
    t.len = s ? (uint32_t)strlen(s) : 0;
    return t;
}

int kvp_add_utf8(kvp_writer *w, uint16_t key, const kvp_utf8 *t)
{
    if (!t)
        return w ? fail(w, KVP_E_ARGUMENT) : KVP_E_ARGUMENT;
    return kvp_add(w, key, KVP_TEXT, t->p, t->len);
}

int kvp_begin_msg(kvp_writer *w, uint16_t key, kvp_writer *sub, uint32_t command)
{
    uint8_t *p;
    int rc;
    if (!w || !sub)
        return KVP_E_ARGUMENT;
    memset(sub, 0, sizeof *sub);
    if (w->error) {
        sub->error = w->error;
        return w->error;
    }
    if (w->depth >= KVP_MAX_DEPTH) {
        sub->error = fail(w, KVP_E_FORMAT);
        return sub->error;
    }
    if (w->cap - w->len < KVP_ITEM_SIZE + KVP_HEADER_SIZE) {
        sub->error = fail(w, KVP_E_FULL);
        return sub->error;
    }
    w->def = NULL;
    p = w->buf + w->len;
    wr16(p, key);
    wr16(p + 2, KVP_MSG);
    wr32(p + 4, 0);                 /* sealed by kvp_end_msg */
    rc = kvp_begin(sub, p + KVP_ITEM_SIZE, w->cap - w->len - KVP_ITEM_SIZE, command);
    sub->depth = w->depth + 1;
    return rc;
}

int kvp_end_msg(kvp_writer *w, kvp_writer *sub)
{
    size_t n;
    int rc;
    if (!w || !sub)
        return KVP_E_ARGUMENT;
    if (w->error)
        return w->error;
    rc = kvp_end(sub, &n);
    if (rc != KVP_OK)
        return fail(w, rc);
    wr32(w->buf + w->len + 4, (uint32_t)n);
    w->len += KVP_ITEM_SIZE + n;
    w->nitems++;
    return KVP_OK;
}

/* --- writing tuples ------------------------------------------------------ */

/* field_at reads the field of a definition at *pos and moves *pos past it;
 * KVP_E_FORMAT when it does not lie inside the size bytes of def. */
static int field_at(const uint8_t *def, uint32_t size, uint32_t *pos, kvp_field *f)
{
    uint32_t p = *pos;
    if (size - p < KVP_TUPLEDEF_FIELD_SIZE)
        return KVP_E_FORMAT;
    f->type = rd16(def + p);
    f->name.len = rd16(def + p + 2);
    f->meta.len = rd32(def + p + 4);
    p += KVP_TUPLEDEF_FIELD_SIZE;
    if (!padded(def + p, size - p, f->name.len))
        return KVP_E_FORMAT;
    f->name.p = (const char *)(def + p);
    p += (uint32_t)KVP_PAD(f->name.len);
    if (!padded(def + p, size - p, f->meta.len))
        return KVP_E_FORMAT;
    f->meta.p = def + p;
    *pos = p + (uint32_t)KVP_PAD(f->meta.len);
    return KVP_OK;
}

/* name_used says whether one of the fields in def[8..size) has that name. */
static int name_used(const uint8_t *def, uint32_t size, const char *name, uint32_t len)
{
    uint32_t pos = KVP_TUPLEDEF_SIZE;
    kvp_field f;
    while (pos < size && field_at(def, size, &pos, &f) == KVP_OK)
        if (f.name.len == len && memcmp(f.name.p, name, len) == 0)
            return 1;
    return 0;
}

/* has_tupledef says whether the items written so far hold a definition
 * under key. */
static int has_tupledef(const kvp_writer *w, uint16_t key)
{
    size_t pos = KVP_HEADER_SIZE;
    while (pos < w->len) {
        const uint8_t *p = w->buf + pos;
        if (rd16(p) == key && rd16(p + 2) == KVP_TUPLEDEF)
            return 1;
        pos += KVP_ITEM_SIZE + KVP_PAD(rd32(p + 4));
    }
    return 0;
}

/* open_item writes the header of an item whose value another writer fills
 * in place, and points that writer at the value. */
static int open_item(kvp_writer *w, uint16_t key, uint16_t type, kvp_writer *sub, size_t room)
{
    uint8_t *p;
    if (w->cap - w->len < KVP_ITEM_SIZE + room) {
        sub->error = fail(w, KVP_E_FULL);
        return sub->error;
    }
    p = w->buf + w->len;
    wr16(p, key);
    wr16(p + 2, type);
    wr32(p + 4, 0);                 /* sealed when the value is closed */
    sub->buf = p + KVP_ITEM_SIZE;
    sub->cap = w->cap - w->len - KVP_ITEM_SIZE;
    return KVP_OK;
}

int kvp_begin_tupledef(kvp_writer *w, uint16_t key, kvp_writer *def)
{
    if (!w || !def)
        return KVP_E_ARGUMENT;
    memset(def, 0, sizeof *def);
    if (w->error) {
        def->error = w->error;
        return w->error;
    }
    w->def = NULL;
    if (has_tupledef(w, key)) {     /* one definition per key */
        def->error = fail(w, KVP_E_FORMAT);
        return def->error;
    }
    if (open_item(w, key, KVP_TUPLEDEF, def, KVP_TUPLEDEF_SIZE) != KVP_OK)
        return def->error;
    def->len = KVP_TUPLEDEF_SIZE;   /* the field count, sealed by kvp_end_tupledef */
    def->def_key = key;
    return KVP_OK;
}

int kvp_tupledef_add(kvp_writer *def, uint16_t type, const char *name, const void *meta, uint32_t meta_size)
{
    size_t n;
    uint8_t *p;
    if (!def)
        return KVP_E_ARGUMENT;
    if (def->error)
        return def->error;
    if (meta_size == KVP_STRLEN) {              /* a NUL-terminated meta: measure it */
        n = meta ? strlen((const char *)meta) : 0;
        if (n >= KVP_STRLEN)
            return fail(def, KVP_E_FULL);
        meta_size = (uint32_t)n;
    }
    if (!name || !name[0] || (!meta && meta_size))
        return fail(def, KVP_E_ARGUMENT);
    if (!field_type_ok(type))
        return fail(def, KVP_E_TYPE);
    n = strlen(name);
    if (n > 0xFFFFu)                            /* its size has 16 bits */
        return fail(def, KVP_E_ARGUMENT);
    if (def->nitems >= 0xFFFFu)                 /* the key of a field in a tuple too */
        return fail(def, KVP_E_FULL);
    if (name_used(def->buf, (uint32_t)def->len, name, (uint32_t)n))
        return fail(def, KVP_E_ARGUMENT);
    if (!fits(def->cap - def->len, KVP_TUPLEDEF_FIELD_SIZE + KVP_PAD(n), meta_size))
        return fail(def, KVP_E_FULL);
    p = def->buf + def->len;
    wr16(p, type);
    wr16(p + 2, (uint16_t)n);
    wr32(p + 4, meta_size);
    p += KVP_TUPLEDEF_FIELD_SIZE;
    put_value(p, name, (uint32_t)n);
    put_value(p + KVP_PAD(n), meta, meta_size);
    def->len += KVP_TUPLEDEF_FIELD_SIZE + KVP_PAD(n) + KVP_PAD(meta_size);
    def->nitems++;
    return KVP_OK;
}

int kvp_end_tupledef(kvp_writer *w, kvp_writer *def)
{
    uint8_t *p;
    if (!w || !def)
        return KVP_E_ARGUMENT;
    if (w->error)
        return w->error;
    if (def->error)
        return fail(w, def->error);
    p = w->buf + w->len;
    wr32(def->buf, def->nitems);
    wr32(def->buf + 4, 0);          /* reserved */
    wr32(p + 4, (uint32_t)def->len);
    w->def = def->buf;
    w->def_size = (uint32_t)def->len;
    w->def_key = def->def_key;
    w->len += KVP_ITEM_SIZE + def->len;
    w->nitems++;
    return KVP_OK;
}

int kvp_begin_tuple(kvp_writer *w, uint16_t key, kvp_writer *row)
{
    if (!w || !row)
        return KVP_E_ARGUMENT;
    memset(row, 0, sizeof *row);
    if (w->error) {
        row->error = w->error;
        return w->error;
    }
    if (!w->def || w->def_key != key) {     /* no definition right before */
        row->error = fail(w, KVP_E_FORMAT);
        return row->error;
    }
    if (open_item(w, key, KVP_TUPLE, row, 0) != KVP_OK)
        return row->error;
    row->def = w->def;
    row->def_size = w->def_size;
    row->def_pos = KVP_TUPLEDEF_SIZE;
    row->def_key = key;
    row->depth = w->depth;
    return KVP_OK;
}

/* put_field writes the next field of a tuple, an item whose key is its
 * position;
 * a null is the type KVP_NULL with no value. The type must be that or the
 * one the definition declares for the field. */
static int put_field(kvp_writer *row, uint16_t type, const void *value, uint32_t size)
{
    kvp_field f;
    uint32_t pos;
    uint8_t *p;
    if (!row)
        return KVP_E_ARGUMENT;
    if (row->error)
        return row->error;
    if (!row->def || (!value && size))
        return fail(row, KVP_E_ARGUMENT);
    pos = row->def_pos;
    if (pos >= row->def_size || field_at(row->def, row->def_size, &pos, &f) != KVP_OK)
        return fail(row, KVP_E_FORMAT);         /* more values than fields */
    if (type != KVP_NULL && type != f.type)
        return fail(row, KVP_E_TYPE);
    if (type == KVP_MSG && deeper((const uint8_t *)value, size, KVP_MAX_DEPTH - row->depth))
        return fail(row, KVP_E_FORMAT);
    if (!fits(row->cap - row->len, KVP_TUPLE_FIELD_SIZE, size))
        return fail(row, KVP_E_FULL);
    p = row->buf + row->len;
    wr16(p, (uint16_t)(row->nitems + 1));
    wr16(p + 2, type);
    wr32(p + 4, size);
    put_value(p + KVP_TUPLE_FIELD_SIZE, value, size);
    row->len += KVP_TUPLE_FIELD_SIZE + KVP_PAD(size);
    row->def_pos = pos;
    row->nitems++;
    return KVP_OK;
}

int kvp_tuple_int32(kvp_writer *row, int32_t v)
{
    uint8_t b[4];
    wr32(b, (uint32_t)v);
    return put_field(row, KVP_INT32, b, 4);
}

int kvp_tuple_int64(kvp_writer *row, int64_t v)
{
    uint8_t b[8];
    wr64(b, (uint64_t)v);
    return put_field(row, KVP_INT64, b, 8);
}

int kvp_tuple_ts(kvp_writer *row, int64_t unix_seconds)
{
    uint8_t b[8];
    wr64(b, (uint64_t)unix_seconds);
    return put_field(row, KVP_TS, b, 8);
}

int kvp_tuple_text(kvp_writer *row, const char *utf8)
{
    size_t n;
    if (!utf8)
        return row ? fail(row, KVP_E_ARGUMENT) : KVP_E_ARGUMENT;
    n = strlen(utf8);
    if (n > 0xFFFFFFFFu)
        return row ? fail(row, KVP_E_FULL) : KVP_E_ARGUMENT;
    return put_field(row, KVP_TEXT, utf8, (uint32_t)n);
}

int kvp_tuple_utf8(kvp_writer *row, const kvp_utf8 *t)
{
    if (!t)
        return row ? fail(row, KVP_E_ARGUMENT) : KVP_E_ARGUMENT;
    return put_field(row, KVP_TEXT, t->p, t->len);
}

int kvp_tuple_bin(kvp_writer *row, const void *bytes, uint32_t size)
{
    return put_field(row, KVP_BIN, bytes, size);
}

int kvp_tuple_msg(kvp_writer *row, const void *msg, size_t len)
{
    if (len > 0xFFFFFFFFu)
        return row ? fail(row, KVP_E_FULL) : KVP_E_ARGUMENT;
    return put_field(row, KVP_MSG, msg, (uint32_t)len);
}

int kvp_tuple_bool(kvp_writer *row, int v)
{
    uint8_t b = (uint8_t)(v != 0);
    return put_field(row, KVP_BOOL, &b, 1);
}

int kvp_tuple_float64(kvp_writer *row, double v)
{
    uint64_t bits;
    uint8_t b[8];
    memcpy(&bits, &v, 8);
    wr64(b, bits);
    return put_field(row, KVP_FLOAT64, b, 8);
}

int kvp_tuple_ds(kvp_writer *row, int32_t yyyymmdd)
{
    uint8_t b[8];
    ds_write(b, yyyymmdd);
    return put_field(row, KVP_DS, b, 8);
}

int kvp_tuple_null(kvp_writer *row)
{
    return put_field(row, KVP_NULL, NULL, 0);
}

int kvp_end_tuple(kvp_writer *w, kvp_writer *row)
{
    if (!w || !row)
        return KVP_E_ARGUMENT;
    if (w->error)
        return w->error;
    if (row->error)
        return fail(w, row->error);
    if (row->def_pos != row->def_size)      /* fewer values than fields */
        return fail(w, KVP_E_FORMAT);
    wr32(w->buf + w->len + 4, (uint32_t)row->len);
    w->len += KVP_ITEM_SIZE + row->len;
    w->nitems++;
    return KVP_OK;
}

int kvp_end(kvp_writer *w, size_t *len)
{
    uint32_t size;
    if (!w)
        return KVP_E_ARGUMENT;
    if (w->error)
        return w->error;
    size = (uint32_t)(w->len - KVP_HEADER_SIZE);
    wr32(w->buf + 8, w->nitems);
    wr32(w->buf + 12, size);
    wr32(w->buf + 16, kvp_crc32(0, w->buf + KVP_HEADER_SIZE, size));
    if (len)
        *len = w->len;
    return KVP_OK;
}

/* --- reading ------------------------------------------------------------- */

int kvp_header(const void *buf, size_t len, kvp_message *m)
{
    const uint8_t *p = (const uint8_t *)buf;
    if (!buf || !m)
        return KVP_E_ARGUMENT;
    memset(m, 0, sizeof *m);
    if (len < KVP_HEADER_SIZE)
        return KVP_E_TRUNCATED;
    if (p[0] != 'K' || p[1] != 'V' || p[2] != 'P')
        return KVP_E_MAGIC;
    if (p[3] != KVP_VERSION)
        return KVP_E_VERSION;
    m->buf = p;
    m->command = rd32(p + 4);
    m->nitems = rd32(p + 8);
    m->size = rd32(p + 12);
    m->crc32 = rd32(p + 16);
    if (KVP_PADDING(m->size) || rd32(p + 20))
        return KVP_E_FORMAT;
    m->len = KVP_HEADER_SIZE + (size_t)m->size;
    return KVP_OK;
}

uint16_t kvp_service(const void *message)
{
    return message ? rd16((const uint8_t *)message + 6) : 0;
}

void kvp_set_service(void *message, uint16_t service)
{
    if (message)
        wr16((uint8_t *)message + 6, service);
}

/* item_at reads the item header at data offset pos and checks it lies
 * inside the data block. */
static int item_at(const kvp_message *m, size_t pos, kvp_item *it)
{
    const uint8_t *data = m->buf + KVP_HEADER_SIZE;
    int need;
    if (m->size - pos < KVP_ITEM_SIZE)
        return KVP_E_FORMAT;
    it->key = rd16(data + pos);
    it->type = rd16(data + pos + 2);
    it->size = rd32(data + pos + 4);
    it->value = data + pos + KVP_ITEM_SIZE;
    it->pos = pos;
    if (!padded(it->value, m->size - pos - KVP_ITEM_SIZE, it->size))
        return KVP_E_FORMAT;
    need = fixed_size(it->type);
    if (need == SIZE_UNKNOWN || (need >= 0 && (uint32_t)need != it->size))
        return KVP_E_FORMAT;
    if (need > 0 && !valid_value(it->type, it->value))
        return KVP_E_FORMAT;
    return KVP_OK;
}

/* tupledef_check validates a definition: the field count, every size, the
 * padding, the types, and names neither empty nor repeated. */
static int tupledef_check(const uint8_t *def, uint32_t size)
{
    uint32_t pos = KVP_TUPLEDEF_SIZE, start, n, i;
    kvp_field f;
    if (size < KVP_TUPLEDEF_SIZE || rd32(def + 4))
        return KVP_E_FORMAT;
    n = rd32(def);
    if (n > 0xFFFFu)
        return KVP_E_FORMAT;
    for (i = 0; i < n; i++) {
        start = pos;
        if (pos >= size || field_at(def, size, &pos, &f) != KVP_OK)
            return KVP_E_FORMAT;
        if (!field_type_ok(f.type) || f.name.len == 0)
            return KVP_E_FORMAT;
        if (name_used(def, start, f.name.p, f.name.len))
            return KVP_E_FORMAT;
    }
    return pos == size ? KVP_OK : KVP_E_FORMAT;
}

static int parse_at(const void *buf, size_t len, kvp_message *m, int depth);

/* tuple_check validates a tuple against its (already validated)
 * definition: one item per field, each with its position as the key, of the type the definition
 * declares and the size that type demands, or a null; a nested message
 * must parse. depth is that of the message the tuple is in. */
static int tuple_check(const uint8_t *def, uint32_t def_size, const uint8_t *v, uint32_t size, int depth)
{
    uint32_t dpos = KVP_TUPLEDEF_SIZE, pos = 0, n, i = 0;
    uint16_t type;
    kvp_field f;
    kvp_message sub;
    int need;
    while (dpos < def_size) {
        if (field_at(def, def_size, &dpos, &f) != KVP_OK || size - pos < KVP_TUPLE_FIELD_SIZE)
            return KVP_E_FORMAT;
        if (rd16(v + pos) != ++i)
            return KVP_E_FORMAT;
        type = rd16(v + pos + 2);
        n = rd32(v + pos + 4);
        pos += KVP_TUPLE_FIELD_SIZE;
        if (type == KVP_NULL) {
            if (n)
                return KVP_E_FORMAT;
            continue;
        }
        if (type != f.type || !padded(v + pos, size - pos, n))
            return KVP_E_FORMAT;
        need = fixed_size(f.type);
        if (need >= 0 && (uint32_t)need != n)
            return KVP_E_FORMAT;
        if (need > 0 && !valid_value(f.type, v + pos))
            return KVP_E_FORMAT;
        if (f.type == KVP_MSG && parse_at(v + pos, n, &sub, depth + 1) != KVP_OK)
            return KVP_E_FORMAT;
        pos += (uint32_t)KVP_PAD(n);
    }
    return pos == size ? KVP_OK : KVP_E_FORMAT;
}

/* defined_before says whether an item before data offset end is a
 * definition under key. */
static int defined_before(const kvp_message *m, size_t end, uint16_t key)
{
    kvp_item it;
    size_t pos = 0;
    while (pos < end && item_at(m, pos, &it) == KVP_OK) {
        if (it.type == KVP_TUPLEDEF && it.key == key)
            return 1;
        pos += KVP_ITEM_SIZE + KVP_PAD(it.size);
    }
    return 0;
}

/* parse_at is kvp_parse for a message that lies depth - 1 messages inside
 * another: it calls itself for those inside it, and KVP_MAX_DEPTH bounds the
 * stack and the time that takes. */
static int parse_at(const void *buf, size_t len, kvp_message *m, int depth)
{
    kvp_item it;
    size_t pos = 0;
    uint32_t i;
    const uint8_t *def = NULL;      /* the definition the tuples now walked belong to */
    uint32_t def_size = 0;
    uint16_t def_key = 0;
    int rc = kvp_header(buf, len, m);
    if (rc != KVP_OK)
        return rc;
    if (len < m->len)
        return KVP_E_TRUNCATED;
    if (len != m->len)
        return KVP_E_FORMAT;
    if (depth > KVP_MAX_DEPTH || (uint64_t)m->nitems * KVP_ITEM_SIZE > m->size)
        return KVP_E_FORMAT;
    if (kvp_crc32(0, m->buf + KVP_HEADER_SIZE, m->size) != m->crc32)
        return KVP_E_CRC;
    for (i = 0; i < m->nitems; i++) {
        rc = item_at(m, pos, &it);
        if (rc != KVP_OK)
            return rc;
        if (it.type == KVP_MSG) {
            kvp_message sub;
            if (parse_at(it.value, it.size, &sub, depth + 1) != KVP_OK)
                return KVP_E_FORMAT;
        }
        if (it.type == KVP_TUPLEDEF) {
            if (tupledef_check(it.value, it.size) != KVP_OK || defined_before(m, pos, it.key))
                return KVP_E_FORMAT;
            def = it.value;
            def_size = it.size;
            def_key = it.key;
        } else if (it.type == KVP_TUPLE) {
            if (!def || def_key != it.key || tuple_check(def, def_size, it.value, it.size, depth) != KVP_OK)
                return KVP_E_FORMAT;
        } else {
            def = NULL;
        }
        pos += KVP_ITEM_SIZE + KVP_PAD(it.size);
    }
    if (pos != m->size)
        return KVP_E_FORMAT;
    return KVP_OK;
}

int kvp_parse(const void *buf, size_t len, kvp_message *m)
{
    return parse_at(buf, len, m, 1);
}

int kvp_first(const kvp_message *m, kvp_item *it)
{
    if (!m || !it || !m->buf)
        return KVP_E_ARGUMENT;
    if (m->nitems == 0)
        return KVP_E_NOT_FOUND;
    return item_at(m, 0, it);
}

int kvp_next(const kvp_message *m, kvp_item *it)
{
    size_t pos;
    if (!m || !it || !m->buf)
        return KVP_E_ARGUMENT;
    pos = it->pos + KVP_ITEM_SIZE + KVP_PAD(it->size);
    if (pos >= m->size)
        return KVP_E_NOT_FOUND;
    return item_at(m, pos, it);
}

int kvp_find(const kvp_message *m, uint16_t key, kvp_item *it)
{
    int rc;
    for (rc = kvp_first(m, it); rc == KVP_OK; rc = kvp_next(m, it))
        if (it->key == key)
            return KVP_OK;
    return rc;
}

int kvp_find_next(const kvp_message *m, kvp_item *it)
{
    uint16_t key;
    int rc;
    if (!it)
        return KVP_E_ARGUMENT;
    key = it->key;
    for (rc = kvp_next(m, it); rc == KVP_OK; rc = kvp_next(m, it))
        if (it->key == key)
            return KVP_OK;
    return rc;
}

/* --- typed access -------------------------------------------------------- */

int kvp_int32(const kvp_item *it, int32_t *v)
{
    if (!it || !v)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_INT32)
        return KVP_E_TYPE;
    *v = (int32_t)rd32(it->value);
    return KVP_OK;
}

int kvp_int64(const kvp_item *it, int64_t *v)
{
    if (!it || !v)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_INT64)
        return KVP_E_TYPE;
    *v = (int64_t)rd64(it->value);
    return KVP_OK;
}

int kvp_ts(const kvp_item *it, int64_t *unix_seconds)
{
    if (!it || !unix_seconds)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_TS)
        return KVP_E_TYPE;
    *unix_seconds = (int64_t)rd64(it->value);
    return KVP_OK;
}

int kvp_text(const kvp_item *it, char *dst, size_t cap)
{
    size_t n;
    if (!it || !dst || cap == 0)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_TEXT)
        return KVP_E_TYPE;
    n = it->size < cap - 1 ? it->size : cap - 1;
    memcpy(dst, it->value, n);
    dst[n] = 0;
    return n == it->size ? KVP_OK : KVP_E_FULL;
}

int kvp_bin(const kvp_item *it, const void **bytes, uint32_t *size)
{
    if (!it || !bytes || !size)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_BIN)
        return KVP_E_TYPE;
    *bytes = it->value;
    *size = it->size;
    return KVP_OK;
}

int kvp_msg(const kvp_item *it, kvp_message *sub)
{
    if (!it || !sub)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_MSG)
        return KVP_E_TYPE;
    return kvp_parse(it->value, it->size, sub);
}

int kvp_item_utf8(const kvp_item *it, kvp_utf8 *t)
{
    if (!it || !t)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_TEXT)
        return KVP_E_TYPE;
    t->p = (const char *)it->value;
    t->len = it->size;
    return KVP_OK;
}

int kvp_bool(const kvp_item *it, int *v)
{
    if (!it || !v)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_BOOL)
        return KVP_E_TYPE;
    *v = it->value[0];
    return KVP_OK;
}

int kvp_float64(const kvp_item *it, double *v)
{
    uint64_t bits;
    if (!it || !v)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_FLOAT64)
        return KVP_E_TYPE;
    bits = rd64(it->value);
    memcpy(v, &bits, 8);
    return KVP_OK;
}

int kvp_ds(const kvp_item *it, int32_t *yyyymmdd)
{
    if (!it || !yyyymmdd)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_DS)
        return KVP_E_TYPE;
    *yyyymmdd = ds_read(it->value);
    return KVP_OK;
}

int kvp_get_bool(const kvp_message *m, uint16_t key, int *v)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_bool(&it, v) : rc;
}

int kvp_get_float64(const kvp_message *m, uint16_t key, double *v)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_float64(&it, v) : rc;
}

int kvp_get_ds(const kvp_message *m, uint16_t key, int32_t *yyyymmdd)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_ds(&it, yyyymmdd) : rc;
}

int kvp_get_int32(const kvp_message *m, uint16_t key, int32_t *v)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_int32(&it, v) : rc;
}

int kvp_get_int64(const kvp_message *m, uint16_t key, int64_t *v)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_int64(&it, v) : rc;
}

int kvp_get_ts(const kvp_message *m, uint16_t key, int64_t *unix_seconds)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_ts(&it, unix_seconds) : rc;
}

int kvp_get_text(const kvp_message *m, uint16_t key, char *dst, size_t cap)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_text(&it, dst, cap) : rc;
}

int kvp_get_bin(const kvp_message *m, uint16_t key, const void **bytes, uint32_t *size)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_bin(&it, bytes, size) : rc;
}

int kvp_get_msg(const kvp_message *m, uint16_t key, kvp_message *sub)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_msg(&it, sub) : rc;
}

int kvp_get_utf8(const kvp_message *m, uint16_t key, kvp_utf8 *t)
{
    kvp_item it;
    int rc = kvp_find(m, key, &it);
    return rc == KVP_OK ? kvp_item_utf8(&it, t) : rc;
}

/* --- reading tuples ------------------------------------------------------ */

int kvp_tupledef_of(const kvp_item *it, kvp_tupledef *def)
{
    if (!it || !def)
        return KVP_E_ARGUMENT;
    if (it->type != KVP_TUPLEDEF)
        return KVP_E_TYPE;
    if (tupledef_check(it->value, it->size) != KVP_OK)
        return KVP_E_FORMAT;
    def->buf = it->value;
    def->size = it->size;
    def->nfields = rd32(it->value);
    def->item = *it;
    return KVP_OK;
}

int kvp_get_tupledef(const kvp_message *m, uint16_t key, kvp_tupledef *def)
{
    kvp_item it;
    int rc;
    for (rc = kvp_find(m, key, &it); rc == KVP_OK; rc = kvp_find_next(m, &it))
        if (it.type == KVP_TUPLEDEF)
            return kvp_tupledef_of(&it, def);
    return rc;
}

int kvp_tupledef_field(const kvp_tupledef *def, uint32_t index, kvp_field *f)
{
    uint32_t pos = KVP_TUPLEDEF_SIZE, i;
    if (!def || !f || !def->buf)
        return KVP_E_ARGUMENT;
    if (index >= def->nfields)
        return KVP_E_NOT_FOUND;
    for (i = 0; i <= index; i++)
        if (field_at(def->buf, def->size, &pos, f) != KVP_OK)
            return KVP_E_FORMAT;
    return KVP_OK;
}

int kvp_tuple_next(const kvp_message *m, kvp_item *it)
{
    kvp_item next;
    int rc;
    if (!it)
        return KVP_E_ARGUMENT;
    next = *it;
    rc = kvp_next(m, &next);
    if (rc != KVP_OK)
        return rc;
    if (next.type != KVP_TUPLE || next.key != it->key)
        return KVP_E_NOT_FOUND;
    *it = next;
    return KVP_OK;
}

int kvp_tuple_field(const kvp_tupledef *def, const kvp_item *row, uint32_t index, kvp_item *field)
{
    uint32_t dpos = KVP_TUPLEDEF_SIZE, pos = 0, n = 0, i;
    uint16_t type = 0;
    kvp_field f;
    if (!def || !row || !field || !def->buf)
        return KVP_E_ARGUMENT;
    if (row->type != KVP_TUPLE)
        return KVP_E_TYPE;
    if (index >= def->nfields)
        return KVP_E_NOT_FOUND;
    for (i = 0; ; i++) {
        if (field_at(def->buf, def->size, &dpos, &f) != KVP_OK || row->size - pos < KVP_TUPLE_FIELD_SIZE)
            return KVP_E_FORMAT;
        type = rd16(row->value + pos + 2);
        n = rd32(row->value + pos + 4);
        pos += KVP_TUPLE_FIELD_SIZE;
        if (!fits(row->size - pos, 0, n))
            return KVP_E_FORMAT;
        if (i == index)
            break;
        pos += (uint32_t)KVP_PAD(n);
    }
    field->key = (uint16_t)(index + 1);
    field->type = type;
    field->size = n;
    field->value = row->value + pos;
    field->pos = 0;
    return KVP_OK;
}

int kvp_is_null(const kvp_message *m, uint16_t key)
{
    kvp_item it;
    return kvp_find(m, key, &it) == KVP_OK && it.type == KVP_NULL;
}

int kvp_error_text(const kvp_message *m, char *dst, size_t cap)
{
    return kvp_get_text(m, KVP_KEY_ERROR, dst, cap);
}

int kvp_is_error(const kvp_message *m)
{
    kvp_utf8 t;
    return kvp_get_utf8(m, KVP_KEY_ERROR, &t) == KVP_OK;
}

/* --- misc ---------------------------------------------------------------- */

const char *kvp_error_str(int error)
{
    switch (error) {
    case KVP_OK:          return "ok";
    case KVP_E_ARGUMENT:  return "invalid argument";
    case KVP_E_MAGIC:     return "not a kvpack message";
    case KVP_E_VERSION:   return "unsupported version";
    case KVP_E_TRUNCATED: return "message cut short";
    case KVP_E_FORMAT:    return "inconsistent message";
    case KVP_E_CRC:       return "crc32 mismatch";
    case KVP_E_FULL:      return "buffer too small";
    case KVP_E_NOT_FOUND: return "not found";
    case KVP_E_TYPE:      return "wrong type";
    case KVP_E_MISSING:   return "required field missing";
    case KVP_E_REPLY:     return "error reply";
    case KVP_E_CALL:      return "call failed";
    }
    return "unknown error";
}

const char *kvp_type_str(uint16_t type)
{
    switch (type) {
    case KVP_INT32: return "int32";
    case KVP_INT64: return "int64";
    case KVP_TS:    return "ts";
    case KVP_TEXT:  return "text";
    case KVP_BIN:   return "bin";
    case KVP_MSG:   return "msg";
    case KVP_BOOL:  return "bool";
    case KVP_FLOAT64: return "float64";
    case KVP_DS:    return "ds";
    case KVP_NULL:  return "null";
    case KVP_TUPLEDEF: return "tupledef";
    case KVP_TUPLE: return "tuple";
    }
    return "?";
}
