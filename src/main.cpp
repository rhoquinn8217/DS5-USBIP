#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#include <winsvc.h>
// ⓘ Named outright: WIN32_LEAN_AND_MEAN leaves the certificate API out, and
// app/paired_tv.inl checks a TV's pairing proof with it and with CNG.
#include <wincrypt.h>
#include <bcrypt.h>
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")

#include "ctm/hid.h"
#include "ctm/map/runtime.h"
#include "ctm/profile.h"
#include "ctm/version.h"
#include "ctm/product.h"
#include "ctm/audio_volume.h"

#include <hidsdi.h>
// ⓘ Named outright: WIN32_LEAN_AND_MEAN leaves it out, and usbip/fine_timer.inl
// asks for a 1 ms timer while a controller has a rate limit.
#include <timeapi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
// ⛔ A standard header must be named up here, never first inside the
// namespace below: there it makes a std of its own, and std::wstring stops
// being found (old_devices_rule.inl's <cwctype>, 2026-10-13).
#include <cwchar>
#include <cwctype>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <set>         // usbip/server.inl lists its connections' sockets
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <random>      // nickname.inl picks one from a pool
#include <vector>

// ⛔ Named out here, before the namespace below: pc_sound_capture.cpp is a
// unit of its own, and a declaration first seen inside that namespace
// would name a different function, which nothing defines.
#include "audio/pc_sound_capture.h"
#include "audio/default_speaker.h"   // a unit of its own as well, for the same reason

#pragma comment(lib, "hid.lib")
#pragma comment(lib, "ws2_32.lib")

