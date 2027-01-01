// SPDX-License-Identifier: MIT
#pragma once
#include <stddef.h>
#include <stdint.h>

// Offline PSP runtime DB v1 observation only. Neither structural validity
// nor a clean diagnostic grants authority for DMA or device writes.
enum {
    XTX_RUNTIME_DB_MAX_SIZE = 65536,
    XTX_RUNTIME_DB_SLOTS = 64,
    XTX_RUNTIME_DB_DATA_OFFSET = 8 + 8 * XTX_RUNTIME_DB_SLOTS,
    XTX_RUNTIME_DB_BOOT_CONFIG = 5,
    XTX_RUNTIME_DB_SCPM = 6
};

enum {
    XTX_RUNTIME_DB_GECC = 1u << 0,
    XTX_RUNTIME_DB_TWO_STAGE_TRAINING = 1u << 1,
    XTX_RUNTIME_DB_SCPM_DISABLED = 0,
    XTX_RUNTIME_DB_SCPM_ENABLED = 1,
    XTX_RUNTIME_DB_SCPM_ERROR = 2
};

struct xtx_runtime_db {
    uint32_t boot_config_raw, scpm_raw;
    uint8_t has_boot_config, has_scpm;
    uint8_t gecc, two_stage_training;
};

static inline uint32_t xtx_runtime_db_le16(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

static inline uint32_t xtx_runtime_db_le32(const unsigned char *p)
{
    return xtx_runtime_db_le16(p) | (xtx_runtime_db_le16(p+2) << 16);
}

// Return 1 for a structurally valid buffer, even if either observation is
// missing or unfamiliar. On failure return 0 and clear any supplied output.
// The input must be stable and separate from out. No alignment is required.
static inline int xtx_runtime_db_parse(const void *data, size_t size, struct xtx_runtime_db *out)
{
    const unsigned char *p = (const unsigned char *)data;
    const struct xtx_runtime_db empty = {0, 0, 0, 0, 0, 0};
    if (!out) return 0;
    *out = empty;
    if (!p || size<XTX_RUNTIME_DB_DATA_OFFSET || size>XTX_RUNTIME_DB_MAX_SIZE)
        return 0;
    if (xtx_runtime_db_le16(p)!=0x0ed5 || xtx_runtime_db_le16(p+2)!=0x0100)
        return 0;
    uint32_t count = xtx_runtime_db_le16(p+4);
    if (!count || count>=XTX_RUNTIME_DB_SLOTS) return 0;

    // Index all six known types, including opaque types 1..4. A zero
    // start denotes an unused type. Exclusive ends can exceed 16 bits.
    uint32_t start[XTX_RUNTIME_DB_SCPM+1] = {0};
    uint32_t end[XTX_RUNTIME_DB_SCPM+1] = {0};
    for (uint32_t i=0; i<count; ++i) {
        const unsigned char *entry = p + 8 + 8*i;
        uint32_t type = xtx_runtime_db_le32(entry);
        uint32_t offset = xtx_runtime_db_le16(entry+4);
        uint32_t length = xtx_runtime_db_le16(entry+6);
        uint32_t limit = offset + length;
        if (!type || type>XTX_RUNTIME_DB_SCPM || start[type]) return 0;
        if (offset<XTX_RUNTIME_DB_DATA_OFFSET || !length || limit>size) return 0;
        if ((type==XTX_RUNTIME_DB_BOOT_CONFIG && length!=8) ||
            (type==XTX_RUNTIME_DB_SCPM && length!=4))
            return 0;
        for (unsigned j=1; j<=XTX_RUNTIME_DB_SCPM; ++j)
            if (offset<end[j] && start[j]<limit) return 0;
        start[type] = offset;
        end[type] = limit;
    }

    // Decode only after the entire directory has passed validation.
    if (start[XTX_RUNTIME_DB_BOOT_CONFIG]) {
        uint32_t mask = xtx_runtime_db_le32(p + start[XTX_RUNTIME_DB_BOOT_CONFIG]);
        out->has_boot_config = 1;
        out->boot_config_raw = mask;
        out->gecc = (mask & XTX_RUNTIME_DB_GECC) != 0;
        out->two_stage_training = (mask & XTX_RUNTIME_DB_TWO_STAGE_TRAINING) != 0;
    }
    if (start[XTX_RUNTIME_DB_SCPM]) {
        out->has_scpm = 1;
        out->scpm_raw = xtx_runtime_db_le32(p + start[XTX_RUNTIME_DB_SCPM]);
    }
    return 1;
}

// After a successful parse, return the first issue or null. Report observed
// anomalies before missing fields so an absent boot config cannot hide SCPM.
static inline const char *xtx_runtime_db_issue(const struct xtx_runtime_db *db)
{
    const uint32_t known = XTX_RUNTIME_DB_GECC | XTX_RUNTIME_DB_TWO_STAGE_TRAINING;
    if (!db) return "missing runtime DB observation";
    if (db->has_scpm && db->scpm_raw>XTX_RUNTIME_DB_SCPM_ERROR)
        return "unknown SCPM validation value";
    if (db->has_scpm && db->scpm_raw==XTX_RUNTIME_DB_SCPM_ERROR)
        return "SCPM validation error";
    if (db->has_boot_config && (db->boot_config_raw & ~known))
        return "unknown boot config flags";
    if (!db->has_boot_config && !db->has_scpm) return "missing boot config and SCPM validation";
    if (!db->has_boot_config) return "missing boot config";
    if (!db->has_scpm) return "missing SCPM validation";
    return NULL;
}
