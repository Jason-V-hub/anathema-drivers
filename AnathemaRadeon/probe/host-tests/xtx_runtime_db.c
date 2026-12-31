// SPDX-License-Identifier: MIT
#include "../xtx_runtime_db.h"

// Standalone synthetic input, deliberately displaced by one byte.
static unsigned char storage[1 + 65537];
static unsigned char *const data = storage + 1;

static void put16(size_t at, uint32_t v)
{
    data[at] = (unsigned char)v;
    data[at+1] = (unsigned char)(v >> 8);
}

static void put32(size_t at, uint32_t v)
{
    put16(at, v);
    put16(at+2, v >> 16);
}

static void entry(unsigned i, uint32_t type, unsigned offset, unsigned length)
{
    size_t at = 8 + 8*i;
    put32(at, type);
    put16(at+4, offset);
    put16(at+6, length);
}

static int issue_is(const struct xtx_runtime_db *db, const char *expected)
{
    const char *s = xtx_runtime_db_issue(db);
    if (!s) return 0;
    while (*s && *s==*expected) {
        ++s;
        ++expected;
    }
    return *s==*expected;
}

static int rejected(const void *p, size_t size)
{
    struct xtx_runtime_db db = {3, 1, 1, 1, 1, 1};
    return !xtx_runtime_db_parse(p, size, &db) &&
           !db.boot_config_raw && !db.scpm_raw && !db.has_boot_config &&
           !db.has_scpm && !db.gecc && !db.two_stage_training;
}

// Return the failing line number without a hosted assertion library.
#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)