namespace {

#include "app/stop_wait.inl"        // a closing console waits here for the stop to finish; pure
#include "usbip/wire.inl"           // the USB/IP protocol's numbers and byte helpers; pure
#include "app/common.inl"
#include "app/console_attach.inl"   // the parent's console, when the exe was typed into one
#include "app/start_report.inl"     // how a listener that could not start says so
#include "app/home_folder.inl"      // which folder the config, the log and the page live in
#include "usb/descriptors.inl"
#include "audio/reservoir.inl"
#include "map/diagnostics.inl"
#include "log/device_log.inl"
#include "config/device_config.inl"
#include "audio/rumble_floor.inl"        // the weakest motor value a game can feel
#include "audio/ds5_output_overrides.inl"
#include "audio/ds4_rumble.inl"            // a DS4's motors: the rumble dials' bytes
#include "audio/ds4_output_overrides.inl"  // needs device_section_for, from the line above it
#include "audio/ds4_speaker.inl"           // a DS4's one speaker hears both channels; pure
#include "input/gyro_calibration.inl"   // read before gyro_mouse.inl uses it
// ⓘ gyro_mouse.inl gates on this, and it is defined in rebind.inl which comes
// later -- so it is declared here, above its user.
bool ctm_rebind_config_mode_effective();

#include "input/gyro_mouse.inl"          // needs device_config_* and device_section_for
#include "backend/backend.inl"
#include "backend/bt.inl"
/* Defined in audio/mic_ring.inl, which must come AFTER bridge.inl because it
 * needs monotonic_us from it. Declared here so bridge.inl can call it. */
static void mic_ring_push(const CtmBackend *owner, const uint8_t *data, size_t len);
static void mic_ring_reset(const CtmBackend *owner);
#include "backend/bridge.inl"
#include "audio/ds4_dongle.inl"          // a DS4Dongle's settings reports; pure
#include "app/ds4_dongle_keep.inl"       // keeps a DS4Dongle as its config says; needs CtmBackend
#include "audio/mic_ring.inl"
#include "audio/audio_gain.inl"
#include "audio/audio_haptics.inl"     // PC sound as haptics: which pads, and when; before usbip/device.inl
#include "audio/pcm_amplitude_log.inl"  // needs monotonic_us from backend/bridge.inl; must precede its caller
#include "audio/iso_in_test_tone.inl"
// ⓘ And the same for the rebind hook itself: device.inl calls it on the input
// path but is included long before rebind.inl, which needs the keyboard device
// and the config helpers.
// ⓘ rest_config.inl is included before rebind.inl and needs to flip the gate
// from its endpoints, so the setter is forward declared here too.
void ctm_rebind_set_config_mode(bool on);
bool ctm_rebind_config_mode();
void ctm_rebind_set_editing_field(bool on);   // T-141: the page's cursor is in a text field
bool ctm_rebind_editing_field();
void ctm_ui_notify(const std::string &message);   // T-141: one pending bubble for the page
std::string ctm_ui_take_notice();
// ⓘ T-141. Defined in osk.inl, beside ctm_overlay_open_steam and for the same
// reason: rest_config.inl is included before the overlay exists.
void ctm_overlay_hide();
// ⓘ Whether the open keyboard was opened FOR the config window -- naming a
// config there -- the only keyboard that window may close.
bool ctm_overlay_opened_for_page();
bool ctm_rebind_gate_hold();
void ctm_rebind_clear_provisional();
// ⓘ rebind.inl runs on the input path and needs the window check from open_ui.
bool ctm_ui_has_foreground();
/* The page says which layout it is in -- Advanced, Simple or Quick -- so R3
 * sizes the window from that layout's table; `restore` says the window has
 * come back rather than switched, and keeps the size it was left at. Defined
 * below, after config_move.inl. */
void ui_view_set(bool compact, bool quick, bool restore);
/* The controller the compact layouts were showing, and everything the page
 * asks for when it comes back. */
void ui_view_note_ordinal(const std::string &ordinal);
bool ui_view_get(bool *compact, bool *quick, std::string *ordinal);
/* Where the window will go and how big it will be, in physical pixels, for
 * the layout it will show, so the browser can be started there (open_ui.inl).
 * False while no layout is known. */
bool ui_opening_rect(int *x, int *y, int *w, int *h);
/* The "Open on bridge" switch (open_on_bridge.inl), kept in window-state.txt.
 * Defined below, after config_move.inl. */
bool ui_open_on_bridge();
void ui_set_open_on_bridge(bool on);
/* The quick config switch (quick_switch.inl), kept beside it. Defined below,
 * after config_move.inl. */
bool ui_quick_switch();
void ui_set_quick_switch(bool on);
/* The d-pad's app switcher beside it (quick_switch.inl): its own tick, kept
 * while the switch is off, and set by the settings page. */
bool ui_app_switcher();
void ui_set_app_switcher(bool on);
/* ...and at work (quick_switch_session.inl, after rebind.inl, which feeds it
 * every report of a pad with a touchpad and sends its keys): whether two
 * fingers up and down are the switch's right now, so the config's own swipes
 * and two-finger scroll stand aside (touch_mouse.inl), and a page asking which
 * layout to show as it opens (rest_config.inl). */
void quick_switch_report(const void *deviceKey, bool pressed,
                         bool down0, int id0, float x0, float y0,
                         bool down1, int id1, float x1, float y1,
                         bool haveStick, float rx, float ry, bool r3);
bool quick_switch_holds_touchpad(const void *deviceKey, int fingers, bool pressed);
/* ...and whether its right stick is stepping the wheel, so the stick mouse
 * stands aside (stick_mouse.inl). */
bool quick_switch_holds_stick(const void *deviceKey);
const char *quick_switch_key(const void *deviceKey);
/* ...and the d-pad's app switcher: the buttons it takes from a report, to be
 * blanked before the gate and the bindings read them, and the Alt and Tab it
 * holds on the pad's keys, asked once a report. */
uint32_t quick_switch_app_buttons(const void *deviceKey, bool left, bool right, bool cross,
                                  bool haveStick, float rx, float ry);
/* ...and what it keeps of a pad, let go as the pad goes (rebind_forget_pad). */
void quick_switch_forget_pad(const void *deviceKey);
void quick_switch_app_keys(const void *deviceKey, bool *alt, int *tab);
bool quick_switch_has_vertical_swipes();
void quick_switch_page_asked_view();
/* ...and whether the window up now is the switch's own (config_move.inl):
 * the page asks as it opens, and starts no tutorial by itself in it. */
bool ui_quick_view_on();
/* The tutorials (tutorial_state.inl): whether Simple's, Quick's and Advanced's
 * have been seen, kept in window-state.txt, and the tray's request for one, by its
 * tutorial_state::Kind, with the part of it asked for (-1 the whole tour); and the
 * parts done, a bit each by their place in tutorial_state::kParts. Defined below,
 * after config_move.inl. */
bool ui_tutorial_seen(int kind);
void ui_set_tutorial_seen(int kind, bool seen);
void ui_tutorial_ask(int kind, int part);
int ui_tutorial_asked();
int ui_tutorial_asked_part();
void ui_tutorial_take();
uint32_t ui_tutorial_parts_done();
void ui_set_tutorial_part_done(int part);
/* The tutorial's words, drawn beside the configs window rather than in it
 * (tutorial_bubble.inl): shown with what a step says and the buttons under
 * it, hidden, a click on one of those buttons handed over once, and the side
 * of what is lit they stand on. Defined below, after tutorial_bubble.inl. */
void ui_tutorial_words_show(const std::string &title, const std::string &count, const std::string &words,
                            const std::string &buttons, const std::string &focus, bool arrow,
                            int ax, int ay, const std::string &side, const std::string &anchors,
                            const std::string &target, const std::string &obstacles, int clear, int big);
void ui_tutorial_words_hide();
std::string ui_tutorial_words_take_press();
// ⓘ The tour's stand-in for the two finger switch: on while a step asks, and
// its words for the page (quick_switch_session.inl). Defined below.
void ui_tour_pad(bool on);
std::string ui_tour_pad_take();
// ⓘ And whether its step lets the d-pad's window switcher open, for the tour
// to try window select (quick_switch_session.inl). Defined below.
void ui_tour_switcher(bool on);
// ⓘ The tour's words back on top after a pick (tutorial_bubble.inl), and which legend buttons its step lets
// work, a bit each: 1 Options (position), 2 Create (size) (config_move.inl). Defined below.
void ui_tutorial_words_raise();
void ui_tour_legend(int allowed);
// ⓘ A pad's R2, L2 or Circle pressing the words' buttons, the configs window taken to the front, and whether the
// tour's stand-in for the two finger switch is on. Defined below.
void ui_tutorial_words_stay(bool on);
void ui_tutorial_words_confetti(bool on);
bool ui_tutorial_words_pad_press(int which);
void ui_tutorial_window_front();
bool ui_tour_stand_in_on();
// ⓘ The tour's window shrunk in place of a close: no place or size kept from
// it (config_move.inl). Defined below.
void ui_tour_shrunk(bool on);
// ⓘ A tour's large size, borrowed as it starts and given back as it ends
// (config_move.inl). Defined below.
void ui_tour_size(bool large, bool place);
// ⓘ A tour's window going, and the next page asking for its layout: nothing of
// the first kept as it goes (config_move.inl). Defined below.
void ui_tour_window_going();
void ui_page_opened();
std::string ui_tutorial_words_side();
bool ui_tutorial_words_moving();
bool ui_tutorial_words_up();
/* Where the window stands right now, kept for the next one. Called on the way
 * out, while it still exists. */
void ui_view_remember_pos();
// ⭐ T-237: a drag started on empty space in the settings page. The page
// cannot move its own window, so the listener does it. ⓘ No ctm_ prefix:
// new symbols of ours do not take one.
void ui_drag_begin();
// ⭐ T-247: the two window actions a keyboard reaches by P and R. The pad
// does them from its raw report; these are the same calls behind a route.
void ui_position_tap();
void ui_size_next();
// ⭐ The config preview: a box of its own beside the settings window, opened
// or brought back beside it, the front always left with the window, or
// closed with the front given back to the window (open_ui.inl, preview_open
// and preview_close).
void ui_preview(bool open);
// ⓘ Whether the settings window is in Advanced, or has no layout known yet
// and so opens in it: the preview stands on its side with the most room then
// (open_ui.inl, preview_rect). From config_move.inl, included after.
bool ui_view_advanced();
// ⭐ THE SETTINGS WINDOW GOES: its place and size are read while it is still
// there, then it is asked to close. ONE implementation for the page's own
// Close, the tray's Quit and the listener stopping, so the three cannot drift
// apart. Answers whether there was a window to close.
bool ui_close_window();
// ⭐ The tray icon goes. For the agent's way out, which is included long
// before the tray is; the tray's own Quit does it for itself.
void tray_icon_remove();
// ⓘ The chord calls this from the input path; the REST endpoint calls it too.
// ⓘ Takes the controller that ran the chord, so the window can come up on its
// tab. Empty means "no particular one" -- the REST spawn path has no controller
// in hand.
void ctm_chord_show_ui(const std::string &ordinal);

// Which controller a device belongs to, or empty if it is not bridged. The
// input path holds a device pointer; the ordinal lives with the session.
std::string ctm_ordinal_for_device(const void *deviceKey);
void ctm_rebind_set_gate_hold(bool hold);
// ⭐ Which device pressed a button last, or nullptr. 🔗 T-240: the page's
// legend follows the pad in the hand, and only the listener can say which that
// is -- the rebinder clears a bound button before the browser ever sees it.
// ⓘ Declared here because rest_config.inl is included well before rebind.inl.
const void *rebind_last_press_device();
// ⓘ And that press's layout name -- "ds5", "ds4", "xbox" -- or nullptr, so
// the on-screen keyboard opens with the right button symbols.
const char *rebind_last_press_layout();

void ctm_rebind_apply(const void *deviceKey,
                      const std::vector<unsigned char> &descriptor,
                      const std::string &linkedConfig,
                      uint8_t *data, size_t len);
// ℹ Same shape for the touchpad hook and its forget: device.inl calls both
// on the input path, and touch_mouse.inl is included far later because it
// needs the mouse device and the gyro mailbox.
void ctm_touch_mouse_apply(const void *deviceKey,
                           const std::vector<unsigned char> &descriptor,
                           const std::string &linkedConfig,
                           const uint8_t *data, size_t len);
void ctm_touch_mouse_forget(const void *deviceKey);
// ⓘ Same shape again for the trigger click. No ctm_ prefix: that namespace is
// upstream's, and this file is ours.
void trigger_click_apply(const void *deviceKey,
                         const std::vector<unsigned char> &descriptor,
                         const std::string &linkedConfig,
                         const uint8_t *data, size_t len);
void trigger_click_forget(const void *deviceKey);
/* The pad buttons a steady trigger is pressing, which the rebinder presses into
 * the report after its own remaps. */
uint32_t trigger_click_pad_buttons(const void *deviceKey);
// ⓘ And for keeping a config's trigger effect in place over a game's own. It
// is defined in ds5_apply_settings.inl, beside the encoder it calls.
void trigger_defend_host_report(uint8_t *data, size_t length,
                                const std::vector<unsigned char> &descriptor,
                                const std::string &linkedConfig);
// ⓘ Releases only THIS controller's held keys -- they are kept per device so
// two gated pads cannot cancel each other.
void ctm_keyboard_forget_device(const void *deviceKey);
// ⓘ And its held MOUSE buttons, kept per device for the same reason. Defined in
// mouse_device.inl. No ctm_ prefix: new, and ours.
void mouse_forget_device(const void *deviceKey);
// ⓘ Every mouse button this controller holds, on every level, and whether
// Window Select holds Alt for it: device.inl hands both to mouse_route.inl at
// the end of each report, for where its mouse goes. Defined in
// mouse_device.inl and rebind.inl. No ctm_ prefix: new, and ours.
uint8_t mouse_held_for(const void *deviceKey);
bool window_select_alt_held(const void *deviceKey);
// ⓘ And this controller's chord and on-screen keyboard state, kept per pad for
// the same reason. No ctm_ prefix: new, and ours.
void rebind_forget_pad(const void *deviceKey);
// Swallow whatever is held, so a button that dismissed the overlay cannot also
// reach the game on the next report.
void ctm_rebind_swallow_held();
void ctm_mouse_exclusive_apply(const void *deviceKey,
                               const std::vector<unsigned char> &descriptor,
                               const std::string &config, uint8_t *data, size_t len);
void ctm_stick_mouse_apply(const void *deviceKey,
                           const std::vector<unsigned char> &descriptor,
                           const std::string &linkedConfig,
                           const uint8_t *data, size_t len);
void ctm_stick_mouse_forget(const void *deviceKey);

// ⭐ The pad's own charge, sampled where the report arrives and read by the
// settings page over REST (T-195). Read-only: it never touches the report.
void ctm_battery_sample(const void *deviceKey,
                        const std::vector<unsigned char> &descriptor,
                        const uint8_t *data, size_t len);
void ctm_battery_forget(const void *deviceKey);

// ⭐ The TV's overlay chord: Select and Start are dropped from a bridged Xbox
// pad's report while both bumpers are held, so the host never acts on a chord
// meant for the TV (T-216).
void ctm_chord_gate_apply(const void *deviceKey,
                          const std::vector<unsigned char> &descriptor,
                          uint8_t *data, size_t len);
void ctm_chord_gate_forget(const void *deviceKey);
// ⓘ rebind.inl fires the on-screen keyboard toggle, and osk.inl is included
// after it because it reads config through the same accessors.
// ⓘ `button` is the standard index that fired it, so an overlay keyboard can be
// dismissed by the same button that opened it.
void ctm_osk_toggle(const std::string &section, int button, int program);
#include "input/mic_report.inl"  // which input reports are a DualSense's microphone audio
#include "app/device_type.inl"   // controller, keyboard or mouse by descriptor; device.inl asks it
#include "app/device_names.inl"  // what a device is listed by; pure; device.inl asks it for the link
#include "app/device_tag_rule.inl"  // a controller's device tag: random, its type, its serial or custom; pure
#include "usbip/fallback_serial.inl"   // the serial of a device the TV sent none for
#include "usbip/submit_info.inl"    // what a submit reports back; pure
#include "usbip/input_pace.inl"     // a controller's rate limit and its readout; pure
#include "usbip/fine_timer.inl"     // a 1 ms timer while a rate limit holds reports back
// ⓘ A controller's polling limit is its own, kept by its serial
// (config/polling_limits.inl, after config_store, whose serial rule it follows).
bool ctm_polling_limit_has_identity(const std::string &serial);
std::string ctm_polling_limit_get(const std::string &serial);
bool ctm_polling_limit_set(const std::string &serial, const std::string &value);
// ⓘ And kept for one bridge alone when the controller's own settings are
// (config/controller_settings.inl, after polling_limits).
inline bool ctm_controller_settings_for_bridge(const std::string &section);
#include "usbip/device.inl"
#include "audio/iso_in_pacing.inl"
#include "usbip/server.inl"
#include "app/open_ui.inl"      // --ui: open the settings page, or focus one already open
#include "app/cli.inl"
#include "input/trigger_effect.inl"   // the settings report carries these; must precede it
#include "audio/ds5_apply_settings.inl"
#include "config/config_store.inl"   // per-controller config files; needs device_log + g_device_config
#include "config/polling_limits.inl" // each controller's own polling limit, by its serial
#include "config/controller_settings_rule.inl"  // a controller's own settings: its keys, its section; strings alone
#include "config/controller_settings.inl"  // and their store: a file per controller, in the settings map
#include "config/auto_link_store.inl"  // a controller's auto link, kept in its own file
#include "config/config_presets.inl"  // what a new config can start from; needs nothing but strings
#include "config/default_config_rule.inl"  // default_windows_config and the first controller's turn; strings alone
#include "app/device_capabilities.inl" // what a pad can use, from its settings kind; pure
#include "config/config_watcher.inl" // follows config_store: apply_change refreshes it too
#include "app/read_deadline.inl"     // one deadline for a whole request; rest.inl and agent.inl read by it
#include "app/rest.inl"
#include "app/ui_page_generated.inl"   // GENERATED by build.ps1 from the HTML
#include "app/favicon_version.inl"     // the window's icon address, with the icon's fingerprint
#include "app/ui_page.inl"             // serves it, disk first then embedded
#include "app/tutorial_state.inl"      // whether the window's tutorial has been seen: rest_config.inl answers it, config_move.inl keeps it
#include "app/rest_config.inl"
        // config routes; needs rest.inl's helpers, so it follows it
// Forward declaration: agent.inl calls this when a DS5 session becomes ready to
// bring up the synthetic mouse; mouse_device.inl (just below) defines it. This
// breaks the include cycle -- the mouse device needs agent.inl's server and
// asset helpers, while agent.inl needs only this one symbol.
void ctm_gyro_mouse_ensure_mouse_started();
// ⓘ Same cycle, same shape: the keyboard device needs agent.inl's server and
// asset helpers, while agent.inl needs only this one symbol from it.
void ctm_rebind_ensure_keyboard_started();
// ⭐ And the other end of both: the agent's way out stops the two synthetic
// devices, and for the same reason cannot name them. Defined below, after
// both devices, with what it looked like when nothing did this.
void synthetic_devices_stop();
// ⓘ And the same shape again (T-239): agent.inl reads the window's remembered
// place the moment it has settled what a relative path means, and
// config_move.inl is included well below because rebind.inl needs it there.
// The install's check follows it there (tutorial_state.inl).
namespace config_move {
inline void state_load();
inline void install_check(const std::wstring &exeFolder);
// ⓘ default_windows_config's (app/default_config.inl): the install seen this
// start, and the first controller's turn after a fresh one.
inline bool installed_now();
inline bool first_controller_waiting();
inline bool take_first_controller();
}
#include "app/default_config.inl"   // default_windows_config made at an install, the first controller's auto link
#include "input/gyro_calibration_fetch.inl"   // needs CtmBackend; agent.inl calls it
#include "app/nickname.inl"      // controller nicknames; agent.inl assigns one per session
#include "app/same_controller.inl"   // which older session a new bridge retires; agent.inl asks it
#include "app/same_device.inl"       // which sessions are parts of ONE device; they share a nickname
#include "app/control_caller.inl"    // which control commands only this PC may send; agent.inl asks it
#include "app/paired_tv.inl"         // the pairing proof a TV from the internet bridges with; agent.inl asks it
#include "app/tv_sessions.inl"       // which TV a bridge session belongs to, and its port; agent.inl asks it
#include "app/ds4_dongle_return.inl" // a DS4Dongle this listener restarted comes back as itself; agent.inl asks it
#include "app/protocol_level.inl"    // whether this listener and a TV app can work together; agent.inl answers with it
#include "app/open_on_bridge.inl"      // whether a bridge opens the settings window; agent.inl and the tray ask it
#include "app/quick_switch.inl"        // the quick config switch: its setting, its swipe, its keys; pure
#include "input/window_select.inl"     // Window Select: Alt held through Windows' picker; pure
#include "app/agent.inl"
#include "input/mouse_device.inl"      // needs g_agent_usbip_server, find_relative_asset, run_usbip_attach
#include "input/keyboard_device.inl"   // same dependencies as the mouse above
// ⭐⭐ BOTH SYNTHETIC DEVICES STOP ON THE WAY OUT (2026-10-01).
//
// ⛔ NOTHING CALLED THEIR stop(). Each has a pump thread held in a global
// std::thread, started the first time a pad that drives a mouse or a keyboard
// is bridged. When the listener was told to stop, the mouse's pump saw the
// stop flag and returned -- and a thread that has returned is still JOINABLE
// until someone joins it. The keyboard's pump never looks at that flag, so it
// was simply still running. Destroying a joinable std::thread, which is what
// the end of the program does to a global one, is std::terminate() either
// way, and that is abort(). A debug build put up "Microsoft Visual C++ Runtime Library --
// Debug Error! abort() has been called" and sat behind it, its settings window
// and tray icon already gone and its sockets already closed.
//
// ➡️ rhoquinn8217: *"sometimes I get this message. why, how can we avoid
// it?"* Sometimes was every orderly stop after such a pad had been bridged,
// and never one before. ⓘ Closing the console window never showed it:
// Windows ends the process itself a few seconds later, box and all.
//
// ⓘ Defined here because agent.inl, which calls it, is included long
// before either device.
void synthetic_devices_stop()
{
    const bool mouse = ctm_mouse_device::g_started.load();
    const bool keyboard = ctm_keyboard_device::g_started.load();
    // ⓘ Both are safe to call on a device that never started.
    ctm_mouse_device::stop();
    ctm_keyboard_device::stop();
    if (mouse || keyboard) {
        device_log::input_w() << L"synthetic devices stopped on the way out (mouse="
                              << (mouse ? 1 : 0) << L" keyboard=" << (keyboard ? 1 : 0) << L")";
    }
}
// ⛔ AFTER keyboard_device.inl, which it types through, and BEFORE rebind.inl,
//    which calls into it. Both directions matter: the overlay needs the
//    keyboard to exist, and rebind needs the overlay to exist.
#include "app/window_move.inl"      // the Options tap/hold/steer gesture, shared by the two windows below
// Asked by the stick-to-mouse hook, included further down: is this pad steering
// a window with Options? Its test stubs this the way it stubs the gate.
static bool ctm_window_steering(const void *deviceKey) { return window_move::steering(deviceKey); }
#include "app/overlay_window.inl"  // the on-screen keyboard: the always-on-top, never-focused window
// ⚠️ AFTER keyboard_device: rebind pushes key state into it, so it must be
// defined first. And after gyro_mouse, for device_section_for and the config
// helpers.
#include "app/config_move.inl"      // Options moves the settings page; rebind.inl calls it
#include "input/rebind.inl"
#include "app/quick_switch_session.inl"   // the quick config switch at work; rebind.inl feeds it
#include "input/touch_mouse.inl"   // touchpad cursor/scroll/taps; needs the mouse device and the gyro mailbox
#include "input/trigger_click.inl" // the trigger as a mouse click; needs the mouse device and the gyro gate
#include "input/stick_mouse.inl"   // stick cursor; needs the gyro gate and mailbox
#include "input/battery.inl"    // the pad's charge for the settings page; needs device_input_pad_for
#include "input/chord_gate.inl"  // the TV's overlay chord, kept from the host; needs device_input_pad_for
// ⛔ AFTER the three mouse hooks, whose sources it blanks -- see the note in
// the file. It must not run before they have read the motion.
#include "input/mouse_exclusive.inl"  // keep the game out of what drives the mouse
#include "input/osk.inl"          // the on-screen keyboard toggle
// ⛔ AFTER osk.inl, which it calls to open the settings window, and after
// overlay_window.inl, whose keyboard it toggles.
#include "app/tray_menu.inl"       // the words on the tray icon's menu; pure
#include "app/quit_request.inl"    // how another program asks for Quit; pure
#include "app/stream_commands.inl" // our entry in Vibepollo's stream commands; pure
#include "app/stream_start.inl"    // start, stop and stream-commands, which Vibepollo and the installer run
#include "app/old_devices_rule.inl" // which of Windows' old device records are ours; pure
#include "app/old_devices.inl"     // ...listed and removed: old-devices, remove-old-devices
#include "app/tray_icon.inl"       // the notification-area icon
#include "app/window_icon_rule.inl" // the settings window's icon: which sizes, which window
// ⛔ AFTER open_ui.inl, whose title marker says which window is ours.
#include "app/window_icon.inl"     // ...and keeping them on a window the browser owns
#include "app/taskbar_rule.inl"    // when the taskbar stays behind the configs window; pure
#include "app/taskbar_back.inl"    // ...and telling the taskbar so, over a full-screen game
#include "app/tutorial_bubble_rule.inl"  // where the tutorial's words go beside the configs window, and how they break
#include "app/tutorial_bubble.inl"       // ...drawn there, in a window that never takes focus
#include "app/rest_sessions.inl"
#include "app/rest_config_sessions.inl"   // defines what rest_config.inl declares; needs agent.inl's sessions
#include "app/service.inl"

bool ctm_ui_has_foreground()
{
    return ctm_open_ui::window_has_foreground();
}
void ui_view_set(bool compact, bool quick, bool restore)
{
    config_move::set_view(compact, quick, restore);
}
void ui_view_note_ordinal(const std::string &ordinal)
{
    config_move::note_ordinal(ordinal);
}
bool ui_view_get(bool *compact, bool *quick, std::string *ordinal)
{
    return config_move::view_get(compact, quick, ordinal);
}
bool ui_opening_rect(int *x, int *y, int *w, int *h)
{
    return config_move::opening_rect(x, y, w, h);
}
bool ui_open_on_bridge()
{
    return config_move::open_on_bridge();
}
void ui_set_open_on_bridge(bool on)
{
    config_move::set_open_on_bridge(on);
}
bool ui_quick_switch()
{
    return config_move::quick_switch_on();
}
void ui_set_quick_switch(bool on)
{
    config_move::set_quick_switch(on);
}
bool ui_app_switcher()
{
    return config_move::app_switcher_ticked();
}
void ui_set_app_switcher(bool on)
{
    config_move::set_app_switcher(on);
}
bool ui_quick_view_on()
{
    return config_move::quick_view_on();
}
bool ui_tutorial_seen(int kind)
{
    return config_move::tutorial_seen(kind);
}
void ui_set_tutorial_seen(int kind, bool seen)
{
    config_move::set_tutorial_seen(kind, seen);
}
void ui_tutorial_ask(int kind, int part)
{
    config_move::ask_tutorial(kind, part);
}
int ui_tutorial_asked()
{
    return config_move::tutorial_asked();
}
int ui_tutorial_asked_part()
{
    return config_move::tutorial_asked_part();
}
void ui_tutorial_take()
{
    config_move::take_tutorial();
}
uint32_t ui_tutorial_parts_done()
{
    return config_move::tutorial_parts_done();
}
void ui_set_tutorial_part_done(int part)
{
    config_move::set_tutorial_part_done(part);
}
void ui_tutorial_words_show(const std::string &title, const std::string &count, const std::string &words,
                            const std::string &buttons, const std::string &focus, bool arrow,
                            int ax, int ay, const std::string &side, const std::string &anchors,
                            const std::string &target, const std::string &obstacles, int clear, int big)
{
    tutorial_bubble::update(tutorial_bubble::content_of(title, count, words, buttons, focus, arrow, ax, ay, side,
                                                        anchors, target, obstacles, clear, big));
}
void ui_tutorial_words_hide()
{
    tutorial_bubble::hide();
}
void ui_tour_pad(bool on)
{
    quick_switch_session::mock_on(on);
}
void ui_tour_switcher(bool on)
{
    quick_switch_session::mock_switcher(on);
}
void ui_tutorial_words_raise()
{
    tutorial_bubble::raise();
}
void ui_tour_legend(int allowed)
{
    config_move::set_tour_legend(allowed);
}
void ui_tutorial_words_stay(bool on)
{
    tutorial_bubble::set_stay(on);
}
void ui_tutorial_words_confetti(bool on)
{
    tutorial_bubble::set_confetti(on);
}
bool ui_tutorial_words_pad_press(int which)
{
    return tutorial_bubble::pad_press(which);
}
void ui_tutorial_window_front()
{
    ctm_open_ui::FindState ours;
    EnumWindows(ctm_open_ui::find_window_proc, reinterpret_cast<LPARAM>(&ours));
    if (ours.found != nullptr && GetForegroundWindow() != ours.found) ctm_open_ui::force_foreground(ours.found);
}
bool ui_tour_stand_in_on()
{
    return quick_switch_session::g_mockOn.load();
}
std::string ui_tour_pad_take()
{
    return quick_switch_session::take_mock_events();
}
void ui_tour_shrunk(bool on)
{
    config_move::set_tour_shrunk(on);
}
void ui_tour_size(bool large, bool place)
{
    if (large) config_move::tour_size_borrow();
    else config_move::tour_size_give_back(place);
}
void ui_tour_window_going()
{
    config_move::tour_window_going();
}
void ui_page_opened()
{
    config_move::page_opened();
}
std::string ui_tutorial_words_take_press()
{
    return tutorial_bubble::take_press();
}
std::string ui_tutorial_words_side()
{
    return tutorial_bubble::side();
}
bool ui_tutorial_words_moving()
{
    return tutorial_bubble::moving();
}
bool ui_tutorial_words_up()
{
    return tutorial_bubble::up();
}
void ui_view_remember_pos()
{
    config_move::remember_pos_now();
}
void ui_drag_begin()
{
    config_move::drag_begin();
}
void ui_position_tap()
{
    config_move::position_tap();
}
void ui_size_next()
{
    config_move::size_next();
}
void ui_preview(bool open)
{
    if (open) ctm_open_ui::preview_open(g_rest_port);
    else ctm_open_ui::preview_close();
}
bool ui_view_advanced()
{
    bool compact = false, quick = false;
    const bool known = config_move::view_get(&compact, &quick, nullptr);
    return !known || !compact;
}
bool ui_close_window()
{
    // ⓘ FIRST, while the window is still there: this is the one moment that
    // catches a window someone dragged by its title bar.
    config_move::remember_pos_now();
    // ⓘ WM_CLOSE through close_existing(), which matches on the [ctm-app]
    // marker and so can only ever reach our own window.
    return ctm_open_ui::close_existing();
}
void tray_icon_remove()
{
    ctm_tray::remove_icon();
}


// ⭐ Show the settings window and take the controllers.
//
// One implementation for the chord and the REST endpoint, so the two cannot
// drift apart. Defined here because it needs the window helpers AND the gate,
// which live in files included at different points.
//
// ⛔ Clears the hold FIRST. Hold beats config mode by design, so showing the
// window with one set would gate nothing and report success anyway.
void ctm_chord_show_ui(const std::string &ordinal)
{
    ctm_rebind_set_gate_hold(false);
    // ⛔ ONE AT A TIME. Whoever takes the claim does the open; anyone who
    // cannot has ALREADY LEFT ITS TARGET in the same step, and the open in
    // flight will use it if its URL is not built yet. ⓘ Before any close: the
    // target is read when the new URL is built. Two of these running at once
    // close each other's windows -- see the note beside claim_open_on.
    if (!ctm_open_ui::claim_open_on(ordinal)) {
        device_log::session_w() << L"window open already in flight -- retargeted";
        return;
    }
    // ⓘ Released here on every early way out; once a window is launched the
    // claim is handed to raise_when_ready, which releases it when the window
    // exists (see there: bridges close together each opened a window).
    struct Release {
        bool armed = true;
        ~Release() { if (armed) ctm_open_ui::release_open(); }
    } release;

    // ⛔ WAIT FOR THE CLOSE. Measured 2026-08-29: with a window already open,
    // WM_CLOSE was posted and open_new ran immediately -- so the old window was
    // still there, the new one did not come forward, and the taskbar icon just
    // flashed.
    //
    // ⚠️ That failure is worse than it looks. The gate takes the pad, but the
    // KEYSTROKES go to whatever has focus -- and with the game still in front,
    // Ctrl+Alt+Shift+W is just W to anything reading scancodes and ignoring
    // modifiers. The gate was handing the game keyboard input in place of the
    // pad.
    //
    // ⓘ Polls rather than sleeping a fixed time: a window that closes quickly
    // should not cost anyone 300ms.
    if (ctm_open_ui::close_existing()) {
        int waited = 0;
        for (; waited < 40; ++waited) {
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
            if (!ctm_open_ui::window_exists()) break;
        }
        device_log::input_w() << L"ui: waited " << (waited * 25)
                              << L"ms for the old window to go";
    }

    ctm_rebind_set_config_mode(true);
    // ⓘ A new window's page has no tour up yet: the words of one the old window
    // had go with it, and L2 and R2 are the config's again (gate_claims).
    ui_tutorial_words_hide();
    device_log::input_w() << L"ui: launching a new window";
    ctm_open_ui::open_new(g_rest_port);
    // ⭐ Focus is not visibility. A borderless game paints over a focused
    // window, so it has to be lifted in the DRAWING order as well.
    // ⭐ And the claim goes with it, to be released once the window exists.
    release.armed = false;
    ctm_open_ui::raise_when_ready(true);

}

// ⭐ The first start that puts a person's files in their own folder copies the
// ones beside the program across, once (home_folder::should_carry says when,
// and why it copies rather than moves). Returns what to add to the line the log
// writes about the home, since nothing may be logged before settle_home ends.
std::wstring carry_person_files(const std::wstring &from, const std::wstring &to)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    if (from.empty() || to.empty() || fs::equivalent(from, to, ec)) return std::wstring();
    const fs::path src(from), dst(to);
    const auto holds_any = [](const fs::path &folder) {
        std::error_code e;
        for (const wchar_t *name : home_folder::kPersonFiles) {
            if (fs::exists(folder / name, e)) return true;
        }
        const fs::path configs = folder / home_folder::kConfigsFolder;
        return fs::is_directory(configs, e) && !fs::is_empty(configs, e);
    };
    const bool noteThere = fs::exists(dst / home_folder::kCarriedNote, ec);
    if (!home_folder::should_carry(noteThere, holds_any(dst), holds_any(src))) return std::wstring();

