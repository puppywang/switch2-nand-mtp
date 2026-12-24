#pragma once

#include <haze.h>
#include "bis_engine.h"

constexpr u32 NMTP_MAGIC = 0x50544D4Eu; // "NMTP" little-endian
constexpr u32 NMTP_VERSION = 1;

// Request flags (param[4] low byte)
constexpr u32 NMTP_REQ_COMPRESS_ZSTD = (1u << 0);
constexpr u32 NMTP_REQ_ZERO_SKIP     = (1u << 1);

// Response header flags
constexpr u32 NMTP_HDR_RAW      = 0u;
constexpr u32 NMTP_HDR_ZSTD     = (1u << 0);
constexpr u32 NMTP_HDR_ALL_ZERO = (1u << 1);

struct __attribute__((packed)) NandChunkHeader {
    u32 magic;          // NMTP_MAGIC
    u32 version;        // NMTP_VERSION
    u32 part_id;
    u32 flags;          // NMTP_HDR_*
    u64 offset;
    u32 raw_len;
    u32 payload_len;
    u8  raw_sha256[32];
};
static_assert(sizeof(NandChunkHeader) == 64, "NandChunkHeader must be 64 bytes");

bool vendor_nand_init(const BisTable* table);
void vendor_nand_exit();
bool vendor_nand_handle(haze::VendorCommandIo* io);
void vendor_nand_session_closed();
