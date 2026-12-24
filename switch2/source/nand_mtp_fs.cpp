#include "nand_mtp_fs.h"
#include "telemetry.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

constexpr Result kRcReadOnly = MAKERESULT(Module_Libnx, LibnxError_BadInput);
constexpr Result kRcNotFound = MAKERESULT(2, 1); // fs PathNotFound-like code

struct VirtualEntry {
    std::string name;
    bool is_dir = false;
    bool is_text = false;
    bool is_last_sha = false;
    u32 part_id = 0;
    u64 base_offset = 0;
    u64 size = 0;
};

struct VirtualFileHandle {
    VirtualEntry entry;
    bool is_raw_bis = false;
    FsStorage storage{};
    bool storage_open = false;
    std::string text_snapshot;

    // Single-pass SHA-256 tracking for sequential reads [0..size].
    bool sha_valid = false;
    s64 sha_next_off = 0;
    Sha256Context sha_ctx{};
};

struct VirtualDirHandle {
    std::vector<VirtualEntry> entries;
    size_t cursor = 0;
};

class NandRawFs final : public haze::FileSystemProxyImpl {
public:
    explicit NandRawFs(const BisTable* table) : m_table(table) {
        m_partitions_txt.resize(8192);
        size_t n = bis_format_text(table, &m_partitions_txt[0], m_partitions_txt.size());
        m_partitions_txt.resize(n);

        // Build root entries.
        VirtualEntry txt;
        txt.name = "partitions.txt";
        txt.is_text = true;
        txt.size = m_partitions_txt.size();
        m_root.push_back(txt);

        VirtualEntry sha;
        sha.name = "last_read.sha256";
        sha.is_text = true;
        sha.is_last_sha = true;
        sha.size = 256;
        m_root.push_back(sha);

        for (size_t i = 0; i < table->count; i++) {
            const auto& p = table->parts[i];
            if (p.kind != BisKind_Raw || !p.openable) continue;

            VirtualEntry fe;
            fe.name = p.filename;
            fe.part_id = p.id;
            fe.base_offset = 0;
            fe.size = static_cast<u64>(p.size);
            m_root.push_back(fe);

            if (fe.size > BIS_PART_SLICE_SIZE) {
                std::string stem = fe.name;
                if (stem.size() > 4 && stem.substr(stem.size() - 4) == ".bin") {
                    stem = stem.substr(0, stem.size() - 4);
                }
                u64 num_parts = (fe.size + BIS_PART_SLICE_SIZE - 1) / BIS_PART_SLICE_SIZE;
                for (u64 idx = 0; idx < num_parts; idx++) {
                    u64 off = idx * BIS_PART_SLICE_SIZE;
                    u64 len = (fe.size - off > BIS_PART_SLICE_SIZE) ? BIS_PART_SLICE_SIZE : (fe.size - off);
                    char pbuf[128];
                    std::snprintf(pbuf, sizeof(pbuf), "%s.part%03llu.bin",
                        stem.c_str(), static_cast<unsigned long long>(idx));
                    VirtualEntry pe;
                    pe.name = pbuf;
                    pe.part_id = p.id;
                    pe.base_offset = off;
                    pe.size = len;
                    m_parts.push_back(pe);
                }
            }
        }

        if (!m_parts.empty()) {
            VirtualEntry dir;
            dir.name = "parts";
            dir.is_dir = true;
            m_root.push_back(dir);
        }
    }

    const char* GetName() const override { return "nand_raw"; }
    const char* GetDisplayName() const override { return "NAND Raw (只读)"; }
    bool IsReadOnly() override { return true; }

    Result GetTotalSpace(const char*, s64* out) override {
        *out = m_table->openable_raw_total;
        return 0;
    }

    Result GetFreeSpace(const char*, s64* out) override {
        *out = 0;
        return 0;
    }

    Result GetEntryType(const char* path, haze::FileAttrType* out_type) override {
        VirtualEntry e;
        if (!lookup(path, &e)) return kRcNotFound;
        *out_type = e.is_dir ? haze::FileAttrType_DIR : haze::FileAttrType_FILE;
        return 0;
    }

