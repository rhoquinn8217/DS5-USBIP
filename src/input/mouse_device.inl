// Synthetic mouse device: creation, export, attach, and the pump that turns
// mailbox deltas into HID mouse reports.
//
// LIFECYCLE DECISION (design doc §20). The mouse is created ONCE when the first
// DS5 session with a mouse gate becomes ready, and lives for the process. It is
// deliberately NOT created-per-session and NOT "appears on movement": config is
// read live, so a device that only existed when a gate was set at session start
// could never be turned on mid-session -- you cannot send movement to a device
// that does not exist. Always-present means the gate only decides whether the
// pump emits, never whether the device exists. Untidy (a mouse shows in Device
// Manager even with gyro off) but it is the only shape that preserves live
// tuning, which is the whole point.
//
// HOW IT SERVES REPORTS. CtmUsbipServer::handle_interrupt_in drains the
// device's own pendingInputReports_ queue and needs no backend -- so a device
// with nothing behind it works as-is. The pump thread below calls
// inject_synthetic_input() whenever the mailbox has movement, and the server's
// interrupt-IN worker delivers it to Windows. When idle it enqueues nothing, so
// the poll simply blocks -- correct for a mouse (no movement = no reports).

#pragma once

// ⓘ Outside the namespace: the per-pad store is its own, and the test binary
// includes it without any of this file's device machinery.
#include "mouse_held.inl"
#include "mouse_route.inl"