int main(void)
{
    struct xtx_runtime_db db;
    CHECK(sizeof(db)==12);
    CHECK(offsetof(struct xtx_runtime_db, boot_config_raw)==0);
    CHECK(offsetof(struct xtx_runtime_db, scpm_raw)==4);
    CHECK(offsetof(struct xtx_runtime_db, has_boot_config)==8);
    CHECK(offsetof(struct xtx_runtime_db, has_scpm)==9);
    CHECK(offsetof(struct xtx_runtime_db, gecc)==10);
    CHECK(offsetof(struct xtx_runtime_db, two_stage_training)==11);

    // Measured layout. The absent boot config must not hide the unknown word.
    put16(0, 0x0ed5);
    put16(2, 0x0100);
    put16(4, 1);
    entry(0, 6, 520, 4);
    data[523] = 0x40;
    CHECK(xtx_runtime_db_parse(data, 524, &db));
    CHECK(!db.has_boot_config && !db.boot_config_raw && !db.gecc && !db.two_stage_training);
    CHECK(db.has_scpm && db.scpm_raw==0x40000000);
    CHECK(issue_is(&db, "unknown SCPM validation value"));
    CHECK(!xtx_runtime_db_parse(data, 524, NULL));
    CHECK(rejected(NULL, 524));
    for (size_t n=0; n<524; ++n) CHECK(rejected(data, n));

    put32(520, 0);
    CHECK(xtx_runtime_db_parse(data, 524, &db));
    CHECK(db.has_scpm && !db.scpm_raw && issue_is(&db, "missing boot config"));
    put32(520, 2);
    CHECK(xtx_runtime_db_parse(data, 524, &db));
    CHECK(!db.has_boot_config && issue_is(&db, "SCPM validation error"));
    put32(520, 0);
    entry(0, 5, 520, 8);
    put32(524, 0xffffffffu); // Reserved boot word.
    CHECK(rejected(data, 527));
    CHECK(xtx_runtime_db_parse(data, 528, &db));
    CHECK(db.has_boot_config && !db.has_scpm && issue_is(&db, "missing SCPM validation"));

    put32(520, 0x80000000u);
    CHECK(xtx_runtime_db_parse(data, 528, &db));
    CHECK(!db.has_scpm && issue_is(&db, "unknown boot config flags"));

    put16(4, 2);
    put16(6, 0xffff); // Reserved header bytes.
    entry(1, 6, 528, 4);
    for (uint32_t mask=0; mask<4; ++mask) {
        put32(520, mask);
        put32(528, mask & 1);
        CHECK(xtx_runtime_db_parse(data, 532, &db));
        CHECK(db.has_boot_config && db.has_scpm && !xtx_runtime_db_issue(&db));
        CHECK(db.boot_config_raw==mask && db.scpm_raw==(mask & 1));
        CHECK(db.gecc==(mask & 1) && db.two_stage_training==(mask >> 1));
    }
    put32(528, 2);
    CHECK(xtx_runtime_db_parse(data, 532, &db));
    CHECK(db.scpm_raw==2 && issue_is(&db, "SCPM validation error"));
    put32(528, 3);
    CHECK(xtx_runtime_db_parse(data, 532, &db));
    CHECK(db.scpm_raw==3 && issue_is(&db, "unknown SCPM validation value"));
    put32(528, 1);
    put32(520, 0x80000001u);
    CHECK(xtx_runtime_db_parse(data, 532, &db));
    CHECK(db.boot_config_raw==0x80000001u && db.gecc && !db.two_stage_training);
    CHECK(issue_is(&db, "unknown boot config flags"));

    // Unsorted, adjacent and gapped ranges. The last byte is addressable.
    put16(4, 6);
    entry(0, 6, 65532, 4);
    entry(1, 3, 530, 3);
    entry(2, 1, 520, 1);
    entry(3, 5, 521, 8);
    entry(4, 2, 533, 2);
    entry(5, 4, 535, 4);
    put32(521, 2);
    put32(65532, 1);
    CHECK(xtx_runtime_db_parse(data, 65536, &db));
    CHECK(!db.gecc && db.two_stage_training && db.scpm_raw==1 && !xtx_runtime_db_issue(&db));
    CHECK(rejected(data, 65535));
    CHECK(rejected(data, 65537));
    entry(0, 6, 65533, 4);
    CHECK(rejected(data, 65536));

    put16(4, 1);
    entry(0, 1, 65535, 1);
    CHECK(xtx_runtime_db_parse(data, 65536, &db));
    CHECK(!db.has_boot_config && !db.has_scpm && !db.boot_config_raw && !db.scpm_raw);
    CHECK(issue_is(&db, "missing boot config and SCPM validation"));
    entry(0, 1, 65535, 65535);
    CHECK(rejected(data, 65536));
    entry(0, 1, 520, 0);
    CHECK(rejected(data, 521));
    entry(0, 1, 519, 1);
    CHECK(rejected(data, 521));
    entry(0, 0, 520, 1);
    CHECK(rejected(data, 521));
    entry(0, 7, 520, 1);
    CHECK(rejected(data, 521));
    entry(0, 0x10005, 520, 8);
    CHECK(rejected(data, 528));

    // Give wrong lengths enough room so bounds alone cannot reject them.
    for (unsigned n=0; n<=9; ++n) {
        entry(0, 5, 520, n);
        if (n!=8) CHECK(rejected(data, 540));
        entry(0, 6, 520, n);
        if (n!=4) CHECK(rejected(data, 540));
    }
    entry(0, 6, 520, 4);
    put16(0, 0x0ed4);
    CHECK(rejected(data, 524));
    put16(0, 0x0ed5);
    put16(2, 0x0101);
    CHECK(rejected(data, 524));
    put16(2, 0x0100);
    put16(4, 0);
    CHECK(rejected(data, 524));
    put16(4, 64);
    CHECK(rejected(data, 524));
    put16(4, 0x101);
    CHECK(rejected(data, 524));

    put16(4, 2);
    for (unsigned t=1; t<=6; ++t) {
        unsigned length = t==5 ? 8 : 4;
        entry(0, t, 520, length);
        entry(1, t, 528, length);
        CHECK(rejected(data, 536));
    }
    entry(0, 5, 524, 8);
    entry(1, 6, 531, 4);
    CHECK(rejected(data, 540));
    entry(1, 1, 520, 5);
    CHECK(rejected(data, 540));
    entry(1, 2, 524, 1);
    CHECK(rejected(data, 540));
    entry(0, 4, 525, 2);
    entry(1, 3, 520, 12);
    CHECK(rejected(data, 540));
    return 0;
}