    Result GetEntryAttributes(const char* path, haze::FileAttr* out) override {
        VirtualEntry e;
        if (!lookup(path, &e)) return kRcNotFound;
        *out = {};
        out->type = e.is_dir ? haze::FileAttrType_DIR : haze::FileAttrType_FILE;
        out->flag = haze::FileAttrFlag_READ_ONLY;
        if (e.is_last_sha) {
            char buf[512];
            g_tel.get_last_sha(buf, sizeof(buf));
            out->size = std::strlen(buf);
        } else {
            out->size = e.size;
        }
        return 0;
    }

    Result CreateFile(const char*, s64) override { return kRcReadOnly; }
    Result DeleteFile(const char*) override { return kRcReadOnly; }
    Result RenameFile(const char*, const char*) override { return kRcReadOnly; }
    Result SetFileSize(haze::File*, s64) override { return kRcReadOnly; }
    Result WriteFile(haze::File*, s64, const void*, u64) override { return kRcReadOnly; }
    Result CreateDirectory(const char*) override { return kRcReadOnly; }
    Result DeleteDirectoryRecursively(const char*) override { return kRcReadOnly; }
    Result RenameDirectory(const char*, const char*) override { return kRcReadOnly; }

    Result OpenFile(const char* path, haze::FileOpenMode mode, haze::File* out_file) override {
        if (mode != haze::FileOpenMode_READ) return kRcReadOnly;
        VirtualEntry e;
        if (!lookup(path, &e) || e.is_dir) return kRcNotFound;

        auto* fh = new VirtualFileHandle();
        fh->entry = e;
        if (e.is_last_sha) {
            char buf[512];
            g_tel.get_last_sha(buf, sizeof(buf));
            fh->text_snapshot = buf;
            fh->entry.size = fh->text_snapshot.size();
        } else if (e.is_text) {
            fh->text_snapshot = m_partitions_txt;
            fh->entry.size = fh->text_snapshot.size();
        } else {
            Result rc = fsOpenBisStorage(&fh->storage, static_cast<FsBisPartitionId>(e.part_id));
            if (R_FAILED(rc)) {
                delete fh;
                return rc;
            }
            fh->storage_open = true;
            fh->is_raw_bis = true;
            fh->sha_valid = true;
            fh->sha_next_off = 0;
            sha256ContextCreate(&fh->sha_ctx);

            g_tel.last_mode_vendor.store(false, std::memory_order_relaxed);
            g_tel.active_part_id.store(static_cast<int>(e.part_id), std::memory_order_relaxed);
            g_tel.active_part_size.store(e.size, std::memory_order_relaxed);
            g_tel.active_part_offset.store(0, std::memory_order_relaxed);
            g_tel.raw_bytes_read.store(0, std::memory_order_relaxed);
            g_tel.wire_bytes_sent.store(0, std::memory_order_relaxed);
            g_tel.zero_bytes_skipped.store(0, std::memory_order_relaxed);
            g_tel.win_start_ns.store(0, std::memory_order_relaxed);
            char label[128];
            std::snprintf(label, sizeof(label), "[标准MTP] %s", e.name.c_str());
            g_tel.set_label(label);
            g_tel.push_log(label);
        }
        out_file->impl = fh;
        return 0;
    }

    Result GetFileSize(haze::File* file, s64* out_size) override {
        auto* fh = static_cast<VirtualFileHandle*>(file->impl);
        *out_size = static_cast<s64>(fh->entry.size);
        return 0;
    }

