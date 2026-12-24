#include "bis_engine.h"

#include <cstdio>
#include <cstring>

namespace {

struct BisKnown {
    u32 id;
    const char* name;
    const char* alias;
    BisKind kind;
};

// Matches cheeky-nands v0.2 static partition map (plus Switch 2 id 39).
const BisKnown kKnown[] = {
    {  0, "BootPartition1Root",              "BOOT0",                BisKind_Raw },
    { 10, "BootPartition2Root",              "BOOT1",                BisKind_Raw },
    { 20, "UserDataRoot",                    nullptr,                BisKind_Raw },
    { 21, "BootConfigAndPackage2Part1",      "BCPKG2-1-Normal-Main", BisKind_Raw },
    { 22, "BootConfigAndPackage2Part2",      "BCPKG2-2-Normal-Sub",  BisKind_Raw },
    { 23, "BootConfigAndPackage2Part3",      "BCPKG2-3-SafeMode-Main", BisKind_Raw },
    { 24, "BootConfigAndPackage2Part4",      "BCPKG2-4-SafeMode-Sub",  BisKind_Raw },
    { 25, "BootConfigAndPackage2Part5",      "BCPKG2-5-Repair-Main", BisKind_Raw },
    { 26, "BootConfigAndPackage2Part6",      "BCPKG2-6-Repair-Sub",  BisKind_Raw },
    { 27, "CalibrationBinary",               "PRODINFO",             BisKind_Raw },
    { 28, "CalibrationFile",                 "PRODINFOF",            BisKind_Fs  },
    { 29, "SafeMode",                        "SAFE",                 BisKind_Raw },
    { 30, "User",                            "USER",                 BisKind_Raw },
    { 31, "System",                          "SYSTEM",               BisKind_Raw },
    { 32, "SystemProperEncryption",          nullptr,                BisKind_Raw },
    { 33, "SystemProperPartition",           nullptr,                BisKind_Raw },
    { 34, "SignedSystemPartitionOnSafeMode", nullptr,                BisKind_Raw },
    { 35, "DeviceTreeBlob",                  nullptr,                BisKind_Raw },
    { 36, "System0",                         nullptr,                BisKind_Raw },
    { 39, "Switch2Unidentified39",           nullptr,                BisKind_Raw },
};

const BisKnown* find_known(u32 id) {
    for (const auto& k : kKnown) {
        if (k.id == id) return &k;
    }
    return nullptr;
}

bool absent_on_switch2(u32 id) {
    switch (id) {
        case 21: case 22: case 23: case 24: case 25: case 26:
        case 29: case 32: case 34: case 36: case 39:
            return true;
        default:
            return false;
    }
}

void make_filename(char* out, size_t cap, u32 id, const char* name, const char* alias) {
    if (alias && alias[0] && std::strchr(alias, '/') == nullptr && std::strlen(alias) <= 12) {
        std::snprintf(out, cap, "%02u_%s_%s.bin", id, name, alias);
    } else {
        std::snprintf(out, cap, "%02u_%s.bin", id, name);
    }
}

constexpr int kWalkMaxDepth = 16;
constexpr s64 kWalkBatch = 32;
static FsDirectoryEntry g_walk_ents[kWalkMaxDepth + 1][kWalkBatch];

Result walk_bis_fs(FsFileSystem* fs, const char* path, int depth, int* out_files, int* out_dirs, s64* out_bytes) {
    if (depth > kWalkMaxDepth) {
        return 0;
    }
    FsDir dir{};
    Result rc = fsFsOpenDirectory(fs, path, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, &dir);
    if (R_FAILED(rc)) return rc;

    for (;;) {
        s64 got = 0;
        rc = fsDirRead(&dir, &got, kWalkBatch, g_walk_ents[depth]);
        if (R_FAILED(rc) || got <= 0) break;

        for (s64 i = 0; i < got; i++) {
            const auto& e = g_walk_ents[depth][i];
            if (e.name[0] == '\0' || std::strcmp(e.name, ".") == 0 || std::strcmp(e.name, "..") == 0) {
                continue;
            }
            char child[FS_MAX_PATH];
            int n = (path[0] == '/' && path[1] == '\0')
                ? std::snprintf(child, sizeof(child), "/%s", e.name)
                : std::snprintf(child, sizeof(child), "%s/%s", path, e.name);
            if (n <= 0 || n >= FS_MAX_PATH) {
                continue;
            }
            if (e.type == FsDirEntryType_Dir) {
                (*out_dirs)++;
                Result sub = walk_bis_fs(fs, child, depth + 1, out_files, out_dirs, out_bytes);
                if (R_FAILED(sub) && R_SUCCEEDED(rc)) rc = sub;
            } else {
                (*out_files)++;
                *out_bytes += e.file_size;
            }
        }
        if (got < kWalkBatch) break;
    }

    fsDirClose(&dir);
    return rc;
}

// Storage cache state (strictly read-only handles).
Mutex g_cache_mutex;
bool g_cache_open = false;
u32 g_cache_part_id = 0;
s64 g_cache_part_size = 0;
FsStorage g_cache_st{};

} // namespace

