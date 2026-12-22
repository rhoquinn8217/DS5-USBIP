// Button rebinding: a controller button sends a keyboard key instead of itself.
//
// ⭐ Runs on the INPUT path, after the map, on a report that is already in the
// virtual device's layout -- which is what the profile describes, and what
// makes standard button indices meaningful.
//
// ⛔ REPLACE, NOT ADD. A rebound button is cleared from the report before it
// reaches Windows, so the game never sees it. That is what makes this the POC
// for config mode: the gate is this with a fixed target.

#pragma once

// ⓘ Outside the namespace: this file opens ctm_rebind itself, and including it
// inside would nest a second one.
#include "button_layout.inl"
// ⓘ What a binding's value can name -- keys, mouse actions, the on-screen
// keyboards, pad buttons -- and the one function that reads a value. The names
// lived here until the touchpad's gestures needed the same list.
#include "binding_names.inl"
// ⓘ Buttons a touchpad gesture is pressing; apply() below presses them.
#include "pad_press.inl"
#include "held_edges.inl"
// ⓘ Where each pad's mouse goes, for Window Select's Alt (below). Plain
// bookkeeping, so the tests that include this file have it too.
#include "mouse_route.inl"

namespace ctm_rebind {

// ---- Turbo ------------------------------------------------------------------
//
// ⭐ MILLISECONDS between presses, which is the established convention: reWASD
// describes an "adjustable pause between shots" and AntiMicroX "turbo-repeat
// intervals". Both express it as time, not rate.
//
// ⛔ trigger_r2_fire_hz on the experimental trigger branch is a RATE and is NOT
// precedent -- that work was exploratory and set no conventions.
struct TurboState { bool phaseDown; long long nextFlipMs; };
inline std::map<std::pair<const void *, int>, TurboState> g_turbo;
inline std::mutex g_turboMutex;

// ⭐ WINDOW SELECT, EACH PAD ITS OWN (window_select.inl): its Alt and the keys
// on their way, the bound buttons held on the report before (for their
// presses and their releases), its own buttons, and Create, down and waiting
// to act as they come up, whether the TV's overlay chord was made (nothing
// acts until all of it is up), the buttons held back while held (Enter
// picked, Escape cancelled), those waiting for Alt to go up (anything else),
// and the touchpad's press.
struct WindowSelectPad {
    window_select::State state;
    uint32_t heldBefore = 0;
    uint32_t pending = 0;
    bool chord = false;
    uint32_t holdBack = 0;
    uint32_t waitForAlt = 0;
    bool touchBefore = false;
};
inline std::map<const void *, WindowSelectPad> g_windowSelect;
inline std::mutex g_windowSelectMutex;

// Its Alt let go at once and its state forgotten: the pad gone, or the gate
// taking it, whose own keys go out without Alt.
inline void window_select_forget(const void *deviceKey)
{
    std::lock_guard<std::mutex> lock(g_windowSelectMutex);
    g_windowSelect.erase(deviceKey);
}

inline long long now_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---- The hook ---------------------------------------------------------------

// ---- Config mode ------------------------------------------------------------
//
// ⭐ WHY THIS EXISTS. With the settings page open, the buttons you press to
// navigate it ALSO reach the game -- you press select and your character jumps.
//
// ⛔ The page cannot fix that. It already ignores the pad when it is not the
// front window, but it cannot make the GAME ignore it. Only the agent can,
// because it is what presents the controller to Windows.
//
// ➡️ So the agent strips the navigation buttons from the report and sends
// KEYSTROKES instead. Keyboard input goes to whichever window is in front, so
// the keys reach the page and cannot leak to the game.
//
// ⓘ This is button rebinding with a fixed target, which is why rebinding was
// built first.
inline std::atomic_bool g_configMode{false};

// ⭐ HELD OFF. Beats focus, because a toggle that focus can undo is not a
// control -- click the page and it would turn straight back on.
//
// ⓘ Deliberately NOT persisted. Every window is a fresh one, and each session
// starting in the default mode matches that; if you want the pad free again you
// say so again.
inline std::atomic_bool g_gateHold{false};

// ⭐⭐ WHICH DEVICE PRESSED SOMETHING LAST (T-240).
//
// ⛔⛔ THE BROWSER CANNOT ANSWER THIS, and that is the whole reason this
// exists. `apply()` below CLEARS a rebound button from the report before
// Windows sees it, so a pad whose buttons are bound to keys is invisible to
// `navigator.getGamepads()` -- rhoquinn8217, 2026-09-21: *"only L1 and R1 on
// xbox and dualsense trigger the legend switch. all button from controller in
// the config are mapped to keyboad keys. It looks like L1 and R1 are not."*
// ➡️ Exactly right: L1 and R1 are the two the config does not claim, so they
// are the only two that survive into the report the browser reads. The better
// someone's config, the blinder the page.
//
// ⓘ The POINTER only. Resolving it to an ordinal costs a string and a lock,
// and this runs on every report from every pad; the REST side resolves it once
// when it is asked, with ctm_ordinal_for_device().
inline std::atomic<const void *> g_lastPressDevice{nullptr};
// ⓘ And its layout, for the on-screen keyboard's button symbols.
inline std::atomic<const Layout *> g_lastPressLayout{nullptr};

inline const void *last_press_device()
{
    return g_lastPressDevice.load(std::memory_order_relaxed);
}

// ⭐ The chord's memory, PER PAD: its last Options state (for the edge),
// whether its own chord press is still held -- so the gate below leaves that one
// button alone and the game can pause itself -- and what chord_debug last said.
//
// ⛔⛔ THESE WERE THREE STATICS AND ONE GLOBAL, SHARED BY EVERY PAD (found in
// review, 2026-09-15). With two pads bridged, the idle pad's report -- Options up
// -- landed between the other pad's reports and cleared the pass-through, so the
// gate ate the chord's Options and the game never paused; and it re-armed the
// edge, so a held Options could look freshly pressed again. Two DualSenses always
// shared it; a DualSense beside a DS4 started to once the chord read a DS4.
// ⓘ Every relay thread runs the chord, so the map is locked.
struct ChordPad {
    bool lastOptions = false;
    bool passOptions = false;
    int  lastDebugState = -1;
    // The swallow below, per pad: the arming this pad has seen, and which of its
    // buttons are still waiting to be seen released.
    uint32_t swallowGeneration = 0;
    uint32_t swallowMask = 0;
};

inline std::mutex g_chordMutex;
inline std::map<const void *, ChordPad> g_chordPads;

inline bool pass_options_for(const void *deviceKey)
{
    std::lock_guard<std::mutex> lock(g_chordMutex);
    const auto it = g_chordPads.find(deviceKey);
    return it != g_chordPads.end() && it->second.passOptions;
}

inline void forget_chord_pad(const void *deviceKey)
{
    std::lock_guard<std::mutex> lock(g_chordMutex);
    g_chordPads.erase(deviceKey);
}

inline bool gate_hold() { return g_gateHold.load(std::memory_order_relaxed); }

inline void set_config_mode(bool on);

inline void set_gate_hold(bool hold)
{
    g_gateHold.store(hold, std::memory_order_relaxed);
    if (hold) {
        set_config_mode(false);      // release immediately, not on next focus
    }
}

// ⭐ Buttons still held when the gate releases must not reach the game.
//
// ⛔ Measured 2026-08-29: pressing cross to close the window released the gate
// while cross was STILL DOWN -- so the game saw it the moment the pad came
// back, and a press meant for the settings page arrived in the game.
//
// ⓘ Cleared per button as each is released, not on a timer: a button held
// deliberately across the transition should start working when it is next
// pressed, not after an arbitrary wait.
//
// ⭐⭐ ARMED FOR EVERY PAD, CLEARED BY EACH PAD FOR ITSELF (code review,
// 2026-10-05). This was one mask for all pads, so with two bridged the other
// pad's next report, 4 ms later, cleared the buttons IT was not holding: close
// the window with Cross on pad A and A's still-held Cross reached the game.
// ➡️ Arming now counts up; each pad, at its next report, takes its own copy of
// the mask (in ChordPad) and clears only its own released buttons.
inline std::atomic<uint32_t> g_swallowGeneration{0};

// ⭐ THE GATE IS PROVISIONAL UNTIL THE PAGE CONFIRMS IT.
//
// ⛔ Observed: sometimes the chord opens the window BEHIND the game. The gate is
// on, the keystrokes go to whatever has focus, and the pad is locked with no way
// out except a keyboard or mouse -- which is exactly the situation this whole
// feature exists to avoid.
//
// ⭐ So the chord turns the gate on HOPEFULLY. If no page has said "I have
// focus" within a few seconds, it did not come forward, and the gate releases
// itself.
//
// ⚠️ Agent-side on purpose. A page-side timer cannot help when the page never
// loaded, or crashed on the way up -- and those are the cases that strand you.
inline std::atomic<long long> g_gateProvisionalUntil{0};

inline long long chord_now_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

inline void set_config_mode(bool on)
{
    // ⛔ Nothing turns the gate on while it is held off.
    if (on && g_gateHold.load(std::memory_order_relaxed)) return;

    // Leaving the gate: whatever is down now must be released before the game
    // hears it.
    if (!on && g_configMode.load(std::memory_order_relaxed)) {
        g_swallowGeneration.fetch_add(1);
    }

    const bool was = g_configMode.exchange(on);
    if (was && !on) {
        // ⛔ Release everything on the way out. A key left down repeats forever
        // and looks like a stuck keyboard -- and this is the path that runs
        // when someone closes the settings window, so it must not depend on
        // anything else going right.
        ctm_keyboard_device::release_all();
    }
}

inline bool config_mode() { return g_configMode.load(std::memory_order_relaxed); }

// ⭐ Everything this pad's rebinding is holding, let go: its keys and its mouse
// buttons. For a report the rebinder does not see, so would not release.
inline void let_go(const void *deviceKey)
{
    if (ctm_keyboard_device::holds_for(deviceKey)) {
        ctm_keyboard_device::set_state_for(deviceKey, 0, nullptr, 0);
    }
    ctm_mouse_device::set_buttons_for(deviceKey, 0);
}

// ⭐⭐ IS THE PAGE'S CURSOR IN A TEXT FIELD? (T-141, 2026-09-03.)
//
// ⛔ The listener already knows when the WINDOW has focus -- ui/focus and
// window_has_foreground() both say so. It cannot know when a FIELD does: that
// is a page-side event, so the page sends `ui/field`.
//
// ⓘ Why it exists: the on-screen keyboard refuses to open while the config
// window is focused, because the pad belongs to that window exclusively and a
// keyboard silently taking it is the fault this ticket was filed for. A text
// field is the one place on that page a keyboard earns its place.
inline std::atomic<bool> g_editingField{false};

// ⓘ So the "why didn't the keyboard open" notice is said once per visit to the
// config window, not once per toggle. Cleared when the window takes focus.
inline bool g_saidKeyboardRefused = false;

inline bool editing_field() { return g_editingField.load(std::memory_order_relaxed); }

// ⓘ One pending notice for the page to collect, because nothing pushes
// host->page. Read-once: one refusal, one bubble (T-141).
inline std::mutex g_noticeMutex;
inline std::string g_notice;

// ⛔ THE PAGE INTERPRETS THESE, and they carry CTRL+ALT.
//
// ⚠️ MEASURED 2026-08-28, after a long hunt: F13-F24 do NOT reach a browser as
// keystrokes. The same virtual keyboard types 't' from a rebind in the same
// session, so detection, resolution, publishing and the device were all fine --
// only the choice of key was wrong.
//
// ⛔ The mistake was mine and is worth naming: I confirmed F13-F24 have virtual
// key constants and that Microsoft leaves them unassigned, then treated "the OS
// understands the key" as "the browser receives a keydown". Those are different
// claims and only the first had evidence.
//
// ⭐ CTRL+ALT is what makes ordinary letters safe here. A text field ignores
// them, so typing a config name still works, and the page can tell a gate press
// from someone typing 'd'.
//
// ⓘ WASD because it reads as movement without a lookup table, and Q/E because
// those are the keys beside it that games use for adjacent actions. The letters
// are for legibility; the MODIFIERS are what make it work.
//
// ⓘ Native keys were tried before this and rejected for a different reason:
// arrows scroll rather than moving between controls, Tab focus is a different
// visual that is not trapped inside a modal, and space toggles a checkbox but
// OPENS a dropdown -- one key meaning two things.
struct GateBinding { int standardIndex; const char *code; uint8_t modifier; };

// ⭐ Ctrl (0x01) + Shift (0x02) + Alt (0x04) on every one.
//
// ⛔ Ctrl+Alt alone was not enough: Ctrl+Alt+S opens the Windows SOUND panel,
// measured 2026-08-28. THREE modifiers is a far smaller target -- it is what
// applications reach for precisely because the OS and browsers leave it alone.
//
// ⓘ Adding Shift also let KeyS come back, so WASD reads properly again.
#define CTM_GATE_MODS 0x07

inline const GateBinding kConfigModeKeys[] = {
    { kBtnDpadUp,    "KeyW",  CTM_GATE_MODS },   // up
    { kBtnDpadDown,  "KeyS",  CTM_GATE_MODS },   // down
    { kBtnDpadLeft,  "KeyA",  CTM_GATE_MODS },   // left  -- coarse step
    { kBtnDpadRight, "KeyD",  CTM_GATE_MODS },   // right -- coarse step
    { kBtnL1,        "KeyQ",  CTM_GATE_MODS },   // previous tab
    { kBtnR1,        "KeyE",  CTM_GATE_MODS },   // next tab
    { kBtnFaceDown,  "Enter", CTM_GATE_MODS },   // cross:  select
    { kBtnFaceRight, "KeyZ",  CTM_GATE_MODS },   // circle: back out
    // ⛔ CREATE NO LONGER REACHES THE PAGE (rhoquinn8217, 2026-09-20). It
    // resizes the settings window instead, and config_move.inl reads it from
    // the RAW report -- so sending a key as well would make one press do two
    // things. ⓘ It used to cycle compact and full (2026-09-09), then after
    // T-233 only moved focus to the Mode picker, which the d-pad reaches.
    // ⭐⭐ SQUARE TOGGLES AGAIN (rhoquinn8217, 2026-09-03, same evening).
    //
    // ⓘ It moved to Triangle earlier that day to free Square for the on-screen
    // keyboard. ⛔ That reason then evaporated: the keyboard REFUSES to open
    // over this window at all, except inside a text box -- so Square was never
    // going to open it here, and the move bought nothing.
    //
    // ⚠️ The one place the two meanings meet is a setting whose value is a text
    // box: in the box Square types, out of it Square toggles. ⭐ Judged not
    // worth avoiding (rhoquinn8217): booleans and choices are dropdowns, and
    // integers have increment steps that beat typing a number from a sofa. So
    // the collision is nearly theoretical, and when it happens you notice and
    // step off the box.
    { kBtnFaceLeft,  "KeyX",  CTM_GATE_MODS },   // square: toggle; unlink on the config selector
    // ⭐ TRIANGLE REACHES THE PAGE (rhoquinn8217, 2026-10-15: "Pressing
    // triangle when you are on the config selector auto links it, all
    // modes"). It sent nothing here until then.
    { kBtnFaceUp,    "KeyY",  CTM_GATE_MODS },   // triangle: auto link on the config selector
    // ⭐ R3 OPENS THE CONTROLLER'S OWN SETTINGS, IN EVERY VIEW (rhoquinn8217,
    // 2026-11-09: "We need to add the R3 button functionality to advance mode
    // as well"). ⓘ It opened Quick's polling limit from 2026-10-16 ("R3 will
    // be the key that lets you reach the rate limit") and Simple's from
    // 2026-10-20, and was the config's in Advanced until now. It is the
    // virtual keyboard's size while a name is being typed.
    { kBtnR3,        "KeyL",  CTM_GATE_MODS },   // R3: the controller's own settings
    // ⭐ L3 GOES TO SIMPLE'S NEXT TIP (rhoquinn8217, 2026-10-28: "L3 in simple
    // mode cycles through hints"): only while Simple is in front, the one
    // layout with tips (gate_claims). The virtual keyboard has no use for it.
    { kBtnL3,        "KeyH",  CTM_GATE_MODS },   // L3: Simple's next tip
    // ⭐ L2 AND R2 REACH THE PAGE WHILE A TOUR IS UP (rhoquinn8217, 2026-10-29:
    // "add R2 symbol in the "Continue" button, L2 to the "Go Back" button"):
    // its Go back and Continue. Only then (gate_claims): otherwise they are the
    // config's, clicks over the window included.
    { kBtnL2,        "KeyG",  CTM_GATE_MODS },   // L2: a tour's Go back
    { kBtnR2,        "KeyF",  CTM_GATE_MODS },   // R2: a tour's Continue
    // ⭐ PS OPENS THE CONFIG PREVIEW, AND CLOSES IT (rhoquinn8217, 2026-11-11:
    // "When the config window is up, pressing the PS/XBOX button open a
    // separate browser box that lists out all the the enabled settings"): a
    // box of its own beside the window, which the page asks for (ui/preview).
    // ⓘ It reached nothing over the window until then. An Xbox pad's Guide
    // has no byte in its report (button_layout.inl), so it has no button for
    // the preview yet.
    { kBtnHome,      "KeyP",  CTM_GATE_MODS },   // PS: the config preview
};

// ⓘ Whether the page has this button: every one in the table, but L3
// only while the window is in Simple; in Advanced and Quick it does what
// the config binds it to, as it did before. ⓘ R3 in every view since
// 2026-11-09, where it was Simple's and Quick's alone.
inline bool gate_claims(int standardIndex)
{
    // ⭐ L2 AND R2 ONLY WHILE A TOUR IS UP (2026-10-29): its Go back and
    // Continue then. ⛔ Claimed always, they lost the presets' clicks over the
    // window, R2 the left button and L2 the right (config_presets.inl), which
    // are meant to work there: claimed buttons are skipped below before the
    // mouse is (rhoquinn8217, 2026-09-03: gating clicks "left the pad unable to
    // click on the very page it was driving").
    if (standardIndex == kBtnL2 || standardIndex == kBtnR2) return ::ui_tutorial_words_up();
    if (standardIndex != kBtnL3) return true;
    bool compact = false, quick = false;
    if (!config_move::view_get(&compact, &quick, nullptr) || !compact) return false;
    return !quick;
}

inline void apply(const void *deviceKey,
                  const std::vector<unsigned char> &descriptor,
                  const std::string &linkedConfig,
                  uint8_t *data, size_t len)
{
    if (data == nullptr || len < 11) return;

    // ⭐ THE CHORD: two fingers resting on the touchpad, then Options.
    //
    // ⛔ This is the missing link. Config mode works once the settings window is
    // in front -- and without this there is no CONTROLLER-ONLY way to get it
    // there, which makes everything after that point moot. "Just alt-tab"
    // assumes a keyboard in the room, which is the thing this project exists to
    // remove.
    //
    // ⭐ OPTIONS IS PASSED THROUGH, deliberately. It already pauses the game, so
    // the chord does not need to: the game pauses itself and the window comes up
    // over something already stopped. One gesture, and the game handles its half.
    //
    // ⓘ Two-finger TOUCH, not press: no click means no button event, so there is
    // nothing for a game to misread -- it is pure touch data, which games do not
    // read. And two fingers resting while pressing Options is not something
    // anyone does by accident.
    //
    // ⚠️ Offsets measured 2026-08-29, not guessed:
    //     [33] finger 1, [37] finger 2 -- DOWN when bit 0x80 is CLEAR
    //     [9] bit 0x20   Options
    // Three clean repetitions showed both fingers held steady for the whole
    // press with no flicker, landing 8-16ms apart. So an instant check is enough
    // and no memory window is needed.
    //
    // ⭐⭐ AT THE PAD'S OWN OFFSETS NOW, AND ONLY ON A PAD WITH A TOUCHPAD.
    // Those numbers are a DualSense's. A DS4 keeps its newest two fingers at [35]
    // and [39] and Options at [6] 0x20; its layout says so, and the chord asks it.
    //
    // ⛔ The first guard was "is it a DualSense", and it was there for a reason
    // worth keeping: an Xbox GIP report -- 48 bytes, so it passed `len > 40` --
    // was read here every report. Bytes 18..47 of that report are always zero,
    // and "finger down" is bit 0x80 CLEAR, so BOTH fingers read as permanently
    // resting; and [9] is the right trigger's high byte, so RT alone supplied
    // the Options edge. The chord could fire on a pad with no touchpad at all.
    // ➡️ The layout keeps that out -- an Xbox layout has no touchpad -- without
    // also keeping out a DS4, which has one.
    // ⛔ And merely dropping that guard would have been wrong in a different way:
    // on a DS4 the DualSense reads are not absent but MISLEADING. Its [33] is the
    // touch-packet count, whose high bit is always clear, so "finger 1 down"
    // would have been true forever. ⓘ On hardware (2026-09-15) the chord simply
    // did nothing on a DS4, because the guard kept it out.
    // ⭐ THE D-PAD'S APP SWITCHER'S KEYS on this report (quick_switch_session.inl,
    // app_keys): Alt, and a Tab, added below to whichever key set goes out.
    bool appAlt = false;
    int appTab = 0;
    const InputPad chordPad = device_input_pad_for(descriptor);
    if (chordPad.layout != nullptr && chordPad.layout->touch.present &&
        len >= ctm_rebind::touch_min_len(*chordPad.layout)) {
        const ctm_rebind::Layout &chordLayout = *chordPad.layout;
        const bool f1 = ctm_rebind::touch_finger_down(chordLayout, data, len, 0);
        const bool f2 = ctm_rebind::touch_finger_down(chordLayout, data, len, 1);
        const bool options = ctm_rebind::is_pressed(chordLayout, data, len, ctm_rebind::kBtnStart);

        // ⭐ THE QUICK CONFIG SWITCH reads the same fingers, and the pad
        // pressed in, on every report, in the window or out of it: two
        // fingers pressing open the window in Quick, each swipe of a finger
        // up or down steps the config, the last finger lifting closes it,
        // and a second press keeps it (quick_switch_session.inl). ⓘ Before
        // anything here changes the report, and it changes nothing itself:
        // mouse_exclusive.inl hides the touchpad it holds.
        // ⭐ And the right stick, which steps the config too while a finger
        // holds the window up (2026-11-03), and R3, which keeps the window as a
        // second press does, for the settings it opens (2026-11-09).
        // ⓘ The right stick, read once for the switch and its app switcher below.
        float rx = 0.0f, ry = 0.0f;
        const bool stick = ctm_rebind::stick_axis(chordLayout, data, len, ctm_rebind::kStickRX, &rx) &&
                           ctm_rebind::stick_axis(chordLayout, data, len, ctm_rebind::kStickRY, &ry);
        {
            int x1 = 0, y1 = 0, x2 = 0, y2 = 0;
            const bool at1 = f1 && ctm_rebind::touch_finger_pos(chordLayout, data, len, 0, &x1, &y1);
            const bool at2 = f2 && ctm_rebind::touch_finger_pos(chordLayout, data, len, 1, &x2, &y2);
            quick_switch_report(deviceKey, ctm_rebind::touch_pressed(chordLayout, data, len),
                at1, ctm_rebind::touch_finger_id(chordLayout, data, len, 0),
                static_cast<float>(x1), static_cast<float>(y1),
                at2, ctm_rebind::touch_finger_id(chordLayout, data, len, 1),
                static_cast<float>(x2), static_cast<float>(y2),
                stick, rx, ry, ctm_rebind::is_pressed(chordLayout, data, len, ctm_rebind::kBtnR3));
        }

        // ⭐ AND THE D-PAD'S APP SWITCHER (rhoquinn8217, 2026-11-06;
        // quick_switch.inl): while the switch holds the window up, left and
        // right, and the right stick's, are Windows' window switcher, Alt
        // held, and Cross its pick.
        // ⓘ Unlike the switch above, this does change the report: the buttons
        // it takes are blanked here, before the gate and the bindings below
        // read them, so neither the page nor the game sees them.
        {
            const uint32_t taken = quick_switch_app_buttons(deviceKey,
                ctm_rebind::is_pressed(chordLayout, data, len, ctm_rebind::kBtnDpadLeft),
                ctm_rebind::is_pressed(chordLayout, data, len, ctm_rebind::kBtnDpadRight),
                ctm_rebind::is_pressed(chordLayout, data, len, ctm_rebind::kBtnFaceDown),
                stick, rx, ry);
            for (int i = 0; taken != 0 && i < ctm_rebind::kButtonCount; ++i) {
                if ((taken & (1u << i)) != 0) ctm_rebind::clear_button(chordLayout, data, len, i);
            }
            quick_switch_app_keys(deviceKey, &appAlt, &appTab);
        }

        // ⛔ EDGE, not level. Options is held for about 300ms and this runs at
        // 250Hz, so a level check would fire seventy times for one press.
        // ⓘ This pad's own edge -- see ChordPad for why it is not shared.
        //
        // ⛔ LET OPTIONS THROUGH FOR THIS PRESS.
        //
        // Measured 2026-08-29: the chord fires, config mode turns on, and then
        // the SAME report reaches the gate below -- which wipes byte 9,
        // including Options. So the game never saw the button and never paused,
        // which is the one thing the pass-through exists for.
        //
        // ⓘ Held until Options is RELEASED, not for a fixed time: the game needs
        // the whole press, and its length is the person's to decide.
        bool optionsPressedNow = false;
        {
            std::lock_guard<std::mutex> lock(g_chordMutex);
            ChordPad &chordState = g_chordPads[deviceKey];
            optionsPressedNow = options && !chordState.lastOptions;
            chordState.lastOptions = options;
            if (!options) chordState.passOptions = false;
        }

        // ⛔ NOT WHILE THE GATE IS ALREADY ON. If the window is up and in front,
        // the chord has nothing to do -- and firing anyway closed and reopened
        // it while passing Options through to the game behind, so the game
        // paused for no reason.
        //
        // ⓘ Options is then gated normally, like every other button.
        // ⭐ "On" as it APPLIES, the flag and the window in front (code review,
        // 2026-10-05). The flag alone refused the chord with the window left
        // behind the game, which is when the chord is the way back to it.
        // ⛔ And still refused while the window the last chord asked for is on
        // its way (the four seconds below), as the flag alone refused it
        // before: a second chord then would close the opening window, open
        // another, and give the game a second Options, unpausing it.
        const bool windowComing = chord_now_ms() < g_gateProvisionalUntil.load();
        if (f1 && f2 && optionsPressedNow && !windowComing &&
            !(config_mode() && ctm_ui_has_foreground())) {
            device_log::input(device_log::msg()
                << "chord: two fingers + Options -- showing the settings window");
            {
                std::lock_guard<std::mutex> lock(g_chordMutex);
                g_chordPads[deviceKey].passOptions = true;
            }
            // ⓘ The chord belongs to a CONTROLLER, and this function has that
            // device in hand -- so the window can open on its tab rather than
            // on Overview.
            const std::string chordOrdinal = ctm_ordinal_for_device(deviceKey);
            // ⓘ Four seconds: long enough for a browser to start cold, short
            // enough that being locked out is a blip rather than a problem.
            g_gateProvisionalUntil.store(chord_now_ms() + 4000);
            // ⭐ OFF THIS THREAD, as every other caller does (code review,
            // 2026-10-05). This is the pad's own report thread, and opening the
            // window can take a second and a browser start: this pad's presses
            // were lost meanwhile and then burst out together.
            std::thread([chordOrdinal]() { ctm_chord_show_ui(chordOrdinal); }).detach();
        }

        if (device_config_bool("global", "chord_debug", false)) {
            // ⚠️ TOUCH-ERA NARROWING (2026-08-31): fingers are a CURSOR now,
            // so logging every finger transition narrated all of touchpad use
            // -- dozens of lines a minute of pure churn. Only chord-relevant
            // states speak: Options involved, or both fingers down -- entering
            // OR leaving them, so a chord attempt still traces end to end.
            // ⓘ Per pad, so two pads' states do not read as changes of each other.
            const int state = (f1 ? 4 : 0) | (f2 ? 2 : 0) | (options ? 1 : 0);
            bool speak = false;
            {
                std::lock_guard<std::mutex> lock(g_chordMutex);
                int &lastState = g_chordPads[deviceKey].lastDebugState;
                const bool was = lastState >= 0 &&
                    ((lastState & 1) != 0 || (lastState & 6) == 6);
                const bool is = (state & 1) != 0 || (state & 6) == 6;
                if (state != lastState) {
                    speak = was || is;
                    lastState = state;
                }
            }
            if (speak) {
                device_log::input(device_log::msg()
                    << "chord: finger1=" << (f1 ? "down" : "up")
                    << " finger2=" << (f2 ? "down" : "up")
                    << " options=" << (options ? "down" : "up"));
            }
        }
    }

    // ⭐ WHICH SECTION, AND WHICH LAYOUT -- two questions, asked separately.
    //
    // ⛔ device_section_for() used to answer both here, and it answers neither
    // well: it says "ds4" for a pad whose bytes are not where it implies, and
    // nullptr for every Xbox pad, which is what kept them out of the rebinder.
    const char *kind = device_button_section_for(descriptor);
    if (kind == nullptr) return;
    const Layout *layout = layout_for(kind);
    if (layout == nullptr) return;
    // ⓘ Each layout knows the shortest report its own spots can be read from,
    // so a truncated report is refused per pad rather than against a DualSense
    // constant that means nothing to the others.
    if (len < layout->minLength) return;

    // ⭐⭐ WHO PRESSED LAST -- RECORDED HERE, BEFORE ANYTHING CLEARS A BUTTON.
    //
    // ⛔ Position is the whole point: config mode below and the user's rebinds
    // further down both call clear_button(), so by the end of this function the
    // report no longer shows what was pressed. ⓘ The chord gate above may
    // already have taken Options, which is a deliberate gesture rather than a
    // press, and is the one acceptable gap.
    //
    // ⓘ Any button at all, not the ten the page navigates with: a trigger
    // pull is a press. ⚠️ Buttons only -- a stick is an axis, it idles off
    // centre, and it would thrash between two pads.
    for (int i = 0; i < kButtonCount; ++i) {
        if (is_pressed(*layout, data, len, i)) {
            g_lastPressDevice.store(deviceKey, std::memory_order_relaxed);
            g_lastPressLayout.store(layout, std::memory_order_relaxed);
            break;
        }
    }

    // ⭐ CONFIG MODE WINS over anything the user bound.
    //
    // ⛔ Otherwise a pad with cross bound to KeyF could not press "select" on
    // the settings page -- the lockout problem arriving by a different route.
    // While the page is open, the pad drives the page. Full stop.
    //
    // ⓘ It runs for EVERY bridged controller, not just the one being
    // configured: nobody is playing while the settings page is up, including
    // co-op players on the same screen, and gating one pad while leaving
    // another live would suggest the other person could carry on.
    // ⛔ THE CONFIG KEY ACTS ON CHANGE, NOT CONTINUOUSLY.
    //
    // ⚠️ Measured 2026-08-28: it used to assert the file's value on every input
    // report -- 250 times a second -- so /api/v1/ui/focus set the gate and the
    // very next report read `false` from disk and turned it straight back off.
    // The endpoint appeared to do nothing.
    //
    // ⓘ It looked fine in an earlier test only because the config key was
    // ticked at the time, so both sources agreed and the conflict was invisible.
    //
    // ➡️ Remembering the last value seen makes the two sources coexist: ticking
    // the box turns it on, the endpoints can turn it off, and ticking again
    // turns it back on. That is what an escape hatch has to do.
    //
    // ⚠️ Read per device but applied GLOBALLY -- setting it on one controller
    // gates them all, which is intended and worth knowing when reading a config.
    {
        // ⭐ [global] in ctm-device-config.txt, NOT the per-controller config.
        //
        // ⛔ It gates every bridged pad, so living in ds5_config_3 said it was a
        // property of that controller when it never was.
        //
        // ⚠️ And it stays a FILE setting rather than becoming a button on the
        // settings page. It exists for the one case nothing else catches -- the
        // page frozen but still holding focus, so no blur fires and no beacon
        // sends. A control inside a frozen page cannot rescue anything.
        // ⓘ [global] only. It is a GLOBAL state -- it gates every bridged pad --
        // so a per-controller checkbox misrepresented it, and the chord and the
        // page's own focus handle the normal cases anyway. This stays purely as
        // the way out when neither can be reached.
        const bool fromFile = device_config_bool("global", "config_mode", false);
        static bool lastFromFile = false;
        if (fromFile != lastFromFile) {
            lastFromFile = fromFile;
            set_config_mode(fromFile);
        }
    }

    // ⛔ Provisional and unconfirmed? Let go. The window never came forward.
    {
        const long long until = g_gateProvisionalUntil.load();
        if (until != 0 && chord_now_ms() > until) {
            g_gateProvisionalUntil.store(0);
            if (config_mode()) {
                device_log::input(device_log::msg()
                    << "config mode: no page took focus within 4s -- releasing"
                    << " so the pad is not stranded");
                set_config_mode(false);
            }
        }
    }

    // ⛔ GATE ONLY WHILE OUR WINDOW HAS THE KEYBOARD. Asked of Windows every
    // report, rather than trusting the page to notice it lost focus.
    //
    // ⚠️ Measured 2026-08-29: after being RAISED the window is visible and
    // reports focus it does not have -- the game still owns the keyboard, so
    // the gate stayed on and every keystroke went to the game as a remapped
    // button. Raising changes drawing order; it does not move input.
    // ⚠️ EDGE-TRIGGERED (2026-08-31): this was a 2-second heartbeat, and any
    // config session that left the flag set had it drumming into the log
    // indefinitely. Transitions speak; steady state is silent.
    //
    // ⭐⭐ AND NOT GATING MEANS THE PAD WORKS AS IT DOES IN A GAME (code review,
    // 2026-10-05). This returned here, before the bindings, so the game behind
    // got the raw pad with none of them, and every key the gate had down stayed
    // down. ➡️ Only the gate is skipped now; the bindings below run as they do
    // with the window closed. ⓘ What is held as the window drops behind is
    // swallowed until released, as on leaving the gate, so a press meant for
    // the page does not land in the game.
    // ⛔ ONLY A WINDOW THAT WAS IN FRONT DROPS BEHIND. The pad shortcut turns
    // config mode on before its window exists, and its own Options is passed
    // through, held, so the game pauses: swallowing there would cut that press
    // to one report. So the swallow is armed on gating -> not gating alone,
    // and the exchange makes exactly one report see that edge.
    static bool g_saidNotInFront = false;
    static std::atomic<bool> g_wasGating{false};
    const bool gating = config_mode() && ctm_ui_has_foreground();
    if (g_wasGating.exchange(gating) && !gating && config_mode()) {
        g_swallowGeneration.fetch_add(1);
    }
    if (config_mode() && !gating) {
        if (!g_saidNotInFront) {
            g_saidNotInFront = true;
            device_log::input(device_log::msg()
                << "config mode: our window is not in front -- not gating"
                << " (silent until that changes)");
        }
    } else if (g_saidNotInFront) {
        g_saidNotInFront = false;
        if (config_mode()) {
            device_log::input(device_log::msg()
                << "config mode: window is back in front -- gating again");
        }
    }

    // ⛔⛔ THE SWALLOW RUNS BEFORE THE GATE, not after (2026-09-03).
    //
    // ⚠️ It used to sit below the config-mode branch -- which RETURNS -- so in
    // config mode the swallow never ran at all. That is the mode where it
    // matters most: close the on-screen keyboard with Circle still held, and
    // the very next report reached the gate as a fresh press, which sent its
    // "back" key and threw you into the footer.
    //
    // ⓘ A held button is blanked until it is seen RELEASED. Whatever armed it
    // -- hide(), a keyboard close, a mode change -- gets the same protection,
    // and it has to be applied before anything can consume the report.
    uint32_t swallow = 0;
    {
        const uint32_t generation = g_swallowGeneration.load();
        std::lock_guard<std::mutex> lock(g_chordMutex);
        ChordPad &pad = g_chordPads[deviceKey];
        if (pad.swallowGeneration != generation) {
            pad.swallowGeneration = generation;
            pad.swallowMask = 0xffffffffu;
        }
        swallow = pad.swallowMask;
    }
    if (swallow != 0 && len > 10) {
        for (int i = 0; i < kButtonCount; ++i) {
            const uint32_t bit = 1u << i;
            if ((swallow & bit) == 0) continue;
            if (is_pressed(*layout, data, len, i)) {
                clear_button(*layout, data, len, i);
            } else {
                swallow &= ~bit;
            }
        }
        std::lock_guard<std::mutex> lock(g_chordMutex);
        g_chordPads[deviceKey].swallowMask = swallow;
    }

    if (gating) {
        // ⓘ Window Select's Alt goes with the gate: its keys go out without it.
        window_select_forget(deviceKey);
        // ⛔ BUILT HERE, not borrowed. `section` is not created until well
        // below this branch -- after the gate has already returned -- so
        // reaching for it compiled nowhere. ⓘ At the TOP, because the Square
        // reservation AND the mouse/keyboard exceptions both need it.
        const std::string gateSection = device_settings_section(kind, linkedConfig);

        uint8_t gateKeys[6] = {0, 0, 0, 0, 0, 0};
        size_t gateCount = 0;
        uint8_t gateMods = 0;

        // ⭐⭐ IN A TEXT BOX, SQUARE OPENS THE KEYBOARD (rhoquinn8217, 2026-09-03).
        //
        // ⛔ THE TRAP IT REMOVES: someone playing a game has Square bound to
        // something the game needs. They open this window to rename a config,
        // move into the name box -- and cannot type, because they have no
        // keyboard and Square is not bound to one. To get one they must edit
        // THAT config to add a keyboard binding, rename it, then remember to
        // undo the binding before going back to the game. A loop where the fix
        // requires changing the thing you came to change.
        //
        // ⭐ So Square is RESERVED here, exactly as Cross, Circle and the
        // shoulders already are: this window claims the buttons it needs to be
        // usable, and typing is one of them. ⓘ Narrow on purpose -- only in a
        // text box, only in this window. Outside the box Square toggles the
        // setting as it always has.
        //
        // ⓘ Pressing it again closes the keyboard, because the overlay owns
        // Square while it is up. One button, both directions.
        {
            const bool sq = is_pressed(*layout, data, len, kBtnFaceLeft);
            const bool fresh =
                !held_edges::exchange(held_edges::kGateSquare, deviceKey, kBtnFaceLeft, sq) && sq;

            if (ctm_rebind_editing_field()) {
                clear_button(*layout, data, len, kBtnFaceLeft);
                if (fresh) ctm_osk_toggle(gateSection, kBtnFaceLeft, 2);   // 2 = ours
            } else if (fresh) {
                // ⭐⭐ SAY WHY THE KEYBOARD DID NOT OPEN (rhoquinn8217,
                // 2026-09-03). ⛔ The presets bind Square to our keyboard, so
                // pressing it here and getting a TOGGLE instead looks like a
                // bug -- the person bound a keyboard and no keyboard appeared,
                // with nothing said.
                //
                // ⓘ Only when Square is actually bound to a keyboard. Someone
                // who bound it to something else is not expecting one and does
                // not need telling.
                // ⛔ ONCE PER VISIT, not once per press. Square IS the toggle
                // here, so saying this every time would bury the page in
                // notices while somebody edits. ⓘ The flag clears when the
                // window next takes focus, so the next visit says it again.
                const std::string sqCode =
                    device_config_str(gateSection.c_str(), "rebind_2");
                if (!g_saidKeyboardRefused && binding::osk_program_for(sqCode) >= 0) {
                    g_saidKeyboardRefused = true;
                    ctm_ui_notify(
                        "DS5-USBIP Virtual keyboard opens only while naming "
                        "a config -- renaming one, or naming a copy.");
                }
            }
        }

        for (const GateBinding &g : kConfigModeKeys) {
            // ⛔ Square and Triangle belong to the keyboard while a text box
            // has focus, where they are backspace and space; sending the
            // page's keys as well would do both. R3 is its size there.
            if ((g.standardIndex == kBtnFaceLeft || g.standardIndex == kBtnFaceUp ||
                 g.standardIndex == kBtnR3) &&
                ctm_rebind_editing_field()) continue;
            if (!gate_claims(g.standardIndex)) continue;
            const bool held = is_pressed(*layout, data, len, g.standardIndex);
            // ⛔ Cleared whether or not it is held, so a button released this
            // frame cannot leave a stale bit behind.
            clear_button(*layout, data, len, g.standardIndex);
            if (!held) continue;
            const KeyName *k = key_for(g.code);
            if (k != nullptr && k->usage != 0 && gateCount < 6) {
                gateKeys[gateCount++] = k->usage;
                // ⓘ Shift for Shift+Tab. The modifier rides in report byte 0
                // alongside the key, which is how a real keyboard sends it.
                gateMods = static_cast<uint8_t>(gateMods | g.modifier);
            }
        }

        // ⭐ THE QUICK CONFIG SWITCH'S STEPS (quick_switch_session.inl): KeyJ
        // for the next config, KeyK for the one before, a moment each, which
        // the page turns into a step of the wheel. In the same key set as the
        // buttons', so nothing else publishes this pad's keys.
        if (const char *qsKey = quick_switch_key(deviceKey)) {
            const KeyName *k = key_for(qsKey);
            if (k != nullptr && k->usage != 0 && gateCount < 6) {
                gateKeys[gateCount++] = k->usage;
                gateMods = static_cast<uint8_t>(gateMods | CTM_GATE_MODS);
            }
        }

        // ⭐ THE D-PAD'S APP SWITCHER'S ALT AND TAB (app_keys, above): Alt
        // alone (0x04), Shift with it for Shift+Tab. ⛔ And nothing of the
        // page's while Alt is down: its keys ride on Ctrl, Shift and Alt, and
        // would reach Windows' switcher too.
        if (appAlt) {
            gateCount = 0;
            gateMods = 0x04;
            if (appTab != 0) {
                const KeyName *tk = key_for("Tab");
                if (tk != nullptr && tk->usage != 0) gateKeys[gateCount++] = tk->usage;
                if (appTab < 0) gateMods = static_cast<uint8_t>(gateMods | 0x02);
            }
        }

        // ⓘ Verbose only. This fires on every press, and it was left on by
        // accident after the F13-F24 hunt -- which filled the log during normal
        // use with something nobody needs unless they are debugging the gate.
        // ⭐ EVERYTHING ELSE, once the buttons have been READ.
        //
        // ⛔ Sticks and triggers were still reaching the game, so "controllers
        // → page" was not true -- you could steer and shoot while adjusting
        // settings. If the pad is driving the page, nothing of it should drive
        // the game.
        //
        // ⚠️ AFTER the loop above, deliberately: wiping first would erase the
        // buttons before they were read, and nothing would ever register.
        //
        // ⓘ Sticks go to CENTRE, not zero: 0x80 on a DualSense, where zero is
        // full deflection, and 0 on an Xbox pad's signed axes. The layout knows.
        // ⛔⛔ READ THE BUTTONS BEFORE THE REPORT IS WIPED (2026-09-03).
        //
        // ⚠️ The blanking below clears a DualSense's byte 9, which carries L1,
        // R1, L2, R2, Create, Options, L3 and R3. The keyboard-and-mouse exception below
        // ran AFTER that, so is_pressed always answered false and the triggers
        // appeared to do nothing at all -- with no log line, because the log
        // was inside the same `if (pressed)`.
        //
        // ⓘ A snapshot rather than moving the exception: the blanking must
        // still happen, and it must happen before anything can forget to.
        bool gatePressed[kButtonCount] = {};
        for (int i = 0; i < kButtonCount; ++i) gatePressed[i] = is_pressed(*layout, data, len, i);

        // ⛔ AT THIS PAD'S OWN OFFSETS. These were five lines of DualSense
        // positions, which broke an Xbox report's header -- blank_to_rest()
        // says what that did and why a layout answers it.
        // ⓘ Options survives while the chord's own press is held -- otherwise
        // the button that triggered this would be eaten by it.
        blank_to_rest(*layout, data, len, pass_options_for(deviceKey));

        if (gateCount > 0 && ctm_verbose_logs()) {
            device_log::input(device_log::msg()
                << "config mode: sending " << gateCount << " key(s), first usage 0x"
                << std::hex << static_cast<int>(gateKeys[0]) << std::dec);
        }

        // ⓘ PER DEVICE. Every gated controller runs this on every report; one
        // shared last-writer-wins state made them cancel each other at report
        // rate, which is what "instant rapid fire with two pads" was.
        ctm_keyboard_device::set_state_for(deviceKey, gateMods, gateKeys, gateCount);

        // ⭐⭐ EXCEPT THE ON-SCREEN KEYBOARD (rhoquinn8217, 2026-09-03: "the
        // virtual keyboard is disabled" while the settings page is up).
        //
        // ⛔ The gate exists to stop a pad MIRRORING INTO A GAME. Opening a
        // keyboard cannot do that -- and the settings page is exactly where
        // someone needs one, to type a config name or a nickname.
        //
        // ⓘ Only for buttons the gate does not already claim, so nothing
        // fights: pressing a gate button still drives the page.
        uint8_t gateMouseButtons = 0;
        bool gateAnyMouse = false;
        bool gateGaveUpATrigger = false;

        for (int i = 0; i < kButtonCount; ++i) {
            bool claimed = false;
            for (const GateBinding &g : kConfigModeKeys) {
                if (g.standardIndex == i && gate_claims(i)) { claimed = true; break; }
            }
            if (claimed) {
                // ⓘ A trigger a tour has (gate_claims) that the config binds to
                // the mouse still has the mouse told it is up, or a click held as
                // the tour began would stay down (mouse_held.inl).
                if (i == kBtnL2 || i == kBtnR2) {
                    char ckn[32];
                    snprintf(ckn, sizeof(ckn), "rebind_%d", i);
                    if (mouse_action_for(device_config_str(gateSection.c_str(), ckn)) != kMouseNone) {
                        gateAnyMouse = true;
                    }
                }
                continue;
            }

            // ⛔⛔ A TRIGGER HANDED TO THE GESTURE IS NOT FIRED HERE EITHER.
            //
            // The note below says the triggers were never claimed by the gate,
            // which was true while a blanket return stopped all user rebinds.
            // It stopped being true when this loop learned mouse buttons, and
            // the suppression added for the same problem sits in the MAIN loop,
            // below the branch that returns before reaching it.
            //
            // ⚠️ So with the settings page in front, both clickers were live:
            // the gesture waiting for the break, and this firing on the pad's
            // digital bit within the first few percent of the travel. The
            // digital bit always won. rhoquinn8217, 2026-09-11: *"I'm barely
            // tapping the L2 and it's still registering a click"* -- and then
            // the observation that cracked it, *"the clicks are only
            // registering on the config window and nothing else"*, which is
            // exactly the scope of this branch.
            //
            // ⚠️ ONLY TO A GESTURE THAT CAN TAKE IT (2026-09-15). An Xbox pad's
            // triggers press by travel now, with no bit behind them, and the
            // gesture never runs for that pad -- so giving one up here would
            // leave its binding with nothing to fire it.
            // ⛔ AND ONLY WHILE THE SWITCH IS ON (2026-09-15). This asked whether
            // the key held any value, so "off" -- the page's default, saved like
            // any other choice -- gave the trigger up to a gesture that would
            // not take it, and nothing fired. steady_value_on is the gesture's
            // own test.
            if ((i == kBtnL2 || i == kBtnR2) && trigger_click_can_take(*layout) &&
                trigger_effect::steady_value_on(device_config_str(
                    gateSection.c_str(),
                    trigger_effect::steady_key(i == kBtnR2 ? "right" : "left").c_str()))) {
                gateGaveUpATrigger = true;
                continue;
            }


            char kn[32];
            snprintf(kn, sizeof(kn), "rebind_%d", i);
            const std::string c = device_config_str(gateSection.c_str(), kn);
            const int which = binding::osk_program_for(c);
            // ⓘ From the snapshot taken before the wipe, not from the report.
            const bool now = gatePressed[i];

            if (which >= 0) {
                const bool was = held_edges::exchange(held_edges::kGateOsk, deviceKey, i, now);
                if (now && !was) ctm_osk_toggle(gateSection, i, which);
                clear_button(*layout, data, len, i);
                continue;
            }

            // ⭐⭐ AND MOUSE BUTTONS AND THE WHEEL (rhoquinn8217, 2026-09-03).
            //
            // ⛔ Same reasoning that freed the cursor: a CLICK cannot mirror
            // into a game. It goes to whatever has focus -- our own settings
            // window, or a browser you deliberately clicked into. Gating it
            // protected nothing and left the pad unable to click on the very
            // page it was driving.
            //
            // ⓘ The triggers were never claimed by the gate anyway; they were
            // caught by the blanket return that stops ALL user rebinds.
            const MouseAction gma = mouse_action_for(c);
            if (gma != kMouseNone) {
                gateAnyMouse = true;      // bound, whether or not it is held
                if (gma == kMouseWheelUp || gma == kMouseWheelDown) {
                    const bool was = held_edges::exchange(held_edges::kGateWheel, deviceKey, i, now);
                    if (now && !was) {
                        ctm_mouse_device::add_wheel_for(deviceKey, gma == kMouseWheelUp ? 1 : -1);
                    }
                } else if (now) {
                    gateMouseButtons = static_cast<uint8_t>(
                        gateMouseButtons | (gma == kMouseLeft ? 0x01 :
                                            gma == kMouseRight ? 0x02 : 0x04));
                }
                clear_button(*layout, data, len, i);
            }
        }

        // ⓘ Published once, after the loop, so two buttons held together arrive
        // as one state rather than overwriting each other.
        //
        // ⛔ AND WHENEVER A MOUSE ACTION IS BOUND, not only while one is held --
        // otherwise releasing publishes nothing and the button stays down. The
        // main path does the same; copied rather than reasoned about afresh.
        //
        // ⓘ The virtual mouse has to be started, or the clicks go nowhere.
        // ⭐ Publish when we have an opinion, giving a trigger up included --
        // the same rule as the main path, and for the same reason: going
        // silent leaves whatever was last published held forever.
        // ⓘ PER DEVICE, like the keys above and for the same reason: every
        // gated pad publishes here on every report, and one shared level let a
        // pad at rest release another pad's click at report rate.
        if (gateAnyMouse || gateGaveUpATrigger) {
            ctm_mouse_device::set_buttons_for(deviceKey, gateMouseButtons);
        }
        if (gateAnyMouse) {
            ctm_gyro_mouse_ensure_mouse_started();
        }
        return;                       // ⭐ other user rebinds do not run here
    }

    // ⭐ Swallow anything still held from before the gate released. Each button
    // clears as it is let go, so the pad becomes live piece by piece rather than
    // all at once with a stale press in flight.

    const std::string section = device_settings_section(kind, linkedConfig);

    uint8_t modifiers = 0;
    uint8_t keys[6] = {0, 0, 0, 0, 0, 0};
    size_t keyCount = 0;
    bool anyBound = false;
    uint8_t mouseButtons = 0;
    bool anyMouse = false;
    // ⛔ A trigger handed to the gesture still counts as something we have an
    // opinion about. See where this is used, at the publish below.
    bool gaveUpATrigger = false;
    // ⭐⭐ BUTTONS THIS REPORT SHOULD GAIN (T-242 part A), pressed AFTER the
    // loop and not inside it.
    // ⛔ Inside would be a bug that only shows on some pairs: the loop clears
    // every bound button as it reaches it, so binding Cross -> Circle works
    // while Circle -> Cross does not -- index 0 is visited before index 1, and
    // the press would be wiped by the clear that follows it.
    bool pressAfter[kButtonCount];
    for (int i = 0; i < kButtonCount; ++i) pressAfter[i] = false;
    bool anyPressAfter = false;

    // ⭐ WINDOW SELECT (window_select.inl): this pad's, copied out and put back
    // after the loop, so nothing below is called holding its lock.
    const long long wsNow = now_ms();
    WindowSelectPad ws;
    {
        std::lock_guard<std::mutex> lock(g_windowSelectMutex);
        const auto found = g_windowSelect.find(deviceKey);
        if (found != g_windowSelect.end()) ws = found->second;
    }
    const bool wsAltBefore = ws.state.alt;
    // ⓘ The touchpad pressed in while Alt is held is a click, as a mouse
    // button bound to one is: it goes out first, Alt after (the touchpad's
    // own click is the touchpad mouse's, which this does not see).
    if (layout->touch.present && len >= touch_min_len(*layout)) {
        const bool touchNow = touch_pressed(*layout, data, len);
        if (touchNow && !ws.touchBefore && window_select::active(ws.state)) {
            window_select::other_press(ws.state, window_select::Other::Click, wsNow);
        }
        ws.touchBefore = touchNow;
    }
    // ⭐⭐ THE TV'S OVERLAY CHORD STEPS NOTHING (rhoquinn8217, 2026-12-16: *"In
    // Desktop mode, L1 and R1 window switch functionality should trigger on
    // button up rather than button down. This allows the overlay chord to be
    // pressed without switching windows when desktop mode is on."*). The
    // chord is L1, R1, Create and Options held together (aurora-tv's
    // QUIT_BUTTONS), and in Desktop Mode the TV reads a pad that is bridged
    // here, so this sees the chord as well. L1 and R1 go down first, and a
    // step taken as they went down opened Windows' picker on the PC.
    // ➡️ As the TV's own L1 and R1 do it (its lock_keys.c, LOCK_CHORD): a
    // Window Select button steps as it comes up (in the loop below), and once
    // all four are down together nothing steps, neither what is held then nor
    // anything pressed again, until all four are up.
    {
        const bool l1 = is_pressed(*layout, data, len, kBtnL1);
        const bool r1 = is_pressed(*layout, data, len, kBtnR1);
        const bool create = is_pressed(*layout, data, len, kBtnSelect);
        const bool options = is_pressed(*layout, data, len, kBtnStart);
        if (l1 && r1 && create && options) {
            ws.chord = true;
            ws.pending = 0;
        } else if (!l1 && !r1 && !create && !options) {
            ws.chord = false;
        }
    }
    // ⭐⭐ AND CREATE'S KEY GOES OUT AS CREATE COMES UP, in a config with
    // Window Select (rhoquinn8217, 2026-12-16: *"yes to Create's Tab"*).
    // default_windows_config binds Create to Tab, and Create goes down inside
    // the chord too: its Tab went out then, to the PC, where the TV's own
    // Create waits for its release and the chord drops it.
    // ➡️ So a key bound to Create waits while Create is held, goes out once
    // as Create comes up (a tap, ctm_keyboard_device::pulse_key), and the
    // chord drops it as it drops a step.
    // ⓘ Only in a config that binds a button to Window Select, so a Tab held
    // down in a game still holds. Only a key: a modifier alone is held for
    // what it modifies, and a click, the on-screen keyboard or a pad button
    // are no key. Not with rapid fire, which repeats a held button.
    const KeyName *createTap = nullptr;
    {
        char name[32];
        snprintf(name, sizeof(name), "rebind_%d", kBtnSelect);
        const std::string code = device_config_str(section.c_str(), name);
        snprintf(name, sizeof(name), "turbo_%d", kBtnSelect);
        const KeyName *k = nullptr;
        if (!code.empty() && device_config_int(section.c_str(), name, 0) <= 0 &&
            binding::pad_button_for(code) == binding::kNotAPadButton &&
            binding::osk_program_for(code) < 0 && mouse_action_for(code) == kMouseNone) {
            k = key_for(code);
        }
        for (int b = 0; k != nullptr && k->usage != 0 && b < kButtonCount; ++b) {
            snprintf(name, sizeof(name), "rebind_%d", b);
            if (window_select::step_of(device_config_str(section.c_str(), name)) != 0) {
                createTap = k;
                break;
            }
        }
    }

    for (int i = 0; i < kButtonCount; ++i) {
        // ⛔⛔ A TRIGGER BOUND THROUGH THE GESTURE IS NOT ALSO BOUND HERE.
        //
        // Two settings could bind one trigger and BOTH fired: this one on the
        // pad's own digital bit, early and untunable, and the gesture at a
        // depth it chooses with the cursor held still. Two presses per pull
        // (rhoquinn8217, 2026-09-10).
        //
        // ➡️ The gesture WINS, because it is a superset: it can do everything
        // this can, plus a depth and a drag. ⓘ Pointing them at one another as
        // two views of one value was considered and refused -- they are not
        // equivalent, and hiding that would be worse than choosing.
        // ⚠️ The key name comes from trigger_effect.inl, which both files can
        // see, so a rename cannot leave the two disagreeing.
        // ⚠️ And only where the gesture can take the trigger at all, asked the
        // way the gesture asks it -- the same test as config mode's, above.
        // ⛔ Including whether its switch is ON: a key set to "off" is still a
        // key, and treating it as on left the trigger firing nothing.
        if ((i == kBtnL2 || i == kBtnR2) && trigger_click_can_take(*layout) &&
            trigger_effect::steady_value_on(device_config_str(
                section.c_str(),
                trigger_effect::steady_key(i == kBtnR2 ? "right" : "left").c_str()))) {
            // ⛔⛔ AND THE MASK STILL HAS TO BE PUBLISHED. Skipping the button
            // here also skips the publish below, which is what LATCHES it: if
            // this trigger was the only mouse binding, anyMouse stays false,
            // set_buttons_for is never called again, and whatever this pad last
            // published is held forever. rhoquinn8217, 2026-09-11: *"click with
            // R2 is still sticking and won't unstick."*
            // ⓘ The comment on the gate path above had already worked out that
            // publishing only while something is HELD latches the release. This
            // is one step further out: publishing only while something is BOUND
            // latches it too, once a binding can be taken away mid-press.
            gaveUpATrigger = true;
            // ⓘ Window Select: the trigger's click goes out first, Alt after.
            {
                const uint32_t bit = 1u << i;
                const bool pulled = is_pressed(*layout, data, len, i);
                if (pulled && (ws.heldBefore & bit) == 0 && window_select::active(ws.state)) {
                    window_select::other_press(ws.state, window_select::Other::Click, wsNow);
                }
                if (pulled) ws.heldBefore |= bit; else ws.heldBefore &= ~bit;
            }
            continue;
        }

        char keyName[32];
        snprintf(keyName, sizeof(keyName), "rebind_%d", i);
        const std::string code = device_config_str(section.c_str(), keyName);

        char turboName[32];
        snprintf(turboName, sizeof(turboName), "turbo_%d", i);
        const int turboMs = device_config_int(section.c_str(), turboName, 0);

        if (code.empty() && turboMs <= 0) continue;
        anyBound = true;

        // ⓘ Diagnostic, behind rebind_debug. "Nothing happened" has three
        // causes that look identical: the setting never reached here, the
        // button was never seen as pressed, or the key never reached Windows.
        // This separates the first two; the third is the keyboard device's.
        if (device_config_bool(section.c_str(), "rebind_debug", false)) {
            // ⛔ ON CHANGE, not on a timer. A 500ms sample landed in the gaps
            // between presses and reported "not pressed" throughout -- which
            // looked like the button was never detected at all.
            static uint8_t lastBytes[3] = {0xff, 0xff, 0xff};
            if (data[8] != lastBytes[0] || data[9] != lastBytes[1] ||
                data[10] != lastBytes[2]) {
                lastBytes[0] = data[8]; lastBytes[1] = data[9]; lastBytes[2] = data[10];
                device_log::input(device_log::msg()
                    << "rebind " << i << " -> '" << code << "' turbo=" << turboMs
                    << " pressed=" << (is_pressed(*layout, data, len, i) ? "yes" : "no")
                    << "  bytes[8]=0x" << std::hex << static_cast<int>(data[8])
                    << " [9]=0x" << static_cast<int>(data[9])
                    << " [10]=0x" << static_cast<int>(data[10]) << std::dec);
            }
        }

        const bool held = is_pressed(*layout, data, len, i);

        // ⭐ Turbo alternates the button's own state when nothing is rebound,
        // and the KEY's state when something is. Independent settings, because
        // "rapid-fire Cross but keep it as Cross" is a normal thing to want.
        bool active = held;
        if (held && turboMs > 0) {
            std::lock_guard<std::mutex> lock(g_turboMutex);
            auto &st = g_turbo[{deviceKey, i}];
            const long long now = now_ms();
            if (st.nextFlipMs == 0) { st.phaseDown = true; st.nextFlipMs = now + turboMs; }
            else if (now >= st.nextFlipMs) { st.phaseDown = !st.phaseDown; st.nextFlipMs = now + turboMs; }
            active = st.phaseDown;
        } else if (!held && turboMs > 0) {
            std::lock_guard<std::mutex> lock(g_turboMutex);
            g_turbo.erase({deviceKey, i});
        }

        if (code.empty()) {
            // Turbo with no rebind: the button repeats itself.
            if (held && !active) clear_button(*layout, data, len, i);
            continue;
        }

        // ⛔ REPLACE. The button is cleared whether or not it is currently in
        // its turbo "down" phase -- the game must never see it at all, or a
        // rebind would double up with the original.
        // ⓘ An Edge's Fn too: a passthrough setting for it came and went the
        // same day (rhoquinn8217, 2026-11-07: "fn passthrough setting doesn't
        // seem necessary, Lets remove them.").
        clear_button(*layout, data, len, i);

        // ⭐ WINDOW SELECT (window_select.inl; rhoquinn8217, 2026-11-12, Desktop
        // Mode's hand-over). A button bound to WindowSelectBack or
        // WindowSelectNext steps Windows' picker, Alt held; while it is held,
        // another bound button's press acts by what it is bound to: Enter and
        // Escape held back while held (they picked or cancelled), anything that
        // lets Alt go waiting until Alt is up, the rest as ever.
        // ⭐ IT STEPS AS IT COMES UP, NOT AS IT GOES DOWN (rhoquinn8217,
        // 2026-12-16; the overlay chord, above the loop): pressed, it waits,
        // and let go, it steps, unless the chord was made in between.
        {
            const uint32_t bit = 1u << i;
            const bool press = held && (ws.heldBefore & bit) == 0;
            const bool release = !held && (ws.heldBefore & bit) != 0;
            if (held) ws.heldBefore |= bit; else ws.heldBefore &= ~bit;
            const int dir = window_select::step_of(code);
            if (dir != 0) {
                if (press && !ws.chord) ws.pending |= bit;
                if (release && (ws.pending & bit) != 0) {
                    ws.pending &= ~bit;
                    window_select::step(ws.state, dir, wsNow);
                }
                continue;
            }
            // ⭐ CREATE'S KEY, AS CREATE COMES UP (above the loop): pressed, it
            // waits, and let go, it goes out once, unless the chord was made in
            // between. With Windows' picker up, the release does what a bound
            // button's press does then: Enter picks and Escape cancels, neither
            // then sent; Tab and the arrows go out with Alt (Tab steps the
            // picker); anything else lets Alt go, and goes out once it is up.
            if (i == kBtnSelect && createTap != nullptr) {
                if (press && !ws.chord) ws.pending |= bit;
                if (release && (ws.pending & bit) != 0) {
                    ws.pending &= ~bit;
                    bool now = true;
                    if (window_select::active(ws.state)) {
                        const window_select::Other what = window_select::classify(code);
                        if (window_select::other_press(ws.state, what, wsNow)) {
                            now = false;
                        } else if (what == window_select::Other::LetGo) {
                            ws.waitForAlt |= bit;
                            now = false;
                        }
                    } else if (ws.state.alt) {
                        ws.waitForAlt |= bit;      // Alt on its way up: after it
                        now = false;
                    }
                    if (now) ctm_keyboard_device::pulse_key(createTap->modifier, createTap->usage);
                }
                if ((ws.waitForAlt & bit) != 0 && !ws.state.alt) {
                    ws.waitForAlt &= ~bit;
                    ctm_keyboard_device::pulse_key(createTap->modifier, createTap->usage);
                }
                continue;
            }
            // ⓘ Bound to something else now: a press it had waiting is no step.
            ws.pending &= ~bit;
            if (!held) {
                ws.holdBack &= ~bit;
                ws.waitForAlt &= ~bit;
            } else if (press && window_select::active(ws.state)) {
                const window_select::Other what = window_select::classify(code);
                if (window_select::other_press(ws.state, what, wsNow)) ws.holdBack |= bit;
                if (what == window_select::Other::LetGo) ws.waitForAlt |= bit;
            }
            if ((ws.holdBack & bit) != 0) continue;
            if ((ws.waitForAlt & bit) != 0) {
                if (ws.state.alt) continue;
                ws.waitForAlt &= ~bit;
            }
        }

        // ⭐⭐ A CONTROLLER BUTTON BECOMES ANOTHER CONTROLLER BUTTON
        // (T-242 part A). ⓘ First, because `button_` is an unambiguous prefix
        // and cannot collide with a key name, a mouse action or an opener.
        //
        // ⚠️ PREFIXED ON PURPOSE. The bare names -- `cross`, `x`, `a` -- are
        // what the gate takes, and they would be ambiguous here: `x` is both a
        // face button and a letter someone may want typed. The gate has no
        // keyboard to confuse it with; this does.
        // 🔗 `button_index_for` in button_layout.inl is the one vocabulary,
        // shared with `gyro_to_mouse_gate_button`.
        // ⓘ Read by binding_names.inl, which a touchpad gesture asks too.
        const int target = binding::pad_button_for(code);
        if (target != binding::kNotAPadButton) {
            // ⓘ An unknown name binds to nothing, like an unknown key name
            // below -- it must not fall through and be read as a keystroke.
            if (target >= 0 && active) {
                pressAfter[target] = true;
                anyPressAfter = true;
            }
            continue;
        }

        // ⭐ The on-screen keyboard, before the mouse and key paths: it is
        // neither, and like a wheel click it fires ONCE per press -- a toggle
        // repeated at 250Hz would open and close the keyboard continuously.
        // ⓘ 0 Steam, 1 Windows' osk.exe, 2 ours. ⛔ OSKeyboard is kept as an
        // alias for our own so configs written before the split keep working --
        // it was the only one that could mean anything else, and it meant
        // whatever osk_program said.
        const int oskWhich = binding::osk_program_for(code);
        if (oskWhich >= 0) {
            const bool wasHeld = held_edges::exchange(held_edges::kOsk, deviceKey, i, active);
            if (active && !wasHeld) ctm_osk_toggle(section, i, oskWhich);
            continue;
        }

        // ⭐ Mouse next: a wheel click is a DELTA, sent once per press, or the
        // page would scroll forever while the button was held.
        const MouseAction ma = mouse_action_for(code);
        if (ma != kMouseNone) {
            if (ma == kMouseWheelUp || ma == kMouseWheelDown) {
                const bool wasHeld = held_edges::exchange(held_edges::kWheel, deviceKey, i, active);
                if (active && !wasHeld) {
                    ctm_mouse_device::add_wheel_for(deviceKey, ma == kMouseWheelUp ? 1 : -1);
                }
            } else if (active) {
                mouseButtons = static_cast<uint8_t>(
                    mouseButtons | (ma == kMouseLeft ? 0x01 :
                                    ma == kMouseRight ? 0x02 : 0x04));
            }
            anyMouse = true;
            continue;
        }

        if (!active) continue;
        const KeyName *k = key_for(code);
        if (k == nullptr) continue;          // unknown name: bound to nothing
        // ⓘ Both halves of a name: a modifier's bit and a key's usage. Most
        // names have one; Win+Tab has both, and either alone would press half.
        modifiers = static_cast<uint8_t>(modifiers | k->modifier);
        if (k->usage != 0 && keyCount < 6) keys[keyCount++] = k->usage;
    }

    // ⭐ T-242 part A: now that every bound button has been cleared, the
    // report can be given the ones it should gain. ⓘ Nothing to undo on
    // release -- the next report arrives without the source held, so nothing
    // is collected and nothing is pressed.
    if (anyPressAfter) {
        for (int i = 0; i < kButtonCount; ++i) {
            if (pressAfter[i]) set_button(*layout, data, len, i);
        }
    }

    // ⭐ AND THE BUTTONS A TOUCHPAD GESTURE IS PRESSING (pad_press.inl): a tap
    // bound to a button, down for a moment, or the pad pressed in and bound to
    // one, down while a finger stays on it. After the loop for the same reason
    // as the block above: a press made inside it would be wiped by the clear
    // of a button visited later.
    // ⓘ They are not run through the remaps above. A gesture bound to Cross
    // presses Cross, whatever Cross itself is bound to.
    // ⓘ Nothing to undo: when the gesture lets go, or a tap's time is up, the
    // next report simply arrives without it.
    const uint32_t touchPressed = pad_press::shared().pressed(deviceKey, now_ms());
    for (int i = 0; touchPressed != 0 && i < kButtonCount; ++i) {
        if ((touchPressed & (1u << i)) != 0) set_button(*layout, data, len, i);
    }
    // ⭐ And the buttons a steady trigger is pressing (trigger_click.inl), for
    // the same reason and in the same place: a trigger bound to a pad button
    // presses it at the trigger's own depth (code review, 2026-10-05).
    const uint32_t triggerPressed = trigger_click_pad_buttons(deviceKey);
    for (int i = 0; triggerPressed != 0 && i < kButtonCount; ++i) {
        if ((triggerPressed & (1u << i)) != 0) set_button(*layout, data, len, i);
    }

    // ⭐ A CLICK ALT WAITS FOR, held back on the TV's route until Windows'
    // cursor has caught up with the TV's (mouse_route.inl): Alt goes up
    // kAfterClickMs after the click has gone, not after the press.
    if (ws.state.letGoAt != 0 && mouse_route::shared().windows_waiting(deviceKey) &&
        ws.state.letGoAt < wsNow + window_select::kAfterClickMs) {
        ws.state.letGoAt = wsNow + window_select::kAfterClickMs;
    }
    // ⭐ WINDOW SELECT'S ALT, AND ITS TAB OR ESC (window_select.inl), with what
    // the bindings hold, and its state put back for the next report.
    const window_select::Keys wsKeys = window_select::keys(ws.state, wsNow);
    if (wsKeys.alt) {
        modifiers = static_cast<uint8_t>(modifiers | 0x04);
        const KeyName *wk = wsKeys.key == window_select::kEscape ? key_for("Escape")
                          : wsKeys.key != window_select::kNone   ? key_for("Tab") : nullptr;
        if (wk != nullptr && wk->usage != 0 && keyCount < 6) keys[keyCount++] = wk->usage;
        if (wsKeys.key == window_select::kShiftTab) modifiers = static_cast<uint8_t>(modifiers | 0x02);
    }
    if (wsAltBefore != wsKeys.alt) {
        device_log::input(device_log::msg() << "window select: Alt " << (wsKeys.alt ? "down" : "up"));
    }
    {
        std::lock_guard<std::mutex> lock(g_windowSelectMutex);
        if (wsKeys.alt || ws.heldBefore != 0 || ws.pending != 0 || ws.chord ||
            ws.holdBack != 0 || ws.waitForAlt != 0 || ws.touchBefore) {
            g_windowSelect[deviceKey] = ws;
        } else {
            g_windowSelect.erase(deviceKey);
        }
    }

    // ⭐ THE D-PAD'S APP SWITCHER'S ALT AND TAB (app_keys, above), with what
    // the bindings hold. ⓘ Here as well as in the gate: Windows' switcher
    // takes the front from the window, and the gate lets go of the pad then.
    if (appAlt) {
        modifiers = static_cast<uint8_t>(modifiers | 0x04);
        if (appTab != 0) {
            const KeyName *tk = key_for("Tab");
            if (tk != nullptr && tk->usage != 0 && keyCount < 6) keys[keyCount++] = tk->usage;
            if (appTab < 0) modifiers = static_cast<uint8_t>(modifiers | 0x02);
        }
    }

    // ⭐ AND WHILE THIS PAD STILL HOLDS SOMETHING, bound or not (code review,
    // 2026-10-05). Publishing only while a binding exists left a key down for
    // good once its last binding was taken away mid-press, or when the gate's
    // keys were still down as the window dropped behind.
    if (anyBound || appAlt || wsKeys.alt || ctm_keyboard_device::holds_for(deviceKey)) {
        ctm_keyboard_device::set_state_for(deviceKey, modifiers, keys, keyCount);
    }
    // ⓘ This once ran only when something was bound to a mouse button, so a
    // controller with no mouse bindings never touched the mouse; the last note
    // below says why it runs on every report now.
    // ⭐ PUBLISH WHENEVER WE HAVE AN OPINION, which includes "this trigger is
    // not mine any more" -- that is precisely when the bit needs clearing.
    // ⓘ Starting the mouse is a separate question: a suppressed trigger may be
    // bound to a key, and trigger_click starts the mouse itself when it needs
    // one.
    // ⛔⛔ UNDER THIS PAD'S OWN KEY (rhoquinn8217, 2026-09-15). This was one
    // level every pad wrote whole, and every pad with a mouse binding publishes
    // on every report: with a DS4 and an Xbox pad bridged, the DS4 at rest
    // released the Xbox pad's held RT between its reports, and a drag became
    // *"double or multi clicking"*. Each pad's mask is kept apart now and the
    // mouse sends the union (mouse_held.inl).
    // ⭐ ON EVERY REPORT NOW (code review, 2026-10-05), for the reason the keys
    // above give: a mouse binding taken away mid-press left its button down.
    // ⓘ Safe for a pad with no mouse binding: the level is this pad's own and
    // the rebinder's alone, so "nothing" clears only what this wrote.
    ctm_mouse_device::set_buttons_for(deviceKey, mouseButtons);
    if (anyMouse || gaveUpATrigger) {
        if (device_config_bool(section.c_str(), "trigger_probe", false)) {
            static uint8_t lastPublished = 0xff;
            if (mouseButtons != lastPublished) {
                lastPublished = mouseButtons;
                device_log::input(device_log::msg()
                    << "[rebind-mouse] published=0x" << std::hex
                    << static_cast<int>(mouseButtons) << std::dec
                    << " anyMouse=" << (anyMouse ? 1 : 0)
                    << " gaveUpATrigger=" << (gaveUpATrigger ? 1 : 0));
            }
        }
    }
    if (anyMouse) {
        ctm_gyro_mouse_ensure_mouse_started();
    }
}

} // namespace ctm_rebind

