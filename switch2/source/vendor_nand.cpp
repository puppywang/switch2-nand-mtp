#include "vendor_nand.h"
#include "telemetry.h"

#include <zstd.h>
#include <cstdlib>
#include <cstring>
#include <cstdio>

namespace {

constexpr size_t kRawBufSize = BIS_MAX_CHUNK_SIZE;             // 8 MiB
constexpr size_t kZstBufSize = BIS_MAX_CHUNK_SIZE + 131072ULL; // 8 MiB + 128 KiB headroom

const BisTable* g_table = nullptr;
u8* g_raw_buf = nullptr;
u8* g_zst_buf = nullptr;
ZSTD_CCtx* g_cctx = nullptr;
char g_list_json[16384];
size_t g_list_json_len = 0;

// Cached Zstd frames for common all-zero chunk sizes (8 MiB / 4 MiB / 2 MiB / 1 MiB).
struct ZeroFrameCache {
    size_t raw_len;
    u8 frame[1024];
    size_t frame_len;
    u8 sha256[32];
};
ZeroFrameCache g_zero_cache[4]{};

bool is_all_zero(const void* buf, size_t len) {
    const u8* p = static_cast<const u8*>(buf);
    size_t i = 0;
    // Fast 32-byte unrolled u64 scan.
    if ((reinterpret_cast<uintptr_t>(p) & 7) == 0) {
        const u64* q = reinterpret_cast<const u64*>(p);
        size_t n = len / 8;
        size_t j = 0;
        for (; j + 4 <= n; j += 4) {
            if ((q[j] | q[j + 1] | q[j + 2] | q[j + 3]) != 0) return false;
        }
        for (; j < n; j++) {
            if (q[j] != 0) return false;
        }
        i = n * 8;
    }
    for (; i < len; i++) {
        if (p[i] != 0) return false;
    }
    return true;
}

size_t compress_zero_frame(size_t raw_len, u8* out, size_t out_cap) {
    // Feed zeros via ZSTD streaming API without touching g_raw_buf.
    static u8 kZeros[65536]; // .bss is zero-initialized
    ZSTD_CCtx_reset(g_cctx, ZSTD_reset_session_only);
    ZSTD_CCtx_setParameter(g_cctx, ZSTD_c_compressionLevel, 1);
    ZSTD_CCtx_setParameter(g_cctx, ZSTD_c_checksumFlag, 1);
    ZSTD_CCtx_setPledgedSrcSize(g_cctx, raw_len);

    ZSTD_outBuffer ob = { out, out_cap, 0 };
    size_t rem = raw_len;
    while (rem > 0) {
        size_t step = rem < sizeof(kZeros) ? rem : sizeof(kZeros);
        ZSTD_inBuffer ib = { kZeros, step, 0 };
        size_t rc = ZSTD_compressStream2(g_cctx, &ob, &ib, rem == step ? ZSTD_e_end : ZSTD_e_continue);
        if (ZSTD_isError(rc)) return 0;
        rem -= step;
        if (rem == 0 && rc != 0) {
            ZSTD_inBuffer empty = { nullptr, 0, 0 };
            while (rc != 0) {
                rc = ZSTD_compressStream2(g_cctx, &ob, &empty, ZSTD_e_end);
                if (ZSTD_isError(rc)) return 0;
            }
        }
    }
    return ob.pos;
}

void sha256_zeros(size_t raw_len, u8 out_sha[32]) {
    static u8 kZeros[65536];
    Sha256Context ctx;
    sha256ContextCreate(&ctx);
    size_t rem = raw_len;
    while (rem > 0) {
        size_t step = rem < sizeof(kZeros) ? rem : sizeof(kZeros);
        sha256ContextUpdate(&ctx, kZeros, step);
        rem -= step;
    }
    sha256ContextGetHash(&ctx, out_sha);
}

bool get_cached_zero(size_t raw_len, const u8** out_frame, size_t* out_len, const u8** out_sha) {
    for (auto& c : g_zero_cache) {
        if (c.raw_len == raw_len && c.frame_len > 0) {
            *out_frame = c.frame;
            *out_len = c.frame_len;
            if (out_sha) *out_sha = c.sha256;
            return true;
        }
    }
    return false;
}

bool handle_list(haze::VendorCommandIo* io) {
    g_tel.session_open.store(true, std::memory_order_relaxed);
    g_tel.last_mode_vendor.store(true, std::memory_order_relaxed);
    const bool need_pad = ((12 + g_list_json_len) % 512) == 0;
    const size_t send_len = g_list_json_len + (need_pad ? 1 : 0);
    if (!io->begin_data(io->user, send_len)) return false;
    if (!io->send_data(io->user, g_list_json, static_cast<u32>(g_list_json_len))) return false;
    if (need_pad) {
        const char sp = ' ';
        if (!io->send_data(io->user, &sp, 1)) return false;
    }
    if (!io->end_data(io->user)) return false;
    io->response_code = 0x2001;
    g_tel.push_log("[Vendor] 已发送分区列表 JSON (0x9901)");
    return true;
}

bool handle_read_chunk(haze::VendorCommandIo* io) {
    if (io->num_params < 4) {
        io->response_code = 0x201D; // InvalidParameter
        return false;
    }
    if (!g_raw_buf || !g_zst_buf || !g_cctx || !g_table) {
        io->response_code = 0x2002;
        return false;
    }

    const u32 part_id = io->params[0];
    const u64 offset  = static_cast<u64>(io->params[1]) | (static_cast<u64>(io->params[2]) << 32);
    const u32 req_len = io->params[3];
    const u32 flags   = (io->num_params >= 5) ? io->params[4] : (NMTP_REQ_COMPRESS_ZSTD | NMTP_REQ_ZERO_SKIP);
    const bool want_zstd = (flags & NMTP_REQ_COMPRESS_ZSTD) != 0;
    const bool want_zero = (flags & NMTP_REQ_ZERO_SKIP) != 0;
    int zstd_level = static_cast<int>(static_cast<s8>((flags >> 8) & 0xFF));
    if (zstd_level == 0) zstd_level = -3;
    if (zstd_level < -15) zstd_level = -15;
    if (zstd_level > 9) zstd_level = 9;

    const BisPartitionInfo* pi = bis_find(g_table, part_id);
    if (!pi || pi->kind != BisKind_Raw || !pi->openable) {
        io->response_code = 0x2009; // InvalidObjectHandle / partition not raw openable
        return false;
    }
    if (offset >= static_cast<u64>(pi->size)) {
        io->response_code = 0x201D; // InvalidParameter
        return false;
    }

    u64 rem = static_cast<u64>(pi->size) - offset;
    size_t actual_len = req_len == 0 ? kRawBufSize : static_cast<size_t>(req_len);
    if (actual_len > kRawBufSize) actual_len = kRawBufSize;
    if (actual_len > rem) actual_len = static_cast<size_t>(rem);

    // Update active partition telemetry on switch.
    if (g_tel.active_part_id.load(std::memory_order_relaxed) != static_cast<int>(part_id) || offset == 0) {
        g_tel.active_part_id.store(static_cast<int>(part_id), std::memory_order_relaxed);
        g_tel.active_part_size.store(static_cast<u64>(pi->size), std::memory_order_relaxed);
        g_tel.active_part_offset.store(offset, std::memory_order_relaxed);
        if (offset == 0) {
            g_tel.raw_bytes_read.store(0, std::memory_order_relaxed);
            g_tel.wire_bytes_sent.store(0, std::memory_order_relaxed);
            g_tel.zero_bytes_skipped.store(0, std::memory_order_relaxed);
            g_tel.chunks_sent.store(0, std::memory_order_relaxed);
            g_tel.zero_chunks.store(0, std::memory_order_relaxed);
            g_tel.raw_fallback_chunks.store(0, std::memory_order_relaxed);
            g_tel.win_start_ns.store(0, std::memory_order_relaxed);
        }
        char label[128];
        std::snprintf(label, sizeof(label), "[加速压缩] %02u %s", pi->id, pi->name);
        g_tel.set_label(label);
    }

    g_tel.session_open.store(true, std::memory_order_relaxed);
    g_tel.busy.store(true, std::memory_order_relaxed);
    g_tel.last_mode_vendor.store(true, std::memory_order_relaxed);
    u64 now = monotonic_ns();
    g_tel.last_transfer_ns.store(now, std::memory_order_relaxed);

    s64 real_size = 0;
    Result rc = bis_cache_read(part_id, static_cast<s64>(offset), g_raw_buf, actual_len, &real_size);
    if (R_FAILED(rc)) {
        g_tel.busy.store(false, std::memory_order_relaxed);
        g_tel.last_error_rc.store(rc, std::memory_order_relaxed);
        io->last_result = rc;
        io->response_code = 0x2002;
        char msg[128];
        std::snprintf(msg, sizeof(msg), "读取失败 BIS %u @0x%llx rc=0x%x",
            part_id, static_cast<unsigned long long>(offset), static_cast<unsigned>(rc));
        g_tel.push_log(msg);
        return false;
    }

    NandChunkHeader hdr{};
    hdr.magic = NMTP_MAGIC;
    hdr.version = NMTP_VERSION;
    hdr.part_id = part_id;
    hdr.offset = offset;
    hdr.raw_len = static_cast<u32>(actual_len);

    const u8* payload = g_raw_buf;
    size_t payload_len = actual_len;
    u64 zero_delta = 0;

    if (want_zero && is_all_zero(g_raw_buf, actual_len)) {
        const u8* cached_frame = nullptr;
        const u8* cached_sha = nullptr;
        size_t cached_len = 0;
        if (get_cached_zero(actual_len, &cached_frame, &cached_len, &cached_sha)) {
            payload = cached_frame;
            payload_len = cached_len;
            std::memcpy(hdr.raw_sha256, cached_sha, 32);
        } else {
            size_t clen = compress_zero_frame(actual_len, g_zst_buf, kZstBufSize);
            sha256_zeros(actual_len, hdr.raw_sha256);
            if (clen > 0) {
                payload = g_zst_buf;
                payload_len = clen;
            }
        }
        hdr.flags = (payload != g_raw_buf) ? (NMTP_HDR_ZSTD | NMTP_HDR_ALL_ZERO) : NMTP_HDR_ALL_ZERO;
        zero_delta = actual_len;
        g_tel.zero_chunks.fetch_add(1, std::memory_order_relaxed);
    } else {
        sha256CalculateHash(hdr.raw_sha256, g_raw_buf, actual_len);
        if (want_zstd) {
            ZSTD_CCtx_reset(g_cctx, ZSTD_reset_session_only);
            ZSTD_CCtx_setParameter(g_cctx, ZSTD_c_compressionLevel, zstd_level);
            ZSTD_CCtx_setParameter(g_cctx, ZSTD_c_checksumFlag, 1);
            size_t csize = ZSTD_compress2(g_cctx, g_zst_buf, kZstBufSize, g_raw_buf, actual_len);
            if (!ZSTD_isError(csize) && csize <= actual_len + 64) {
                payload = g_zst_buf;
                payload_len = csize;
                hdr.flags = NMTP_HDR_ZSTD;
            } else {
                // Incompressible high-entropy chunk: send raw to save bandwidth & CPU.
                hdr.flags = NMTP_HDR_RAW;
                g_tel.raw_fallback_chunks.fetch_add(1, std::memory_order_relaxed);
            }
        } else {
            hdr.flags = NMTP_HDR_RAW;
        }
    }

    hdr.payload_len = static_cast<u32>(payload_len);

    // Avoid ZLP boundary (multiple of 512 or 1024 bytes) on variable-length chunks.
    const size_t wire_total = 12 + sizeof(hdr) + payload_len;
    const size_t wire_pad = ((wire_total % 512) == 0) ? 16 : 0;
    static const u8 kZeroPad[16]{};

    bool ok = io->begin_data(io->user, sizeof(hdr) + payload_len + wire_pad) &&
              io->send_data(io->user, &hdr, sizeof(hdr)) &&
              (payload_len == 0 || io->send_data(io->user, payload, static_cast<u32>(payload_len))) &&
              (wire_pad == 0 || io->send_data(io->user, kZeroPad, static_cast<u32>(wire_pad))) &&
              io->end_data(io->user);

    u64 end_now = monotonic_ns();
    g_tel.last_transfer_ns.store(end_now, std::memory_order_relaxed);
    g_tel.busy.store(false, std::memory_order_relaxed);

    if (!ok) {
        g_tel.push_log("[Vendor] USB 发送块失败，等待重试");
        io->response_code = 0x2007; // IncompleteTransfer
        return false;
    }

    g_tel.chunks_sent.fetch_add(1, std::memory_order_relaxed);
    g_tel.active_part_offset.store(offset + actual_len, std::memory_order_relaxed);
    g_tel.add_progress(actual_len, sizeof(hdr) + payload_len, zero_delta, end_now);
    io->response_code = 0x2001;
    return true;
}

} // namespace

