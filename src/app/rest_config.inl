// REST routes for per-controller config.
//
// ⭐ THESE ARE ROUTES, NOT A SECOND SERVER. Everything about transport --
// listening, HTTP parsing, bearer auth, method-not-allowed, JSON escaping,
// error shape -- comes from rest.inl and is reused verbatim. A parallel HTTP
// server would have duplicated all of it and let the two drift apart.
//
// WHY THESE ENDPOINTS. The existing REST surface is status, sessions and
// restart -- session control, which the TV's line protocol already does. It
// touches ctm-device-config.txt not at all. These are the endpoints with a
// user: a web app that manages controller configs, which is the thing the API
// was wanted for.
//
// ⭐ A DEVICE MAY BE NAMED WHEREVER A SERIAL OR KIND IS NEEDED, so a UI can
// work entirely in terms of the controllers it just listed and never show a
// person a MAC address.

#pragma once

// Provided by rest_config_sessions.inl, which is included after agent.inl --
// same split, and for the same reason, as collect_bridge_session_snapshots().
struct RestDeviceView {
    std::string ordinal;        // "ds5_3" -- monotonic, never reused
    std::string nickname;       // "Titan" -- for people; never a handle
    std::string kind;
    std::string serial;
    std::string linkedConfig;   // "" = shared [kind] section
    bool ready = false;         // false = still starting or tearing down
    std::string product;        // the device's own name, from the TV at HELLO
    std::string deviceType;     // "controller", "keyboard", "mouse" or ""
    std::string tvAddress;      // the address its TV asked for the bridge from, or ""
    std::string link;           // "USB" or "BT" by the TV's HELLO, or ""
    // ⛔ -1 is "the pad did not say", which is NOT zero percent: a flat pad and
    // a pad with no battery byte are opposite facts and must not share a value
    // (T-195). A kind with nothing to report carries no field at all.
    int         batteryPercent = -1;   // 0 to 100, or -1
    std::string batteryState;          // "charging", "full", "discharging" or ""
    // ⭐⭐ WHAT THIS DEVICE CAN ACTUALLY USE (T-227). A setting it has no
    // hardware for is worse than absent: it reads as broken when it does
    // nothing. The page drops the whole section rather than greying rows.
    //
    // ⓘ Read from the pad's LAYOUT, which already carries the answer --
    // `motion.present` and `touch.present` in button_layout.inl -- so nothing
    // new is being detected here.
    //
    // ⚠️ DEFAULTS ARE ALL TRUE, and deliberately: a device whose layout is
    // unknown gets every section. A false hide costs someone a feature they
    // own and cannot find; a false show costs one dead row.
    bool hasAudio = true;      // the pad speaker, the headset jack, echo cancel
    bool hasRumbleGains = true; // the rumble dials, on a DualSense's report or a DS4's
    bool hasTouchpad = true;
    bool hasGyro = true;
    // ⭐ The DualSense Edge's Fn and back buttons (device_capabilities.inl).
    bool hasEdgeButtons = true;
    // ⭐ Its own settings' section (controller_settings.inl), empty for a device
    // that is not a controller: the page's gear and settings window.
    std::string controllerSection;
    // ⭐ THE POLLING RATE (usbip/input_pace.inl): the reports a second Windows
    // is getting now, and arriving from the TV, which differ only under a
    // limit; whether a limit can apply at all, a controller's and never a
    // keyboard's or a mouse's; and the limit its settings set, as written and
    // as applied.
    int inputRateHz = 0;
    int arrivalRateHz = 0;
    bool takesRateLimit = false;
    std::string pollingRate;    // the controller's own limit; "" for Real time
    int rateLimitHz = 0;        // 0 is none
};
static std::vector<RestDeviceView> rest_collect_devices();
static bool rest_link_device(const std::string &ordinal, const std::string &configName,
                             std::string *error);
static bool rest_set_polling_rate(const std::string &ordinal, const std::string &value,
                                  std::string *error);
static bool rest_find_device(const std::string &ordinal, RestDeviceView *out);
static bool rest_controller_section(const std::string &ordinal, std::string *section);
static std::string rest_controller_settings_json(const std::string &ordinal, const std::string &section);
static void rest_apply_controller_settings(const std::string &ordinal);
static void rest_device_tag_written(const std::string &ordinal, const std::string &section,
                                    const std::string &modeBefore, const std::string &customBefore);
static void rest_device_tags_settle(const std::string &ordinal);

// The name the shared section answers to in the API. Reserved, so a real config
// cannot take it -- see config_store::valid_name().
static const char *kSharedName = "shared";

static std::string rest_device_json(const RestDeviceView &d)
{
    std::string out = "{\"ordinal\":\"" + rest_json_escape(d.ordinal) + "\"";
    out += ",\"nickname\":\"" + rest_json_escape(d.nickname) + "\"";
    out += ",\"kind\":\"" + rest_json_escape(d.kind) + "\"";
    out += ",\"serial\":\"" + rest_json_escape(d.serial) + "\"";
    out += ",\"linked_config\":\"" + rest_json_escape(d.linkedConfig) + "\"";
    // ⚠️ linked_config is "" for an unlinked device, which reads as "nothing
    // applies" and is wrong: it is reading the shared section. `reads` says so.
    out += ",\"reads\":\"" +
           rest_json_escape(d.linkedConfig.empty() ? std::string(kSharedName) : d.linkedConfig) +
           "\"";
    out += ",\"ready\":" + std::string(d.ready ? "true" : "false");
    // ⭐ What the page names a device by when its kind is not one it knows:
    // the model name, then the type, and the raw kind only last
    // (rhoquinn8217, 2026-09-13: never "hid" where anything better is known).
    out += ",\"product\":\"" + rest_json_escape(d.product) + "\"";
    out += ",\"device_type\":\"" + rest_json_escape(d.deviceType) + "\"";
    // ⭐ What the device is LISTED by, worked out here and nowhere else
    // (device_names.inl). The page shows this, and the tray icon's menu shows
    // the same words because it asks the same function.
    out += ",\"label\":\"" +
           rest_json_escape(device_names::label(d.kind, d.product, d.deviceType, d.link)) + "\"";
    // ⭐ Only when the pad actually said. Absent means the page draws nothing;
    // it must never be able to read a missing battery as an empty one.
    if (d.batteryPercent >= 0) {
        out += ",\"battery_percent\":" + std::to_string(d.batteryPercent);
        out += ",\"battery_state\":\"" + rest_json_escape(d.batteryState) + "\"";
    }
    // ⭐ T-227: what this device can use, so the page can drop a section it has
    // no hardware for. ⓘ Always written, never omitted -- a MISSING key would
    // have to mean "true" for older pages and "unknown" for new ones at once.
    out += ",\"has_audio\":" + std::string(d.hasAudio ? "true" : "false");
    out += ",\"has_rumble_gains\":" + std::string(d.hasRumbleGains ? "true" : "false");
    out += ",\"has_touchpad\":" + std::string(d.hasTouchpad ? "true" : "false");
    out += ",\"has_gyro\":" + std::string(d.hasGyro ? "true" : "false");
    out += ",\"has_edge_buttons\":" + std::string(d.hasEdgeButtons ? "true" : "false");
    // ⭐ Whether it has settings of its own (a controller), and whether they are
    // kept in its file or for this bridge alone (controller_settings.inl).
    out += ",\"has_settings\":" + std::string(d.controllerSection.empty() ? "false" : "true");
    // ⭐ What its device tag is by its type, by its serial and by its address
    // (device_tag_rule.inl), for the settings window's Preview: the same
    // words the agent names it by. ⓘ "" for a serial or an address it has
    // none of.
    if (!d.controllerSection.empty()) {
        out += ",\"tag_type\":\"" +
               rest_json_escape(device_tag::type_name(device_names::model_for_kind(d.kind), d.product,
                                                      d.deviceType)) + "\"";
        out += ",\"tag_serial\":\"" +
               rest_json_escape(device_tag::serial_tag(config_store::normalise_serial(d.serial))) + "\"";
        out += ",\"tag_ip\":\"" + rest_json_escape(device_tag::ip_tag(d.tvAddress)) + "\"";
    }
    out += ",\"settings_kept\":" +
           std::string(controller_settings::is_kept_section(d.controllerSection) ? "true" : "false");
    // ⭐ The polling rate column, Advanced only on the page.
    out += ",\"input_rate_hz\":" + std::to_string(d.inputRateHz);
    out += ",\"arrival_rate_hz\":" + std::to_string(d.arrivalRateHz);
    out += ",\"takes_rate_limit\":" + std::string(d.takesRateLimit ? "true" : "false");
    out += ",\"polling_rate\":\"" + rest_json_escape(d.pollingRate) + "\"";
    out += ",\"rate_limit_hz\":" + std::to_string(d.rateLimitHz);
    out += ",\"supports_config\":" +
           std::string(config_store::kind_supports_config(d.kind) ? "true" : "false") + "}";
    return out;
}

static std::string rest_devices_json()
{
    std::string out = "{\"devices\":[";
    bool first = true;
    for (const RestDeviceView &d : rest_collect_devices()) {
        if (!first) out += ",";
        first = false;
        out += rest_device_json(d);
    }
    // ⭐ The REAL gate state, alongside the devices the page already polls.
    //
    // ⛔ The page cannot read this from the config file: the endpoints set the
    // flag directly and never write to disk, so a ticked or unticked box there
    // says nothing about what is actually happening. A checkbox that lies is
    // worse than no checkbox.
    // ⛔ THE EFFECTIVE GATE, not the flag.
    //
    // Measured 2026-08-29: with the window behind, the flag was on and the
    // footer read "controllers to page" -- while the agent was NOT gating,
    // because it checks the foreground on every report. The footer said one
    // thing and the pad did another.
    //
    // ⭐ Reporting what is actually happening also fixes the ungated warning for
    // free: it keys off this, so it stops firing in a state where nothing is
    // gated anyway.
    out += "],\"config_mode\":";
    out += (ctm_rebind_config_mode() && ctm_ui_has_foreground()) ? "true" : "false";
    // ⭐ Which window the agent considers current. A page carrying a different
    // token is stale.
    out += ",\"ui_token\":\"" + rest_json_escape(ctm_open_ui::current_ui_token()) + "\"";
    // ⓘ Constant for this listener run; the page keeps its remembered place
    // only while this value is unchanged.
    out += ",\"run_id\":\"" + rest_json_escape(ctm_open_ui::agent_run_id()) + "\"";
    out += ",\"gate_hold\":";
    out += ctm_rebind_gate_hold() ? "true" : "false";
    return out + "}";
}

static std::string rest_config_json(const config_store::ConfigFile &cfg,
                                    const std::vector<RestDeviceView> &devices)
{
    // ⛔ No "kind" (2026-09-12). A config is not tied to a controller type, and
    // a field saying which one it was for would invite a UI to filter on it.
    std::string out = "{\"name\":\"" + rest_json_escape(cfg.name) + "\"";
    out += ",\"auto_link\":[";
    for (size_t i = 0; i < cfg.autoLink.size(); ++i) {
        if (i) out += ",";
        out += "\"" + rest_json_escape(cfg.autoLink[i]) + "\"";
    }
    // Which live devices currently read this config. Makes the consequence of
    // archiving visible before anyone does it.
    out += "],\"linked_by\":[";
    bool first = true;
    for (const RestDeviceView &d : devices) {
        if (config_store::lower(d.linkedConfig) != config_store::lower(cfg.name)) continue;
        if (!first) out += ",";
        first = false;
        out += "\"" + rest_json_escape(d.ordinal) + "\"";
    }
    return out + "]}";
}

// ⭐ THE SHARED SECTION, EXPOSED AS A CONFIG BUT READ-ONLY.
//
// Every device with no link reads ctm-device-config.txt's [ds5] block. That is
// long-standing behaviour and stays -- for a single-controller setup it is the
// whole feature, and create-and-link is a lot of ceremony to change one volume.
//
// ⚠️ But it applies to EVERYTHING, silently. A stale value there attenuated
// every controller in this project for an evening while the API cheerfully
// reported "linked_config": "" -- which reads as "nothing applies" and actually
// means "reading whatever is in that file".
//
// So it is listed like any other config and its settings are readable, but the
// API refuses to WRITE it: a change that affects every device should be a
// deliberate hand edit, not something a UI can do by accident.
//
// ⛔⛔ AND IT IS SEVERAL SECTIONS, NOT ONE (code review, 2026-10-05). This
// served [ds5] alone and listed EVERY unlinked device as reading it; the rules
// that replace that are in rest_shared_section.inl, with their tests. Each
// section now comes with the devices that really read it, under `sections`;
// the top level is one of them, [ds5] unless the request names another kind
// (`?kind=ds4`, a session kind or a section name).
#include "rest_shared_section.inl"