namespace ctm_mouse_device {

// Guards one-time creation and holds the long-lived objects.
inline std::mutex g_mutex;
inline std::shared_ptr<CtmUsbipDevice> g_device;   // the synthetic mouse
inline std::thread g_pump;
inline std::atomic_bool g_running{false};
inline std::atomic_bool g_started{false};
// ⛔ A FAILED START WAITS BEFORE THE NEXT TRY (code review, 2026-10-05).
// ensure_started() is called on every report that wants this device, and a
// failed one re-read its profile and map from disk 250 times a second. Two
// seconds is soon enough to catch the USB/IP server coming up.
inline std::atomic<unsigned long long> g_nextTryMs{0};
constexpr unsigned long long kRetryMs = 2000;

inline std::wstring mouse_profile_path()
{
    return find_relative_asset(L"profiles\\descriptors\\virtual_mouse.profile");
}

inline std::wstring mouse_map_path()
{
    return find_relative_asset(L"maps\\virtual_mouse.map");
}

// Drains the mailbox and pushes 4-byte boot-mouse reports. Runs until stop().
// ⭐ Buttons and wheel, set by the input hooks and read by the pump.
//
// ⓘ The device already declares all of this -- three buttons and a signed wheel
// byte -- so nothing about the profile changes. Only the pump was hardcoding
// zero for both.
//
// ⚠️ The wheel is a DELTA, not a state: it must be sent once and cleared, or the
// page would scroll forever after one press.
inline std::atomic<int> g_wheelPending{0};

inline void add_wheel(int clicks) { g_wheelPending.fetch_add(clicks, std::memory_order_relaxed); }

// ⭐ One pad's wheel: its TV's while that pad's mouse goes to the TV
// (mouse_route.inl), else this mouse's, as above.
inline void add_wheel_for(const void *deviceKey, int clicks)
{
    if (mouse_route::shared().wheel(deviceKey, clicks)) return;
    add_wheel(clicks);
}

// ⭐⭐ THE HELD BUTTONS, KEPT PER PAD (rhoquinn8217, 2026-09-15: a DS4 and an
// Xbox pad bridged together, and a drag with the Xbox pad's RT arrived as
// *"double or multi clicking"*).
//
// ⛔ These were three global atomics -- g_buttons, g_dragMask, g_triggerMask --
// and each hook writes its level WHOLE from whichever pad's relay thread runs.
// The DS4 had mouse bindings too, so its reports (trigger up, 250 a second)
// wrote 0 between the Xbox pad's and the host saw press, release, press. The
// keyboard's fault of 2026-09-01, on the mouse. mouse_held.inl keeps every
// pad's three levels apart, and the pump sends the union.
//
// ⛔ AND NO SETTER WITHOUT A PAD. The keyboard kept set_state for callers with no
// controller in hand; every mouse caller has one, and a setter that takes none
// is the fault itself, waiting for a caller.
inline mouse_held::Buttons g_held;

// The rebinder's level: every bound mouse button this pad has down right now,
// config mode included. Written whole on every report the pad has a mouse
// binding.
inline void set_buttons_for(const void *deviceKey, uint8_t mask)
{
    g_held.set(deviceKey, mouse_held::kRebind, mask);
}

// ⭐ A momentary click, for tap-to-click. The levels here are HELD, rewritten
// whole by their owners; a tap needs a press-then-release the pad itself never
// produces. The pump ORs a pending click over the held mask, holds it ~30ms
// (two host polls), then drops it -- so the two can never stomp each other.
// ⓘ And it needs no pad: it only ever ADDS bits, and only the pump takes them
// away, so one pad cannot erase another's tap.
inline std::atomic<uint8_t> g_clickPending{0};
inline void add_click(uint8_t mask) { g_clickPending.fetch_or(mask, std::memory_order_relaxed); }

// ⭐ One pad's tap: its TV holds the click while that pad's mouse goes to the
// TV (mouse_route.inl), else this mouse does, as above.
inline void add_click_for(const void *deviceKey, uint8_t mask)
{
    if (mouse_route::shared().click(deviceKey, mask)) return;
    add_click(mask);
}

// ⭐ A HELD button, for dragging. Distinct from both of the above: the rebinder
// owns a level it rewrites every report, and add_click is a momentary pulse.
// A drag is neither -- it is held across many reports by something that is not
// the rebinder, so it needs its own level to be OR'd in beside the others.
inline void set_drag_for(const void *deviceKey, uint8_t mask)
{
    g_held.set(deviceKey, mouse_held::kDrag, mask);
}

// ⭐ AND A LEVEL FOR THE TRIGGERS, held the same way a drag is but by a
// different owner. ⛔ It cannot share the drag's level: the trigger gesture
// writes its WHOLE mask every report, so it would erase a drag the same pad's
// touchpad holds, and the touchpad runs first on the input path. Its own level
// is the same answer the comment above gives for the rebinder.
inline void set_trigger_buttons_for(const void *deviceKey, uint8_t mask)
{
    g_held.set(deviceKey, mouse_held::kTrigger, mask);
}

// ⛔ A pad going away releases every button IT holds, on every level, and
// nobody else's. Called from the device's stop(): no report of its will ever
// carry the release, so without this a button held at unbridge stays held.
inline void forget_device(const void *deviceKey)
{
    g_held.forget(deviceKey);
    // ⓘ And where its mouse went. Its TV lets go of what the bridge held as
    // the bridge ends.
    mouse_route::shared().forget(deviceKey);
}

inline void pump_loop()
{
    // The mouse endpoint from the profile. Kept in one place so it matches the
    // profile's [usb.endpoints] hid_in.
    constexpr uint8_t kMouseInEndpoint = 0x81;

    // ⛔⛔ PER-RUN STATE, NOT STATICS (rhoquinn8217, 2026-09-11). These three
    // were function-local statics, which meant a pump that stopped and started
    // again -- an unbridge and re-bridge, which is exactly what someone does to
    // clear a stuck button -- began life believing it had already sent whatever
    // the last run had. A button held at stop time was then never released,
    // because the new pump compared against a stale value and saw no change.
    uint8_t clickDown = 0;
    long long clickDownAtMs = 0;
    // ⭐ What the HOST actually received, which is NOT the same as what we last
    // computed. See where it is committed, below.
    uint8_t lastSent = 0;
    // Windows clicks that waited for Windows' cursor, as last logged.
    unsigned long long waitsLogged = 0;

    while (g_running.load() && !g_stop.load()) {
        int8_t dx = 0, dy = 0;
        const bool moved = ctm_gyro_mouse::shared_mailbox().drain(&dx, &dy);
        const long long nowMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();

        // ⭐ A WINDOWS CLICK ON THE TV'S ROUTE WAITS FOR WINDOWS' CURSOR
        // (mouse_route.inl): Window Select's, which Windows' cursor reaches a
        // network trip after the TV's. Read here, where the clicks go out,
        // and only while one waits. Its clicks go as a tap's do.
        if (mouse_route::shared().waiting()) {
            long cx = 0;
            long cy = 0;
            const bool have = ctm_gyro_mouse::cursor_read(&cx, &cy);
            const uint8_t due = mouse_route::shared().settle(nowMs, have, cx, cy);
            if (due != 0) g_clickPending.fetch_or(due, std::memory_order_relaxed);
            const unsigned long long ended = mouse_route::shared().waits_ended();
            if (ended != waitsLogged) {
                waitsLogged = ended;
                device_log::input(device_log::msg()
                    << "mouse: a Windows click on the TV's route waited "
                    << mouse_route::shared().last_wait_ms() << " ms for Windows' cursor");
            }
        }

        // ⭐ A button or a wheel click is worth a report on its own -- waiting
        // for movement would mean a click did nothing while the pad was still.
        // ⓘ Every level of every pad, OR'd: a button is down while ANY pad holds
        // it, which is the only meaning one mouse shared by several pads can have.
        // ⭐ Less what is the TV's: a pad whose mouse goes to its TV presses
        // there (mouse_route.inl), and a press here as well would be two clicks.
        uint8_t buttons = g_held.combined([](const void *pad, uint8_t mask) {
            return mouse_route::shared().windows_bits(pad, mask);
        });
        int wheel = g_wheelPending.exchange(0, std::memory_order_relaxed);
        if (wheel > 127) wheel = 127;
        if (wheel < -127) wheel = -127;

        // Momentary clicks from tap-to-click: take one pending click when none
        // is in flight, hold it ~30ms, then release. Sequential taps become
        // sequential clicks, which is what makes a double-tap a double-click
        // with no special case.
        if (clickDown == 0) {
            clickDown = g_clickPending.exchange(0, std::memory_order_relaxed);
            if (clickDown != 0) clickDownAtMs = nowMs;
        } else if (nowMs - clickDownAtMs >= 30) {
            clickDown = 0;
        }
        buttons = static_cast<uint8_t>(buttons | clickDown);

        const bool buttonsChanged = buttons != lastSent;

        bool sent = false;
        if (moved || buttonsChanged || wheel != 0) {
            std::shared_ptr<CtmUsbipDevice> dev;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                dev = g_device;
            }
            if (dev) {
                CTM_INPUT_REPORT report = {};
                report.endpoint_address = kMouseInEndpoint;
                report.length = 4;
                report.data[0] = buttons;                    // left/right/middle
                report.data[1] = static_cast<uint8_t>(dx);   // relative X
                report.data[2] = static_cast<uint8_t>(dy);   // relative Y
                report.data[3] = static_cast<uint8_t>(wheel);
                dev->inject_synthetic_input(report);
                sent = true;
            }
        }

        // ⛔⛔ COMMIT ONLY WHAT WENT OUT. The old code recorded the new mask
        // before the report was built, so a transition that arrived while
        // g_device was momentarily null -- a re-attach, a session cycling --
        // was recorded as sent and never retried. The next pass compared equal,
        // found no change, and the button stayed down at the host until a real
        // mouse or a re-bridge moved it. rhoquinn8217, 2026-09-11: *"The left
        // click is getting stuck and won't release until I use a real mouse to
        // click with or I bridge cycle."*
        // ⭐ Leaving lastSent alone is the whole retry: the mask still differs
        // next pass, so the release goes out as soon as there is a device.
        if (sent) {
            lastSent = buttons;
        } else {
            // Nothing went out, either because nothing was pending or because
            // there was no device to send it to. Sleep a mouse poll interval
            // rather than spin. ~4ms keeps latency well under the 10ms endpoint
            // bInterval while costing almost nothing when idle.
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }
    }