void bis_fmt_size(char* out, size_t cap, u64 bytes) {
    static const char* units[] = { "B", "KiB", "MiB", "GiB", "TiB" };
    double v = static_cast<double>(bytes);
    int u = 0;
    while (v >= 1024.0 && u < 4) {
        v /= 1024.0;
        u++;
    }
    if (u == 0) {
        std::snprintf(out, cap, "%llu B", static_cast<unsigned long long>(bytes));
    } else {
        std::snprintf(out, cap, "%.2f %s", v, units[u]);
    }
}

Result bis_io_read_storage(FsStorage* st, s64 off, void* buf, size_t n) {
    Result rc = fsStorageRead(st, off, buf, n);
    if (R_VALUE(rc) != RC_BIS_BUFFER_UNUSABLE) {
        return rc;
    }
    u8 tmp[0x4000];
    u8* dst = static_cast<u8*>(buf);
    for (size_t d = 0; d < n; d += sizeof(tmp)) {
        size_t m = (n - d < sizeof(tmp)) ? (n - d) : sizeof(tmp);
        rc = fsStorageRead(st, off + static_cast<s64>(d), tmp, m);
        if (R_FAILED(rc)) return rc;
        std::memcpy(dst + d, tmp, m);
    }
    return 0;
}

Result bis_io_read_file(FsFile* f, s64 off, void* buf, size_t n, u64* out_read) {
    u64 got = 0;
    Result rc = fsFileRead(f, off, buf, n, FsReadOption_None, &got);
    if (R_VALUE(rc) != RC_BIS_BUFFER_UNUSABLE) {
        if (out_read) *out_read = got;
        return rc;
    }
    u8 tmp[0x4000];
    u8* dst = static_cast<u8*>(buf);
    u64 total = 0;
    for (size_t d = 0; d < n; d += sizeof(tmp)) {
        size_t m = (n - d < sizeof(tmp)) ? (n - d) : sizeof(tmp);
        got = 0;
        rc = fsFileRead(f, off + static_cast<s64>(d), tmp, m, FsReadOption_None, &got);
        if (R_FAILED(rc)) {
            if (out_read) *out_read = total;
            return rc;
        }
        std::memcpy(dst + d, tmp, got);
        total += got;
        if (got < m) break;
    }
    if (out_read) *out_read = total;
    return 0;
}

void bis_cache_init() {
    mutexInit(&g_cache_mutex);
}

Result bis_cache_read(u32 part_id, s64 off, void* buf, size_t n, s64* out_part_size) {
    mutexLock(&g_cache_mutex);
    if (!g_cache_open || g_cache_part_id != part_id) {
        if (g_cache_open) {
            fsStorageClose(&g_cache_st);
            g_cache_open = false;
        }
        FsStorage st{};
        Result rc = fsOpenBisStorage(&st, static_cast<FsBisPartitionId>(part_id));
        if (R_FAILED(rc)) {
            mutexUnlock(&g_cache_mutex);
            return rc;
        }
        s64 sz = 0;
        rc = fsStorageGetSize(&st, &sz);
        if (R_FAILED(rc) || sz < 0) {
            fsStorageClose(&st);
            mutexUnlock(&g_cache_mutex);
            return R_FAILED(rc) ? rc : MAKERESULT(Module_Libnx, LibnxError_BadInput);
        }
        g_cache_st = st;
        g_cache_part_id = part_id;
        g_cache_part_size = sz;
        g_cache_open = true;
    }
    if (out_part_size) *out_part_size = g_cache_part_size;
    if (off < 0 || off >= g_cache_part_size || n > static_cast<size_t>(g_cache_part_size - off)) {
        mutexUnlock(&g_cache_mutex);
        return MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    }
    Result rc = bis_io_read_storage(&g_cache_st, off, buf, n);
    mutexUnlock(&g_cache_mutex);
    return rc;
}