// Defined out here for main.cpp's forward declaration -- device.inl calls this
// on the input path, and is included long before this file.
// ⭐ Nothing held right now may reach the game.
//
// ⛔ Called when the overlay closes. The button that closed it is STILL DOWN,
// and the very next report takes the ordinary path -- where a config that
// rebinds Cross to Enter would hand the app behind an Enter nobody pressed.
// rhoquinn8217 saw exactly that, 2026-09-02.
//
// ⓘ The mechanism already existed for leaving config mode, which has the same
// problem for the same reason.
void ctm_rebind_swallow_held()
{
    ctm_rebind::g_swallowGeneration.fetch_add(1);
}

void ctm_keyboard_forget_device(const void *deviceKey)
{
    ctm_keyboard_device::forget_device(deviceKey);
}

// ⓘ A pad going away takes its chord memory, its on-screen keyboard state and
// its held-button flags with it, so a later pad handed the same address starts
// clean.
void rebind_forget_pad(const void *deviceKey)
{
    ctm_rebind::forget_chord_pad(deviceKey);
    ctm_overlay::forget_device(deviceKey);
    held_edges::forget(deviceKey);
    // ⭐ And its quick switch state, its app switcher's Alt above all.
    quick_switch_forget_pad(deviceKey);
    // ⭐ And its Window Select's Alt.
    ctm_rebind::window_select_forget(deviceKey);
}