// "linked_by" and "settings" for one shared section. The caller holds
// g_device_config_mutex.
static std::string rest_shared_section_body(const std::vector<RestDeviceView> &devices,
                                            const std::string &section)
{
    std::string out = "\"linked_by\":[";
    bool first = true;
    for (const RestDeviceView &d : devices) {
        if (!rest_shared::reads_section(d.linkedConfig, d.kind, section)) continue;
        if (!first) out += ",";
        first = false;
        out += "\"" + rest_json_escape(d.ordinal) + "\"";
    }
    out += "],\"settings\":{";
    auto it = g_device_config.find(section);
    bool firstKey = true;
    if (it != g_device_config.end()) {
        for (const auto &entry : it->second) {
            if (!firstKey) out += ",";
            firstKey = false;
            out += "\"" + rest_json_escape(entry.first) + "\":\"" +
                   rest_json_escape(entry.second) + "\"";
        }
    }
    return out + "}";
}

static std::string rest_shared_json(const std::vector<RestDeviceView> &devices,
                                    const std::string &section = "ds5")
{
    std::string out = "{\"name\":\"shared\",\"kind\":\"" + rest_json_escape(section) +
                      "\",\"read_only\":true";
    out += ",\"note\":\"Applies to every device with no config linked, each kind "
           "reading its own section. Edit ctm-device-config.txt by hand.\"";
    out += ",\"auto_link\":[]";
    {
        // ⭐ RELOAD, do not trust the cache.
        //
        // Everything else reads settings through the cached table, which the
        // file watcher refreshes on save -- correct, and fast enough for a path
        // that runs 250 times a second.
        //
        // ⛔ This endpoint must not. Its entire job is answering "what is
        // actually in effect right now", and it was caught on 2026-08-21
        // reporting speaker_volume=33 from a file that had already been
        // emptied: the watcher's debounce had not yet fired. A diagnostic that
        // can itself be stale is worse than no diagnostic, because it is
        // believed. This is a human-paced call -- rereading a small file costs
        // nothing next to being wrong.
        // ⚠️ ERASE FIRST, which the reload does: loading alone only INSERTS,
        // so it would keep a key that had been DELETED from the file. That
        // is precisely the case this fix exists for: an emptied file still
        // reporting speaker_volume=33. Only the sections this file owns are
        // dropped; the "cfg:" sections belong to config_store.
        // ⭐ And the file is read before the input lock is taken, not under it
        // (code review, 2026-10-05): this runs on every page poll.
        device_config_reload_shared();
        std::lock_guard<std::mutex> lock(g_device_config_mutex);

        out += "," + rest_shared_section_body(devices, section);
        out += ",\"sections\":{";
        bool firstSection = true;
        for (const char *name : rest_shared::kSections) {
            if (!firstSection) out += ",";
            firstSection = false;
            out += "\"" + std::string(name) + "\":{" +
                   rest_shared_section_body(devices, name) + "}";
        }
        out += "}";
    }
    return out + "}";
}

static std::string rest_configs_json()
{
    // ⛔ SCAN DISK FIRST, the same as the detail endpoint below.
    //
    // Without it this answered from whatever happened to be loaded, and at
    // startup that is nothing but the shared section -- the config files are
    // only read when a device bridges. So a page opened alongside the listener
    // was told there were no configs, correctly reported it, and looked like a
    // bug in the page. Measured 2026-08-25.
    //
    // Cheap: the files are tiny and this is a human-paced call.
    config_store::reload_all();

    const std::vector<RestDeviceView> devices = rest_collect_devices();
    std::string out = "{\"configs\":[";
    bool first = false;
    out += rest_shared_json(devices);              // always first, always present
    for (const config_store::ConfigFile &cfg : config_store::list_configs()) {
        if (!first) out += ",";
        first = false;
        out += rest_config_json(cfg, devices);
    }
    return out + "]}";
}

// One config with its settings as currently loaded.
static std::string rest_config_detail_json(const config_store::ConfigFile &cfg)
{
    const std::string section = config_store::config_section(cfg.name);
    std::string out = rest_config_json(cfg, rest_collect_devices());
    out.pop_back();                                   // drop the closing brace
    out += ",\"settings\":{";
    // ⭐ Reload from disk first, for the same reason as the shared endpoint:
    // this answers "what is in this config right now", and a hand edit that
    // the watcher has not yet noticed would otherwise be invisible. Cheap --
    // these files are tiny and this is a human-paced call.
    config_store::reload_all();
    {
        std::lock_guard<std::mutex> lock(g_device_config_mutex);
        if (!g_device_config_loaded) {
            device_config_load_locked();
        }
        auto it = g_device_config.find(section);
        bool first = true;
        if (it != g_device_config.end()) {
            for (const auto &entry : it->second) {
                if (!first) out += ",";
                first = false;
                out += "\"" + rest_json_escape(entry.first) + "\":\"" +
                       rest_json_escape(entry.second) + "\"";
            }
        }
    }
    return out + "}}";
}