    int carried = 0;
    std::wstring failed;
    for (const wchar_t *name : home_folder::kPersonFiles) {
        std::error_code e;
        if (!fs::exists(src / name, e)) continue;
        if (fs::copy_file(src / name, dst / name, fs::copy_options::skip_existing, e)) ++carried;
        else if (e) failed += std::wstring(L" ") + name;
    }
    {
        std::error_code e;
        const fs::path configs = src / home_folder::kConfigsFolder;
        if (fs::is_directory(configs, e)) {
            fs::copy(configs, dst / home_folder::kConfigsFolder,
                     fs::copy_options::recursive | fs::copy_options::skip_existing, e);
            if (e) failed += std::wstring(L" ") + home_folder::kConfigsFolder;
            else ++carried;
        }
    }
    // ⓘ The note says where the originals are, and its being there is what
    // stops a second copy. Written last, so a start that dies half way tries
    // again next time rather than leaving half a person's files behind.
    {
        std::wofstream note((dst / home_folder::kCarriedNote).wstring().c_str());
        note << L"DS5-USBIP copied these here on its first start in this folder, from:\n"
             << from << L"\n"
             << L"The originals are still there. This note stops it copying again.\n";
    }
    return L"; carried " + std::to_wstring(carried) + L" of a person's files from " + from +
           (failed.empty() ? std::wstring() : L" (could not copy:" + failed + L")");
}

