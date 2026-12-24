/*
 * Copyright (c) Atmosphère-NX
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms and conditions of the GNU General Public License,
 * version 2, as published by the Free Software Foundation.
 *
 * This program is distributed in the hope it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */
#include <haze.hpp>
#include <cstdio>

namespace haze {

    ErrorLogHook GetErrorLogHook();

    namespace {

        constinit UsbSession g_usb_session;

        // Error-only logger (never called on normal chunk hot path).
        void LogUsbError(const char *dir, const char *stage, u32 size, u32 req, u32 xfer, ::Result rc, s32 waiter_idx) {
            UsbState st = UsbState_Detached;
            UsbDeviceSpeed sp = UsbDeviceSpeed_None;
            g_usb_session.TryGetLinkInfo(std::addressof(st), std::addressof(sp));

            const u64 sec = armTicksToNs(armGetSystemTick()) / 1000000000ULL;
            char line[256];
            std::snprintf(line, sizeof(line),
                "[%llus] dir=%s stage=%s size=%u req=%u xfer=%u rc=0x%08x idx=%d st=%u sp=%u\n",
                static_cast<unsigned long long>(sec),
                dir, stage, size, req, xfer, static_cast<unsigned>(rc), waiter_idx,
                static_cast<unsigned>(st), static_cast<unsigned>(sp));

            if (FILE *fp = std::fopen("sdmc:/switch/nand-mtp/error.log", "a")) {
                std::fputs(line, fp);
                std::fclose(fp);
            }
            if (auto hook = GetErrorLogHook()) {
                char ui_msg[128];
                std::snprintf(ui_msg, sizeof(ui_msg), "[USB] %s %s rc=0x%x sz=%u xfer=%u",
                    dir, stage, static_cast<unsigned>(rc), size, xfer);
                hook(ui_msg);
            }
        }

    }

    Result AsyncUsbServer::Initialize(const UsbCommsInterfaceInfo *interface_info, u16 id_vendor, u16 id_product, EventReactor *reactor) {
        m_reactor = reactor;
        m_interface_info = *interface_info;
        m_vid = id_vendor;
        m_pid = id_product;
        m_write_faulted.store(false, std::memory_order_relaxed);

        /* Set up a new USB session. */
        R_TRY(g_usb_session.Initialize(std::addressof(m_interface_info), m_vid, m_pid));

        R_SUCCEED();
    }

    void AsyncUsbServer::Finalize() {
        g_usb_session.Finalize();
    }

    Result AsyncUsbServer::Reconnect() {
        LogUsbError("SYS", "soft_reconnect_begin", 0, 0, 0, 0, -1);
        g_usb_session.Finalize();
        svcSleepThread(400000000ULL);
        const Result rc = g_usb_session.Initialize(std::addressof(m_interface_info), m_vid, m_pid);
        m_write_faulted.store(false, std::memory_order_relaxed);
        LogUsbError("SYS", R_SUCCEEDED(rc) ? "soft_reconnect_ok" : "soft_reconnect_fail", 0, 0, 0, rc.GetValue(), -1);
        R_RETURN(rc);
    }

    bool AsyncUsbServer::TryGetLinkInfo(u32 *out_state, u32 *out_speed) {
        UsbState st = UsbState_Detached;
        UsbDeviceSpeed sp = UsbDeviceSpeed_None;
        if (!g_usb_session.TryGetLinkInfo(std::addressof(st), std::addressof(sp))) {
            return false;
        }
        if (out_state) *out_state = static_cast<u32>(st);
        if (out_speed) *out_speed = static_cast<u32>(sp);
        return true;
    }