// ⭐ Describes every setting a UI can offer: type, range, choices, and a line
// of help. The agent does NOT enforce this list -- a hand-written key still
// works -- so it is descriptive, not a schema. It exists so a web app can
// build its own form without hard-coding what this fork happens to support.
static std::string rest_keys_json()
{
    // ⛔ TWO LITERALS, JOINED AT RUNTIME. MSVC caps a single string literal at
    // 16,380 bytes -- NOT the 65,535 quoted elsewhere -- and this list crossed
    // it on 2026-08-31 when the stick keys landed -- "string too big, trailing characters truncated", which would
    // have shipped a keys list cut off mid-entry and a settings page missing
    // whatever came after the cut. Same limit build.ps1 already works around
    // for the embedded page, which is why that one is a byte array.
    //
    // ⚠️ Three pieces, split at structural boundaries -- buttons, pointer
    // settings, key names -- so each stays a whole readable thing. Two pieces
    // left under 400 bytes of headroom, which two more keys would have eaten,
    // and the failure is a silently truncated list rather than a loud error at
    // the point of use. Split again at the next boundary if one nears 16,000.
    // ⛔ CUSTOM DELIMITER, and it is load-bearing. A default raw string ends at
    // the first `)"` -- so a help line reading "...held down)" or a button
    // named "(A)" TERMINATES THE LITERAL EARLY, and the compiler then fails
    // somewhere unrelated. Both happened on 2026-09-01. With CTMKEYS the text
    // can contain anything except that exact delimiter.
    const std::string settings = R"CTMKEYS({"keys":[
{"key":"rebind_debug","type":"bool","default":false,"help":"Logs what each bound button is doing, twice a second: whether it was seen as pressed, and the raw button bytes. For working out why a rebind does nothing."},
{"key":"rebind_0","type":"string","name":"(✕) | (A)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_0","type":"int","min":0,"max":1000,"name":"(✕) | (A)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_1","type":"string","name":"(○) | (B)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_1","type":"int","min":0,"max":1000,"name":"(○) | (B)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_2","type":"string","name":"(□) | (X)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_2","type":"int","min":0,"max":1000,"name":"(□) | (X)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_3","type":"string","name":"(△) | (Y)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_3","type":"int","min":0,"max":1000,"name":"(△) | (Y)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_4","type":"string","name":"(L1) | (LB)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_4","type":"int","min":0,"max":1000,"name":"(L1) | (LB)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_5","type":"string","name":"(R1) | (RB)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_5","type":"int","min":0,"max":1000,"name":"(R1) | (RB)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_8","type":"string","name":"(Create) | (Select)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_8","type":"int","min":0,"max":1000,"name":"(Create) | (Select)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_9","type":"string","name":"(Options) | (Start)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_9","type":"int","min":0,"max":1000,"name":"(Options) | (Start)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_10","type":"string","name":"(L3)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_10","type":"int","min":0,"max":1000,"name":"(L3)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_11","type":"string","name":"(R3)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_11","type":"int","min":0,"max":1000,"name":"(R3)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_12","type":"string","name":"(↑)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_12","type":"int","min":0,"max":1000,"name":"(↑)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_13","type":"string","name":"(↓)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_13","type":"int","min":0,"max":1000,"name":"(↓)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_14","type":"string","name":"(←)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_14","type":"int","min":0,"max":1000,"name":"(←)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_15","type":"string","name":"(→)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_15","type":"int","min":0,"max":1000,"name":"(→)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_16","type":"string","name":"(PS) | (Home)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_16","type":"int","min":0,"max":1000,"name":"(PS) | (Home)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"rebind_17","type":"string","name":"(Fn left)","default":"","help":"Rebind button to keyboard key or mouse action. Warning: profile switching with Fn can't be turned off, and fires this rebind too."},
{"key":"rebind_18","type":"string","name":"(Fn right)","default":"","help":"Rebind button to keyboard key or mouse action. Warning: profile switching with Fn can't be turned off, and fires this rebind too."},
{"key":"rebind_19","type":"string","name":"(back left)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"rebind_20","type":"string","name":"(back right)","default":"","help":"Rebind button to keyboard key or mouse action"},
)CTMKEYS";
    // The button rebinds and turbos are the bulk of the list, so they are
    // their own piece -- the next-largest structural boundary after the key
    // names.
    const std::string pointers = R"CTMKEYS(
{"key":"right_stick_mode","type":"choice","choices":["off","mouse","scroll"],"default":"off","help":"What the RIGHT stick does. Off leaves it a stick. Mouse moves the cursor. Scroll scrolls, pushed up or down. A stick can only do one of these at a time, which is why this is one setting and not several."},
{"key":"right_stick_no_passthrough","type":"bool","default":false,"help":"Turn this on together with the right stick mode above, so that stick moves only the cursor and nothing else can read it. Leave it off and the game reads it as a stick as well, so you get both at once -- the game steering or walking AND the cursor moving. The left stick is untouched."},
{"key":"right_stick_gate","type":"choice","choices":["always","L2","R2","L1","R1","touchpad","!touchpad","touchpad_click","PS"],"default":"always","help":"What must be held for the RIGHT stick to do its job. Always means whenever it is set. The gate belongs to the stick, not to the job, so it applies whether that stick points or scrolls."},
{"key": "right_stick_mouse_speed", "type": "int", "min": 50, "max": 5000, "default": 1200, "help": "Cursor pixels per second at full stick deflection. Time-based, so the speed does not change with the controller's report rate."},
{"key": "right_stick_mouse_deadzone", "type": "int", "min": 0, "max": 50, "default": 15, "help": "Percent of stick travel ignored around the centre, so a resting stick does not drift the cursor. Movement grows from zero at the edge of it rather than jumping."},
{"key": "right_stick_mouse_curve", "type": "choice", "choices": ["linear", "quadratic", "cubic", "sqrt"], "default": "quadratic", "help": "How deflection maps to speed. Linear is direct. Quadratic slows the low end for precision. Cubic slows it further, so small pushes are very fine and the edge is still fast. Sqrt is quick from the first push, as the TV moves its own pointer."},
{"key": "right_stick_mouse_invert", "type": "int", "min": 0, "max": 3, "default": 0, "help": "1 inverts horizontal, 2 inverts vertical, 3 inverts both."},
{"key": "right_stick_scroll_speed", "type": "int", "min": 1, "max": 60, "default": 10, "help": "Wheel clicks per second at full push. Time-based, so it does not change with the controller's report rate."},
{"key": "right_stick_scroll_deadzone", "type": "int", "min": 0, "max": 60, "default": 25, "help": "Percent of stick travel ignored around the centre. Larger than the cursor's by default, so a stick used for aiming does not scroll by accident."},
{"key": "right_stick_scroll_natural", "type": "bool", "default": false, "help": "Scroll direction. Off: pushing up scrolls the content up, like a wheel. On: inverted, the phone convention."},
{"key":"left_stick_mode","type":"choice","choices":["off","mouse","scroll"],"default":"off","help":"What the LEFT stick does. Off leaves it a stick -- which for most games is movement, so think before spending it. With BOTH sticks set to mouse, whichever is pushed further drives, so either hand can take the cursor while the other is busy."},
{"key":"left_stick_no_passthrough","type":"bool","default":false,"help":"Turn this on together with the left stick mode above, so that stick moves only the cursor and nothing else can read it. Leave it off and the game reads it as a stick as well. The right stick is untouched."},
{"key":"left_stick_gate","type":"choice","choices":["always","L2","R2","L1","R1","touchpad","!touchpad","touchpad_click","PS"],"default":"always","help":"What must be held for the LEFT stick to do its job. Always means whenever it is set."},
{"key": "left_stick_mouse_speed", "type": "int", "min": 50, "max": 5000, "default": 1200, "help": "Cursor pixels per second at full stick deflection. Time-based, so the speed does not change with the controller's report rate."},
{"key": "left_stick_mouse_deadzone", "type": "int", "min": 0, "max": 50, "default": 15, "help": "Percent of stick travel ignored around the centre, so a resting stick does not drift the cursor. Movement grows from zero at the edge of it rather than jumping."},
{"key": "left_stick_mouse_curve", "type": "choice", "choices": ["linear", "quadratic", "cubic", "sqrt"], "default": "quadratic", "help": "How deflection maps to speed. Linear is direct. Quadratic slows the low end for precision. Cubic slows it further, so small pushes are very fine and the edge is still fast. Sqrt is quick from the first push, as the TV moves its own pointer."},
{"key": "left_stick_mouse_invert", "type": "int", "min": 0, "max": 3, "default": 0, "help": "1 inverts horizontal, 2 inverts vertical, 3 inverts both."},
{"key": "left_stick_scroll_speed", "type": "int", "min": 1, "max": 60, "default": 10, "help": "Wheel clicks per second at full push. Time-based, so it does not change with the controller's report rate."},
{"key": "left_stick_scroll_deadzone", "type": "int", "min": 0, "max": 60, "default": 25, "help": "Percent of stick travel ignored around the centre. Larger than the cursor's by default, so a stick used for aiming does not scroll by accident."},
{"key": "left_stick_scroll_natural", "type": "bool", "default": false, "help": "Scroll direction. Off: pushing up scrolls the content up, like a wheel. On: inverted, the phone convention."},
{"key":"touchpad_no_passthrough","type":"bool","default":false,"help":"Turn this on together with the touchpad mouse settings below, so a finger on the touchpad moves only the cursor and nothing else can read the touchpad. Leave it off and, in a game that responds to the touchpad, you get both at once -- the game reacting to your finger AND the cursor moving."},
{"key":"touchpad_to_mouse_gate","type":"choice","choices":["always","L2","R2","L1","R1","touchpad_click","PS"],"default":"always","help":"What must be held for the touchpad to move the cursor, scroll or tap. Blank means always -- the touchpad settings have their own switches, so an absent gate is not off."},
{"key":"touchpad_to_mouse","type":"bool","default":false,"help":"One finger on the touchpad moves the cursor, laptop-trackpad style. Relative: lift and reposition without the cursor jumping. Feeds the same virtual mouse as gyro."},
{"key":"touchpad_mouse_speed","type":"int","min":1,"max":400,"default":100,"help":"Touchpad cursor speed, percent. At 100 a full-pad swipe crosses roughly a full screen width."},
{"key":"touchpad_scroll","type":"choice","choices":["0","1","2"],"default":"0","help":"How many fingers scroll. 0 is off. 1 is one finger, which is what controller makers do -- and on a DualSense/DualShock4 a pointer finger reaches the pad without either thumb leaving a stick. 2 is two fingers, the laptop way, and the only option when one finger is already moving the cursor. An older config saying true means 2."},
{"key":"touchpad_scroll_speed","type":"int","min":1,"max":400,"default":100,"help":"Scroll speed, percent."},
{"key":"touchpad_scroll_natural","type":"bool","default":false,"help":"Scroll direction. Off: fingers down scrolls the page down, the classic wheel. On: content follows your fingers, the phone convention."},
{"key":"touchpad_one_finger_tap","type":"string","default":"","name":"One finger tap","help":"What a quick ONE finger tap does. Takes the same values a button rebind does: a mouse action, a keyboard key, a button on the pad, or an on-screen keyboard. A mouse button is a click, and a double click is simply two taps. A key or a pad button is pressed for a moment and let go. Blank means the one finger tap does nothing."},
{"key":"touchpad_two_finger_tap","type":"string","default":"","name":"Two finger tap","help":"What a quick TWO finger tap does, in the same values. Blank means it does nothing, which is why this is a key of its own rather than part of the one finger tap."},
{"key":"touchpad_press_touch_drag","type":"string","default":"","name":"Press and drag","help":"What is HELD while the pad is pressed in, in the same values. Press the pad in with a finger on it and this goes down; it comes back up when no finger is left on the pad, NOT when the click is released. With a mouse button that is a drag you can keep going after letting go of the click, which trackpads call drag lock. A key or a pad button is held for the same length of time, and an on-screen keyboard is toggled once. Blank turns it off."},
{"key":"touchpad_double_tap_drag","type":"bool","default":false,"name":"Double tap and hold","help":"Tap, then touch again within 0.3 seconds and keep your finger down: the button a one-finger tap clicks goes down, moving drags, and lifting lets go. A quick second tap is still a double-click. Works when the one-finger tap is set to a mouse button."},
{"key":"touchpad_two_finger_swipe_up","type":"string","default":"","name":"Two finger swipe up","help":"What sliding two fingers up the touchpad does, in the same values a button rebind takes: a key or a pair such as Win+Tab, which opens Task View, a mouse action, a button on the pad, or an on-screen keyboard. Blank does nothing. It acts once per touch, as soon as the fingers have slid about a quarter of the way up; a key or a pad button is pressed for a moment and let go, and like a tap's, not while the pad is driving this window. Two-finger scroll moves the same way, so this does nothing while touchpad_scroll is 2."},
{"key":"touchpad_two_finger_swipe_down","type":"string","default":"","name":"Two finger swipe down","help":"What sliding two fingers down the touchpad does, in the same values a button rebind takes: a key or a pair such as Win+Tab, a mouse action, a button on the pad, or an on-screen keyboard. Blank does nothing. It acts once per touch, as soon as the fingers have slid about a quarter of the way down; a key or a pad button is pressed for a moment and let go, and like a tap's, not while the pad is driving this window. Two-finger scroll moves the same way, so this does nothing while touchpad_scroll is 2."},
{"key":"touchpad_two_finger_swipe_left","type":"string","default":"","name":"Two finger swipe left","help":"What sliding two fingers left across the touchpad does, in the same values a button rebind takes: a key or a pair such as Win+Tab, a mouse action, a button on the pad, or an on-screen keyboard. Blank does nothing. It acts once per touch, as soon as the fingers have slid about a quarter of the way across; a key or a pad button is pressed for a moment and let go, and like a tap's, not while the pad is driving this window. Two-finger scroll reads only up and down, so this works whatever touchpad_scroll says."},
{"key":"touchpad_two_finger_swipe_right","type":"string","default":"","name":"Two finger swipe right","help":"What sliding two fingers right across the touchpad does, in the same values a button rebind takes: a key or a pair such as Win+Tab, a mouse action, a button on the pad, or an on-screen keyboard. Blank does nothing. It acts once per touch, as soon as the fingers have slid about a quarter of the way across; a key or a pad button is pressed for a moment and let go, and like a tap's, not while the pad is driving this window. Two-finger scroll reads only up and down, so this works whatever touchpad_scroll says."},
{"key":"touchpad_click_drag","type":"bool","default":false,"help":"SUPERSEDED by touchpad_press_touch_drag, and read only when that key is blank, so a config written before the split keeps its drag. Click the touchpad in with a finger on it to grab, move to drag, then LIFT THE FINGER to drop -- the click itself can be released straight away. Trackpads call this drag lock; three-finger drag is not possible here because the pad reports only two touches."},
{"key":"touchpad_tap_click","type":"bool","default":false,"help":"SUPERSEDED by touchpad_one_finger_tap and touchpad_two_finger_tap, and read only when both are blank. ON meant exactly those two set to MouseLeft and MouseRight. A quick tap clicks: one finger is left click, two fingers is right click. Double-click is just tapping twice. Turn off if taps misfire in your grip."},
{"key":"gyro_no_passthrough","type":"bool","default":false,"help":"Turn this on together with the gyro-to-mouse setting below, so tilting the pad moves only the cursor and nothing else can read the gyro. Leave it off and, in a game that responds to gyro, you get both at once -- the game reacting to the tilt AND the cursor moving."},
)CTMKEYS";
    // ⛔ SPLIT ON PURPOSE. MSVC refuses a single string literal over 16380
    // bytes (C2026) and this one grew past it as the trigger settings were
    // documented. Two literals joined at the end cost nothing and the break
    // can move wherever is convenient -- it is not a section boundary.
    const std::string pointers2 = R"CTMKEYS(
{"key":"rebind_7","type":"string","name":"(R2) | (RT)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_7","type":"int","min":0,"max":1000,"name":"(R2) | (RT)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"right_trigger_steady_cursor_pull","type":"choice","choices":["off","immediate","before_press","after_press"],"default":"off","name":"RIGHT trigger steadies the cursor","help":"Hold the cursor still while you work the right trigger, so a click lands where you were pointing. \"immediate\" locks it the moment the trigger moves. \"before_press\" locks it just short of the press instead, leaving the early part of the pull free to aim with — for a trigger that is also the gyro gate. \"after_press\" never locks during the pull and holds it only once the click has fired, for as long as the double-click wait, so a second click lands in the same place. \"off\" makes it an ordinary button, and the (R2) rebind fires on the pad's own bit rather than at a chosen depth."},
{"key":"right_trigger_press_at","type":"int","min":10,"max":100,"default":90,"name":"RIGHT trigger presses at","help":"How far the right trigger travels before it presses, as a percent. Only used when it steadies the cursor, and ignored when its effect is \"click\" or \"wall\", which report their own point."},
{"key":"right_trigger_double_click_ms","type":"int","min":0,"max":1000,"default":200,"name":"RIGHT trigger: cursor waits for a second click","help":"After a right trigger click, how long the cursor stays still in case a second one follows, in milliseconds. Longer makes double-clicking easier and makes the cursor feel slower to respond. 0 frees it the moment the trigger is released."},
{"key":"right_trigger_drag_after_ms","type":"int","min":0,"max":2000,"default":600,"name":"RIGHT trigger: hold becomes a drag after","help":"How long a right trigger press is held before it becomes a drag, in milliseconds. 0 turns dragging off for this trigger, which is what a trigger doubling as the gyro gate wants — holding it is its resting state, so the timer would measure nothing."},
{"key":"right_trigger_effect","type":"choice","choices":["","off","click","wall","notch","snap"],"default":"","name":"RIGHT trigger feel","help":"Resistance on the right trigger. \"click\" is a break at the point. \"wall\" is steady resistance from it down. \"notch\" is a wall with a bump in it. \"snap\" is a break that also pushes back. Blank leaves the trigger alone, \"off\" clears it. Wired only."},
{"key":"right_trigger_effect_at","type":"int","min":0,"max":100,"default":90,"name":"RIGHT trigger feel sits at","help":"Where the right effect sits, as a percent. Blank follows the point the trigger sends at. A \"click\" break can only land between 40 and 90."},
{"key":"right_trigger_effect_strength","type":"int","min":1,"max":7,"default":5,"name":"RIGHT trigger feel strength","help":"How hard the right effect pushes back, 1 to 7. A \"notch\" needs 5 or more before its bump can be felt."},
{"key":"right_trigger_snap_force","type":"int","min":1,"max":7,"default":3,"name":"RIGHT trigger snap force","help":"How hard \"snap\" pushes the right trigger back to rest. Nothing else uses it."},
{"key":"rebind_6","type":"string","name":"(L2) | (LT)","default":"","help":"Rebind button to keyboard key or mouse action"},
{"key":"turbo_6","type":"int","min":0,"max":1000,"name":"(L2) | (LT)","default":0,"help":"Set milliseconds between rapid fire presses, 0 means held down"},
{"key":"left_trigger_steady_cursor_pull","type":"choice","choices":["off","immediate","before_press","after_press"],"default":"off","name":"LEFT trigger steadies the cursor","help":"Hold the cursor still while you work the left trigger, so a click lands where you were pointing. \"immediate\" locks it the moment the trigger moves. \"before_press\" locks it just short of the press instead, leaving the early part of the pull free to aim with — for a trigger that is also the gyro gate. \"after_press\" never locks during the pull and holds it only once the click has fired, for as long as the double-click wait, so a second click lands in the same place. \"off\" makes it an ordinary button, and the (L2) rebind fires on the pad's own bit rather than at a chosen depth."},
{"key":"left_trigger_press_at","type":"int","min":10,"max":100,"default":90,"name":"LEFT trigger presses at","help":"How far the left trigger travels before it presses, as a percent. Only used when it steadies the cursor, and ignored when its effect is \"click\" or \"wall\", which report their own point."},
{"key":"left_trigger_double_click_ms","type":"int","min":0,"max":1000,"default":200,"name":"LEFT trigger: cursor waits for a second click","help":"After a left trigger click, how long the cursor stays still in case a second one follows, in milliseconds. Longer makes double-clicking easier and makes the cursor feel slower to respond. 0 frees it the moment the trigger is released."},
{"key":"left_trigger_drag_after_ms","type":"int","min":0,"max":2000,"default":600,"name":"LEFT trigger: hold becomes a drag after","help":"How long a left trigger press is held before it becomes a drag, in milliseconds. 0 turns dragging off for this trigger, which is what a trigger doubling as the gyro gate wants — holding it is its resting state, so the timer would measure nothing."},
{"key":"left_trigger_effect","type":"choice","choices":["","off","click","wall","notch","snap"],"default":"","name":"LEFT trigger feel","help":"Resistance on the left trigger. The same shapes as the right trigger above."},
{"key":"left_trigger_effect_at","type":"int","min":0,"max":100,"default":90,"name":"LEFT trigger feel sits at","help":"Where the left effect sits, as a percent. Blank follows the point the trigger sends at."},
{"key":"left_trigger_effect_strength","type":"int","min":1,"max":7,"default":5,"name":"LEFT trigger feel strength","help":"How hard the left effect pushes back, 1 to 7."},
{"key":"left_trigger_snap_force","type":"int","min":1,"max":7,"default":3,"name":"LEFT trigger snap force","help":"How hard \"snap\" pushes the left trigger back to rest."},
{"key":"trigger_freeze_at","type":"int","min":4,"max":50,"default":6,"name":"Both triggers: cursor freezes at","help":"How far either trigger moves before the cursor freezes, as a percent. Lower reacts to a lighter touch. Too low and a resting trigger reads as a finger, so the cursor never comes back."},
{"key":"trigger_probe","type":"bool","default":false,"name":"Both triggers: log the raw report","help":"Diagnostic logging for the triggers, both the gesture and the raw report. Noisy; leave it off."},
{"key":"gyro_to_mouse_gate_type","type":"choice","choices":["","until_held","while_held"],"default":"","name":"Gyro moves the mouse","help":"Off, or on button release, or on button hold. ON BUTTON RELEASE means the gyro moves the cursor and holding the button below STOPS it; with no button chosen that is simply always on. ON BUTTON HOLD means it moves only while that button is held. A trigger set to steady the cursor suppresses the gyro on top of either, so the two can be combined."},
{"key":"gyro_to_mouse_gate_button","type":"choice","choices":["","l2","r2","l1","r1","l3","r3","touchpad_touch","touchpad_touch_press","touchpad_only_1_touch","touchpad_only_1_touch_press","touchpad_only_2_touch","touchpad_only_2_touch_press","face_down","face_right","face_left","face_up","dpad_up","dpad_down","dpad_left","dpad_right","select","start","home"],"default":"","name":"...and this button gates it","help":"Any button on the pad, plus six touchpad gestures: a finger on it at all, ONLY one finger, or ONLY two -- each of those either resting or with the pad pressed in. Leave it blank to mean no button at all, which with ON BUTTON RELEASE is simply always on and with ON BUTTON HOLD is off."},
{"key":"gyro_to_mouse_gate","type":"choice","choices":["","always","L2","R2","L1","R1","R3","touchpad","!touchpad","touchpad_click","PS"],"default":"","help":"SUPERSEDED by gyro_to_mouse_gate_type and gyro_to_mouse_gate_button, and read only when no type is set, so a config written before the split keeps its gate. What must be held for gyro to move the mouse. Blank is off. A trigger set to steady the cursor suppresses the gyro on top of whichever gate is chosen, so the two can be combined."},
{"key":"gyro_mouse_px_per_360","type":"int","min":1000,"max":200000,"default":1920,"help":"Pixels the cursor travels for one full turn. 1920 means one turn crosses a 1080p screen, which is the calibrated figure -- if you need far more than that, the sensitivity settings are usually what is actually wrong."},
{"key":"gyro_mouse_min_sens","type":"int","min":0,"max":60,"default":8,"help":"Sensitivity for slow, precise movement. 8 is the recommended starting point and 4-10 is the useful band; below about 4 slow movement becomes almost dead, which people then compensate for by raising everything else."},
{"key":"gyro_mouse_sens","type":"int","min":1,"max":200,"default":50,"help":"Legacy single sensitivity. Scales both tiers; 50 leaves them as shipped."},
{"key":"gyro_mouse_debug_gate","type":"bool","default":false,"help":"Logs the raw trigger and touchpad bytes twice a second, for diagnosing a gate that never opens."},
{"key":"gyro_mouse_debug_scale","type":"bool","default":false,"help":"Logs measured degrees turned, pixels emitted, report interval and rate twice a second. For finding why a usable speed needs a px_per_360 far above the calibrated figure."},
{"key":"gyro_mouse_max_sens","type":"int","min":0,"max":60,"default":16,"help":"Sensitivity for fast turns. Set it EQUAL to min to turn acceleration off, and start there -- with a wide gap between them the same setting feels too slow and too fast depending on how fast you happen to be moving."},
{"key":"gyro_mouse_min_threshold","type":"int","min":0,"max":200,"default":5,"help":"Degrees per second below which min_sens applies."},
{"key":"gyro_mouse_max_threshold","type":"int","min":0,"max":400,"default":75,"help":"Degrees per second above which max_sens applies."},
{"key":"gyro_mouse_speed_h","type":"int","min":10,"max":300,"default":100,"help":"Horizontal speed as a percentage. 100 is unchanged, not maximum."},
{"key":"gyro_mouse_speed_v","type":"int","min":10,"max":300,"default":100,"help":"Vertical speed as a percentage. Lower than horizontal suits fine aiming, since a screen is wider than it is tall."},
{"key":"gyro_mouse_invert","type":"int","min":0,"max":3,"default":0,"help":"0 neither, 1 horizontal, 2 vertical, 3 both."},
{"key":"gyro_mouse_player_space","type":"bool","default":true,"help":"Account for how the controller is being held."},
{"key":"gyro_mouse_recenter_button","type":"choice","choices":["","touchpad_click","PS","L1","R1"],"default":"","help":"Warps the cursor to screen centre. Desktop only -- games hide the cursor and read movement instead."},
{"key":"gyro_to_stick_gate_type","type":"choice","choices":["","until_held","while_held"],"default":"","name":"Gyro moves the right stick","help":"Off, or on button release, or on button hold, the same choices as the mouse above. The right stick moves by how fast the controller turns, on top of wherever your thumb has it, so the game only ever sees a controller. For a game that drops a held button, or flickers, whenever a mouse moves."},
{"key":"gyro_to_stick_gate_button","type":"choice","choices":["","l2","r2","l1","r1","l3","r3","touchpad_touch","touchpad_touch_press","touchpad_only_1_touch","touchpad_only_1_touch_press","touchpad_only_2_touch","touchpad_only_2_touch_press","face_down","face_right","face_left","face_up","dpad_up","dpad_down","dpad_left","dpad_right","select","start","home"],"default":"","name":"...and this button gates the stick","help":"The same buttons and touchpad gestures as the mouse's. Leave it blank to mean no button at all, which with ON BUTTON RELEASE is simply always on and with ON BUTTON HOLD is off."},
{"key":"gyro_stick_sens","type":"int","min":1,"max":100,"default":50,"name":"Gyro stick sensitivity","help":"How far the stick moves for a turn. 50 moves it by about the controller's raw turning speed. If slow turns move nothing, raise it: games put a dead zone on the stick."},
{"key":"gyro_stick_sens_v","type":"int","min":0,"max":100,"default":0,"name":"Gyro stick vertical sensitivity","help":"The same for up and down. 0 follows the sensitivity above."},
{"key":"gyro_stick_axis","type":"choice","choices":["","yaw","roll"],"default":"","name":"Gyro stick: left and right come from","help":"Blank is player space: turning left and right, however the controller is held. yaw is turning the controller itself left and right. roll is tilting it like a steering wheel."},
{"key":"gyro_stick_invert","type":"int","min":0,"max":3,"default":0,"name":"Gyro stick invert","help":"0 neither, 1 left and right, 2 up and down, 3 both."},
{"key":"device_tag_mode","type":"choice","choices":["auto","type","serial","ip","custom"],"default":"auto","help":"What this controller is called when it is bridged: a random name, its type, its serial or MAC, the IP address of the TV it is bridged from, or a custom tag. Up to 20 characters, the rest cut off; another with the same tag gets (2), (3)."},
{"key":"device_tag","type":"string","default":"","help":"This controller's own tag, up to 20 characters."},
{"key":"tv_cursor","type":"bool","default":false,"name":"Use TV cursor","help":"On: this controller's mouse moves the TV's cursor, and its clicks reach the TV's own buttons as well as Windows. Needs the TV's cursor on."},
{"key":"audio_output","type":"choice","choices":["auto","headset","headset_mono","speaker","off"],"default":"auto","help":"Where controller audio goes. auto follows the controller's headphone jack: the headphones while something is plugged in, the speaker while nothing is. The mode also decides which volume keys apply."},
{"key":"speaker_volume","type":"int","min":0,"max":100,"default":100,"help":"Controller speaker level. 100 is maximum."},
{"key":"headset_volume","type":"int","min":0,"max":100,"default":100,"help":"Controller headset jack level. 100 is maximum."},
{"key":"audio_gain","type":"int","min":0,"max":100,"default":100,"help":"Scales audio passing through. 100 is unchanged, not maximum, and it can only lower: louder would clip."},
{"key":"audio_latency_ms","type":"int","min":0,"max":255,"default":60,"help":"Controller speaker jitter buffer, Bluetooth only. Below 20 is unusable; 20-60 trades responsiveness for reliability. Absent leaves the TV to decide."},
{"key":"force_echo_cancel","type":"bool","default":false,"help":"Off makes the controller mute its own speaker as feedback protection."},
{"key":"master_rumble_gain","type":"int","min":0,"max":500,"default":100,"help":"Scales all rumble. 100 is unchanged."},
{"key":"rumble_gain_heavy","type":"int","min":0,"max":500,"default":100,"help":"Heavy weight only. Multiplies with master."},
{"key":"rumble_gain_soft","type":"int","min":0,"max":500,"default":100,"help":"Soft weight only. Multiplies with master."},
{"key":"rumble_floor","type":"int","min":0,"max":100,"default":12,"help":"Weakest motor value the game can actually feel, as a percentage. Below its start-up threshold a motor does not spin, so a faint cue becomes silence; this lifts it back. 0 turns the floor off. It never makes a resting pad buzz."},
{"key":"audio_haptics","type":"bool","default":false,"name":"PC sound as vibration","help":"Turns the low part of what the PC plays into vibration in the controller: explosions, engines, bass. While it is on, the controller's sound stream keeps running whenever there is sound to feel."},
{"key":"audio_haptics_strength","type":"int","min":0,"max":200,"default":100,"name":"PC sound vibration strength","help":"How strong. 100 is the normal strength, 0 is none."},
{"key":"audio_haptics_bass_hz","type":"int","min":40,"max":300,"default":150,"name":"PC sound vibration bass","help":"The highest pitch that becomes vibration. Lower feels only the deepest booms; higher lets in more of the music."},
{"key":"audio_haptics_mode","type":"choice","choices":["yield","mix","replace"],"default":"yield","name":"When the game vibrates too","help":"yield steps aside while the game sends its own haptics and comes back after; mix plays both; replace plays only the PC's sound."}
])CTMKEYS";
    const std::string names = R"CTMKEYS(,