// ⭐⭐ THE LISTENER'S HOME, SETTLED BEFORE ANYTHING IS READ OR WRITTEN.
//
// The config, the configs folder, the log, the window's state and the settings
// page on disk are all opened by a relative path. This makes the folder they
// resolve in the one home_folder.inl finds from the exe, and no longer the
// folder the listener happened to be started from.
//
// ⛔ BEFORE THE FIRST LOG LINE. The log is opened once, at its first write,
// wherever the working directory is at that moment; a line written before
// this ran would pin the whole run's log to the wrong folder.
//
// ⓘ `asked` is --home: a folder named on purpose, for running one build
// against another folder's configs. It has to exist and is otherwise taken at
// its word; the profiles and maps are still found beside the exe.
//
// ⓘ Then the file a build leaves beside the exe (home_folder.inl says why a
// build's output folder cannot be taken for a home). A file that names a
// folder which is not there is passed over, and the log says it was.
//
// Returns false, having said why, when there is nowhere to run from.
bool settle_home(const std::wstring &asked)
{
    const auto is_folder = [](const std::wstring &path) {
        const DWORD attrs = GetFileAttributesW(path.c_str());
        return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0;
    };
    // ⓘ The folder Windows means by a path: `..` worked out, slashes one way.
    const auto full = [](const std::wstring &path) {
        wchar_t buffer[MAX_PATH] = {};
        const DWORD len = GetFullPathNameW(path.c_str(), ARRAYSIZE(buffer), buffer, nullptr);
        return (len == 0 || len >= ARRAYSIZE(buffer)) ? path : std::wstring(buffer);
    };
    const std::wstring exeFolder = module_directory();

    std::wstring home;
    std::wstring passedOver;
    // ⭐ Whether this run was PINNED to one folder on purpose: --home, or the
    // file a build leaves beside its exe. A pinned run keeps a person's files
    // beside the program, exactly as every run did before; an ordinary one
    // puts them in their own folder. The block above SetCurrentDirectoryW
    // below says why.
    bool pinned = false;
    if (!asked.empty()) {
        if (!is_folder(asked)) {
            start_report::failed(L"DS5-USBIP cannot start: --home names a folder that does not exist.\n\n" + asked);
            return false;
        }
        home = full(asked);
        home_folder::g_chosen_how = L"named with --home";
        pinned = true;
    }
    if (home.empty()) {
        const std::wstring pointerPath = exeFolder + L"\\" + home_folder::kPointerFile;
        std::wifstream pointer(pointerPath.c_str());
        std::wstring line;
        if (pointer && std::getline(pointer, line)) {
            const std::wstring named = home_folder::pointed_at(exeFolder, line);
            if (!named.empty() && is_folder(named)) {
                home = full(named);
                home_folder::g_chosen_how = std::wstring(L"named by ") + home_folder::kPointerFile + L" beside the exe";
                pinned = true;
            } else if (!named.empty()) {
                passedOver = std::wstring(L"; ") + home_folder::kPointerFile + L" beside the exe names a folder that is not there: " + named;
            }
        }
    }
    if (home.empty()) {
        home = home_folder::find(exeFolder, [&is_folder](const std::wstring &folder) {
            return is_folder(folder + L"\\profiles\\descriptors");
        });
        home_folder::g_chosen_how = L"found from the exe, not from where it was started" + passedOver;
    }

    if (home.empty()) {
        // ⓘ An installed layout keeps its profiles under %ProgramData%, which
        // find_relative_asset looks in first. Then the exe's own folder is home.
        if (file_exists(find_relative_asset(L"profiles\\descriptors\\ds5_composite.profile"))) {
            home = exeFolder;
        } else {
            // ⛔ WITHOUT ITS PROFILES THE LISTENER STARTS NORMALLY AND BRIDGES
            // NOTHING, which is a confusing way to fail however it was started.
            // A launcher script used to make this check; with no script in
            // front of the exe, the exe makes it.
            start_report::failed(
                L"DS5-USBIP cannot start: the profiles folder is missing.\n\n"
                L"DS5-USBIP.exe needs its profiles and maps folders beside it. "
                L"Extract the whole zip, keep the folder together, and start it again.\n\n"
                L"Looked beside: " + exeFolder);
            return false;
        }
    }

    // ⭐⭐ WHERE A PERSON'S FILES LIVE, AND WHY IT IS NOT BESIDE THE PROGRAM.
    //
    // Everything a person owns -- configs\, device.log, the window's place and
    // the keyboard's -- is opened by a relative path, so it lands in whatever
    // the working directory is. That used to be the program's own folder,
    // which is fine for a zip extracted somewhere writable and impossible once
    // the program is installed: Program Files is not writable by a normal
    // user, so every save fails and NOTHING SAYS SO. The settings just never
    // come back.
    //
    // ⭐ So an ordinary run works from %LOCALAPPDATA%\DS5-USBIP, and the
    // program's own files go on being found beside the exe: both asset
    // look-ups already try the exe's folder (find_relative_asset in agent.inl,
    // find_ds5_descriptor_profile in common.inl), so neither depends on the
    // working directory.
    //
    // ⓘ ONE FOLDER, AND LOCAL RATHER THAN ROAMING. Local is the right kind of
    // folder for a 20 MB log. Putting the configs in %APPDATA% as well, so
    // they follow a person between domain machines, would mean handing the log
    // writer an absolute path -- and it opens its file with a NARROW one,
    // which breaks the moment a user name is not plain ASCII. A relative path
    // has no such problem: Windows resolves it against the working directory
    // itself, in wide form.
    //
    // ⓘ A PINNED RUN IS LEFT ALONE. --home, and a checkout whose build leaves
    // home-folder.txt beside the exe, both keep everything together in the
    // folder they named, exactly as before.
    std::wstring working = home;
    if (!pinned) {
        wchar_t buf[MAX_PATH] = {};
        const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, ARRAYSIZE(buf));
        if (len > 0 && len < ARRAYSIZE(buf)) {
            const std::wstring folder = std::wstring(buf) + L"\\DS5-USBIP";
            if (CreateDirectoryW(folder.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS) {
                working = folder;
                home_folder::g_chosen_how += L"; a person's files in " + folder;
                // ⭐ And the ones that lived beside the program come too, once.
                home_folder::g_chosen_how += carry_person_files(home, folder);
            }
            // ⓘ Falling through when that fails is deliberate: a listener that
            // runs from beside its program is worth more than one that refuses
            // to start because a folder could not be made.
        }
    }

    if (!SetCurrentDirectoryW(working.c_str())) {
        start_report::failed(last_error_message(L"DS5-USBIP cannot start: its folder could not be entered") +
                             L"\n\n" + working);
        return false;
    }
    return true;
}
} // namespace

