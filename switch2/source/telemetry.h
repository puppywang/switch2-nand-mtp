#pragma once

#include <switch.h>
#include <atomic>
#include <cstdio>
#include <cstring>

struct Telemetry {
    std::atomic<bool> session_open{false};
    std::atomic<bool> busy{false};
    std::atomic<bool> last_mode_vendor{false};
    std::atomic<int> active_part_id{-1};
    std::atomic<u64> raw_bytes_read{0};
    std::atomic<u64> wire_bytes_sent{0};
    std::atomic<u64> zero_bytes_skipped{0};
    std::atomic<u64> active_part_offset{0};
    std::atomic<u64> active_part_size{0};
    std::atomic<u64> speed_raw_bps{0};
    std::atomic<u64> speed_wire_bps{0};
    std::atomic<u64> chunks_sent{0};
    std::atomic<u64> zero_chunks{0};
    std::atomic<u64> raw_fallback_chunks{0};
    std::atomic<u64> last_transfer_ns{0};
    std::atomic<u64> session_start_ns{0};
    std::atomic<u64> total_raw_since_start{0};
    std::atomic<u64> total_wire_since_start{0};
    std::atomic<u64> win_start_ns{0};
    std::atomic<u64> win_raw_bytes{0};
    std::atomic<u64> win_wire_bytes{0};
    std::atomic<bool> boost_active{false};
    std::atomic<u32> usb_state{0};
    std::atomic<u32> usb_speed{0};
    std::atomic<u32> last_error_rc{0};

    Mutex text_mutex;
    char active_label[128]{};
    char last_sha_text[512]{};
    char logs[8][128]{};
    int log_count = 0;

    void init() {
        mutexInit(&text_mutex);
        std::snprintf(active_label, sizeof(active_label), "等待主机读取...");
        std::snprintf(last_sha_text, sizeof(last_sha_text), "尚未完成完整分区读取");
    }

    void set_label(const char* s) {
        mutexLock(&text_mutex);
        std::snprintf(active_label, sizeof(active_label), "%s", s ? s : "");
        mutexUnlock(&text_mutex);
    }

    void get_label(char* out, size_t cap) {
        mutexLock(&text_mutex);
        std::snprintf(out, cap, "%s", active_label);
        mutexUnlock(&text_mutex);
    }

    void set_last_sha(const char* s) {
        mutexLock(&text_mutex);
        std::snprintf(last_sha_text, sizeof(last_sha_text), "%s", s ? s : "");
        mutexUnlock(&text_mutex);
    }

    void get_last_sha(char* out, size_t cap) {
        mutexLock(&text_mutex);
        std::snprintf(out, cap, "%s", last_sha_text);
        mutexUnlock(&text_mutex);
    }

    void push_log(const char* line) {
        mutexLock(&text_mutex);
        if (log_count >= 8) {
            for (int i = 0; i < 7; i++) {
                std::memcpy(logs[i], logs[i + 1], sizeof(logs[0]));
            }
            log_count = 7;
        }
        std::snprintf(logs[log_count++], sizeof(logs[0]), "%s", line ? line : "");
        mutexUnlock(&text_mutex);
    }

    void add_progress(u64 raw_delta, u64 wire_delta, u64 zero_delta, u64 now_ns) {
        raw_bytes_read.fetch_add(raw_delta, std::memory_order_relaxed);
        wire_bytes_sent.fetch_add(wire_delta, std::memory_order_relaxed);
        if (zero_delta) {
            zero_bytes_skipped.fetch_add(zero_delta, std::memory_order_relaxed);
        }
        total_raw_since_start.fetch_add(raw_delta, std::memory_order_relaxed);
        total_wire_since_start.fetch_add(wire_delta, std::memory_order_relaxed);

        u64 ws = win_start_ns.load(std::memory_order_relaxed);
        if (ws == 0) {
            win_start_ns.store(now_ns, std::memory_order_relaxed);
            win_raw_bytes.store(raw_delta, std::memory_order_relaxed);
            win_wire_bytes.store(wire_delta, std::memory_order_relaxed);
            return;
        }
        u64 wr = win_raw_bytes.fetch_add(raw_delta, std::memory_order_relaxed) + raw_delta;
        u64 ww = win_wire_bytes.fetch_add(wire_delta, std::memory_order_relaxed) + wire_delta;
        u64 elapsed = now_ns > ws ? (now_ns - ws) : 0;
        if (elapsed >= 500000000ULL) {
            u64 raw_bps = (u64)(((unsigned __int128)wr * 1000000000ULL) / elapsed);
            u64 wire_bps = (u64)(((unsigned __int128)ww * 1000000000ULL) / elapsed);
            speed_raw_bps.store(raw_bps, std::memory_order_relaxed);
            speed_wire_bps.store(wire_bps, std::memory_order_relaxed);
            win_start_ns.store(now_ns, std::memory_order_relaxed);
            win_raw_bytes.store(0, std::memory_order_relaxed);
            win_wire_bytes.store(0, std::memory_order_relaxed);
        }
    }
};

extern Telemetry g_tel;

inline u64 monotonic_ns() {
    return armTicksToNs(armGetSystemTick());
}