// ⓘ Whether Window Select holds Alt for this pad. A click it makes meanwhile
// goes to Windows even when its mouse goes to the TV (mouse_route.inl): Alt
// goes up 40 ms after the click, and the TV's way round is a network trip
// longer. ⓘ It waits there for Windows' cursor to catch up, and Alt with it.
bool window_select_alt_held(const void *deviceKey)
{
    std::lock_guard<std::mutex> lock(ctm_rebind::g_windowSelectMutex);
    const auto found = ctm_rebind::g_windowSelect.find(deviceKey);
    return found != ctm_rebind::g_windowSelect.end() && found->second.state.alt;
}

bool ctm_rebind_config_mode()
{
    return ctm_rebind::config_mode();
}

void ctm_rebind_clear_provisional()
{
    ctm_rebind::g_gateProvisionalUntil.store(0);
}

// ⭐ The gate as it is ACTUALLY APPLYING -- the flag AND our window being in
// front. Other input paths need the same answer the report path uses, or one of
// them keeps working while the rest are gated.
bool ctm_rebind_config_mode_effective()
{
    return ctm_rebind::config_mode() && ctm_ui_has_foreground();
}

// ⓘ No ctm_ prefix: new symbols of ours do not take one. 🔗 T-240.
const void *rebind_last_press_device()
{
    return ctm_rebind::last_press_device();
}