    Result AsyncUsbServer::TransferPacketImpl(bool read, void *page, u32 size, u32 *out_size_transferred) const {
        u32 urb_id;
        s32 waiter_idx;
        const char *dir = read ? "READ" : "WRITE";

        /* Clear any stale state-change event before checking configured state (race-free ordering). */
        if (g_usb_session.GetConfigured()) {
            eventClear(usbDsGetStateChangeEvent());
        }

        /* If we're not configured yet, wait to become configured first. */
        if (!g_usb_session.GetConfigured()) {
            log_write("Not configured, waiting for configuration...\n");
            R_TRY(m_reactor->WaitFor(std::addressof(waiter_idx), waiterForEvent(usbDsGetStateChangeEvent())));
            R_TRY(eventClear(usbDsGetStateChangeEvent()));
            log_write("Woke up from configuration wait\n");

            R_THROW(haze::ResultNotConfigured());
        }

        /* Select the appropriate endpoint and begin a transfer. */
        UsbSessionEndpoint ep = read ? UsbSessionEndpoint_Read : UsbSessionEndpoint_Write;
        log_write("%s %u bytes\n", read ? "Reading" : "Writing", size);
        const ::Result post_rc = g_usb_session.TransferAsync(ep, page, size, std::addressof(urb_id)).GetValue();
        if (R_FAILED(post_rc)) {
            if (!read) {
                m_write_faulted.store(true, std::memory_order_relaxed);
            }
            LogUsbError(dir, "post_failed", size, 0, 0, post_rc, -1);
            R_THROW(::ams::Result(post_rc));
        }

        /* Watch completion event alongside USB state changes; guard writes with a 6 s timeout so WPD cancellations never wedge us. */
        log_write("Waiting for transfer completion...\n");
        const u64 max_wait_ns = 6000000000ULL;
        const u64 start_ns = read ? 0 : armTicksToNs(armGetSystemTick());
        while (true) {
            u64 timeout_ns = svc::WaitInfinite;
            if (!read) {
                const u64 elapsed = armTicksToNs(armGetSystemTick()) - start_ns;
                if (elapsed >= max_wait_ns) {
                    g_usb_session.CancelTransfer(ep);
                    m_write_faulted.store(true, std::memory_order_relaxed);
                    LogUsbError(dir, "wait_timeout", size, 0, 0, 0xEA01, -1);
                    R_THROW(haze::ResultTransferFailed());
                }
                timeout_ns = max_wait_ns - elapsed;
            }

            const ::Result wait_rc = m_reactor->WaitForWithTimeout(
                std::addressof(waiter_idx),
                timeout_ns,
                waiterForEvent(g_usb_session.GetCompletionEvent(ep)),
                waiterForEvent(usbDsGetStateChangeEvent())).GetValue();
            if (R_FAILED(wait_rc)) {
                g_usb_session.CancelTransfer(ep);
                if (!read) {
                    m_write_faulted.store(true, std::memory_order_relaxed);
                }
                LogUsbError(dir, "wait_failed", size, 0, 0, wait_rc, -1);
                R_THROW(::ams::Result(wait_rc));
            }
            if (waiter_idx == 1) {
                eventClear(usbDsGetStateChangeEvent());
                if (g_usb_session.GetConfigured()) {
                    LogUsbError(dir, "state_evt_still_cfg", size, 0, 0, 0, waiter_idx);
                    continue;
                }
                g_usb_session.CancelTransfer(ep);
                if (!read) {
                    m_write_faulted.store(true, std::memory_order_relaxed);
                }
                LogUsbError(dir, "state_unconfigured", size, 0, 0, 0, waiter_idx);
                R_THROW(haze::ResultNotConfigured());
            }
            break;
        }
        log_write("Woke up from transfer wait\n");

        /* Return what we transferred. */
        u32 req_size = 0;
        u32 xfer_size = 0;
        const ::Result res_rc = g_usb_session.GetTransferResultDetailed(ep, urb_id, std::addressof(xfer_size), std::addressof(req_size)).GetValue();
        if (R_FAILED(res_rc)) {
            if (!read) {
                m_write_faulted.store(true, std::memory_order_relaxed);
            }
            LogUsbError(dir, "report_failed", size, req_size, xfer_size, res_rc, 0);
            R_THROW(::ams::Result(res_rc));
        }
        if (out_size_transferred) {
            *out_size_transferred = xfer_size;
        }
        R_SUCCEED();
    }

}