    // ⛔ NOTHING LEAVES A BUTTON DOWN. The pump is stopped while a press is
    // held whenever a pad unbridges mid-click, and the host has no idea the
    // device that owed it a release has gone.
    if (lastSent != 0) {
        std::shared_ptr<CtmUsbipDevice> dev;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            dev = g_device;
        }
        if (dev) {
            CTM_INPUT_REPORT report = {};
            report.endpoint_address = kMouseInEndpoint;
            report.length = 4;
            dev->inject_synthetic_input(report);
        }
    }
}

// Create + export + attach the mouse, once. Safe to call on every DS5 session
// becoming ready; subsequent calls are no-ops. Returns true if the mouse is up
// (or already was).
inline bool ensure_started()
{
    if (g_started.load()) {
        return true;
    }
    const unsigned long long nowMs = GetTickCount64();
    if (nowMs < g_nextTryMs.load()) {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_started.load()) {
        return true;
    }
    if (nowMs < g_nextTryMs.load()) {
        return false;               // another thread just tried
    }
    // Set before trying, so every way this attempt can fail waits.
    g_nextTryMs.store(nowMs + kRetryMs);

    if (!g_agent_usbip_server) {
        return false;               // server not up yet; try again next session
    }

    auto device = std::make_shared<CtmUsbipDevice>();
    std::wstring error;
    if (!device->load(mouse_profile_path(), mouse_map_path(),
                      /*audioLatency*/ 0,
                      /*hasAudioBlockOverride*/ false,
                      /*audioBlockOverride*/ 0,
                      &error)) {
        std::wcerr << L"gyro mouse: profile/map load failed: " << error << L"\n";
        return false;
    }

    // A fixed busid distinct from any controller session. 31-char limit; this
    // is well under and cannot collide with the "1-<port>" controller busids.
    const std::string busId = "ctm-gyro-mouse";
    if (!g_agent_usbip_server->add_device(device, busId, &error)) {
        std::wcerr << L"gyro mouse: USB/IP export failed: " << error << L"\n";
        return false;
    }

    // Attach locally so Windows binds its HID mouse driver.
    if (!run_usbip_attach(widen_ascii(busId.c_str(), busId.size()), kDefaultUsbipPort)) {
        std::wcerr << L"gyro mouse: local attach failed\n";
        // Leave it exported; a manual attach can still pick it up. Not fatal.
    }

    g_device = device;
    g_running.store(true);
    g_pump = std::thread(pump_loop);
    g_started.store(true);
    device_log::input_w() << L"gyro mouse: synthetic mouse up (busid=" << widen_ascii(busId.c_str(), busId.size()) << L")";
    return true;
}

inline void stop()
{
    g_running.store(false);
    if (g_pump.joinable()) {
        g_pump.join();
    }
    std::lock_guard<std::mutex> lock(g_mutex);
    g_device.reset();
    g_started.store(false);
}

} // namespace ctm_mouse_device

// Free-function hook matching the forward declaration in main.cpp. agent.inl
// calls this (it is compiled before this file, so it cannot name the namespace
// function directly); the definition lives here where the server and asset
// helpers are in scope.
void ctm_gyro_mouse_ensure_mouse_started()
{
    ctm_mouse_device::ensure_started();
}

// ⓘ The same shape for device.inl's stop(), which is included long before this
// file: it releases only THIS controller's held mouse buttons. No ctm_ prefix:
// new, and ours.
void mouse_forget_device(const void *deviceKey)
{
    ctm_mouse_device::forget_device(deviceKey);
}

// ⓘ The same shape for device.inl's end of a report: every mouse button this
// controller holds, on every level, for mouse_route.inl.
uint8_t mouse_held_for(const void *deviceKey)
{
    return ctm_mouse_device::g_held.pad_mask(deviceKey);
}