const char *rebind_last_press_layout()
{
    const ctm_rebind::Layout *l = ctm_rebind::g_lastPressLayout.load(std::memory_order_relaxed);
    return l != nullptr ? l->name : nullptr;
}

bool ctm_rebind_gate_hold()
{
    return ctm_rebind::gate_hold();
}

void ctm_rebind_set_gate_hold(bool hold)
{
    ctm_rebind::set_gate_hold(hold);
}

void ctm_rebind_set_config_mode(bool on)
{
    ctm_rebind::set_config_mode(on);
    // ⛔ A WINDOW THAT LOSES FOCUS IS NOT EDITING ANYTHING, whatever the page
    // last said (T-141). ⚠️ A window that closes abruptly never gets to send
    // `editing: false`, so the flag would latch on forever and the keyboard
    // would keep opening when it should refuse.
    // ⭐⭐ EITHER WAY, THE KEYBOARD CLOSES (T-141).
    // ⛔ NOT ON GAINING IT ANY MORE (rhoquinn8217, 2026-10-03: "I also don't
    // want the keyboard to close when the config window is opened"). The
    // keyboard stays up and keeps the pad until Circle closes it. Losing
    // focus still closes one that was opened FOR this window, to name a
    // config; one opened over a game is not this window's to close.
    //
    // **Losing** focus ends its warrant: it was allowed to open only because a
    // field in THIS window had focus.
    // **Gaining** focus closes it too (rhoquinn8217, 2026-09-03) -- bringing
    // the config window forward means you want to drive the PAGE, and the
    // keyboard would silently be holding the pad, which is the fault this
    // ticket exists for.
    //
    // ⓘ This runs only on a focus TRANSITION, so it cannot interrupt typing:
    // the window keeps focus throughout and no transition happens.
    // ⓘ hide() arms the swallow, so a trigger held across the close does not
    // arrive as a press nobody made.
    if (!on && ctm_overlay_opened_for_page()) ctm_overlay_hide();

    // ⓘ A fresh visit gets the explanation again.
    if (on) ctm_rebind::g_saidKeyboardRefused = false;

    if (!on) ctm_rebind::g_editingField.store(false, std::memory_order_relaxed);
}