    Result ReadFile(haze::File* file, s64 off, void* buf, u64 read_size, u64* out_bytes_read) override {
        auto* fh = static_cast<VirtualFileHandle*>(file->impl);
        if (off < 0 || static_cast<u64>(off) >= fh->entry.size) {
            *out_bytes_read = 0;
            return 0;
        }
        u64 avail = fh->entry.size - static_cast<u64>(off);
        u64 n = read_size < avail ? read_size : avail;

        if (!fh->is_raw_bis) {
            std::memcpy(buf, fh->text_snapshot.data() + off, static_cast<size_t>(n));
            *out_bytes_read = n;
            return 0;
        }

        g_tel.busy.store(true, std::memory_order_relaxed);
        u64 now = monotonic_ns();
        g_tel.last_transfer_ns.store(now, std::memory_order_relaxed);

        Result rc = bis_io_read_storage(&fh->storage, static_cast<s64>(fh->entry.base_offset) + off, buf, static_cast<size_t>(n));
        if (R_FAILED(rc)) {
            g_tel.busy.store(false, std::memory_order_relaxed);
            g_tel.last_error_rc.store(rc, std::memory_order_relaxed);
            *out_bytes_read = 0;
            return rc;
        }

        // Track single-pass SHA-256 on sequential read from offset 0.
        if (fh->sha_valid && off == fh->sha_next_off) {
            sha256ContextUpdate(&fh->sha_ctx, buf, static_cast<size_t>(n));
            fh->sha_next_off += static_cast<s64>(n);
            if (static_cast<u64>(fh->sha_next_off) == fh->entry.size) {
                u8 digest[32];
                sha256ContextGetHash(&fh->sha_ctx, digest);
                char hex[65];
                for (int i = 0; i < 32; i++) std::snprintf(hex + i * 2, 3, "%02x", digest[i]);
                char sha_line[512];
                std::snprintf(sha_line, sizeof(sha_line),
                    "%s  %s\n# part_id=%u offset=0x%llx size=%llu\n",
                    hex,
                    fh->entry.name.c_str(),
                    fh->entry.part_id,
                    static_cast<unsigned long long>(fh->entry.base_offset),
                    static_cast<unsigned long long>(fh->entry.size));
                g_tel.set_last_sha(sha_line);
                char logmsg[128];
                std::snprintf(logmsg, sizeof(logmsg), "SHA256 完成: %s %.12s...", fh->entry.name.c_str(), hex);
                g_tel.push_log(logmsg);
            }
        } else {
            fh->sha_valid = false;
        }

        u64 end_now = monotonic_ns();
        g_tel.last_transfer_ns.store(end_now, std::memory_order_relaxed);
        g_tel.busy.store(false, std::memory_order_relaxed);
        g_tel.active_part_offset.store(static_cast<u64>(off) + n, std::memory_order_relaxed);
        g_tel.add_progress(n, n, 0, end_now);

        *out_bytes_read = n;
        return 0;
    }

    void CloseFile(haze::File* file) override {
        auto* fh = static_cast<VirtualFileHandle*>(file->impl);
        if (!fh) return;
        if (fh->storage_open) {
            fsStorageClose(&fh->storage);
        }
        delete fh;
        file->impl = nullptr;
    }

    Result OpenDirectory(const char* path, haze::Dir* out_dir) override {
        std::string p = normalize(path);
        auto* dh = new VirtualDirHandle();
        if (p == "/") {
            dh->entries = m_root;
        } else if (p == "/parts" && !m_parts.empty()) {
            dh->entries = m_parts;
        } else {
            delete dh;
            return kRcNotFound;
        }
        out_dir->impl = dh;
        return 0;
    }

    Result ReadDirectory(haze::Dir* d, s64* out_total, size_t max_entries, haze::DirEntry* buf) override {
        auto* dh = static_cast<VirtualDirHandle*>(d->impl);
        s64 written = 0;
        while (static_cast<size_t>(written) < max_entries && dh->cursor < dh->entries.size()) {
            std::snprintf(buf[written].name, sizeof(buf[written].name), "%s", dh->entries[dh->cursor].name.c_str());
            dh->cursor++;
            written++;
        }
        *out_total = written;
        return 0;
    }

    Result GetDirectoryEntryCount(haze::Dir* d, s64* out_count) override {
        auto* dh = static_cast<VirtualDirHandle*>(d->impl);
        *out_count = static_cast<s64>(dh->entries.size());
        return 0;
    }

    void CloseDirectory(haze::Dir* d) override {
        delete static_cast<VirtualDirHandle*>(d->impl);
        d->impl = nullptr;
    }

private:
    static std::string normalize(const char* raw) {
        if (!raw || raw[0] == '\0') return "/";
        std::string s = raw;
        // Strip leading storage name if libhaze passed "nand_raw/..."
        while (!s.empty() && s[0] == '/') s.erase(0, 1);
        const std::string prefix = "nand_raw";
        if (s == prefix) return "/";
        if (s.size() > prefix.size() && s.compare(0, prefix.size(), prefix) == 0 && s[prefix.size()] == '/') {
            s = s.substr(prefix.size() + 1);
        }
        while (!s.empty() && s.back() == '/') s.pop_back();
        return "/" + s;
    }

