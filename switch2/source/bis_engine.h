// Strict READ-ONLY BIS (NAND) partition engine for Switch 2.
//
// ONLY read APIs are called against NAND:
//   fsOpenBisStorage, fsStorageGetSize, fsStorageRead, fsStorageClose,
//   fsOpenBisFileSystem, fsFsOpenDirectory, fsDirRead, fsDirClose,
//   fsFsGetEntryType, fsFsOpenFile(FsOpenMode_Read), fsFileGetSize, fsFileRead,
//   fsFileClose, fsFsClose.
// Zero write / setsize / operate-range / delete calls exist in this module.
#pragma once

#include <switch.h>
#include <cstddef>
#include <cstdint>

constexpr u32 BIS_SCAN_MAX_ID = 255;
constexpr size_t BIS_MAX_PARTITIONS = 64;
constexpr u64 BIS_PART_SLICE_SIZE = 2ULL * 1024ULL * 1024ULL * 1024ULL; // 2 GiB (< 4 GiB MTP limit)
constexpr size_t BIS_MAX_CHUNK_SIZE = 8ULL * 1024ULL * 1024ULL;       // 8 MiB vendor chunk cap
constexpr u32 RC_BIS_BUFFER_UNUSABLE = 0xD401;

enum BisKind : u8 {
    BisKind_Raw = 0,
    BisKind_Fs  = 1,
};

struct BisPartitionInfo {
    u32 id;
    char name[40];
    const char* alias;
    char filename[80]; // e.g. "00_BootPartition1Root_BOOT0.bin"
    bool known;
    bool openable;
    Result open_rc;
    s64 size;
    BisKind kind;

    // For BisKind_Fs (partition 28 / PRODINFOF)
    bool fs_mounted;
    Result fs_rc;
    int fs_files;
    int fs_dirs;
    s64 fs_bytes;
};

struct BisTable {
    BisPartitionInfo parts[BIS_MAX_PARTITIONS];
    size_t count;
    size_t openable_raw_count;
    s64 openable_raw_total;
    bool prodinfof_ok;
    Result prodinfof_rc;
    int prodinfof_files;
    int prodinfof_dirs;
    s64 prodinfof_bytes;
    char serial[32];
};

// Scan all BIS partitions 0..255 (strictly read-only).
void bis_scan(BisTable* table);

// Find partition entry by id (or nullptr).
const BisPartitionInfo* bis_find(const BisTable* table, u32 id);

// Format human-readable partitions.txt summary.
size_t bis_format_text(const BisTable* table, char* out, size_t cap);

// Format JSON manifest for vendor command 0x9901.
size_t bis_format_json(const BisTable* table, char* out, size_t cap);

// Read-only IStorage read with 0xD401 stack-bounce fallback.
Result bis_io_read_storage(FsStorage* st, s64 off, void* buf, size_t n);

// Read-only FsFile read with 0xD401 stack-bounce fallback.
Result bis_io_read_file(FsFile* f, s64 off, void* buf, size_t n, u64* out_read);

// Cached FsStorage reader (thread-safe via internal mutex).
// Used by vendor chunk reads so FsStorage stays open across sequential 8 MiB reads.
void bis_cache_init();
Result bis_cache_read(u32 part_id, s64 off, void* buf, size_t n, s64* out_part_size);
void bis_cache_close();

// Format byte count concisely (e.g. "256.00 GiB", "4.00 MiB").
void bis_fmt_size(char* out, size_t cap, u64 bytes);