"key_names":[
"KeyA","KeyB","KeyC","KeyD","KeyE","KeyF","KeyG","KeyH","KeyI","KeyJ","KeyK",
"KeyL","KeyM","KeyN","KeyO","KeyP","KeyQ","KeyR","KeyS","KeyT","KeyU","KeyV",
"KeyW","KeyX","KeyY","KeyZ",
"Digit1","Digit2","Digit3","Digit4","Digit5","Digit6","Digit7","Digit8",
"Digit9","Digit0",
"Enter","Escape","Backspace","Tab","Space","Minus","Equal","BracketLeft",
"BracketRight","Backslash","Semicolon","Quote","Backquote","Comma","Period",
"Slash","CapsLock",
"F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12",
"Insert","Home","PageUp","Delete","End","PageDown",
"ArrowUp","ArrowDown","ArrowLeft","ArrowRight",
"Numpad0","Numpad1","Numpad2","Numpad3","Numpad4","Numpad5","Numpad6",
"Numpad7","Numpad8","Numpad9","NumpadEnter",
"F13","F14","F15","F16","F17","F18","F19","F20","F21","F22","F23","F24",
"ControlLeft","ShiftLeft","AltLeft","MetaLeft",
"ControlRight","ShiftRight","AltRight","MetaRight",
"Win+Tab",
"AudioVolumeUp","AudioVolumeDown","AudioVolumeMute",
"MediaPlayPause","MediaStop","MediaTrackPrevious","MediaTrackNext",
"MouseLeft","MouseRight","MouseMiddle","MouseWheelUp","MouseWheelDown",
"KeyboardDS5_USBIP","KeyboardSteam","KeyboardWindows",
"WindowSelectBack","WindowSelectNext",
"button_cross","button_circle","button_square","button_triangle",
"button_l1","button_r1","button_l2","button_r2","button_l3","button_r3",
"button_dpad_up","button_dpad_down","button_dpad_left","button_dpad_right",
"button_select","button_start","button_home"
]})CTMKEYS";
    return settings + pointers + pointers2 + names;
}