    bool lookup(const char* raw, VirtualEntry* out) const {
        std::string p = normalize(raw);
        if (p == "/") {
            *out = {};
            out->name = "";
            out->is_dir = true;
            return true;
        }
        if (p == "/parts" && !m_parts.empty()) {
            *out = {};
            out->name = "parts";
            out->is_dir = true;
            return true;
        }
        if (p.compare(0, 7, "/parts/") == 0) {
            std::string name = p.substr(7);
            for (const auto& e : m_parts) {
                if (e.name == name) { *out = e; return true; }
            }
            return false;
        }
        std::string name = p.substr(1);
        for (const auto& e : m_root) {
            if (e.name == name) { *out = e; return true; }
        }
        return false;
    }

    const BisTable* m_table;
    std::string m_partitions_txt;
    std::vector<VirtualEntry> m_root;
    std::vector<VirtualEntry> m_parts;
};

// Direct read-only MTP proxy for BIS 28 (PRODINFOF) via OpenBisFileSystem.
class ProdinfofFs final : public haze::FileSystemProxyImpl {
public:
    explicit ProdinfofFs(const BisTable* table) : m_total_bytes(table->prodinfof_bytes) {
        mutexInit(&m_mutex);
        Result rc = fsOpenBisFileSystem(&m_fs, FsBisPartitionId_CalibrationFile, "");
        m_mounted = R_SUCCEEDED(rc);
    }

    ~ProdinfofFs() {
        if (m_mounted) {
            fsFsClose(&m_fs);
            m_mounted = false;
        }
    }

    bool is_mounted() const { return m_mounted; }

    const char* GetName() const override { return "prodinfof"; }
    const char* GetDisplayName() const override { return "PRODINFOF (BIS 28 只读)"; }
    bool IsReadOnly() override { return true; }

    Result GetTotalSpace(const char*, s64* out) override { *out = m_total_bytes; return 0; }
    Result GetFreeSpace(const char*, s64* out) override { *out = 0; return 0; }

    Result GetEntryType(const char* path, haze::FileAttrType* out_type) override {
        char p[FS_MAX_PATH];
        norm_path(path, p);
        mutexLock(&m_mutex);
        FsDirEntryType t{};
        Result rc = fsFsGetEntryType(&m_fs, p, &t);
        mutexUnlock(&m_mutex);
        if (R_FAILED(rc)) return rc;
        *out_type = (t == FsDirEntryType_Dir) ? haze::FileAttrType_DIR : haze::FileAttrType_FILE;
        return 0;
    }

    Result GetEntryAttributes(const char* path, haze::FileAttr* out) override {
        char p[FS_MAX_PATH];
        norm_path(path, p);
        *out = {};
        out->flag = haze::FileAttrFlag_READ_ONLY;
        mutexLock(&m_mutex);
        FsDirEntryType t{};
        Result rc = fsFsGetEntryType(&m_fs, p, &t);
        if (R_FAILED(rc)) {
            mutexUnlock(&m_mutex);
            return rc;
        }
        out->type = (t == FsDirEntryType_Dir) ? haze::FileAttrType_DIR : haze::FileAttrType_FILE;
        if (t == FsDirEntryType_File) {
            FsFile f{};
            if (R_SUCCEEDED(fsFsOpenFile(&m_fs, p, FsOpenMode_Read, &f))) {
                s64 sz = 0;
                if (R_SUCCEEDED(fsFileGetSize(&f, &sz)) && sz >= 0) {
                    out->size = static_cast<u64>(sz);
                }
                fsFileClose(&f);
            }
        }
        mutexUnlock(&m_mutex);
        return 0;
    }

    Result CreateFile(const char*, s64) override { return kRcReadOnly; }
    Result DeleteFile(const char*) override { return kRcReadOnly; }
    Result RenameFile(const char*, const char*) override { return kRcReadOnly; }
    Result SetFileSize(haze::File*, s64) override { return kRcReadOnly; }
    Result WriteFile(haze::File*, s64, const void*, u64) override { return kRcReadOnly; }
    Result CreateDirectory(const char*) override { return kRcReadOnly; }
    Result DeleteDirectoryRecursively(const char*) override { return kRcReadOnly; }
    Result RenameDirectory(const char*, const char*) override { return kRcReadOnly; }

    Result OpenFile(const char* path, haze::FileOpenMode mode, haze::File* out_file) override {
        if (mode != haze::FileOpenMode_READ) return kRcReadOnly;
        char p[FS_MAX_PATH];
        norm_path(path, p);
        auto* f = new FsFile{};
        mutexLock(&m_mutex);
        Result rc = fsFsOpenFile(&m_fs, p, FsOpenMode_Read, f);
        mutexUnlock(&m_mutex);
        if (R_FAILED(rc)) {
            delete f;
            return rc;
        }
        out_file->impl = f;
        return 0;
    }