bool vendor_nand_init(const BisTable* table) {
    g_table = table;
    g_list_json_len = bis_format_json(table, g_list_json, sizeof(g_list_json));

    g_raw_buf = static_cast<u8*>(aligned_alloc(0x1000, kRawBufSize));
    g_zst_buf = static_cast<u8*>(aligned_alloc(0x1000, kZstBufSize));
    g_cctx = ZSTD_createCCtx();
    if (!g_raw_buf || !g_zst_buf || !g_cctx) {
        vendor_nand_exit();
        return false;
    }

    // Precompute standard Zstd frames + SHA-256 for common all-zero chunk sizes.
    static const size_t kZeroSizes[4] = {
        8ULL * 1024 * 1024,
        4ULL * 1024 * 1024,
        2ULL * 1024 * 1024,
        1ULL * 1024 * 1024,
    };
    for (int i = 0; i < 4; i++) {
        g_zero_cache[i].raw_len = kZeroSizes[i];
        g_zero_cache[i].frame_len = compress_zero_frame(kZeroSizes[i], g_zero_cache[i].frame, sizeof(g_zero_cache[i].frame));
        sha256_zeros(kZeroSizes[i], g_zero_cache[i].sha256);
    }

    return true;
}

void vendor_nand_exit() {
    bis_cache_close();
    if (g_cctx) {
        ZSTD_freeCCtx(g_cctx);
        g_cctx = nullptr;
    }
    if (g_raw_buf) {
        std::free(g_raw_buf);
        g_raw_buf = nullptr;
    }
    if (g_zst_buf) {
        std::free(g_zst_buf);
        g_zst_buf = nullptr;
    }
}

bool vendor_nand_handle(haze::VendorCommandIo* io) {
    switch (io->code) {
        case 0x9901: return handle_list(io);
        case 0x9902: return handle_read_chunk(io);
        default:
            io->response_code = 0x2005; // OperationNotSupported
            return false;
    }
}

void vendor_nand_session_closed() {
    bis_cache_close();
    g_tel.session_open.store(false, std::memory_order_relaxed);
    g_tel.busy.store(false, std::memory_order_relaxed);
}