// The refusal for a device that takes no config: a keyboard, a mouse, or
// anything else that is not a controller kind. ⓘ One wording, used by every
// route that links, so the page shows the same sentence wherever it lands.
static std::string rest_no_config_error(const RestDeviceView &view)
{
    return view.ordinal + " is a " + view.kind + ", which does not take a config";
}

// Returns true when this request was one of ours and `out` holds the response.
static bool rest_route_config(const RestRequest &req, std::string *out)
{
    // ⭐ GET / -- the settings page itself.
    //
    // Handled here rather than in rest.inl so the whole settings surface, page
    // and endpoints, sits in one file. It is also the only route that answers
    // with something other than JSON.
    if (req.path == "/" || req.path == "/index.html") {
        if (req.method != "GET") {
            *out = rest_error_response(405, "method not allowed", "Allow: GET, OPTIONS\r\n");
            return true;
        }
        *out = ctm_ui_page::http_response();
        return true;
    }

    // ⭐ GET /favicon.ico -- the settings window's icon, which is the listener's
    // own. A browser asks for this by itself; see favicon_response() for why it
    // matters to a window that is not a web page to the person using it.
    if (req.path == "/favicon.ico") {
        if (req.method != "GET") {
            *out = rest_error_response(405, "method not allowed", "Allow: GET, OPTIONS\r\n");
            return true;
        }
        if (!ctm_ui_page::favicon_response(out)) {
            *out = rest_error_response(404, "this build carries no icon");
        }
        return true;
    }

    // GET /api/v1/devices
    if (req.path == "/api/v1/devices") {
        if (req.method != "GET") {
            *out = rest_error_response(405, "method not allowed", "Allow: GET, OPTIONS\r\n");
            return true;
        }
        *out = rest_http_response(200, rest_devices_json());
        return true;
    }

    // GET|POST /api/v1/devices/{ordinal}/settings: a controller's own settings
    //   (controller_settings.inl), {"key":"value"} to set, "" for the default
    // POST /api/v1/devices/{ordinal}/link   {"config":"name"} or {} to unlink
    // POST /api/v1/devices/{ordinal}/polling_rate   {"polling_rate":"250"}: the
    //   controller's own limit, "real_time" or nothing for none
    static const char kDevPrefix[] = "/api/v1/devices/";
    if (req.path.compare(0, sizeof(kDevPrefix) - 1, kDevPrefix) == 0) {
        const std::string rest = req.path.substr(sizeof(kDevPrefix) - 1);
        const size_t slash = rest.find('/');
        const std::string action =
            slash == std::string::npos ? std::string() : rest.substr(slash);
        if (action != "/link" && action != "/polling_rate" && action != "/settings" &&
            action != "/settings_closed") {
            *out = rest_error_response(404, "unknown path");
            return true;
        }
        const std::string ordinal = rest.substr(0, slash);
        // ⭐ ITS SETTINGS WINDOW CLOSED: its device tag names it now, if it
        // changed while the window was open (rest_device_tags_settle).
        if (action == "/settings_closed") {
            if (req.method != "POST") {
                *out = rest_error_response(405, "method not allowed", "Allow: POST, OPTIONS\r\n");
                return true;
            }
            rest_device_tags_settle(ordinal);
            *out = rest_http_response(200, R"({"ok":true})");
            return true;
        }
        // ⭐ A CONTROLLER'S OWN SETTINGS (controller_settings.inl; rhoquinn8217,
        // 2026-11-08): read, and set one key at a time or several, kept in its
        // file or for this bridge alone.
        if (action == "/settings") {
            std::string section;
            if (!rest_controller_section(ordinal, &section)) {
                *out = rest_error_response(404, ordinal + " is not a bridged controller");
                return true;
            }
            if (req.method == "GET") {
                *out = rest_http_response(200, rest_controller_settings_json(ordinal, section));
                return true;
            }
            if (req.method != "POST") {
                *out = rest_error_response(405, "method not allowed", "Allow: GET, POST, OPTIONS\r\n");
                return true;
            }
            RestJson json;
            std::string parseError;
            if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                *out = rest_error_response(400, parseError);
                return true;
            }
            std::vector<std::pair<std::string, std::string>> writes;
            for (const auto &e : json.strings) writes.emplace_back(e.first, e.second);
            for (const auto &e : json.numbers) writes.emplace_back(e.first, std::to_string(e.second));
            for (const auto &e : json.bools) writes.emplace_back(e.first, e.second ? "true" : "false");
            // ⭐ ITS DEVICE TAG WAITS FOR THE SETTINGS WINDOW TO CLOSE
            // (rhoquinn8217, 2026-11-10: "Don't change the tag until after the
            // setting window is closed"): written as chosen, with what the
            // choice and the custom tag were before, and the controller named
            // by it as the window closes, or as the page goes.
            for (const auto &w : writes) {
                if (w.first != device_tag::kModeKey && w.first != device_tag::kCustomKey) continue;
                const auto before = controller_settings::get(section);
                auto value = [&](const char *key) {
                    const auto it = before.find(key);
                    return it == before.end() ? std::string() : it->second;
                };
                rest_device_tag_written(ordinal, section, value(device_tag::kModeKey),
                                        value(device_tag::kCustomKey));
                break;
            }
            for (const auto &w : writes) {
                std::string error;
                if (!controller_settings::set(section, w.first, w.second, &error)) {
                    *out = rest_error_response(400, error);
                    return true;
                }
                device_log::config(device_log::msg() << ordinal << " settings: " << w.first << " = "
                                                     << (w.second.empty() ? std::string("(default)") : w.second));
            }
            rest_apply_controller_settings(ordinal);
            *out = rest_http_response(200, rest_controller_settings_json(ordinal, section));
            return true;
        }
        if (req.method != "POST") {
            *out = rest_error_response(405, "method not allowed", "Allow: POST, OPTIONS\r\n");
            return true;
        }
        RestJson json;
        std::string parseError;
        if (!req.body.empty() && !rest_parse_flat_json(req.body, &json, &parseError)) {
            *out = rest_error_response(400, parseError);
            return true;
        }
        if (action == "/polling_rate") {
            const auto rate = json.strings.find("polling_rate");
            const std::string value =
                rate == json.strings.end() ? std::string() : rate->second;
            std::string rateError;
            if (!rest_set_polling_rate(ordinal, value, &rateError)) {
                *out = rest_error_response(400, rateError);
                return true;
            }
            *out = rest_http_response(200, rest_devices_json());
            return true;
        }
        auto it = json.strings.find("config");
        const std::string configName = it == json.strings.end() ? std::string() : it->second;
        std::string error;
        if (!rest_link_device(ordinal, configName, &error)) {
            *out = rest_error_response(400, error);
            return true;
        }
        *out = rest_http_response(200, rest_devices_json());
        return true;
    }

    // ---- Config mode -------------------------------------------------------
    //
    // ⭐ Four endpoints, all the same shape: set a flag, maybe touch a window.
    //
    // ⛔ RELEASE THE GATE BEFORE TOUCHING THE WINDOW, in every path. If the
    // window work throws or hangs, the release has already happened -- the gate
    // is what can strand someone mid-game; a leftover window is only untidy.
    //
    // ⓘ The TV does NOT drive these: it asks for the window over the agent
    // port. The page uses the rest. `reset` and `open`, which nothing calls,
    // are kept as test levers: a POST does exactly what the pad
    // shortcut and the tray do, with nobody holding a pad, which is how the
    // window's remembered place was measured on 2026-09-21 (code review,
    // 2026-10-05, asked whether anything still used them).
    if (req.path.rfind("/api/v1/ui/", 0) == 0) {
        const std::string what = req.path.substr(11);

        // ⭐ ONE OF TWO GETS HERE (the other is open-on-bridge, below): the
        // page, freshly made by the chord, asking what
        // it was showing when it last went away -- which layout, and which
        // controller. The SIZE and the PLACE are not in the answer: the page
        // cannot set them in its own coordinates at every display scaling, so
        // the listener applies those itself when the page says it has come
        // back. ⓘ "known" is false on a listener that has just started and has
        // never seen a page; the page then falls back to its own record.
        if (req.method == "GET" && what == "view") {
            // ⭐ A page's first question as it opens: its scripts are
            // running and its keys are heard, so the quick config switch's
            // steps may go (quick_switch_session.inl).
            quick_switch_page_asked_view();
            // ⓘ And a tour's window that went before it is done with
            // (config_move::page_opened).
            ui_page_opened();
            bool compact = false, quick = false;
            std::string ordinal;
            const bool known = ui_view_get(&compact, &quick, &ordinal);
            // ⓘ And whether this is the quick config switch's window, which
            // starts no tutorial by itself.
            *out = rest_http_response(200,
                std::string("{\"known\":") + (known ? "true" : "false") +
                ",\"compact\":" + (compact ? "true" : "false") +
                ",\"quick\":" + (quick ? "true" : "false") +
                ",\"quick_switch\":" + (ui_quick_view_on() ? "true" : "false") +
                ",\"ordinal\":\"" + rest_json_escape(ordinal) + "\"}");
            return true;
        }

        // ⭐ OPEN ON BRIDGE (rhoquinn8217, 2026-10-09): whether a bridge brings
        // this window up by itself. A GET reads it, as the page opens and each
        // time it regains focus, so a change made in the tray shows there; a
        // POST of {"on": true or false} sets it and is kept at once.
        if (what == "open-on-bridge") {
            if (req.method == "POST") {
                RestJson json;
                std::string parseError;
                if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                    *out = rest_error_response(400, parseError);
                    return true;
                }
                auto on = json.bools.find("on");
                if (on == json.bools.end()) {
                    *out = rest_error_response(400, "say on, true or false");
                    return true;
                }
                ui_set_open_on_bridge(on->second);
                device_log::session_w() << L"settings page: Open on bridge is "
                                        << (on->second ? L"on" : L"off") << L" now";
            } else if (req.method != "GET") {
                *out = rest_error_response(405, "method not allowed", "Allow: GET, POST, OPTIONS\r\n");
                return true;
            }
            *out = rest_http_response(200, std::string(R"({"on":)") +
                                           (ui_open_on_bridge() ? "true" : "false") + "}");
            return true;
        }

        // ⭐ THE QUICK CONFIG SWITCH (rhoquinn8217, 2026-10-23), the same
        // shape as Open on bridge: GET says it, POST {"on": bool} sets it.
        // ⓘ quick_switch.inl says what it is.
        // ⭐ AND THE D-PAD'S APP SWITCHER BESIDE IT (2026-11-06), in the same
        // answer as "app_switcher": its own tick, kept while the switch is
        // off; POST {"app_switcher": bool} sets it, with "on" or alone.
        if (what == "quick-switch") {
            if (req.method == "POST") {
                RestJson json;
                std::string parseError;
                if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                    *out = rest_error_response(400, parseError);
                    return true;
                }
                auto on = json.bools.find("on");
                auto app = json.bools.find("app_switcher");
                if (on == json.bools.end() && app == json.bools.end()) {
                    *out = rest_error_response(400, "say on or app_switcher, true or false");
                    return true;
                }
                if (on != json.bools.end()) {
                    ui_set_quick_switch(on->second);
                    device_log::session_w() << L"settings page: the quick config switch is "
                                            << (on->second ? L"on" : L"off") << L" now";
                }
                if (app != json.bools.end()) {
                    ui_set_app_switcher(app->second);
                    device_log::session_w() << L"settings page: the d-pad's app switcher is "
                                            << (app->second ? L"ticked" : L"unticked") << L" now";
                }
            } else if (req.method != "GET") {
                *out = rest_error_response(405, "method not allowed", "Allow: GET, POST, OPTIONS\r\n");
                return true;
            }
            *out = rest_http_response(200, std::string(R"({"on":)") +
                                           (ui_quick_switch() ? "true" : "false") +
                                           R"(,"app_switcher":)" +
                                           (ui_app_switcher() ? "true" : "false") + "}");
            return true;
        }

        // ⭐ THE TUTORIALS (rhoquinn8217, 2026-10-14): a GET says whether
        // Simple's, Quick's and Advanced's have been seen and which the tray
        // asked for, once a second while the page is in view, as Open on
        // bridge is read. A POST of {"seen": "simple"}, "quick" or "advanced"
        // keeps that one seen; {"taken": true} clears the tray's request once
        // the page has it (tutorial_state.inl). ⭐ And the parts (2026-11-13):
        // the GET says which part of its tour the tray asked for ("part", empty
        // for the whole tour) and which parts are done ("parts_done", their ids
        // in a line); a POST of {"part_done": "modes"} keeps a part done.
        if (what == "tutorial") {
            if (req.method == "POST") {
                RestJson json;
                std::string parseError;
                if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                    *out = rest_error_response(400, parseError);
                    return true;
                }
                auto seen = json.strings.find("seen");
                auto taken = json.bools.find("taken");
                auto partDone = json.strings.find("part_done");
                const int part = partDone == json.strings.end() ? -1
                                                                : tutorial_state::part_index(partDone->second);
                if (partDone != json.strings.end() && part < 0) {
                    *out = rest_error_response(400, "part_done is the id of a part");
                    return true;
                }
                const int kind = seen == json.strings.end() ? tutorial_state::None
                                                            : tutorial_state::kind_of(seen->second);
                if (seen != json.strings.end() && kind == tutorial_state::None) {
                    *out = rest_error_response(400, "seen is simple, quick or advanced");
                    return true;
                }
                if (seen == json.strings.end() && taken == json.bools.end() && part < 0) {
                    *out = rest_error_response(400, "say seen (simple, quick or advanced), taken (true) "
                                                    "or part_done (a part's id)");
                    return true;
                }
                if (kind != tutorial_state::None) {
                    ui_set_tutorial_seen(kind, true);
                    device_log::session_w() << L"settings page: the "
                                            << (kind == tutorial_state::Quick      ? L"Quick"
                                                : kind == tutorial_state::Advanced ? L"Advanced"
                                                                                   : L"Simple")
                                            << L" tutorial is seen now";
                }
                if (part >= 0 && !(ui_tutorial_parts_done() & (1u << part))) {
                    ui_set_tutorial_part_done(part);
                    device_log::session_w() << L"settings page: the tutorials' part "
                                            << tutorial_state::kParts[part].name << L" is done now";
                }
                if (taken != json.bools.end() && taken->second) ui_tutorial_take();
            } else if (req.method != "GET") {
                *out = rest_error_response(405, "method not allowed", "Allow: GET, POST, OPTIONS\r\n");
                return true;
            }
            *out = rest_http_response(200, tutorial_state::json(ui_tutorial_seen(tutorial_state::Simple),
                                                                ui_tutorial_seen(tutorial_state::Quick),
                                                                ui_tutorial_seen(tutorial_state::Advanced),
                                                                ui_tutorial_asked(),
                                                                ui_tutorial_asked_part(),
                                                                ui_tutorial_parts_done()));
            return true;
        }

        // ⭐ THE TUTORIAL'S WORDS, OUTSIDE THE WINDOW (rhoquinn8217,
        // 2026-10-14: *"We need to move the descriptions so that they don't
        // cover any of the browser box."*). The page POSTs what a step says,
        // the buttons under it as one string ("id:Label:kind|...",
        // tutorial_bubble_rule::parse_buttons) and where its lit part sits,
        // and the listener draws the words beside the window
        // (tutorial_bubble.inl); {"show": false} takes them away. "arrow"
        // says whether one points at a lit part, "anchors" where each arrow
        // points when there are several ("ax,ay|ax,ay"), "side" the side of
        // the window the step asks for, and "title" heads the start's card
        // and the end's question. "target" is what the step lights and
        // "obstacles" what is on the window ("l,t,r,b|...", thousandths of
        // the view), for the words to stand beside the one and off the other,
        // with "clear" left for the page's arrow. A GET of tutorial-press
        // hands over a click on one of the buttons, by its id, once, for the
        // page to act on, and says which side of what is lit the words stand
        // and whether they are still on their way there ("moving"), for the
        // page's dim to fade back in once they arrive.
        if (what == "tutorial-bubble") {
            if (req.method != "POST") {
                *out = rest_error_response(405, "method not allowed", "Allow: POST, OPTIONS\r\n");
                return true;
            }
            RestJson json;
            std::string parseError;
            if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                *out = rest_error_response(400, parseError);
                return true;
            }
            auto flag = [&](const char *key) {
                auto it = json.bools.find(key);
                return it != json.bools.end() && it->second;
            };
            auto text = [&](const char *key) {
                auto it = json.strings.find(key);
                return it == json.strings.end() ? std::string() : it->second;
            };
            auto number = [&](const char *key, int fallback) {
                auto it = json.numbers.find(key);
                return it == json.numbers.end() ? fallback : static_cast<int>(it->second);
            };
            if (flag("show")) {
                ui_tutorial_words_show(text("title"), text("count"), text("words"), text("buttons"),
                                       text("focus"), flag("arrow"), number("ax", 500), number("ay", 500),
                                       text("side"), text("anchors"), text("target"),
                                       text("obstacles"), number("clear", 0),
                                       // ⓘ The card's size, 1 to 3; true, as before, the largest.
                                       flag("big") ? 3 : number("big", 0));
            } else {
                ui_tutorial_words_hide();
            }
            // ⓘ The two finger press reported while the step shown asks
            // ("pad"), and only then (quick_switch::mock_report).
            ui_tour_pad(flag("show") && flag("pad"));
            // ⓘ And, on the step that tries window select ("switcher"), the
            // d-pad's window switcher let open while the press holds Quick up.
            ui_tour_switcher(flag("show") && flag("pad") && flag("switcher"));
            // ⓘ And the window shrunk for the tour ("shrunk"): nothing of it kept.
            ui_tour_shrunk(flag("show") && flag("shrunk"));
            // ⭐ And which legend button the step lets work ("position" Options, "resize" Create, none else).
            ui_tutorial_words_stay(flag("show") && flag("stay"));
            ui_tutorial_words_confetti(flag("show") && flag("confetti"));
            {
                const std::string legend = text("legend");
                ui_tour_legend(!flag("show") ? 3 : legend == "position" ? 1 : legend == "resize" ? 2 : 0);
            }
            *out = rest_http_response(200, R"({"ok":true})");
            return true;
        }
        if (what == "tutorial-press") {
            if (req.method != "GET") {
                *out = rest_error_response(405, "method not allowed", "Allow: GET, OPTIONS\r\n");
                return true;
            }
            *out = rest_http_response(200, std::string(R"({"press":")") + ui_tutorial_words_take_press() +
                                           R"(","side":")" + ui_tutorial_words_side() +
                                           R"(","moving":)" + (ui_tutorial_words_moving() ? "true" : "false") +
                                           R"(,"pad":")" + ui_tour_pad_take() + R"("})");
            return true;
        }

        if (req.method != "POST") {
            *out = rest_error_response(405, "method not allowed", "Allow: GET, POST, OPTIONS\r\n");
            return true;
        }

        // ⭐ RESET, not "open" -- named for what it does rather than what you
        // hoped for. It kills whatever window exists, sets the gate, and opens a
        // fresh one. Opening the first window is a special case of that, not a
        // separate action.
        //
        // ⓘ A separate reset endpoint was designed and dropped as redundant:
        // there is no state that survives this, so there is nothing left for one
        // to clear.
        //
        // ⚠️ Kill and recreate rather than focusing an existing window -- every
        // call then lands in a known state, with nothing carried over from a
        // window left in the middle of something.
        if (what == "reset" || what == "open") {
            // ⛔ CLEAR THE HOLD FIRST. Hold beats config mode by design, so a
            // reset with one still set would close the window, fail to gate,
            // and leave the caller believing it had worked.
            //
            // ⓘ This is what makes it a reset rather than an open: every path
            // into it lands in the same known state.
            // ⭐ Same call the chord makes, so the two cannot drift apart.
            ctm_chord_show_ui(std::string());   // no controller in hand here
            *out = rest_http_response(200, R"({"ok":true,"config_mode":true})");
            return true;
        }

        // ⭐⭐ A NOTICE THE PAGE COLLECTS (T-141).
        //
        // ⛔ Nothing pushes host->page. ⚠️ The first attempt hung this on the
        // `focus` reply -- but syncFocus posts only when focus CHANGES, so a
        // refusal while the window stayed focused would never be collected.
        //
        // ➡️ The page asks instead, once a second and ONLY while it has focus:
        // the only moment a refusal can happen and the only moment a bubble
        // could be seen.
        //
        // ⭐ READING IT CLEARS IT, so one refusal makes one bubble and a missed
        // reply does not queue them. ⓘ Same shape as the KEYBOARD_PENDING
        // contract proposed for the TV side, for the same reason.
        if (what == "notice") {
            const std::string notice = ctm_ui_take_notice();
            *out = rest_http_response(200,
                notice.empty()
                    ? std::string(R"({"ok":true,"notice":""})")
                    : std::string(R"({"ok":true,"notice":")")
                      + rest_json_escape(notice) + R"("})");
            return true;
        }

        // ⭐ T-141. The same shape as `focus`, for a thing the listener cannot
        // see for itself: whether the page's cursor sits in a text field.
        // ⓘ Sent on change only, not per keystroke.
        if (what == "field") {
            RestJson json;
            std::string parseError;
            if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                device_log::input(device_log::msg()
                    << "ui/field: body did not parse -- " << parseError
                    << " (body was: " << req.body << ")");
                *out = rest_error_response(400, parseError);
                return true;
            }
            device_log::input(device_log::msg() << "ui/field: " << req.body);
            auto it = json.bools.find("editing");
            const bool editing = (it != json.bools.end()) && it->second;
            ctm_rebind_set_editing_field(editing);
            // ⛔ Leaving a field CLOSES an open keyboard. It was allowed to open
            // only because a field had focus, and the pad belongs to the page.
            // ⭐ hide() ALREADY ARMS THE SWALLOW (overlay_window.inl), which is
            // exactly what a close-by-focus needs: a trigger still held when the
            // keyboard vanishes must not arrive at the page, or a game, as a
            // press nobody made.
            //
            // ⛔ Through a free function, NOT ctm_overlay:: directly. This file
            // is included at main.cpp:146 and the overlay at :164, so the
            // namespace does not exist yet here.
            // ⓘ Only a keyboard opened FOR the page (rhoquinn8217, 2026-10-03):
            // the page's first focus after it opens says "not editing", and
            // that closed a keyboard the window had nothing to do with.
            if (!editing && ctm_overlay_opened_for_page()) ctm_overlay_hide();
            *out = rest_http_response(200, editing ? R"({"ok":true,"editing":true})"
                                                   : R"({"ok":true,"editing":false})");
            return true;
        }

        // ⭐ The page reporting FOCUS. The gate follows it, so clicking away
        // hands the pad straight back to the game -- and the window stays,
        // because one vanishing mid-edit is worse than the bookkeeping is good.
        if (what == "focus") {
            RestJson json;
            std::string parseError;
            if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                // ⚠️ Says so rather than failing quietly. The page sends this
                // with a .catch that swallows errors, so a 400 here would
                // vanish entirely and look like the request was never made.
                device_log::input(device_log::msg()
                    << "ui/focus: body did not parse -- " << parseError
                    << " (body was: " << req.body << ")");
                *out = rest_error_response(400, parseError);
                return true;
            }
            device_log::input(device_log::msg()
                << "ui/focus: " << req.body);
            // ⓘ RestJson keeps parsed booleans in their own map, so a JSON
            // `true` arrives as a bool -- no string comparison needed.
            //
            // ⚠️ Absent means FALSE, deliberately: a malformed body should
            // release the gate rather than engage it. Releasing wrongly is a
            // nuisance; gating wrongly leaves someone unable to play.
            auto it = json.bools.find("focused");
            const bool on = (it != json.bools.end()) && it->second;
            // ⭐ A page claiming focus CONFIRMS a provisional gate -- the
            // window came forward, so the failsafe can stand down.
            if (on) ctm_rebind_clear_provisional();
            ctm_rebind_set_config_mode(on);
            // ⭐ AND THE FRONT IS FOLLOWED WHILE THE WINDOW HAS IT (2026-10-22),
            // however the window was opened: a notification that takes it is
            // made to give it back, and the log names what took it
            // (open_ui.inl, follow_front). ⓘ One follower at a time.
            if (on) ctm_open_ui::follow_front();

            const std::string notice = ctm_ui_take_notice();
            std::string body = std::string("{\"ok\":true,\"config_mode\":")
                             + (on ? "true" : "false");
            if (!notice.empty()) {
                body += ",\"notice\":\"" + rest_json_escape(notice) + "\"";
            }
            body += "}";
            *out = rest_http_response(200, body);
            return true;
        }

        // The page reporting its own teardown, sent with navigator.sendBeacon
        // so it survives the page being torn down.
        // ⭐ THE MANUAL ESCAPE HATCH. Stops gating and STAYS off, whatever
        // focus does -- otherwise clicking the page would turn it straight back
        // on and the control would look broken.
        //
        // ⓘ Two reasons to want it: adjusting settings at the desk while not
        // minding that the game sees the pad, and getting out when something is
        // stuck. The second is why it must not live only in a config file --
        // one you would have to find and hand-edit is not reachable in the
        // moment you need it.
        if (what == "hold") {
            RestJson json;
            std::string parseError;
            if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                *out = rest_error_response(400, parseError);
                return true;
            }
            auto it = json.bools.find("hold");
            const bool hold = (it != json.bools.end()) && it->second;
            ctm_rebind_set_gate_hold(hold);
            *out = rest_http_response(200, hold ? R"({"ok":true,"hold":true})"
                                                : R"({"ok":true,"hold":false})");
            return true;
        }

        // ⭐ OPEN ONLY, never close. For a page that has found itself in an
        // ordinary browser tab and wants a proper window.
        //
        // ⛔ It must NOT use reset: close_existing matches windows by TITLE, and
        // the browser window holding that tab has the same title -- so reset
        // closed the person's entire browser. Measured 2026-08-29.
        if (what == "spawn") {
            ctm_open_ui::open_new(g_rest_port);
            *out = rest_http_response(200, R"({"ok":true})");
            return true;
        }

        // ⭐ VIEW: the page says whether it is compact, so R3 sizes it from the
        // right table. Sent on every switch and whenever the page regains
        // focus, so a restarted listener learns it too.
        if (what == "view") {
            RestJson json;
            std::string parseError;
            if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                *out = rest_error_response(400, parseError);
                return true;
            }
            // ⓘ Noted whether or not the layout changed, and before the
            // early return below: the controller moves under L1/R1 without any
            // layout changing at all.
            auto ov = json.strings.find("ordinal");
            if (ov != json.strings.end()) ui_view_note_ordinal(ov->second);

            auto cv = json.bools.find("compact");
            auto qv = json.bools.find("quick");
            auto rv = json.bools.find("restore");
            const bool compact = (cv != json.bools.end()) && cv->second;
            const bool quick = compact && (qv != json.bools.end()) && qv->second;
            // The window coming back, not a switch: keep the size it was left at.
            const bool restore = (rv != json.bools.end()) && rv->second;
            ui_view_set(compact, quick, restore);
            *out = rest_http_response(200, std::string("{\"ok\":true,\"compact\":") +
                                               (compact ? "true" : "false") +
                                               ",\"quick\":" + (quick ? "true" : "false") + "}");
            return true;
        }

        // ⭐⭐ DRAG: the page saw a mousedown on empty space (T-237).
        //
        // ⓘ Fire and forget -- it answers at once and the drag runs on its own
        // thread until the button comes up. The page sends nothing further;
        // one POST per drag, not one per mouse-move.
        // ⚠️ Not guarded on config mode or the foreground: the window has just
        // been clicked, so it IS in front, and refusing here would only make a
        // drag fail silently the moment the checks disagreed.
        if (what == "drag") {
            ui_drag_begin();
            *out = rest_http_response(200, R"({"ok":true})");
            return true;
        }

        // ⭐⭐ POSITION and RESIZE: P and R from a keyboard (T-247).
        //
        // ⛔ The pad reaches both from its RAW REPORT -- Create at index 8
        // resizes, Options taps to snap -- and a keystroke cannot get there.
        // ➡️ These call the SAME two functions the pad does, so the two ways
        // in cannot drift apart.
        // ⓘ A tap, not the hold: holding Options steers the window with the
        // stick, which has no keyboard equivalent.
        if (what == "position") {
            ui_position_tap();
            *out = rest_http_response(200, R"({"ok":true})");
            return true;
        }
        if (what == "resize") {
            ui_size_next();
            *out = rest_http_response(200, R"({"ok":true})");
            return true;
        }
        // ⭐ THE CONFIG PREVIEW (rhoquinn8217, 2026-11-11): {"open": true} as PS
        // on a pad, or V, opens a box of its own beside the window, in front,
        // or brings an open one back beside it; {"open": false} closes it and
        // gives the front back to the window (open_ui.inl). ⓘ No body is an
        // open, as it was.
        if (what == "preview") {
            bool open = true;
            RestJson json;
            std::string parseError;
            if (!req.body.empty() && rest_parse_flat_json(req.body, &json, &parseError)) {
                auto it = json.bools.find("open");
                if (it != json.bools.end()) open = it->second;
            }
            ui_preview(open);
            *out = rest_http_response(200, R"({"ok":true})");
            return true;
        }
        // ⭐ A TOUR'S LARGE SIZE (rhoquinn8217, 2026-11-06: *"when tutorial
        // starts, resize the window to its large mode"*): {"large": true} as a
        // tour starts borrows the layout's large size; {"large": false,
        // "place": true or false} as it ends gives back the size from before,
        // and the window's place with it when the page is in the layout the
        // tour started in (config_move.inl).
        if (what == "tour-size") {
            RestJson json;
            std::string parseError;
            if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                *out = rest_error_response(400, parseError);
                return true;
            }
            auto large = json.bools.find("large");
            auto place = json.bools.find("place");
            ui_tour_size(large != json.bools.end() && large->second,
                         place != json.bools.end() && place->second);
            *out = rest_http_response(200, R"({"ok":true})");
            return true;
        }

        // ⭐ CLOSE: Circle, in Simple or Quick. The window ENDS -- it does not
        // hide behind the game (rhoquinn8217, 2026-09-09, reversing that
        // morning's park). The ways back are the chord and the tray icon's
        // "Open Controller Configs", and the listener remembers the layout, the size,
        // the place and the controller, so the next one comes back as this
        // one left. ⓘ WM_CLOSE through close_existing(), which matches on the
        // [ctm-app] marker and so can only ever reach our own window; the
        // page's teardown beacon releases the gate on the way out.
        if (what == "close") {
            // ⓘ The last look at the window and the close are ONE call, the
            // same one the tray's Quit and the listener stopping make.
            const bool ok = ui_close_window();
            *out = rest_http_response(200, ok ? R"({"ok":true})" : R"({"ok":false})");
            return true;
        }

        if (what == "closed") {
            // ⓘ Logged because it was silent: a close produced a focus report
            // but no beacon line, so there was no way to tell whether the
            // beacon fired at all. Focus happening to fire on close is luck --
            // this is the path meant to be reliable.
            device_log::input(device_log::msg()
                << "ui/closed: the page reported its own teardown");
            // ⓘ The tutorial's words have nothing left to stand beside.
            ui_tutorial_words_hide();
            ui_tour_pad(false);
            // ⓘ And a settings window that went with it: its device tag now.
            rest_device_tags_settle(std::string());
            // The other way out -- the X, or the browser going away. The
            // window may still be up for a moment; if it is, its place is
            // worth having.
            ui_view_remember_pos();
            // ⭐ A tour's window: nothing more of it kept, at this report's
            // twin above all (config_move::tour_window_going).
            ui_tour_window_going();
            ui_tour_shrunk(false);
            // ⓘ And a size a tour borrowed, for the next window.
            ui_tour_size(false, false);
            ctm_rebind_set_config_mode(false);
            // ⭐ AND A FULL-SCREEN GAME GETS THE FRONT BACK (rhoquinn8217,
            // 2026-10-09), when the window had the front as it went -- the
            // page says so -- and was raised over one. open_ui.inl.
            RestJson closing;
            std::string closingError;
            bool hadFront = false;
            if (rest_parse_flat_json(req.body, &closing, &closingError)) {
                auto hf = closing.bools.find("had_focus");
                hadFront = hf != closing.bools.end() && hf->second;
            }
            ctm_open_ui::give_front_back(hadFront);
            *out = rest_http_response(200, R"({"ok":true,"config_mode":false})");
            return true;
        }

        *out = rest_error_response(404, "unknown ui action");
        return true;
    }

    // ⭐⭐ GET /api/v1/lastpress -- WHICH PAD IS IN THE HAND (T-240).
    //
    // ⛔ ITS OWN ENDPOINT, AND DELIBERATELY TINY. The page polls /devices
    // every POLL_MS, which is four seconds -- fine for a battery reading and
    // useless for a legend that is meant to follow the pad you just pressed.
    // This answers in a few dozen bytes so the page can ask several times a
    // second while its window is in front, and stop when it is not.
    //
    // ⓘ The kind is what the caller actually wants -- "ds5", "ds4", "xbox",
    // "hid" -- because the page already maps a kind to a legend, including
    // rhoquinn8217's 2026-09-20 rule that a generic `hid` pad shows the Xbox
    // set. The ordinal rides along so the page can tell two pads of one kind
    // apart without asking again.
    //
    // ⓘ Empty strings mean "nothing has pressed anything yet", which is a
    // real state: a listener that has just started, or a window opened and not
    // yet touched. The page keeps its own fallback for that.
    if (req.path == "/api/v1/lastpress") {
        if (req.method != "GET") {
            *out = rest_error_response(405, "method not allowed", "Allow: GET, OPTIONS\r\n");
            return true;
        }
        std::string ordinal;
        std::string kind;
        const void *key = rebind_last_press_device();
        if (key != nullptr) {
            ordinal = ctm_ordinal_for_device(key);
            RestDeviceView view;
            // ⚠️ A pad that has since been unplugged still has a pointer here,
            // and its session is gone. Not an error: the answer is simply
            // empty, and the page falls back like it does before any press.
            if (!ordinal.empty() && rest_find_device(ordinal, &view)) {
                kind = view.kind;
            } else {
                ordinal.clear();
            }
        }
        *out = rest_http_response(200,
            std::string("{\"ordinal\":\"") + rest_json_escape(ordinal) +
            "\",\"kind\":\"" + rest_json_escape(kind) + "\"}");
        return true;
    }

    // GET /api/v1/keys
    if (req.path == "/api/v1/keys") {
        if (req.method != "GET") {
            *out = rest_error_response(405, "method not allowed", "Allow: GET, OPTIONS\r\n");
            return true;
        }
        *out = rest_http_response(200, rest_keys_json());
        return true;
    }

    // GET, POST /api/v1/configs
    // ⭐ The presets a UI can offer. ⓘ Listed by the agent rather than
    // hardcoded in the page, for the same reason /api/v1/keys exists: two
    // places naming the same thing is two places to disagree.
    if (req.path == "/api/v1/presets") {
        if (req.method != "GET") {
            *out = rest_error_response(405, "method not allowed", "Allow: GET, OPTIONS\r\n");
            return true;
        }
        std::string body = "{\"presets\":[";
        for (size_t i = 0; i < ctm_presets::preset_count(); ++i) {
            const ctm_presets::Preset &p = ctm_presets::kPresets[i];
            if (i) body += ",";
            body += "{\"name\":\"" + rest_json_escape(p.name) + "\"";
            // ⭐ What the picker shows; the name is what a config is named after.
            body += ",\"label\":\"" + rest_json_escape(p.label) + "\"";
            body += ",\"help\":\"" + rest_json_escape(p.help) + "\"";
            // ⭐ The settings themselves, so a UI can show what the preset
            // DOES rather than a sentence about it. ⓘ Derived display beats a
            // written description: the two cannot drift apart.
            body += ",\"settings\":[";
            for (size_t s = 0; s < p.count; ++s) {
                if (s) body += ",";
                body += "{\"key\":\"" + rest_json_escape(p.settings[s].key) + "\"";
                body += ",\"value\":\"" + rest_json_escape(p.settings[s].value) + "\"}";
            }
            body += "]";
            body += ",\"kinds\":[";
            bool first = true;
            // ⓘ Every kind the preset suits, because the settings page filters its
            // picker by this list: a kind missing here is a preset the page never
            // offers, however well it would work.
            auto addKind = [&](bool suits, const char *kind) {
                if (!suits) return;
                body += first ? "\"" : ",\"";
                body += kind;
                body += "\"";
                first = false;
            };
            addKind(p.ds5, "ds5");
            addKind(p.ds5_edge, "ds5_edge");
            addKind(p.ds4, "ds4");
            addKind(p.xbox, "xbox");
            body += "]}";
        }
        body += "]}";
        *out = rest_http_response(200, body);
        return true;
    }

    if (req.path == "/api/v1/configs") {
        if (req.method == "GET") {
            *out = rest_http_response(200, rest_configs_json());
            return true;
        }
        if (req.method == "POST") {
            RestJson json;
            std::string parseError;
            if (!rest_parse_flat_json(req.body, &json, &parseError)) {
                *out = rest_error_response(400, parseError);
                return true;
            }
            auto nameIt = json.strings.find("name");
            if (nameIt == json.strings.end()) {
                *out = rest_error_response(400, "name is required");
                return true;
            }
            std::string error;
            // ⭐ NO KIND (2026-09-12). A config is not tied to a controller
            // type, so a name is all it takes. A "kind" in the body, from an
            // older page, is ignored rather than refused.
            //
            // ⓘ A DEVICE may still be named. The new config is linked to it,
            // so it must be a device that takes a config, and a preset is
            // checked against it -- refused here, before anything is written,
            // rather than leaving a config behind that the link then refuses.
            std::string deviceKind;          // settings kind of the named device
            auto deviceIt = json.strings.find("device");
            if (deviceIt != json.strings.end()) {
                RestDeviceView view;
                if (!rest_find_device(deviceIt->second, &view)) {
                    *out = rest_error_response(400, deviceIt->second + " is not connected");
                    return true;
                }
                if (!config_store::kind_supports_config(view.kind)) {
                    *out = rest_error_response(400, rest_no_config_error(view));
                    return true;
                }
                deviceKind = config_store::settings_kind_for(view.kind);
            }
            // ⭐ An optional preset to start from. Absent means blank, which
            // is what create has always done -- so the plain path is
            // unchanged and a blank config is still one press away.
            const ctm_presets::Preset *preset = nullptr;
            auto presetIt = json.strings.find("preset");
            if (presetIt != json.strings.end() && !presetIt->second.empty()) {
                preset = ctm_presets::find(presetIt->second);
                if (preset == nullptr) {
                    *out = rest_error_response(400, "no preset named " + presetIt->second);
                    return true;
                }
                // ⓘ Only against a named device. With none, the config is for
                // whatever links to it later, and each controller then uses
                // what of the preset it can.
                if (!deviceKind.empty() && !ctm_presets::suits(*preset, deviceKind)) {
                    // ⛔ Named rather than ignored: a preset that cannot act on
                    // this controller would be a config that silently does
                    // nothing, which is the worst shape a setting can take.
                    *out = rest_error_response(400,
                        std::string(preset->name) + " is not for " + deviceKind);
                    return true;
                }
            }

            if (!config_store::create_config(nameIt->second, &error)) {
                *out = rest_error_response(409, error);
                return true;
            }

            if (preset != nullptr) {
                // ⓘ Through set_setting, the same comment-preserving writer
                // everything else uses -- so a preset config reads like any
                // hand-written one and can be edited the same way.
                for (size_t i = 0; i < preset->count; ++i) {
                    std::string writeError;
                    if (!config_store::set_setting(nameIt->second,
                                                   preset->settings[i].key,
                                                   preset->settings[i].value,
                                                   &writeError)) {
                        // ⚠️ The config EXISTS at this point. Reporting the
                        // failure and leaving it is honest; deleting it behind
                        // the user's back would be worse.
                        *out = rest_error_response(500,
                            "created " + nameIt->second + " but could not write " +
                            preset->settings[i].key + ": " + writeError);
                        return true;
                    }
                }
            }
            // Link the device that asked for it, if one was named -- creating a
            // config for a controller and not attaching it would surprise.
            if (deviceIt != json.strings.end()) {
                std::string ignored;
                rest_link_device(deviceIt->second, nameIt->second, &ignored);
            }
            *out = rest_http_response(200, rest_configs_json());
            return true;
        }
        *out = rest_error_response(405, "method not allowed", "Allow: GET, POST, OPTIONS\r\n");
        return true;
    }

    // /api/v1/configs/{name}[/settings|/archive|/autolink|/unautolink]
    static const char kCfgPrefix[] = "/api/v1/configs/";
    if (req.path.compare(0, sizeof(kCfgPrefix) - 1, kCfgPrefix) == 0) {
        const std::string rest = req.path.substr(sizeof(kCfgPrefix) - 1);
        const size_t slash = rest.find('/');
        const std::string name = rest.substr(0, slash);
        const std::string action = slash == std::string::npos ? std::string() : rest.substr(slash + 1);

        // The shared section is readable like any other config and writable by
        // no one. A UI must be able to SHOW what an unlinked device is reading
        // -- that invisibility is what made a stale value so hard to find --
        // without being able to change something that affects every device.
        if (config_store::lower(name) == kSharedName) {
            if (req.method == "GET" && action.empty()) {
                // `?kind=` picks the section the top level shows; [ds5] by
                // default, as it always was.
                const std::string asked = rest_shared::query_value(req.query, "kind");
                const std::string section = asked.empty() ? std::string("ds5")
                                                          : rest_shared::section_for(asked);
                if (section.empty()) {
                    *out = rest_error_response(400, "no shared section for kind " + asked +
                        " -- it reads none (a keyboard, a mouse or another part reads no section)");
                } else {
                    *out = rest_http_response(200, rest_shared_json(rest_collect_devices(), section));
                }
            } else {
                *out = rest_error_response(403,
                    "the shared section is read-only here -- edit ctm-device-config.txt "
                    "by hand. It applies to every device with no config linked, so a "
                    "change to it should be deliberate rather than something a UI does.");
            }
            return true;
        }

        if (!config_store::valid_name(name)) {
            *out = rest_error_response(404, "unknown path");
            return true;
        }
        config_store::ConfigFile cfg;
        if (!config_store::find_config(name, &cfg)) {
            *out = rest_error_response(404, "no config named " + name);
            return true;
        }

        if (action.empty()) {
            if (req.method != "GET") {
                *out = rest_error_response(405, "method not allowed", "Allow: GET, OPTIONS\r\n");
                return true;
            }
            *out = rest_http_response(200, rest_config_detail_json(cfg));
            return true;
        }

        if (req.method != "POST") {
            *out = rest_error_response(405, "method not allowed", "Allow: POST, OPTIONS\r\n");
            return true;
        }
        RestJson json;
        std::string parseError;
        if (!req.body.empty() && !rest_parse_flat_json(req.body, &json, &parseError)) {
            *out = rest_error_response(400, parseError);
            return true;
        }
        std::string error;

        if (action == "settings") {
            // Numbers and bools arrive typed; the file wants text either way.
            for (const auto &entry : json.strings) {
                if (!config_store::set_setting(name, entry.first, entry.second, &error)) {
                    *out = rest_error_response(400, error);
                    return true;
                }
            }
            for (const auto &entry : json.numbers) {
                if (!config_store::set_setting(name, entry.first,
                                               std::to_string(entry.second), &error)) {
                    *out = rest_error_response(400, error);
                    return true;
                }
            }
            for (const auto &entry : json.bools) {
                if (!config_store::set_setting(name, entry.first,
                                               entry.second ? "true" : "false", &error)) {
                    *out = rest_error_response(400, error);
                    return true;
                }
            }
            config_store::find_config(name, &cfg);
            *out = rest_http_response(200, rest_config_detail_json(cfg));
            return true;
        }

        if (action == "rename") {
            auto nameIt = json.strings.find("name");
            if (nameIt == json.strings.end()) {
                *out = rest_error_response(400, "name is required");
                return true;
            }
            if (!config_store::rename_config(name, nameIt->second, &error)) {
                *out = rest_error_response(409, error);
                return true;
            }
            // ⭐ And the controllers auto linking to it follow (auto_link_store.inl).
            auto_link_store::follow_rename(name, nameIt->second);
            // ⚠️ Re-point every live session that was reading it. The file moved
            // and its settings section moved with it, so a session left holding
            // the old name would silently fall back to the shared section --
            // a rename that quietly unlinks is worse than one that fails.
            for (const RestDeviceView &d : rest_collect_devices()) {
                if (config_store::lower(d.linkedConfig) != config_store::lower(name)) continue;
                std::string ignored;
                rest_link_device(d.ordinal, nameIt->second, &ignored);
            }
            *out = rest_http_response(200, rest_configs_json());
            return true;
        }

        if (action == "copy") {
            auto nameIt = json.strings.find("name");
            if (nameIt == json.strings.end()) {
                *out = rest_error_response(400, "name is required");
                return true;
            }
            if (!config_store::copy_config(name, nameIt->second, &error)) {
                *out = rest_error_response(409, error);
                return true;
            }
            // \u24d8 The copy is NOT linked here. Linking is a separate verb the
            // UI can call, and a copy made from Overview belongs to no
            // controller -- deciding for it would be guessing.
            *out = rest_http_response(200, rest_configs_json());
            return true;
        }

        if (action == "archive") {
            std::string movedTo;
            if (!config_store::archive_config(name, &error, &movedTo)) {
                *out = rest_error_response(400, error);
                return true;
            }
            // ⚠️ Drop linked devices back to the shared section HERE, rather
            // than waiting for the directory watcher. Otherwise the response
            // goes out while a device is still pointed at a file that is gone.
            for (const RestDeviceView &d : rest_collect_devices()) {
                if (config_store::lower(d.linkedConfig) != config_store::lower(name)) continue;
                std::string ignored;
                rest_link_device(d.ordinal, std::string(), &ignored);
            }
            *out = rest_http_response(200,
                "{\"archived_to\":\"" + rest_json_escape(movedTo) + "\"}");
            return true;
        }

        if (action == "autolink" || action == "unautolink") {
            std::string serial;
            auto serialIt = json.strings.find("serial");
            if (serialIt != json.strings.end()) serial = serialIt->second;
            else {
                auto deviceIt = json.strings.find("device");
                if (deviceIt == json.strings.end()) {
                    *out = rest_error_response(400, "serial or device is required");
                    return true;
                }
                RestDeviceView view;
                if (!rest_find_device(deviceIt->second, &view)) {
                    *out = rest_error_response(400, deviceIt->second + " is not connected");
                    return true;
                }
                // ⓘ Any config may claim any controller that takes one -- the
                // kind no longer has to match (2026-09-12). A device that takes
                // no config has nothing for a claim to act on.
                if (!config_store::kind_supports_config(view.kind)) {
                    *out = rest_error_response(400, rest_no_config_error(view));
                    return true;
                }
                serial = view.serial;
            }
            // ⭐ Kept in the controller's own file since 2026-11-10
            // (auto_link_store.inl): auto linking to another config moves it.
            const bool ok = action == "autolink"
                ? auto_link_store::add(name, serial, &error)
                : auto_link_store::remove(name, serial, &error);
            if (!ok) {
                *out = rest_error_response(action == "autolink" ? 409 : 400, error);
                return true;
            }
            *out = rest_http_response(200, rest_configs_json());
            return true;
        }

        *out = rest_error_response(404, "unknown path");
        return true;
    }

    return false;                    // not ours; fall through to the existing routes
}