int wmain(int argc, wchar_t **argv)
{
    // ⭐⭐ FIRST: IS ANYBODY READING WHAT THIS PRINTS? (console_attach.inl.)
    // The exe is a Windows program, so it is given no console. Typed into a
    // terminal it borrows that terminal's; handed a pipe or a file by a script
    // it writes there; double-clicked, it has neither, and says what it has to
    // say with a message box instead.
    const console_attach::Result console = console_attach::attach_to_parent();
    start_report::g_someone_reads = console.someone_reads();

    // ⭐ HOWEVER THIS FUNCTION IS LEFT, a console that is closing is told the
    // program has finished stopping, and stops holding Windows off
    // (stop_wait.inl).
    // ⓘ Declared before everything that has to be undone on the way out, so
    // that it is the last of them to go.
    struct StoppedNow {
        ~StoppedNow() { stop_wait::shared().done(); }
    } stoppedNow;

    // ⭐⭐ TELL WINDOWS WE UNDERSTAND HIGH-DPI, before any window exists.
    //
    // ⚠️ Without this the process gets VIRTUALISED screen metrics: on a 4K
    // desktop at 300% scaling, GetSystemMetrics(SM_CXSCREEN) answers 1280
    // rather than 3840. The overlay keyboard would size itself in those
    // pretend pixels and Windows would then stretch the result -- the right
    // physical size, but blurry, which is the one thing that hurts on a
    // television across a room.
    //
    // ⓘ Safe for everything else here: the only other absolute screen use is
    // warping the cursor to the CENTRE (gyro_mouse.inl), and the centre is the
    // centre in either coordinate space. Nothing else in the listener reads
    // screen positions -- the browser window is found by title, not location.
    //
    // ⓘ The capture program already does this, for DuplicateOutput1.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
    // ⭐⭐ DOUBLE-CLICKED, IT IS THE LISTENER. No arguments and nobody reading
    // is a double-click on the exe, or a shortcut straight to it: the one way
    // most people will ever start it. That used to print the usage into a
    // console that flashed and vanished, which looked like a crash, and a
    // launcher script existed to supply `agent --ui` instead.
    // ⛔ ONLY WHEN NOBODY IS READING. Typed into a terminal with no arguments,
    // or run bare by a script, it still prints the usage: someone asked what
    // it takes.
    wchar_t agentWord[] = L"agent";
    wchar_t uiWord[] = L"--ui";
    wchar_t *doubleClicked[] = { argc > 0 ? argv[0] : agentWord, agentWord, uiWord };
    if (argc < 2 && !console.someone_reads()) {
        argc = 3;
        argv = doubleClicked;
    }
    if (argc < 2) {
        print_usage();
        return 2;
    }

    std::wstring mode = argv[1];
    if (mode == L"version" || mode == L"--version" || mode == L"-v") {
        // ⭐ The product AND the relay it is built around, since both are true
        // (include/ctm/product.h), with the product's build number.
        std::wcout << widen_ascii(PRODUCT_NAME, strlen(PRODUCT_NAME)) << L" "
                   << widen_ascii(PRODUCT_VERSION_DISPLAY, strlen(PRODUCT_VERSION_DISPLAY))
                   << L" (relay: ctm-usbip " << widen_ascii(CTM_VERSION_DISPLAY, strlen(CTM_VERSION_DISPLAY))
                   << L")\n";
        return 0;
    }

    // ⭐ VIBEPOLLO'S STREAM START AND END, and the installer's edit of its list
    // (2026-10-12): stream_start.inl. Here, ahead of everything else, as none
    // of them is the listener.
    if (mode == L"start") return stream_start::start();
    if (mode == L"stop") return stream_start::stop();
    if (mode == L"stream-commands") return stream_start::edit_commands(argc, argv);
    // ⓘ What the PC plays and what would be felt (audio_haptics.inl). Not the
    // listener: it plays nothing and opens no pad.
    if (mode == L"audio-haptics-probe") return audio_haptics::probe_mode(argc > 2 ? _wtoi(argv[2]) : 10);
    // ⭐ THE OLD CONTROLLERS WINDOWS KEEPS FROM PAST BRIDGES (2026-10-13):
    // old_devices.inl. Not the listener either.
    if (mode == L"old-devices") return old_devices::list_mode();
    // ⓘ The tutorial's words drawn into a picture, to look at with no window
    // and no page (tutorial_bubble.inl).
    if (mode == L"tutorial-words-picture") return tutorial_bubble::picture_mode(argc, argv);
    // ⓘ And what the page sent for them, placed one after another as the
    // listener places them, to compare where a step's words stand.
    if (mode == L"tutorial-words-replay") return tutorial_bubble::replay_mode(argc, argv);
    if (mode == L"remove-old-devices") {
        bool report = false;
        for (int i = 2; i < argc; ++i) {
            if (std::wstring(argv[i]) == L"--report") report = true;
        }
        return old_devices::remove_mode(report);
    }

    if (mode == L"list-bt" || mode == L"list-hid") {
        // JSON device inventory for GUI front-ends (Ciprian's Bridge). The GUI
        // must never re-implement enumeration/classification — this output is
        // the single host-side source of device knowledge.
        const std::vector<CtmBtDevice> devices =
            mode == L"list-bt" ? ctm_list_bluetooth_hid_devices() : ctm_list_hid_devices();
        auto esc = [](const std::wstring &w) {
            const std::string s = narrow_ascii(w);
            std::string out;
            for (const char c : s) {
                if (c == '"' || c == '\\') { out += '\\'; out += c; }
                else if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else out += c;
            }
            return out;
        };
        std::cout << "[";
        for (size_t i = 0; i < devices.size(); ++i) {
            const CtmBtDevice &d = devices[i];
            std::cout << (i ? ",\n " : "\n ")
                << "{\"index\":" << i
                << ",\"product\":\"" << esc(d.product) << "\""
                << ",\"manufacturer\":\"" << esc(d.manufacturer) << "\""
                << ",\"serial\":\"" << esc(d.serial) << "\""
                << ",\"device_type\":\"" << esc(d.device_type) << "\""
                << ",\"unavailable_reason\":\"" << esc(d.unavailable_reason) << "\""
                << ",\"instance_id\":\"" << esc(d.instance_id) << "\""
                << ",\"parent_instance_id\":\"" << esc(d.parent_instance_id) << "\""
                << ",\"vendor_id\":" << d.vendor_id
                << ",\"product_id\":" << d.product_id
                << ",\"usage_page\":" << d.usage_page
                << ",\"usage\":" << d.usage
                << ",\"input_report_length\":" << d.input_report_length
                << ",\"output_report_length\":" << d.output_report_length
                << ",\"feature_report_length\":" << d.feature_report_length
                << ",\"is_bluetooth\":" << (d.is_bluetooth ? "true" : "false")
                << ",\"is_game_controller\":" << (d.is_game_controller ? "true" : "false")
                << ",\"is_supported\":" << (d.is_supported ? "true" : "false")
                << ",\"can_open\":" << (d.can_open_read_write ? "true" : "false")
                << "}";
        }
        std::cout << "\n]" << std::endl;
        return 0;
    }
    bool noAttach = false;
    std::wstring profileOverride;
    std::wstring mapOverride;
    std::wstring busId = kDefaultBusId;
    uint8_t audioLatency = 0x60;
    bool hasAudioBlockOverride = false;
    uint8_t audioBlockOverride = 0;
    uint16_t usbipPort = kDefaultUsbipPort;
    unsigned long number = 0;

    if (mode == L"agent") {
        unsigned long port = kAgentDefaultPort;
        int argIndex = 2;
        if (argc >= 3 && argv[2][0] != L'-') {
            if (!parse_uint_arg(argv[2], 65535, &port)) {
                print_usage();
                return 2;
            }
            argIndex = 3;
        }
        if (port < 1024) {
            print_usage();
            return 2;
        }
        // ⭐ HOME BEFORE THE FLAGS, because a flag may log and the first log
        // line fixes where the log is (settle_home, above). --home is the one
        // flag that has to be read first, so it is looked for here.
        {
            std::wstring homeAsked;
            for (int i = argIndex; i + 1 < argc; ++i) {
                if (std::wstring(argv[i]) == L"--home") homeAsked = argv[i + 1];
            }
            if (!settle_home(homeAsked)) {
                start_report::show_if_unseen(L"DS5-USBIP");
                return 3;
            }
        }
        for (int i = argIndex; i < argc; ++i) {
            const std::wstring arg = argv[i];
            if (arg == L"--home" && i + 1 < argc) {
                ++i;   // already taken, above
            } else if (arg == L"--rest" && i + 1 < argc) {
                unsigned long value = 0;
                if (!parse_uint_arg(argv[++i], 65535, &value) || value < 1024) {
                    print_usage();
                    return 2;
                }
                g_rest_port = static_cast<uint16_t>(value);
            } else if (arg == L"--verbose") {
                // ⓘ Everything the agent can say, with the per-report lines
                // sampled (ctm_log_report_line). Off by default: those lines run
                // at roughly 250 a second and bury the handful a person needs.
                g_verbose_flag = true;
            } else if (arg == L"--verbose-reports") {
                // ⓘ --verbose, and every per-report line too: for a run about
                // rumble, trigger effects or anything else sent to the pad.
                g_verbose_flag = true;
                g_verbose_reports_flag = true;
            } else if (arg == L"--ui") {
                // ⭐ Opens the settings page once the agent is up, or brings an
                // already-open one forward. The launcher used to do this and
                // could not check for an existing window, so every rebuild left
                // another one behind.
                ctm_open_ui::g_open_ui = true;
                // ⭐ The icon comes with --ui. It is the only way to reach the
                // on-screen keyboard without a bridged controller, which is
                // the whole reason it exists.
                // ⛔ It is STARTED further down, though, once this process
                // knows it is the listener. See there for what starting it
                // here left behind.
            } else if (arg == L"--no-start-window") {
                // ⭐ The tray icon and the API as --ui gives them, and no window
                // until a controller bridges (open_on_bridge.inl): Vibepollo's
                // stream start (stream_start.inl).
                ctm_open_ui::g_no_start_window = true;
            } else if (arg == L"--rest-lan") {
                g_rest_bind_lan = true;
            } else if (arg == L"--rest-token" && i + 1 < argc) {
                const std::wstring token = argv[++i];
                if (token.empty() || token.find(L' ') != std::wstring::npos ||
                    token.find(L'"') != std::wstring::npos) {
                    std::wcerr << L"--rest-token must be non-empty with no spaces or quotes\n";
                    return 2;
                }
                g_rest_token = narrow_ascii(token);
            } else {
                print_usage();
                return 2;
            }
        }
        // ⭐ ONE exe, ONE set of flags, four situations:
        //
        //   listener up,  page open  -> bring the page forward, exit
        //   listener up,  no page    -> open a page, exit
        //   listener off, page open  -> start the listener, bring the page forward
        //   listener off, no page    -> start the listener, open a page
        //
        // The page is FOCUSED first because that works whether or not the agent
        // starts. Opening a NEW one waits until we know which branch we are in:
        // if the agent is not going to run, a page must still appear here; if it
        // is, run_agent opens one only once it is actually listening, so a
        // failed start never leaves a window reporting an unreachable agent.
        if (ctm_open_ui::g_open_ui) {
            // ⭐ --ui IMPLIES --rest. The page is served by the agent now, so
            // without a REST port there is nothing to serve it from and --ui
            // could only fail silently. Turning the port on is the useful
            // reading of "give me the settings page".
            if (g_rest_port == 0) {
                // ⭐ 48053, NOT 48055 (code review, 2026-10-05; chosen by
                // rhoquinn8217, 2026-10-06). 48055 is also the TV's first
                // bridge port: with --rest-lan the page held it on every
                // address, so the first device bridged could not open its
                // port and the TV kept dialling the page. 48053 sits beside
                // the agent's 48054, below every bridge port.
                g_rest_port = 48053;
                device_log::config_w() << L"--ui needs the settings API; enabling it on port "
                           << g_rest_port ;
            }
            // ⛔ ASK WHO ELSE IS RUNNING FIRST.
            //
            // This focused any existing window BEFORE checking for another
            // listener -- so a window left behind by a DEAD one was adopted,
            // and this listener never opened its own. The adopted window then
            // closed itself on the token check, because its token belonged to a
            // listener that no longer exists. Result: no window at all.
            //
            // ⓘ A window only counts as "already open" when the listener that
            // opened it is still there. Otherwise it is a leftover, and closing
            // it is the right thing to do.
            if (ctm_open_ui::agent_already_running(static_cast<uint16_t>(port))) {
                // ⭐ Unless this start is to open no window (--no-start-window,
                // Vibepollo's): then the running one is left exactly as it is.
                if (!ctm_open_ui::g_no_start_window) {
                    const bool focused = ctm_open_ui::focus_only();
                    // ⓘ No token: the OTHER listener serves the API and would not
                    // recognise one minted here, so the window would close itself.
                    if (!focused) ctm_open_ui::open_new(g_rest_port, false);
                }
                std::wcout << L"a listener is already running on port " << port
                           << L" -- left it alone\n";
                return 0;
            }

            // ⭐⭐ THE TRAY ICON STARTS HERE, once this process knows it IS the
            // listener (2026-10-01).
            //
            // ⛔ It used to start where --ui is read, above, so a second copy
            // run only to bring the settings page forward started one too.
            // That copy has just returned, a few lines up, and nothing took
            // its icon away: the tray showed two until the pointer passed
            // over the dead one. And that second copy is not rare. With no
            // console window, a double-click on the shortcut is how someone
            // asks for the settings page back: one evening's log has five
            // of them in nineteen minutes, and one of the five logged an
            // icon of its own.
            ctm_tray::start();

            // ⭐ Nobody else is running, so any window out there is stale.
            if (ctm_open_ui::close_existing()) {
                for (int waited = 0; waited < 40; ++waited) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(25));
                    if (!ctm_open_ui::window_exists()) break;
                }
            }
            ctm_open_ui::g_ui_already_focused = false;
            // ⭐ From here on this process IS the listener, so the settings
            // window's taskbar icon is ours to keep sharp.
            // ⛔ Not with the tray, at the flag: a second copy started only to
            // bring the page forward has returned above, and icons it set
            // would have died with it a moment later.
            window_icon::start();
            // ⭐ And the taskbar kept behind a full-screen game while the
            // configs window is in front of it (taskbar_rule.inl).
            taskbar_back::start();
        }
        const int rc = run_agent(static_cast<uint16_t>(port));
        // ⓘ The settings window can outlive the listener. Its icons cannot.
        window_icon::stop();
        taskbar_back::stop();
        // ⛔ A START THAT FAILED SAYS SO, even with no terminal to say it in
        // (start_report.inl). ⓘ Nothing to show after a run that ended well.
        if (rc != 0) {
            ctm_tray::stop();
            start_report::show_if_unseen(L"DS5-USBIP");
        }
        return rc;
    }

    if (mode == L"service-run") {
        unsigned long port = kAgentDefaultPort;
        int argIndex = 2;
        if (argc >= 3 && argv[2][0] != L'-') {
            if (!parse_uint_arg(argv[2], 65535, &port) || port < 1024) {
                print_usage();
                return 2;
            }
            argIndex = 3;
        }
        for (int i = argIndex; i < argc; ++i) {
            const std::wstring arg = argv[i];
            if (arg == L"--rest" && i + 1 < argc) {
                unsigned long value = 0;
                if (!parse_uint_arg(argv[++i], 65535, &value) || value < 1024) {
                    print_usage();
                    return 2;
                }
                g_rest_port = static_cast<uint16_t>(value);
            } else if (arg == L"--rest-lan") {
                g_rest_bind_lan = true;
            } else if (arg == L"--rest-token" && i + 1 < argc) {
                const std::wstring token = argv[++i];
                if (token.empty() || token.find(L' ') != std::wstring::npos ||
                    token.find(L'"') != std::wstring::npos) {
                    std::wcerr << L"--rest-token must be non-empty with no spaces or quotes\n";
                    return 2;
                }
                g_rest_token = narrow_ascii(token);
            } else {
                print_usage();
                return 2;
            }
        }
        g_service_port = static_cast<uint16_t>(port);
        g_running_as_service.store(true);
        return run_service();
    }

    if (mode == L"install" || mode == L"uninstall") {
        if (mode == L"uninstall") {
            return service_uninstall();
        }
        unsigned long port = kAgentDefaultPort;
        unsigned long restPort = 0;
        bool restLan = false;
        std::wstring restToken;
        int argIndex = 2;
        if (argc >= 3 && argv[2][0] != L'-') {
            if (!parse_uint_arg(argv[2], 65535, &port) || port < 1024) {
                print_usage();
                return 2;
            }
            argIndex = 3;
        }
        for (int i = argIndex; i < argc; ++i) {
            const std::wstring arg = argv[i];
            if (arg == L"--rest" && i + 1 < argc) {
                if (!parse_uint_arg(argv[++i], 65535, &restPort) || restPort < 1024) {
                    print_usage();
                    return 2;
                }
            } else if (arg == L"--rest-lan") {
                restLan = true;
            } else if (arg == L"--rest-token" && i + 1 < argc) {
                // Embedded verbatim in the service image path, so no spaces or
                // quotes (it is visible via `sc qc`, like any service argument).
                restToken = argv[++i];
                if (restToken.empty() || restToken.find(L' ') != std::wstring::npos ||
                    restToken.find(L'"') != std::wstring::npos) {
                    std::wcerr << L"--rest-token must be non-empty with no spaces or quotes\n";
                    return 2;
                }
            } else {
                print_usage();
                return 2;
            }
        }
        return service_install(static_cast<uint16_t>(port),
                               static_cast<uint16_t>(restPort), restLan, restToken);
    }

    if (mode == L"bt") {
        if (argc < 3 || !parse_uint_arg(argv[2], 31, &number)) {
            print_usage();
            return 2;
        }
    } else if (mode == L"bridge") {
        if (argc < 3 || !parse_uint_arg(argv[2], 65535, &number) || number < 1024) {
            print_usage();
            return 2;
        }
    } else {
        print_usage();
        return 2;
    }

    for (int i = 3; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (arg == L"--no-attach") {
            noAttach = true;
        } else if (arg == L"--profile" && i + 1 < argc) {
            profileOverride = argv[++i];
        } else if (arg == L"--map" && i + 1 < argc) {
            mapOverride = argv[++i];
        } else if (arg == L"--busid" && i + 1 < argc) {
            busId = argv[++i];
        } else if (arg == L"--audio-latency" && i + 1 < argc) {
            unsigned long value = 0;
            if (!parse_uint_arg(argv[++i], 255, &value)) {
                std::wcerr << L"invalid --audio-latency\n";
                return 2;
            }
            audioLatency = static_cast<uint8_t>(value);
        } else if (arg == L"--audio-block" && i + 1 < argc) {
            unsigned long value = 0;
            if (!parse_uint_arg(argv[++i], 255, &value)) {
                std::wcerr << L"invalid --audio-block\n";
                return 2;
            }
            hasAudioBlockOverride = true;
            audioBlockOverride = static_cast<uint8_t>(value);
        } else if (arg == L"--usbip-port" && i + 1 < argc) {
            unsigned long value = 0;
            if (!parse_uint_arg(argv[++i], 65535, &value) || value < 1024) {
                std::wcerr << L"invalid --usbip-port (1024..65535)\n";
                return 2;
            }
            usbipPort = static_cast<uint16_t>(value);
        } else {
            std::wcerr << L"invalid argument: " << arg << L"\n";
            return 2;
        }
    }

    std::wstring error;
    CtmUsbipDevice device;
    // "auto" = build the USB profile from the backend's caps (identity
    // pass-through): the default for bridge mode, OPT-IN for local bt mode so
    // generic BT HID devices without a curated profile can be plugged too.
    const bool dynamicBridgeProfile =
        (mode == L"bridge" && (profileOverride.empty() || profileOverride == L"auto")) ||
        (mode == L"bt" && profileOverride == L"auto");
    const std::wstring profilePath = dynamicBridgeProfile
        ? L"auto"
        : (profileOverride.empty() ? find_ds5_descriptor_profile() : profileOverride);
    const std::wstring mapPath = mapOverride.empty()
        ? (dynamicBridgeProfile ? find_hid_identity_map_file() : find_ds5_map_file())
        : mapOverride;
    if (dynamicBridgeProfile) {
        if (!device.load_map(mapPath, audioLatency, hasAudioBlockOverride, audioBlockOverride, &error)) {
            std::wcerr << L"load failed: " << error << L"\n";
            return 3;
        }
    } else if (!device.load(profilePath, mapPath, audioLatency, hasAudioBlockOverride, audioBlockOverride, &error)) {
        std::wcerr << L"load failed: " << error << L"\n";
        return 3;
    }
    std::wcout << L"profile: " << profilePath << L"\n";
    std::wcout << L"map: " << mapPath << L"\n";

    std::unique_ptr<CtmBackend> backend;
    if (mode == L"bt") {
        backend = std::make_unique<LocalBtBackend>(number, device.bt_audio_pace_ms());
    } else {
        backend = std::make_unique<BridgeBackend>(static_cast<uint16_t>(number), device.bt_audio_pace_ms());
    }

    if (!backend->start([&](const uint8_t *data, size_t length, uint8_t endpoint) {
            device.on_physical_input(data, length, endpoint);
        }, &error)) {
        std::wcerr << L"backend start failed: " << error << L"\n";
        return 4;
    }

    if (dynamicBridgeProfile) {
        CtmDescriptorProfile dynamicProfile;
        if (!make_dynamic_hid_profile(backend->caps(), &dynamicProfile, &error) ||
            !device.set_profile(dynamicProfile, &error)) {
            backend->stop();
            std::wcerr << L"dynamic profile failed: " << error << L"\n";
            return 3;
        }
    }

    if (!device.attach_backend(backend.get(), &error)) {
        backend->stop();
        std::wcerr << L"backend attach failed: " << error << L"\n";
        return 5;
    }

    const std::string busIdAscii = narrow_ascii(busId);
    if (busIdAscii.empty() || busIdAscii.size() > 31) {
        std::wcerr << L"invalid --busid: must be non-empty ASCII up to 31 bytes\n";
        backend->stop();
        return 2;
    }

    CtmUsbipServer server(&device, busIdAscii);
    if (!server.start(usbipPort, &error)) {
        backend->stop();
        std::wcerr << L"usbip server start failed: " << error << L"\n";
        return 6;
    }

    if (!noAttach) {
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
        if (!run_usbip_attach(busId, usbipPort)) {
            std::wcerr << L"attach failed; server remains running for manual attach\n";
        }
    }

    std::cout << "DS5-USBIP running; press Ctrl+C to stop" << std::endl;
    while (!g_stop.load()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    server.stop();
    device.stop();
    backend->stop();
    ctm_tray::stop();
    SetConsoleCtrlHandler(console_ctrl_handler, FALSE);
    return 0;
}