// ⓘ Set by the page's `ui/field` message; read when deciding whether the
// on-screen keyboard may open.
void ctm_rebind_set_editing_field(bool on)
{
    ctm_rebind::g_editingField.store(on, std::memory_order_relaxed);
}

bool ctm_rebind_editing_field()
{
    return ctm_rebind::editing_field();
}

void ctm_ui_notify(const std::string &message)
{
    std::lock_guard<std::mutex> lock(ctm_rebind::g_noticeMutex);
    ctm_rebind::g_notice = message;
}

// ⛔ READING CLEARS IT, so a notice is delivered once and a missed reply does
// not queue bubbles.
std::string ctm_ui_take_notice()
{
    std::lock_guard<std::mutex> lock(ctm_rebind::g_noticeMutex);
    std::string out;
    out.swap(ctm_rebind::g_notice);
    return out;
}

void ctm_rebind_apply(const void *deviceKey,
                      const std::vector<unsigned char> &descriptor,
                      const std::string &linkedConfig,
                      uint8_t *data, size_t len)
{
    // ⭐ THE OVERLAY GETS FIRST REFUSAL, and only while it is up.
    //
    // ⓘ One line here on purpose: the deciding, the layout and the drawing all
    // live in overlay_window.inl. This file is the report path, not the place
    // to grow a second feature.
    //
    // ⛔ When it consumes the input, the game must see NOTHING -- so the report
    // is blanked rather than merely left alone. A keyboard on screen that lets
    // stray presses through to what is behind it is worse than no keyboard.
    // ⛔ BOTH OF THESE READ, AND WRITE, THE REPORT -- and neither is handed the
    // descriptor, so the layout is resolved here, at the one place that has both
    // the descriptor and the calls, and handed to them.
    //
    // ⓘ They used to be DualSense-only behind a guard: overlay_window.inl kept
    // its own copy of the DualSense bit table and blanked DualSense positions,
    // which on an Xbox GIP report land on the header, the sequence counter and
    // the length byte. ✅ Both read and write through the pad's layout now
    // (2026-09-15), so a DS4 or an Xbox pad types on the keyboard and moves
    // either window, and a pad with no layout is still left alone.
    const InputPad overlayPad = device_input_pad_for(descriptor);
    if (overlayPad.layout != nullptr) {
        const ctm_rebind::Layout &overlayLayout = *overlayPad.layout;
        if (ctm_overlay::handle_report(deviceKey, overlayLayout, data, len)) {
            ctm_overlay::blank_report(overlayLayout, data, len);
            return;
        }
    // ⭐ Options moves the settings page while it is up and in front, the way
    // it moves the keyboard (2026-09-08). ⓘ After the keyboard on purpose: if
    // both are showing, the keyboard has the pad, as it always has.
        if (config_move::handle_report(deviceKey, overlayLayout, data, len)) {
            ctm_overlay::blank_report(overlayLayout, data, len);
            // ⭐ AND THE REBINDER'S KEYS AND CLICKS LET GO (code review,
            // 2026-10-05). The rebinder is skipped while Options steers, so
            // whatever it had down stayed down: a d-pad held into the steer
            // kept its arrow key held, and Windows repeated it.
            // ⓘ Not for the keyboard above, which owns this pad's keys while
            // it is up.
            ctm_rebind::let_go(deviceKey);
            return;
        }
    }
    ctm_rebind::apply(deviceKey, descriptor, linkedConfig, data, len);
}
