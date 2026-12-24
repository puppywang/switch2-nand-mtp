#include <switch.h>
#include <haze.h>

#include <cstdio>
#include <cstring>
#include <memory>

#include "bis_engine.h"
#include "nand_mtp_fs.h"
#include "telemetry.h"
#include "ui_ft.h"
#include "vendor_nand.h"

Telemetry g_tel;

namespace {

// Switch 2 safe CPU boost (same restore workaround as SeedSwap / sphaira).
bool g_boost_active = false;
bool g_boost_broken = false;
u32 g_boost_from = 0;
AppletOperationMode g_boost_op = AppletOperationMode_Handheld;

u32 cur_perf_cfg() {
    u32 cfg = 0;
    appletGetCurrentPerformanceConfiguration(&cfg);
    return cfg;
}

bool boost_restored() {
    for (int i = 0; i < 20; i++) {
        if (appletGetOperationMode() != g_boost_op || cur_perf_cfg() == g_boost_from) return true;
        svcSleepThread(5000000ULL);
    }
    return false;
}

void cpu_boost_begin() {
    if (g_boost_active || g_boost_broken) return;
    g_boost_from = cur_perf_cfg();
    g_boost_op = appletGetOperationMode();
    if (R_SUCCEEDED(appletSetCpuBoostMode(ApmCpuBoostMode_FastLoad))) {
        g_boost_active = true;
        g_tel.boost_active.store(true, std::memory_order_relaxed);
    }
}

void cpu_boost_end() {
    if (!g_boost_active) return;
    g_boost_active = false;
    g_tel.boost_active.store(false, std::memory_order_relaxed);
    Result rc = appletSetCpuBoostMode(ApmCpuBoostMode_Normal);
    if (R_SUCCEEDED(rc) && boost_restored()) return;
    Result crc = appletCancelCpuBoostMode();
    if (R_SUCCEEDED(crc) && boost_restored()) return;
    g_boost_broken = true;
}

// Color palette
constexpr uint32_t C_BG       = UI_RGBA(0x0D, 0x11, 0x17, 0xFF);
constexpr uint32_t C_PANEL    = UI_RGBA(0x16, 0x1B, 0x22, 0xFF);
constexpr uint32_t C_BORDER   = UI_RGBA(0x30, 0x36, 0x3D, 0xFF);
constexpr uint32_t C_ACCENT   = UI_RGBA(0x3B, 0x82, 0xF6, 0xFF);
constexpr uint32_t C_TEXT     = UI_RGBA(0xE6, 0xED, 0xF3, 0xFF);
constexpr uint32_t C_DIM      = UI_RGBA(0x8B, 0x94, 0x9E, 0xFF);
constexpr uint32_t C_GREEN    = UI_RGBA(0x3F, 0xB9, 0x50, 0xFF);
constexpr uint32_t C_YELLOW   = UI_RGBA(0xD2, 0x99, 0x22, 0xFF);
constexpr uint32_t C_RED      = UI_RGBA(0xF8, 0x51, 0x49, 0xFF);
constexpr uint32_t C_BAR_BG   = UI_RGBA(0x21, 0x26, 0x2D, 0xFF);

const char* usb_state_str(u32 st) {
    switch (st) {
        case UsbState_Configured: return "已连接";
        case UsbState_Default:
        case UsbState_Address:    return "枚举中";
        case UsbState_Suspended:  return "挂起";
        default:                  return "等待 USB 线";
    }
}

const char* usb_speed_str(u32 sp) {
    switch (sp) {
        case UsbDeviceSpeed_Super: return "USB 3.0 SuperSpeed";
        case UsbDeviceSpeed_High:  return "USB 2.0 HighSpeed";
        case UsbDeviceSpeed_Full:  return "USB 1.1 FullSpeed";
        default:                   return "未协商";
    }
}

void draw_ui(const BisTable& table, bool mtp_ok) {
    ui_ft_begin();
    ui_ft_clear(C_BG);

    // Header bar
    ui_ft_rect(0, 0, UI_W, 64, C_PANEL);
    ui_ft_rect(0, 64, UI_W, 2, C_ACCENT);
    ui_ft_text(28, 16, 26, C_TEXT, "Switch 2 NAND MTP 只读备份");

    u32 ust = g_tel.usb_state.load(std::memory_order_relaxed);
    u32 usp = g_tel.usb_speed.load(std::memory_order_relaxed);
    bool boost = g_tel.boost_active.load(std::memory_order_relaxed);
    char badge[128];
    std::snprintf(badge, sizeof(badge), "USB: %s · %s · 加速:%s",
        usb_state_str(ust), usb_speed_str(usp), boost ? "开" : "关");
    uint32_t bcol = (ust == UsbState_Configured) ? C_GREEN : C_YELLOW;
    int bw = ui_ft_text_width(17, badge);
    ui_ft_text(UI_W - 28 - bw, 22, 17, bcol, badge);

    // Left panel: BIS partition list
    const int lx = 24, ly = 84, lw = 576, lh = 576;
    ui_ft_rect(lx, ly, lw, lh, C_PANEL);
    ui_ft_border(lx, ly, lw, lh, 1, C_BORDER);
    char ltitle[128];
    std::snprintf(ltitle, sizeof(ltitle), "BIS 分区扫描 (只读) · 序列号 %s", table.serial);
    ui_ft_text(lx + 18, ly + 14, 18, C_TEXT, ltitle);
    ui_ft_rect(lx + 16, ly + 46, lw - 32, 1, C_BORDER);

    int ry = ly + 56;
    int max_rows = 17;
    for (size_t i = 0; i < table.count && i < static_cast<size_t>(max_rows); i++) {
        const auto& p = table.parts[i];
        char row[160];
        char sz[32];
        uint32_t col = C_TEXT;
        if (p.kind == BisKind_Fs) {
            if (p.fs_mounted) {
                bis_fmt_size(sz, sizeof(sz), static_cast<u64>(p.fs_bytes));
                std::snprintf(row, sizeof(row), "%2u  %-24s  FS  %d 文件 (%s)",
                    p.id, p.alias ? p.alias : p.name, p.fs_files, sz);
                col = C_GREEN;
            } else {
                std::snprintf(row, sizeof(row), "%2u  %-24s  拒绝 0x%x",
                    p.id, p.alias ? p.alias : p.name, static_cast<unsigned>(p.fs_rc));
                col = C_RED;
            }
        } else if (p.openable) {
            bis_fmt_size(sz, sizeof(sz), static_cast<u64>(p.size));
            std::snprintf(row, sizeof(row), "%2u  %-24s  %10s",
                p.id, p.alias ? p.alias : p.name, sz);
            col = (p.id == 0 || p.id == 10 || p.id == 20 || p.id == 27) ? C_GREEN : C_TEXT;
        } else {
            std::snprintf(row, sizeof(row), "%2u  %-24s  锁定 0x%x",
                p.id, p.alias ? p.alias : p.name, static_cast<unsigned>(p.open_rc));
            col = C_DIM;
        }
        ui_ft_text(lx + 18, ry, 16, col, row);
        ry += 29;
    }

    // Summary line at bottom of left panel
    char sum[128];
    char totalsz[32];
    bis_fmt_size(totalsz, sizeof(totalsz), static_cast<u64>(table.openable_raw_total));
    std::snprintf(sum, sizeof(sum), "可读 Raw: %zu 个 / %s · PRODINFOF(28): %s",
        table.openable_raw_count, totalsz, table.prodinfof_ok ? "已挂载只读" : "未挂载");
    ui_ft_rect(lx + 16, ly + lh - 46, lw - 32, 1, C_BORDER);
    ui_ft_text(lx + 18, ly + lh - 34, 15, C_DIM, sum);

    // Right panel: Live telemetry
    const int rx = 620, rw = 636;
    ui_ft_rect(rx, ly, rw, 316, C_PANEL);
    ui_ft_border(rx, ly, rw, 316, 1, C_BORDER);
    ui_ft_text(rx + 18, ly + 14, 18, C_TEXT, mtp_ok ? "实时传输状态" : "MTP 初始化失败!");
    ui_ft_rect(rx + 16, ly + 46, rw - 32, 1, C_BORDER);

    char label[128];
    g_tel.get_label(label, sizeof(label));
    ui_ft_text(rx + 18, ly + 58, 19, C_ACCENT, label);

    u64 part_off = g_tel.active_part_offset.load(std::memory_order_relaxed);
    u64 part_sz  = g_tel.active_part_size.load(std::memory_order_relaxed);
    u64 raw_rd   = g_tel.raw_bytes_read.load(std::memory_order_relaxed);
    u64 wire_tx  = g_tel.wire_bytes_sent.load(std::memory_order_relaxed);
    u64 zero_sk  = g_tel.zero_bytes_skipped.load(std::memory_order_relaxed);
    u64 raw_bps  = g_tel.speed_raw_bps.load(std::memory_order_relaxed);
    u64 wire_bps = g_tel.speed_wire_bps.load(std::memory_order_relaxed);

    // Progress bar
    const int bx = rx + 18, by = ly + 96, bw2 = rw - 36, bh = 22;
    ui_ft_rect(bx, by, bw2, bh, C_BAR_BG);
    double frac = (part_sz > 0) ? static_cast<double>(part_off) / static_cast<double>(part_sz) : 0.0;
    if (frac > 1.0) frac = 1.0;
    if (frac > 0.0) ui_ft_rect(bx, by, static_cast<int>(bw2 * frac), bh, C_ACCENT);
    ui_ft_border(bx, by, bw2, bh, 1, C_BORDER);

    char s1[128], s2[128], s3[128], s4[128];
    char b_off[32], b_sz[32], b_raw[32], b_wire[32], b_zero[32];
    bis_fmt_size(b_off, sizeof(b_off), part_off);
    bis_fmt_size(b_sz, sizeof(b_sz), part_sz);
    bis_fmt_size(b_raw, sizeof(b_raw), raw_rd);
    bis_fmt_size(b_wire, sizeof(b_wire), wire_tx);
    bis_fmt_size(b_zero, sizeof(b_zero), zero_sk);
    double zpct = (raw_rd > 0) ? (100.0 * static_cast<double>(zero_sk) / static_cast<double>(raw_rd)) : 0.0;
    double ratio = (raw_rd > 0) ? (100.0 * static_cast<double>(wire_tx) / static_cast<double>(raw_rd)) : 0.0;

    std::snprintf(s1, sizeof(s1), "分区进度: %s / %s  (%.1f%%)", b_off, b_sz, frac * 100.0);
    std::snprintf(s2, sizeof(s2), "原始读取: %s   |   USB 发送: %s (%.1f%%)", b_raw, b_wire, ratio);
    std::snprintf(s3, sizeof(s3), "全零跳过: %s (%.1f%%)   |   块数: %llu (零:%llu 原始:%llu)",
        b_zero, zpct,
        static_cast<unsigned long long>(g_tel.chunks_sent.load(std::memory_order_relaxed)),
        static_cast<unsigned long long>(g_tel.zero_chunks.load(std::memory_order_relaxed)),
        static_cast<unsigned long long>(g_tel.raw_fallback_chunks.load(std::memory_order_relaxed)));
    std::snprintf(s4, sizeof(s4), "实时速度: 原始 %.1f MB/s   |   USB 线速 %.1f MB/s",
        static_cast<double>(raw_bps) / (1024.0 * 1024.0),
        static_cast<double>(wire_bps) / (1024.0 * 1024.0));

    ui_ft_text(rx + 18, ly + 134, 17, C_TEXT, s1);
    ui_ft_text(rx + 18, ly + 168, 17, C_TEXT, s2);
    ui_ft_text(rx + 18, ly + 202, 16, C_GREEN, s3);
    ui_ft_text(rx + 18, ly + 236, 17, C_YELLOW, s4);

    if (g_tel.last_error_rc.load(std::memory_order_relaxed) != 0) {
        char ebuf[96];
        std::snprintf(ebuf, sizeof(ebuf), "最近错误: 0x%08x",
            static_cast<unsigned>(g_tel.last_error_rc.load(std::memory_order_relaxed)));
        ui_ft_text(rx + 18, ly + 272, 16, C_RED, ebuf);
    } else {
        ui_ft_text(rx + 18, ly + 272, 15, C_DIM, "PC 端运行: NandMtpPull.exe backup --out E:\\Switch2-NAND-Backup");
    }

    // Log panel (right bottom)
    const int logy = ly + 332, logh = 244;
    ui_ft_rect(rx, logy, rw, logh, C_PANEL);
    ui_ft_border(rx, logy, rw, logh, 1, C_BORDER);
    ui_ft_text(rx + 18, logy + 12, 17, C_TEXT, "运行日志");
    ui_ft_rect(rx + 16, logy + 42, rw - 32, 1, C_BORDER);

    mutexLock(&g_tel.text_mutex);
    int cy = logy + 52;
    for (int i = 0; i < g_tel.log_count; i++) {
        ui_ft_text(rx + 18, cy, 15, C_DIM, g_tel.logs[i]);
        cy += 22;
    }
    mutexUnlock(&g_tel.text_mutex);

    // Footer
    ui_ft_rect(0, UI_H - 44, UI_W, 44, C_PANEL);
    ui_ft_rect(0, UI_H - 44, UI_W, 1, C_BORDER);
    ui_ft_text(28, UI_H - 32, 16, C_DIM,
        "+ 键安全退出  |  严格只读模式（零 NAND 写入）  |  零 SD 卡占用  |  已阻止自动休眠");

    ui_ft_end();
}

void haze_err_log(const char* msg) {
    if (!msg) return;
    g_tel.push_log(msg);
}

void haze_cb(const haze::CallbackData* data) {
    if (!data) return;
    switch (data->type) {
        case haze::CallbackType_OpenSession:
            g_tel.session_open.store(true, std::memory_order_relaxed);
            g_tel.push_log("[MTP] 主机已打开会话");
            break;
        case haze::CallbackType_CloseSession:
            g_tel.session_open.store(false, std::memory_order_relaxed);
            g_tel.push_log("[MTP] 主机已关闭会话");
            break;
        default:
            break;
    }
}

} // namespace