    Result GetFileSize(haze::File* file, s64* out_size) override {
        auto* f = static_cast<FsFile*>(file->impl);
        mutexLock(&m_mutex);
        Result rc = fsFileGetSize(f, out_size);
        mutexUnlock(&m_mutex);
        return rc;
    }

    Result ReadFile(haze::File* file, s64 off, void* buf, u64 read_size, u64* out_bytes_read) override {
        auto* f = static_cast<FsFile*>(file->impl);
        mutexLock(&m_mutex);
        Result rc = bis_io_read_file(f, off, buf, static_cast<size_t>(read_size), out_bytes_read);
        mutexUnlock(&m_mutex);
        return rc;
    }

    void CloseFile(haze::File* file) override {
        auto* f = static_cast<FsFile*>(file->impl);
        if (!f) return;
        mutexLock(&m_mutex);
        fsFileClose(f);
        mutexUnlock(&m_mutex);
        delete f;
        file->impl = nullptr;
    }

    Result OpenDirectory(const char* path, haze::Dir* out_dir) override {
        char p[FS_MAX_PATH];
        norm_path(path, p);
        auto* d = new FsDir{};
        mutexLock(&m_mutex);
        Result rc = fsFsOpenDirectory(&m_fs, p, FsDirOpenMode_ReadDirs | FsDirOpenMode_ReadFiles, d);
        mutexUnlock(&m_mutex);
        if (R_FAILED(rc)) {
            delete d;
            return rc;
        }
        out_dir->impl = d;
        return 0;
    }

    Result ReadDirectory(haze::Dir* d, s64* out_total, size_t max_entries, haze::DirEntry* buf) override {
        auto* fd = static_cast<FsDir*>(d->impl);
        std::vector<FsDirectoryEntry> tmp(max_entries);
        mutexLock(&m_mutex);
        Result rc = fsDirRead(fd, out_total, max_entries, tmp.data());
        mutexUnlock(&m_mutex);
        if (R_FAILED(rc)) return rc;
        for (s64 i = 0; i < *out_total; i++) {
            std::snprintf(buf[i].name, sizeof(buf[i].name), "%s", tmp[i].name);
        }
        return 0;
    }

    Result GetDirectoryEntryCount(haze::Dir* d, s64* out_count) override {
        auto* fd = static_cast<FsDir*>(d->impl);
        mutexLock(&m_mutex);
        Result rc = fsDirGetEntryCount(fd, out_count);
        mutexUnlock(&m_mutex);
        return rc;
    }

    void CloseDirectory(haze::Dir* d) override {
        auto* fd = static_cast<FsDir*>(d->impl);
        if (!fd) return;
        mutexLock(&m_mutex);
        fsDirClose(fd);
        mutexUnlock(&m_mutex);
        delete fd;
        d->impl = nullptr;
    }

private:
    static void norm_path(const char* raw, char out[FS_MAX_PATH]) {
        std::memset(out, 0, FS_MAX_PATH);
        if (!raw || raw[0] == '\0') {
            std::strcpy(out, "/");
            return;
        }
        const char* p = raw;
        while (*p == '/') p++;
        const char* prefix = "prodinfof";
        const size_t plen = std::strlen(prefix);
        if (std::strcmp(p, prefix) == 0) {
            std::strcpy(out, "/");
            return;
        }
        if (std::strncmp(p, prefix, plen) == 0 && p[plen] == '/') {
            p += plen + 1;
        }
        if (*p == '\0') {
            std::strcpy(out, "/");
            return;
        }
        std::snprintf(out, FS_MAX_PATH, "/%s", p);
    }

    Mutex m_mutex{};
    FsFileSystem m_fs{};
    bool m_mounted = false;
    s64 m_total_bytes = 0;
};

} // namespace

std::shared_ptr<haze::FileSystemProxyImpl> make_nand_raw_fs(const BisTable* table) {
    return std::make_shared<NandRawFs>(table);
}

std::shared_ptr<haze::FileSystemProxyImpl> make_prodinfof_fs(const BisTable* table) {
    if (!table->prodinfof_ok) return nullptr;
    auto fs = std::make_shared<ProdinfofFs>(table);
    return fs->is_mounted() ? fs : nullptr;
}