void bis_cache_close() {
    mutexLock(&g_cache_mutex);
    if (g_cache_open) {
        fsStorageClose(&g_cache_st);
        g_cache_open = false;
        g_cache_part_id = 0;
        g_cache_part_size = 0;
    }
    mutexUnlock(&g_cache_mutex);
}

void bis_scan(BisTable* table) {
    std::memset(table, 0, sizeof(*table));

    // Read serial number best-effort for metadata JSON.
    if (R_SUCCEEDED(setsysInitialize())) {
        SetSysSerialNumber sn{};
        if (R_SUCCEEDED(setsysGetSerialNumber(&sn))) {
            std::snprintf(table->serial, sizeof(table->serial), "%.*s", 0x18, sn.number);
        }
        setsysExit();
    }
    if (table->serial[0] == '\0') {
        std::snprintf(table->serial, sizeof(table->serial), "UNKNOWN");
    }

    for (u32 id = 0; id <= BIS_SCAN_MAX_ID; id++) {
        const BisKnown* k = find_known(id);
        FsStorage st{};
        Result rc = fsOpenBisStorage(&st, static_cast<FsBisPartitionId>(id));
        bool ok = false;
        s64 size = 0;

        if (R_SUCCEEDED(rc)) {
            rc = fsStorageGetSize(&st, &size);
            if (R_SUCCEEDED(rc) && size >= 0) {
                ok = true;
            }
            fsStorageClose(&st);
        }

        if (!ok) {
            if (!k) continue;
            if (absent_on_switch2(id)) continue;
        }
        if (table->count >= BIS_MAX_PARTITIONS) break;

        BisPartitionInfo& p = table->parts[table->count++];
        p = {};
        p.id = id;
        p.known = (k != nullptr);
        p.kind = k ? k->kind : BisKind_Raw;
        p.openable = ok;
        p.open_rc = ok ? 0 : rc;
        p.size = ok ? size : 0;
        if (k) {
            std::snprintf(p.name, sizeof(p.name), "%s", k->name);
            p.alias = k->alias;
        } else {
            std::snprintf(p.name, sizeof(p.name), "Unknown_%u", id);
            p.alias = nullptr;
        }
        make_filename(p.filename, sizeof(p.filename), p.id, p.name, p.alias);

        if (p.kind == BisKind_Fs) {
            FsFileSystem fs{};
            Result frc = fsOpenBisFileSystem(&fs, static_cast<FsBisPartitionId>(id), "");
            p.fs_rc = frc;
            if (R_SUCCEEDED(frc)) {
                p.fs_mounted = true;
                int files = 0, dirs = 0;
                s64 bytes = 0;
                Result wrc = walk_bis_fs(&fs, "/", 0, &files, &dirs, &bytes);
                p.fs_files = files;
                p.fs_dirs = dirs;
                p.fs_bytes = bytes;
                if (R_FAILED(wrc)) p.fs_rc = wrc;
                fsFsClose(&fs);
            }
            if (id == 28) {
                table->prodinfof_ok = p.fs_mounted;
                table->prodinfof_rc = p.fs_rc;
                table->prodinfof_files = p.fs_files;
                table->prodinfof_dirs = p.fs_dirs;
                table->prodinfof_bytes = p.fs_bytes;
            }
        } else if (ok) {
            table->openable_raw_count++;
            table->openable_raw_total += size;
        }
    }
}

const BisPartitionInfo* bis_find(const BisTable* table, u32 id) {
    for (size_t i = 0; i < table->count; i++) {
        if (table->parts[i].id == id) return &table->parts[i];
    }
    return nullptr;
}