int main(int, char**) {
    g_tel.init();
    bis_cache_init();

    padConfigureInput(8, HidNpadStyleSet_NpadStandard | HidNpadStyleTag_NpadSystemExt);
    PadState pad;
    padInitializeDefault(&pad);

    appletSetAutoSleepDisabled(true);
    appletSetMediaPlaybackState(true);

    bool ui_ok = ui_ft_init();
    if (ui_ok) {
        ui_ft_begin();
        ui_ft_clear(C_BG);
        ui_ft_text(440, 340, 26, C_TEXT, "正在只读扫描 NAND 分区...");
        ui_ft_end();
    }

    static BisTable table;
    bis_scan(&table);

    char msg[128];
    std::snprintf(msg, sizeof(msg), "扫描完成: Raw %zu 个, PRODINFOF %s (%d 文件)",
        table.openable_raw_count,
        table.prodinfof_ok ? "OK" : "失败",
        table.prodinfof_files);
    g_tel.push_log(msg);

    if (!vendor_nand_init(&table)) {
        g_tel.push_log("[警告] 8 MiB 压缩缓冲分配失败，仅启用标准 MTP 模式");
    } else {
        g_tel.push_log("已就绪: Zstd 边读边压 + 全零跳过 + 硬件 SHA-256");
    }

    haze::FsEntries entries;
    entries.push_back(make_nand_raw_fs(&table));
    auto prodinfof = make_prodinfof_fs(&table);
    if (prodinfof) {
        entries.push_back(prodinfof);
    }

    haze::SetVendorHandlers(vendor_nand_handle, vendor_nand_session_closed);
    haze::SetErrorLogHook(haze_err_log);
    bool mtp_ok = haze::Initialize(haze_cb, entries, 0x057e, 0x201d, "Switch2 NAND MTP", false);
    if (mtp_ok) {
        g_tel.push_log("MTP 服务已启动，请插上 USB 线连接 PC");
    } else {
        g_tel.push_log("MTP 服务启动失败!");
    }

    // Initial USB state snapshot before entering main loop.
    {
        u32 st = UsbState_Detached;
        u32 sp = UsbDeviceSpeed_None;
        if (haze::GetUsbLinkInfo(&st, &sp)) {
            g_tel.usb_state.store(st, std::memory_order_relaxed);
            g_tel.usb_speed.store(sp, std::memory_order_relaxed);
        }
    }

    u64 last_draw = 0;
    u64 last_usb_poll = monotonic_ns();
    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 kDown = padGetButtonsDown(&pad);
        if (kDown & HidNpadButton_Plus) {
            break;
        }

        u64 now = monotonic_ns();
        bool busy = g_tel.busy.load(std::memory_order_relaxed);
        // Poll usb:ds at most 1 Hz and only when not actively transferring (matches sphaira).
        if (!busy && (now - last_usb_poll >= 1000000000ULL)) {
            u32 st = UsbState_Detached;
            u32 sp = UsbDeviceSpeed_None;
            if (haze::GetUsbLinkInfo(&st, &sp)) {
                g_tel.usb_state.store(st, std::memory_order_relaxed);
                g_tel.usb_speed.store(sp, std::memory_order_relaxed);
            }
            last_usb_poll = now;
        }

        u64 last_tx = g_tel.last_transfer_ns.load(std::memory_order_relaxed);
        bool recently_active = busy ||
                               (last_tx > 0 && now > last_tx && (now - last_tx) < 5000000000ULL);
        if (recently_active) {
            cpu_boost_begin();
        } else {
            cpu_boost_end();
        }

        if (ui_ok && (now - last_draw >= 120000000ULL)) {
            draw_ui(table, mtp_ok);
            last_draw = now;
        }
        svcSleepThread(20000000ULL);
    }

    cpu_boost_end();
    if (mtp_ok) {
        haze::Exit();
    }
    vendor_nand_exit();
    bis_cache_close();

    appletSetMediaPlaybackState(false);
    appletSetAutoSleepDisabled(false);

    if (ui_ok) {
        ui_ft_exit();
    }
    return 0;
}