size_t bis_format_text(const BisTable* table, char* out, size_t cap) {
    size_t pos = 0;
    auto add = [&](const char* s) {
        if (pos >= cap) return;
        int n = std::snprintf(out + pos, cap - pos, "%s", s);
        if (n > 0) pos += static_cast<size_t>(n);
        if (pos > cap) pos = cap;
    };
    char line[256];
    std::snprintf(line, sizeof(line),
        "# nand-mtp Switch 2 Read-Only BIS Partition Table\n"
        "# Serial: %s\n"
        "# Raw openable: %zu partitions, total %lld bytes\n"
        "# PRODINFOF (BIS 28) OpenBisFileSystem: %s (rc=0x%08x, files=%d, dirs=%d, bytes=%lld)\n\n",
        table->serial,
        table->openable_raw_count,
        static_cast<long long>(table->openable_raw_total),
        table->prodinfof_ok ? "OK" : "FAILED",
        static_cast<unsigned>(table->prodinfof_rc),
        table->prodinfof_files,
        table->prodinfof_dirs,
        static_cast<long long>(table->prodinfof_bytes));
    add(line);

    for (size_t i = 0; i < table->count; i++) {
        const auto& p = table->parts[i];
        char sz[32];
        if (p.kind == BisKind_Fs && p.fs_mounted) {
            bis_fmt_size(sz, sizeof(sz), static_cast<u64>(p.fs_bytes));
            std::snprintf(line, sizeof(line), "%2u  %-32s  FS   %d files, %d dirs, %s  (raw_rc=0x%08x, fs_rc=0x%08x)\n",
                p.id, p.name, p.fs_files, p.fs_dirs, sz,
                static_cast<unsigned>(p.open_rc), static_cast<unsigned>(p.fs_rc));
        } else if (p.openable) {
            bis_fmt_size(sz, sizeof(sz), static_cast<u64>(p.size));
            std::snprintf(line, sizeof(line), "%2u  %-32s  RAW  %14lld B (%s)  file=%s\n",
                p.id, p.name, static_cast<long long>(p.size), sz, p.filename);
        } else {
            std::snprintf(line, sizeof(line), "%2u  %-32s  LOCKED rc=0x%08x\n",
                p.id, p.name, static_cast<unsigned>(p.open_rc));
        }
        add(line);
    }
    return pos;
}

size_t bis_format_json(const BisTable* table, char* out, size_t cap) {
    size_t pos = 0;
    auto append = [&](const char* s) {
        if (pos >= cap) return;
        size_t len = std::strlen(s);
        if (len >= cap - pos) len = cap - pos - 1;
        std::memcpy(out + pos, s, len);
        pos += len;
        out[pos] = '\0';
    };

    char buf[512];
    std::snprintf(buf, sizeof(buf),
        "{\"app\":\"nand-mtp\",\"version\":\"1.0.0\",\"serial\":\"%s\","
        "\"max_chunk_size\":%zu,\"part_slice_size\":%llu,"
        "\"zstd\":true,\"zero_skip\":true,\"read_only\":true,\"partitions\":[",
        table->serial,
        BIS_MAX_CHUNK_SIZE,
        static_cast<unsigned long long>(BIS_PART_SLICE_SIZE));
    append(buf);

    for (size_t i = 0; i < table->count; i++) {
        const auto& p = table->parts[i];
        if (i > 0) append(",");
        std::snprintf(buf, sizeof(buf),
            "{\"id\":%u,\"name\":\"%s\",\"alias\":\"%s\",\"filename\":\"%s\","
            "\"kind\":\"%s\",\"openable\":%s,\"open_rc\":\"0x%08x\",\"size\":%lld,"
            "\"fs_mounted\":%s,\"fs_rc\":\"0x%08x\",\"fs_files\":%d,\"fs_dirs\":%d,\"fs_bytes\":%lld}",
            p.id,
            p.name,
            p.alias ? p.alias : "",
            p.filename,
            p.kind == BisKind_Fs ? "fs" : "raw",
            p.openable ? "true" : "false",
            static_cast<unsigned>(p.open_rc),
            static_cast<long long>(p.size),
            p.fs_mounted ? "true" : "false",
            static_cast<unsigned>(p.fs_rc),
            p.fs_files,
            p.fs_dirs,
            static_cast<long long>(p.fs_bytes));
        append(buf);
    }
    append("]}");
    return pos;
}
