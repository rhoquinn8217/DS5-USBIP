// Tests for per-controller config files.
//
// WHAT THESE PROTECT. The property that matters most here is PRESERVATION: a
// write must not disturb comments, ordering, blank lines, or any key it did not
// name. Someone who hand-edited a config must not lose that work because a UI
// touched the file. Most of what follows exists for that one property.
//
// The rest guard the rules that are easy to state and easy to break silently:
// a config's settings load into ONE section every linked controller reads,
// whatever kind of controller it is -- and an older file with a kind still
// loads into that same section -- a serial is normalised the same way
// everywhere, and nothing reaches the file that could forge a line.
//
// WHAT THEY CANNOT DO. They say nothing about whether a linked config actually
// reaches a controller -- that is threading through the output path and needs
// hardware. Protecting logic, not behaviour.

#include "harness.h"
#include "units.h"

// Presets are plain data -- no Windows, no config file -- so the suite reads
// them directly rather than through the agent.
#include "config/config_presets.inl"
#include "config/default_config_rule.inl"

using namespace ctmtest;

namespace {

namespace cs = units::config_store;

// ⚠️ This comment used to claim configs/ here was scratch space. It was not:
// the runner executes from the build output directory, which is where a
// running agent keeps the USER's configs, and this suite wiped them (fixed
// 2026-08-31 -- tests_main.cpp now moves into a scratch directory first, so
// every relative path below is genuinely scratch).
void wipe_configs()
{
    std::error_code ignored;
    std::filesystem::remove_all("configs", ignored);
}

void write_config(const std::string &name, const std::string &body)
{
    std::filesystem::create_directories("configs");
    std::ofstream out("configs\\" + name + ".txt", std::ios::binary | std::ios::trunc);
    out << body;
    out.close();
    cs::reload_all();
}

std::string read_config(const std::string &name)
{
    std::ifstream in("configs\\" + name + ".txt", std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

// The controllers' own files (controller_settings.inl), beside configs/.
void wipe_controllers()
{
    std::error_code ignored;
    std::filesystem::remove_all("controllers", ignored);
}

void write_controller(const std::string &serial, const std::string &body)
{
    std::filesystem::create_directories("controllers");
    std::ofstream out("controllers\\" + serial + ".txt", std::ios::binary | std::ios::trunc);
    out << body;
    out.close();
}

std::string read_controller(const std::string &serial)
{
    std::ifstream in("controllers\\" + serial + ".txt", std::ios::binary);
    std::ostringstream all;
    all << in.rdbuf();
    return all.str();
}

bool contains(const std::string &haystack, const std::string &needle)
{
    return haystack.find(needle) != std::string::npos;
}

// How many times `needle` appears -- catches a key being duplicated rather
// than rewritten in place.
int count_of(const std::string &haystack, const std::string &needle)
{
    int count = 0;
    size_t at = 0;
    while ((at = haystack.find(needle, at)) != std::string::npos) { ++count; ++at; }
    return count;
}

} // namespace

int run_config_store_tests()
{
    wipe_configs();      // start from nothing, whatever a previous run left

    section("config store: a config is written whole, or left as it was");
    {
        // ⓘ A folder of its own, so the configs folder never sees this file.
        std::filesystem::create_directories("whole-write");
        const std::string path = "whole-write\\test.txt";
        const auto contents = [&path]() {
            std::ifstream in(path, std::ios::binary);
            std::stringstream buffer;
            buffer << in.rdbuf();
            return buffer.str();
        };
        std::string error;
        CTM_CHECK(cs::write_lines_whole(path, {"[settings]", "a = 1"}, &error));
        CTM_CHECK_EQ(contents(), std::string("[settings]\r\na = 1\r\n"));
        // ⭐ A write that cannot be finished, here because its new text cannot
        // be put down (a folder stands where it would go, as a full disk
        // would stop it): refused, and the old file is exactly as it was. A
        // writer that truncated the file first would have lost it.
        std::filesystem::create_directories(path + ".writing");
        CTM_CHECK(!cs::write_lines_whole(path, {"[settings]", "a = 2"}, &error));
        CTM_CHECK(error.find("could not write") != std::string::npos);
        CTM_CHECK_EQ(contents(), std::string("[settings]\r\na = 1\r\n"));
        std::filesystem::remove_all(path + ".writing");
        // A file held open with no sharing cannot be replaced either, and is
        // left as it was, with nothing beside it.
        HANDLE held = CreateFileA(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        CTM_CHECK(held != INVALID_HANDLE_VALUE);
        CTM_CHECK(!cs::write_lines_whole(path, {"[settings]", "a = 2"}, &error));
        if (held != INVALID_HANDLE_VALUE) CloseHandle(held);
        CTM_CHECK_EQ(contents(), std::string("[settings]\r\na = 1\r\n"));
        CTM_CHECK(!std::filesystem::exists(path + ".writing"));
        // And once nothing is in the way, the next write goes in.
        CTM_CHECK(cs::write_lines_whole(path, {"[settings]", "a = 3"}, &error));
        CTM_CHECK_EQ(contents(), std::string("[settings]\r\na = 3\r\n"));
        std::filesystem::remove_all("whole-write");
    }

    section("config store: names");
    CTM_CHECK(cs::valid_name("couch"));
    CTM_CHECK(cs::valid_name("ds5_custom-01"));
    CTM_CHECK(!cs::valid_name(""));
    CTM_CHECK(!cs::valid_name("has space"));
    CTM_CHECK(!cs::valid_name("dots.bad"));
    CTM_CHECK(!cs::valid_name("../escape"));          // must not reach outside configs/
    CTM_CHECK(!cs::valid_name("archive"));            // reserved: the archive folder
    CTM_CHECK(!cs::valid_name("shared"));             // reserved: the shared section
    CTM_CHECK(!cs::valid_name("SHARED"));
    CTM_CHECK(!cs::valid_name(std::string(49, 'a')));

    section("config store: a key or value cannot forge a line");
    CTM_CHECK(cs::valid_setting_key("gyro_mouse_px_per_360"));
    CTM_CHECK(!cs::valid_setting_key(""));
    CTM_CHECK(!cs::valid_setting_key("has=equals"));
    CTM_CHECK(!cs::valid_setting_key("has space"));
    CTM_CHECK(cs::valid_setting_value("64000"));
    CTM_CHECK(cs::valid_setting_value("!touchpad"));  // a real gate value
    CTM_CHECK(!cs::valid_setting_value("a\r\n[ds5_edge]"));   // would write a section
    CTM_CHECK(!cs::valid_setting_value("40 # comment"));      // would comment the line
    CTM_CHECK(!cs::valid_setting_value("has=equals"));

    section("config store: serials normalise the same way however punctuated");
    CTM_CHECK_EQ(cs::normalise_serial("AA:BB:CC:DD:EE:FF"), std::string("aabbccddeeff"));
    CTM_CHECK_EQ(cs::normalise_serial("aa-bb-cc-dd-ee-ff"), std::string("aabbccddeeff"));
    CTM_CHECK_EQ(cs::normalise_serial("aabbccddeeff"), std::string("aabbccddeeff"));
    CTM_CHECK_EQ(cs::normalise_serial(""), std::string(""));
    // ⛔ All zeros is no identity at all, however it is punctuated (T-157).
    CTM_CHECK_EQ(cs::normalise_serial("000000000000"), std::string(""));
    CTM_CHECK_EQ(cs::normalise_serial("00:00:00:00:00:00"), std::string(""));
    CTM_CHECK_EQ(cs::normalise_serial("0"), std::string(""));
    // ⚠️ ...and leading zeros are NOT all zeros: the Pro Controller keeps its
    // serial.
    CTM_CHECK_EQ(cs::normalise_serial("000000000001"), std::string("000000000001"));

    section("config store: the section a device reads");
    CTM_CHECK_EQ(cs::section_for("", "ds5"), std::string("ds5"));
    CTM_CHECK_EQ(cs::section_for("", "xbox"), std::string("xbox"));
    CTM_CHECK_EQ(cs::section_for("Couch", "ds5"), std::string("cfg:couch"));

    section("config store: ⭐ every kind of controller reads a config's ONE section");
    {
        // ⭐⭐ The decision this guards (rhoquinn8217, 2026-09-12): a config is
        // not tied to a controller type. These were "cfg:couch/ds5" and
        // "cfg:couch/ds5_edge" -- two sections, so a DualSense config could not
        // reach an Edge, let alone an Xbox pad.
        CTM_CHECK_EQ(cs::section_for("couch", "ds5_edge"), std::string("cfg:couch"));
        CTM_CHECK_EQ(cs::section_for("couch", "xbox"), std::string("cfg:couch"));
        CTM_CHECK_EQ(cs::config_section("COUCH"), std::string("cfg:couch"));

        // ⛔ And the resolver the report paths use agrees, byte for byte. It is
        // a separate copy (it is included before config_store), so a drift
        // between the two would be a link that reads nothing.
        CTM_CHECK_EQ(units::device_settings_section("ds5", "Couch"), std::string("cfg:couch"));
        CTM_CHECK_EQ(units::device_settings_section("xbox", "couch"), std::string("cfg:couch"));
        CTM_CHECK_EQ(units::device_settings_section("ds4", ""), std::string("ds4"));
        // A device with no kind takes no config, linked or not.
        CTM_CHECK_EQ(units::device_settings_section(nullptr, "couch"), std::string(""));
    }

    section("config store: which devices can take a config");
    // ⚠️ These are the SESSION kinds the agent actually uses. An earlier version
    // listed "ds5_edge", which the agent has never used, so a real DualSense
    // arriving as "ds5_usb" was refused a config entirely.
    CTM_CHECK(cs::kind_supports_config("ds5"));
    CTM_CHECK(cs::kind_supports_config("ds5_usb"));
    CTM_CHECK(cs::kind_supports_config("ds5e_usb"));
    // ⭐ WIDENED 2026-08-27: ds4 and xbox carry configs now, for button
    // rebinding. Buttons are the universal capability -- audio and gyro are the
    // exceptions layered on top.
    CTM_CHECK(cs::kind_supports_config("ds4"));
    CTM_CHECK(cs::kind_supports_config("xbox"));
    // ⛔ The puck is the unsupported case, and structurally so: composite
    // devices take an early return in handle_input and are forwarded verbatim,
    // so they never reach the paths a config would act on.
    CTM_CHECK(!cs::kind_supports_config("puck"));
    // ⛔ A keyboard and a mouse arrive as "hid". They keep their own software
    // and take no config -- device case 2.
    CTM_CHECK(!cs::kind_supports_config("hid"));
    CTM_CHECK(!cs::kind_supports_config("nonsense"));

    section("config store: ⭐ a session kind maps to the settings section name");
    // The section a setting is READ from comes from the USB product id, not the
    // session kind. A config stored under the session kind would load into a
    // section nothing ever reads -- a link that reports success and does
    // nothing.
    CTM_CHECK_EQ(cs::settings_kind_for("ds5"), std::string("ds5"));
    CTM_CHECK_EQ(cs::settings_kind_for("ds5_usb"), std::string("ds5"));
    CTM_CHECK_EQ(cs::settings_kind_for("ds5e_usb"), std::string("ds5_edge"));
    CTM_CHECK_EQ(cs::settings_kind_for("ds4"), std::string("ds4"));
    CTM_CHECK_EQ(cs::settings_kind_for("xbox"), std::string("xbox"));
    // ⓘ A kind the TV never sends must map to nothing, or a config could be
    // created that nothing can ever link to.
    CTM_CHECK_EQ(cs::settings_kind_for("puck"), std::string(""));

    section("config store: a created config names no kind, and writes land in [settings]");
    {
        std::string error;
        CTM_CHECK(cs::create_config("usbcfg", &error));
        cs::ConfigFile made;
        CTM_CHECK(cs::find_config("usbcfg", &made));
        CTM_CHECK_EQ(made.settingsBlock, std::string("settings"));
        const std::string body = read_config("usbcfg");
        CTM_CHECK(!contains(body, "kind"));
        CTM_CHECK(contains(body, "[settings]"));
        // and its settings land where every reader will look for them
        CTM_CHECK(cs::set_setting("usbcfg", "speaker_volume", "42", &error));
        CTM_CHECK(contains(read_config("usbcfg"), "[settings]\r\nspeaker_volume = 42"));
        CTM_CHECK_EQ(units::device_config_int("cfg:usbcfg", "speaker_volume", -1), 42);
    }

    wipe_configs();

    section("config store: settings load into the config's section");
    {
        write_config("couch",
            "[config]\r\nauto_link =\r\n\r\n"
            "[settings]\r\nspeaker_volume = 65\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:couch", "speaker_volume", -1), 65);
        // ...and does not leak into the shared section
        CTM_CHECK_EQ(units::device_config_int("ds5", "speaker_volume", -1), -1);
    }

    section("config store: ⭐ a config written before 2026-09-12 still loads");
    {
        // ⛔ Every config made until today says kind = ds5 and keeps its
        // settings in [ds5]. Dropping the kind must not drop those settings --
        // the block its kind names IS its settings, in the same one section.
        write_config("legacy",
            "[config]\r\nkind = ds5\r\nauto_link =\r\n\r\n"
            "[ds5]\r\nspeaker_volume = 65\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:legacy", "speaker_volume", -1), 65);
        cs::ConfigFile old;
        CTM_CHECK(cs::find_config("legacy", &old));
        CTM_CHECK_EQ(old.settingsBlock, std::string("ds5"));

        // ⭐ A write goes into the block it already has. A [settings] block
        // added beside it would win on the next load and silently drop every
        // setting the [ds5] block held.
        std::string error;
        CTM_CHECK(cs::set_setting("legacy", "gyro_to_mouse_gate", "L2", &error));
        const std::string body = read_config("legacy");
        CTM_CHECK(!contains(body, "[settings]"));
        CTM_CHECK(contains(body, "kind = ds5"));             // never rewritten away
        CTM_CHECK_EQ(units::device_config_int("cfg:legacy", "speaker_volume", -1), 65);
        CTM_CHECK_EQ(units::device_config_str("cfg:legacy", "gyro_to_mouse_gate"),
                     std::string("l2"));
    }

    section("config store: one block is the settings, and any other is ignored");
    {
        // ⚠️ A [ds5] block inside a ds5_edge file is a mistake. Silently
        // applying it would make the file behave differently from how it reads.
        write_config("edgecfg",
            "[config]\r\nkind = ds5_edge\r\nauto_link =\r\n\r\n"
            "[ds5]\r\nspeaker_volume = 11\r\n"
            "[ds5_edge]\r\nspeaker_volume = 22\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:edgecfg", "speaker_volume", -1), 22);

        // ⭐ [settings] wins over a kind block beside it. There is no right
        // order to merge two blocks in, so only one is taken.
        write_config("both",
            "[config]\r\nkind = ds5\r\nauto_link =\r\n\r\n"
            "[ds5]\r\nspeaker_volume = 11\r\nheadset_volume = 12\r\n"
            "[settings]\r\nspeaker_volume = 33\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:both", "speaker_volume", -1), 33);
        CTM_CHECK_EQ(units::device_config_int("cfg:both", "headset_volume", -1), -1);
    }

    section("config store: the [config] section is what makes a file a config");
    {
        // No [config] section: a stray file in configs/, not a config.
        write_config("noconfig", "[ds5]\r\nspeaker_volume = 50\r\n");
        cs::ConfigFile found;
        CTM_CHECK(!cs::find_config("noconfig", &found));
        // ⭐ A [config] section with no kind IS one -- no new config has a kind.
        write_config("nokind", "[config]\r\nauto_link =\r\n\r\n[settings]\r\nspeaker_volume = 50\r\n");
        CTM_CHECK(cs::find_config("nokind", &found));
        CTM_CHECK_EQ(units::device_config_int("cfg:nokind", "speaker_volume", -1), 50);
    }

    section("config store: ⭐ a write preserves comments, layout and other keys");
    {
        write_config("keep",
            "# a note someone wrote\r\n"
            "[config]\r\nkind = ds5\r\nauto_link =\r\n\r\n"
            "[ds5]\r\n"
            "speaker_volume = 40   # why it is 40\r\n"
            "#gyro_mouse_invert = 3\r\n"
            "\r\n");
        std::string error;
        CTM_CHECK(cs::set_setting("keep", "gyro_to_mouse_gate", "L2", &error));

        const std::string body = read_config("keep");
        CTM_CHECK(contains(body, "# a note someone wrote"));    // leading comment
        CTM_CHECK(contains(body, "why it is 40"));              // inline comment
        CTM_CHECK(contains(body, "speaker_volume = 40"));       // untouched key
        CTM_CHECK(contains(body, "gyro_to_mouse_gate = L2"));   // the new key
        CTM_CHECK(contains(body, "[config]"));                  // headers intact
    }

    section("config store: ⭐ a commented-out key is uncommented, not duplicated");
    {
        std::string error;
        CTM_CHECK(cs::set_setting("keep", "gyro_mouse_invert", "2", &error));
        const std::string body = read_config("keep");
        // Exactly one mention -- the commented line was rewritten in place.
        CTM_CHECK_EQ(count_of(body, "gyro_mouse_invert"), 1);
        CTM_CHECK(contains(body, "gyro_mouse_invert = 2"));
        CTM_CHECK(!contains(body, "#gyro_mouse_invert"));
    }

    section("config store: rewriting a key does not duplicate it either");
    {
        std::string error;
        CTM_CHECK(cs::set_setting("keep", "gyro_to_mouse_gate", "R2", &error));
        const std::string body = read_config("keep");
        CTM_CHECK_EQ(count_of(body, "gyro_to_mouse_gate"), 1);
        CTM_CHECK(contains(body, "gyro_to_mouse_gate = R2"));
    }

    section("config store: a bad key or value is refused BEFORE the write");
    {
        const std::string before = read_config("keep");
        std::string error;
        CTM_CHECK(!cs::set_setting("keep", "bad=key", "1", &error));
        CTM_CHECK(!error.empty());
        CTM_CHECK(!cs::set_setting("keep", "ok_key", "a\r\n[ds5]", &error));
        // ⭐ The file is byte-for-byte unchanged -- a refusal must not half-write.
        CTM_CHECK_EQ(read_config("keep"), before);
    }

    section("config store: create writes an empty settings block");
    {
        std::string error;
        CTM_CHECK(cs::create_config("fresh", &error));
        const std::string body = read_config("fresh");
        CTM_CHECK(contains(body, "[config]"));
        // ⭐ No auto_link line: which controllers read it is theirs to say (2026-11-10).
        CTM_CHECK(!contains(body, "auto_link"));
        CTM_CHECK(contains(body, "[settings]"));
        // ⛔ No kind line: nothing a new config holds is tied to one.
        CTM_CHECK(!contains(body, "kind ="));
        // ⭐ Deliberately empty: "all settings at defaults" and "nothing
        // overridden" are the same thing when an absent key is left alone.
        CTM_CHECK(!contains(body, "speaker_volume"));
        // ⛔ CRLF once, never CR CR LF: a text stream doubled the CR.
        CTM_CHECK(contains(body, "[config]\r\n"));
        CTM_CHECK(!contains(body, "\r\r"));
        // and a second create with the same name is refused
        CTM_CHECK(!cs::create_config("fresh", &error));
        CTM_CHECK(contains(error, "already exists"));
    }

    // ⭐ AUTO LINK IS THE CONTROLLER'S (rhoquinn8217, 2026-11-10: "store it
    // controller settings instead configs"): its own file names the config it
    // reads at every bridge (auto_link_store.inl), one config at a time.
    section("auto link: in the controller's own file, one config at a time");
    {
        namespace al = units::auto_link_store;
        wipe_controllers();
        std::string error;
        CTM_CHECK(cs::create_config("first", &error));
        CTM_CHECK(cs::create_config("second", &error));
        CTM_CHECK(al::add("first", "AA:BB:CC:DD:EE:FF", &error));
        CTM_CHECK_EQ(cs::auto_link_for("aabbccddeeff", "ds5"), std::string("first"));
        // written in the controller's file, and nothing in the config's
        CTM_CHECK(contains(read_controller("aabbccddeeff"), "auto_link = first"));
        CTM_CHECK(!contains(read_config("first"), "aabbccddeeff"));
        cs::ConfigFile listed;
        CTM_CHECK(cs::find_config("first", &listed) && listed.autoLink.size() == 1 &&
                  listed.autoLink[0] == "aabbccddeeff");

        // ⭐ ONE ANSWER PER CONTROLLER: auto linked to another config, it moves
        // there; there is no second claim to refuse.
        CTM_CHECK(al::add("second", "aabbccddeeff", &error));
        CTM_CHECK_EQ(cs::auto_link_for("aabbccddeeff", "ds5"), std::string("second"));
        CTM_CHECK(cs::find_config("first", &listed) && listed.autoLink.empty());

        // ⭐ A claim is honoured on any controller that takes a config. This
        // was "a kind that does not match does not match" until 2026-09-12;
        // a config is not tied to a controller type any more.
        CTM_CHECK_EQ(cs::auto_link_for("aabbccddeeff", "ds5e_usb"), std::string("second"));
        CTM_CHECK_EQ(cs::auto_link_for("aabbccddeeff", "xbox"), std::string("second"));
        // ⛔ ...but never on a device that takes no config at all.
        CTM_CHECK_EQ(cs::auto_link_for("aabbccddeeff", "hid"), std::string(""));
        CTM_CHECK_EQ(cs::auto_link_for("aabbccddeeff", "puck"), std::string(""));
        // an empty serial never auto-links
        CTM_CHECK_EQ(cs::auto_link_for("", "ds5"), std::string(""));
        // ⛔ Nor on a serial of ALL ZEROS (T-157's listener half). The Razer
        // Orochi V2's dongle reports `000000000000` -- and so does every other
        // one, so a claim on it would follow the model to the next dongle.
        CTM_CHECK_EQ(cs::auto_link_for("000000000000", "ds5"), std::string(""));
        CTM_CHECK(!al::add("second", "00:00:00:00:00:00", &error));
        CTM_CHECK(contains(error, "no usable serial"));
        // ⚠️ A serial that merely BEGINS with zeros is a real identity, and a
        // rule written as "starts with zeros" would have taken it away: the
        // Switch Pro Controller's `000000000001` links like any other.
        CTM_CHECK(al::add("first", "000000000001", &error));
        CTM_CHECK_EQ(cs::auto_link_for("000000000001", "ds5"), std::string("first"));
        // a config that is not there is refused
        CTM_CHECK(!al::add("nosuch", "aabbccddeeff", &error));
        CTM_CHECK(contains(error, "no config named"));

        // Removed from a config it does not auto link to: nothing changes.
        CTM_CHECK(al::remove("first", "aabbccddeeff", &error));
        CTM_CHECK_EQ(cs::auto_link_for("aabbccddeeff", "ds5"), std::string("second"));
        CTM_CHECK(al::remove("second", "aabbccddeeff", &error));
        CTM_CHECK_EQ(cs::auto_link_for("aabbccddeeff", "ds5"), std::string(""));
        CTM_CHECK(!contains(read_controller("aabbccddeeff"), "auto_link"));
        // ⭐ The rest of the controller's file is kept around it.
        CTM_CHECK(units::controller_settings::set_by_serial("aabbccddeeff", "speaker_volume", "60", &error));
        CTM_CHECK(al::add("first", "aabbccddeeff", &error));
        CTM_CHECK(contains(read_controller("aabbccddeeff"), "speaker_volume = 60") &&
                  contains(read_controller("aabbccddeeff"), "auto_link = first"));
    }

    section("auto link: a rename keeps its controllers, an archive holds them until it is back");
    {
        namespace al = units::auto_link_store;
        std::string error;
        CTM_CHECK(cs::create_config("armchair", &error));
        CTM_CHECK(al::add("armchair", "112233445566", &error));
        CTM_CHECK(cs::rename_config("armchair", "recliner", &error));
        al::follow_rename("armchair", "recliner");
        CTM_CHECK_EQ(cs::auto_link_for("112233445566", "ds5"), std::string("recliner"));
        CTM_CHECK(contains(read_controller("112233445566"), "auto_link = recliner"));
        // Archived: no config to read, and the controller's file keeps the name.
        std::string movedTo;
        CTM_CHECK(cs::archive_config("recliner", &error, &movedTo));
        CTM_CHECK_EQ(cs::auto_link_for("112233445566", "ds5"), std::string(""));
        CTM_CHECK(contains(read_controller("112233445566"), "auto_link = recliner"));
        // Put back by hand: auto linked again.
        std::error_code renamed;
        std::filesystem::rename(movedTo, "configs\\recliner.txt", renamed);
        CTM_CHECK(!renamed);
        cs::reload_all();
        CTM_CHECK_EQ(cs::auto_link_for("112233445566", "ds5"), std::string("recliner"));
        // A copy auto links nothing.
        CTM_CHECK(cs::copy_config("recliner", "recliner_copy", &error));
        cs::ConfigFile copied;
        CTM_CHECK(cs::find_config("recliner_copy", &copied) && copied.autoLink.empty());
        CTM_CHECK_EQ(cs::auto_link_for("112233445566", "ds5"), std::string("recliner"));
    }

    section("auto link: an older config's own line, moved into the controllers' files");
    {
        namespace al = units::auto_link_store;
        std::string error;
        // A controller whose own file names a config already keeps it.
        CTM_CHECK(cs::create_config("own", &error));
        write_controller("0a0b0c0d0e0f", "# kept\r\nauto_link = own\r\n");
        write_config("legacy",
            "# legacy\r\n[config]\r\nauto_link = 665544332211, 0a0b0c0d0e0f\r\n\r\n"
            "[settings]\r\nspeaker_volume = 40\r\n");
        // Before it is moved: honoured for a serial no controller's file names.
        CTM_CHECK_EQ(cs::auto_link_for("665544332211", "ds5"), std::string("legacy"));
        CTM_CHECK_EQ(cs::auto_link_for("0a0b0c0d0e0f", "ds5"), std::string("own"));
        al::move_old_claims();
        CTM_CHECK(contains(read_controller("665544332211"), "auto_link = legacy"));
        CTM_CHECK(contains(read_controller("0a0b0c0d0e0f"), "auto_link = own"));
        CTM_CHECK(!contains(read_config("legacy"), "665544332211"));
        CTM_CHECK(contains(read_config("legacy"), "speaker_volume = 40"));
        CTM_CHECK_EQ(cs::auto_link_for("665544332211", "ds5"), std::string("legacy"));
        CTM_CHECK_EQ(cs::auto_link_for("0a0b0c0d0e0f", "ds5"), std::string("own"));
        CTM_CHECK_EQ(units::device_config_int("cfg:legacy", "speaker_volume", -1), 40);
        // Moved once: a second pass changes nothing.
        const std::string before = read_controller("665544332211");
        al::move_old_claims();
        CTM_CHECK(read_controller("665544332211") == before);
        wipe_controllers();
    }

    section("config store: rename carries the file, its claim and its settings");
    {
        std::string error;
        write_config("oldname",
            "# oldname\r\n[config]\r\nkind = ds5\r\nauto_link = aabbccddeeff\r\n\r\n"
            "[ds5]\r\nspeaker_volume = 55\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:oldname", "speaker_volume", -1), 55);

        CTM_CHECK(cs::rename_config("oldname", "newname", &error));

        cs::ConfigFile gone, moved;
        CTM_CHECK(!cs::find_config("oldname", &gone));
        CTM_CHECK(cs::find_config("newname", &moved));
        // ⭐ Settings follow, under the new namespaced section.
        CTM_CHECK_EQ(units::device_config_int("cfg:newname", "speaker_volume", -1), 55);
        CTM_CHECK_EQ(units::device_config_int("cfg:oldname", "speaker_volume", -1), -1);
        // auto_link lives inside the file, so the claim moves with it.
        CTM_CHECK_EQ(cs::auto_link_for("aabbccddeeff", "ds5"), std::string("newname"));
        // and the header comment is corrected rather than left stale
        CTM_CHECK(contains(read_config("newname"), "# newname"));
    }

    section("config store: a rename to other capitals renames; the same spelling is nothing to do");
    {
        std::string error;
        // ⚠️ Made fresh: a file already there in other capitals keeps its own
        // spelling when it is written again, and the first check would pass
        // without renaming anything.
        std::filesystem::remove("configs\\capsname.txt");
        std::filesystem::remove("configs\\capsother.txt");
        write_config("capsname",
            "# capsname\r\n[config]\r\nkind = ds5\r\n\r\n[ds5]\r\nspeaker_volume = 44\r\n");
        write_config("capsother", "# capsother\r\n[config]\r\nkind = ds5\r\n");

        // ⛔ Until 2026-12-20 this was taken for nothing to do: answered as
        // done, and the name stayed as it was.
        CTM_CHECK(cs::rename_config("capsname", "CapsName", &error));
        cs::ConfigFile renamed;
        CTM_CHECK(cs::find_config("capsname", &renamed));
        CTM_CHECK_EQ(renamed.name, std::string("CapsName"));
        // On disk as well: the folder's listing is what the next start reads.
        std::string onDisk;
        for (const auto &entry : std::filesystem::directory_iterator("configs")) {
            const std::string stem = entry.path().stem().string();
            if (cs::lower(stem) == "capsname") onDisk = stem;
        }
        CTM_CHECK_EQ(onDisk, std::string("CapsName"));
        CTM_CHECK_EQ(units::device_config_int("cfg:capsname", "speaker_volume", -1), 44);
        CTM_CHECK(contains(read_config("CapsName"), "# CapsName"));

        // Asked for by its old name in any capitals.
        CTM_CHECK(cs::rename_config("CAPSNAME", "capsName", &error));
        CTM_CHECK(cs::find_config("capsname", &renamed));
        CTM_CHECK_EQ(renamed.name, std::string("capsName"));

        // The very same spelling is still nothing to do, and still done.
        CTM_CHECK(cs::rename_config("capsName", "capsName", &error));
        CTM_CHECK(cs::find_config("capsName", &renamed));
        CTM_CHECK_EQ(renamed.name, std::string("capsName"));

        // ⛔ Another config's name, in any capitals, is still taken.
        error.clear();
        CTM_CHECK(!cs::rename_config("capsName", "CAPSOTHER", &error));
        CTM_CHECK(contains(error, "already exists"));
        CTM_CHECK(cs::find_config("capsname", &renamed));
        CTM_CHECK_EQ(renamed.name, std::string("capsName"));
    }

    section("presets: every one is well formed and suits a real controller");
    {
        CTM_CHECK(ctm_presets::preset_count() >= 6);
        for (size_t i = 0; i < ctm_presets::preset_count(); ++i) {
            const ctm_presets::Preset &p = ctm_presets::kPresets[i];
            CTM_CHECK(p.name != nullptr && p.name[0] != '\0');
            CTM_CHECK(p.help != nullptr && p.help[0] != '\0');
            CTM_CHECK(p.count > 0);
            // Every key and value must survive the writer's own rules, or the
            // preset would fail halfway through creating a config.
            for (size_t k = 0; k < p.count; ++k) {
                CTM_CHECK(cs::valid_setting_key(p.settings[k].key));
                CTM_CHECK(cs::valid_setting_value(p.settings[k].value));
            }
            CTM_CHECK(p.ds5 || p.ds5_edge);
        }
    }

    section("presets: gyro-to-mouse-L2-aiming BINDS nothing, and hides the gyro");
    {
        // The one preset used WHILE PLAYING. Rebinding a face button here
        // would take it away from the game, which is why this preset binds
        // nothing and must go on binding nothing.
        //
        // ⭐ The suppression is not a binding, and the same reasoning argues
        // FOR it: with the gyro aiming the cursor, a game still reading the
        // gyro gives double input -- the camera drifting as the cursor moves
        // (2026-09-03).
        const ctm_presets::Preset *p = ctm_presets::find("gyro-to-mouse-L2-aiming");
        CTM_CHECK(p != nullptr);
        // GUARDED ON PURPOSE. CTM_CHECK records a failure and carries on, so
        // the line below used to dereference a null pointer the moment a preset
        // was renamed -- the binary died here and every test after it was lost,
        // with nothing on screen to say why (2026-09-19, the rename in this
        // very ticket). A find() that returns null is a normal test failure.
        if (p == nullptr) return 0;
        // ⓘ T-241: three, not two. The gate is a type AND a button now, so the
        // one line that said "L2" is two lines that say while_held and l2.
        CTM_CHECK_EQ(static_cast<int>(p->count), 3);

        bool gateType = false, gateButton = false, hidden = false, anyBinding = false;
        for (size_t k = 0; k < p->count; ++k) {
            const std::string key = p->settings[k].key;
            const std::string val = p->settings[k].value;
            if (key == "gyro_to_mouse_gate_type" && val == "while_held") gateType = true;
            // ⛔ The button is "l2", and the gate reads it as ANALOG TRAVEL past
            // 12% -- not as the DualSense's L2 bit, which sets far lighter. That
            // distinction lives in gate_button_held() and is checked in
            // gyro_mouse_test; here we only pin which button this preset names.
            if (key == "gyro_to_mouse_gate_button" && val == "l2") gateButton = true;
            if (key == "gyro_no_passthrough" && val == "true") hidden = true;
            // ⛔ The rule that matters: NO button is taken from the game.
            if (key.rfind("rebind_", 0) == 0 || key.rfind("turbo_", 0) == 0) {
                anyBinding = true;
            }
        }
        CTM_CHECK(gateType);
        CTM_CHECK(gateButton);
        CTM_CHECK(hidden);
        CTM_CHECK(!anyBinding);
    }

    section("presets: found by name, and only where they suit the controller");
    {
        CTM_CHECK(ctm_presets::find("gyro-to-mouse-always-on") != nullptr);
        CTM_CHECK(ctm_presets::find("GYRO-TO-MOUSE-ALWAYS-ON") != nullptr);
        CTM_CHECK(ctm_presets::find("stick-to-mouse") != nullptr);
        CTM_CHECK(ctm_presets::find("gyro-to-mouse-r3-hold") != nullptr);
        CTM_CHECK(ctm_presets::find("gyro-to-mouse-L2-aiming") != nullptr);
        CTM_CHECK(ctm_presets::find("touchpad-to-mouse") != nullptr);
        CTM_CHECK(ctm_presets::find("gyro-to-mouse-DS5-AT") != nullptr);
        // ⛔ The old names are gone, not aliased. A preset that needs a
        // particular pad says which in its name, and a stale name must fail
        // loudly rather than resolve to something similar.
        CTM_CHECK(ctm_presets::find("touchpad-mouse") == nullptr);
        CTM_CHECK(ctm_presets::find("steady-gyro-mouse") == nullptr);
        CTM_CHECK(ctm_presets::find("DS5-DS4-touchpad-to-mouse") == nullptr);
        CTM_CHECK(ctm_presets::find("DS5-gyro-to-mouse") == nullptr);
        CTM_CHECK(ctm_presets::find("gyro-to-mouse-on-r3") == nullptr);
        CTM_CHECK(ctm_presets::find("gyro-to-mouse-on-L2-aiming") == nullptr);
        CTM_CHECK(ctm_presets::find("gyro-to-stick-on-L2-aiming") == nullptr);
        // ⛔ A label is not a name: the API finds a preset by its name alone.
        CTM_CHECK(ctm_presets::find("touchpad-to-mouse (DS5|DS4)") == nullptr);
        if (const ctm_presets::Preset *t = ctm_presets::find("touchpad-to-mouse")) {
            CTM_CHECK(std::string(t->label) == "touchpad-to-mouse (DS5|DS4)");
        }
        // T-235 renamed these two. A config already made from either
        // keeps its own name, but the preset behind it is gone.
        CTM_CHECK(ctm_presets::find("gyro-to-mouse") == nullptr);
        CTM_CHECK(ctm_presets::find("L2-gyro-mouse-aiming") == nullptr);
        CTM_CHECK(ctm_presets::find("DS5-touchpad-to-mouse") == nullptr);
        CTM_CHECK(ctm_presets::find("nonsense") == nullptr);

        const ctm_presets::Preset *gyro = ctm_presets::find("gyro-to-mouse-always-on");
        CTM_CHECK(ctm_presets::suits(*gyro, "ds5"));
        CTM_CHECK(ctm_presets::suits(*gyro, "ds5_edge"));
        // ✅ A DS4 has a gyro, read at its own offsets since 2026-09-15. This line
        // used to assert the opposite, back when every mouse hook read DualSense
        // bytes and a DS4 preset would have been a config that did nothing.
        CTM_CHECK(ctm_presets::suits(*gyro, "ds4"));
        // ⛔ An Xbox pad has no gyro, and a kind that cannot act is still refused
        // rather than quietly accepted.
        CTM_CHECK(!ctm_presets::suits(*gyro, "xbox"));
        CTM_CHECK(!ctm_presets::suits(*gyro, "puck"));
    }

    section("presets: every name makes a config name the store accepts");
    {
        // ⛔ The page names a config made from a preset after it, and the store
        // takes letters, digits, _ and - alone. A preset's name is only a label
        // and may hold anything (rhoquinn8217, 2026-10-11: "touchpad-to-mouse
        // (DS5|DS4)"), so the page turns each run of characters that are not
        // letters or digits into one _, trimmed (configStemOf). Until then it
        // swapped only the hyphens, and "DS5/DS4-...", the first choice for the
        // touchpad one, would have made every use of that preset a 409.
        auto pageStem = [](const std::string &name) {
            std::string out;
            bool gap = false;
            for (char c : name) {
                const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                  (c >= '0' && c <= '9');
                if (!keep) { gap = true; continue; }
                if (gap && !out.empty()) out.push_back('_');
                out.push_back(c);
                gap = false;
            }
            return out;
        };
        for (size_t i = 0; i < ctm_presets::preset_count(); ++i) {
            // The name itself, and the 99th of them (no "_config" since 2026-10-11).
            CTM_CHECK(cs::valid_name(pageStem(ctm_presets::kPresets[i].name)));
            CTM_CHECK(cs::valid_name(pageStem(ctm_presets::kPresets[i].name) + "_99"));
            // Every preset shows something in the picker.
            CTM_CHECK(ctm_presets::kPresets[i].label != nullptr && *ctm_presets::kPresets[i].label);
        }
        CTM_CHECK(pageStem("touchpad-to-mouse (DS5|DS4)") == "touchpad_to_mouse_DS5_DS4");
        CTM_CHECK(pageStem("gyro-to-mouse (DS5)") == "gyro_to_mouse_DS5");
        CTM_CHECK(pageStem("stick-to-mouse") == "stick_to_mouse");
        // ⛔ The control: the old rule, hyphens only, makes a name the store refuses.
        CTM_CHECK(!cs::valid_name("touchpad_to_mouse (DS5|DS4)"));
    }

    section("presets: which pads each mouse preset suits");
    {
        // ⭐ Every pad with a layout has sticks (rhoquinn8217, 2026-09-15).
        const ctm_presets::Preset *stick = ctm_presets::find("stick-to-mouse");
        CTM_CHECK(stick != nullptr);
        if (stick) {
            CTM_CHECK(ctm_presets::suits(*stick, "ds5"));
            CTM_CHECK(ctm_presets::suits(*stick, "ds5_edge"));
            CTM_CHECK(ctm_presets::suits(*stick, "ds4"));
            CTM_CHECK(ctm_presets::suits(*stick, "xbox"));
        }
        // A touchpad: DualSense, Edge, DS4.
        const ctm_presets::Preset *touch = ctm_presets::find("touchpad-to-mouse");
        CTM_CHECK(touch != nullptr);
        if (touch) {
            CTM_CHECK(ctm_presets::suits(*touch, "ds4"));
            CTM_CHECK(!ctm_presets::suits(*touch, "xbox"));
        }
        // ⛔ Built around the adaptive trigger's break, which a DS4 does not have.
        const ctm_presets::Preset *steady = ctm_presets::find("gyro-to-mouse-DS5-AT");
        CTM_CHECK(steady != nullptr);
        if (steady) {
            CTM_CHECK(ctm_presets::suits(*steady, "ds5"));
            CTM_CHECK(!ctm_presets::suits(*steady, "ds4"));
            CTM_CHECK(!ctm_presets::suits(*steady, "xbox"));
        }
    }

    section("presets: the order is rhoquinn8217's");
    {
        // ⭐ The picker draws the array as it stands, and the order is theirs
        // (2026-10-11, listed in full by label; custom is the page's own first
        // row, not a preset).
        // ⭐ default_windows_config first since 2026-11-07: the config a first
        // install starts with, above the list of 2026-10-11.
        const char *const order[] = { "default_windows_config",
                                      "stick-to-mouse", "gyro-to-stick-L2-aiming",
                                      "gyro-to-mouse-always-on", "gyro-to-mouse-r3-hold",
                                      "gyro-to-mouse-L2-aiming", "gyro-to-mouse-DS5-AT",
                                      "touchpad-to-mouse" };
        const size_t want = sizeof(order) / sizeof(order[0]);
        CTM_CHECK(ctm_presets::preset_count() == want);
        for (size_t i = 0; i < ctm_presets::preset_count() && i < want; ++i) {
            CTM_CHECK(std::string(ctm_presets::kPresets[i].name) == order[i]);
        }
        if (const ctm_presets::Preset *at = ctm_presets::find("gyro-to-mouse-DS5-AT")) {
            CTM_CHECK(std::string(at->label) == "gyro-to-mouse (DS5 adaptive triggers)");
        }
    }

    section("presets: default_windows_config is aurora-tv's Windows sign-in list, Triangle blank, plus theirs");
    {
        // ⭐ rhoquinn8217, 2026-11-07: Square our keyboard, Triangle blank, two
        // fingers scrolling naturally, the left stick scrolling, R3 held for the
        // gyro mouse.
        const ctm_presets::Preset *p = ctm_presets::find("default_windows_config");
        CTM_CHECK(p != nullptr);
        if (p) {
            auto value = [&](const char *key) {
                for (size_t i = 0; i < p->count; ++i) {
                    if (std::string(p->settings[i].key) == key) return std::string(p->settings[i].value);
                }
                return std::string();
            };
            CTM_CHECK(value("rebind_0") == "Enter");
            CTM_CHECK(value("rebind_1") == "Escape");
            CTM_CHECK(value("rebind_2") == "KeyboardDS5_USBIP");
            CTM_CHECK(value("rebind_3").empty());
            CTM_CHECK(value("rebind_12") == "ArrowUp" && value("rebind_13") == "ArrowDown" &&
                      value("rebind_14") == "ArrowLeft" && value("rebind_15") == "ArrowRight");
            CTM_CHECK(value("rebind_7") == "MouseLeft" && value("rebind_6") == "MouseRight");
            CTM_CHECK(value("right_stick_mode") == "mouse");
            CTM_CHECK(value("left_stick_mode") == "scroll");
            CTM_CHECK(value("touchpad_to_mouse") == "true");
            CTM_CHECK(value("touchpad_one_finger_tap") == "MouseLeft");
            CTM_CHECK(value("touchpad_two_finger_tap") == "MouseRight");
            CTM_CHECK(value("touchpad_scroll") == "2" && value("touchpad_scroll_natural") == "true");
            CTM_CHECK(value("gyro_to_mouse_gate_type") == "while_held" &&
                      value("gyro_to_mouse_gate_button") == "r3");
            // Pressing the touchpad clicks; and no steadying on the triggers
            // (their word: letting go of R3 stops the cursor).
            CTM_CHECK(value("touchpad_press_touch_drag") == "MouseLeft");
            CTM_CHECK(value("left_trigger_steady_cursor_pull").empty() &&
                      value("right_trigger_steady_cursor_pull").empty());
            // ⭐ And Desktop Mode's since 2026-11-12: Create Tab, L1 and R1 Window
            // Select, the right stick on sqrt at its speed; PS and Triangle
            // unbound, right click the two-finger tap.
            CTM_CHECK(value("rebind_8") == "Tab");
            CTM_CHECK(value("rebind_4") == "WindowSelectBack" && value("rebind_5") == "WindowSelectNext");
            CTM_CHECK(value("right_stick_mouse_curve") == "sqrt" && value("right_stick_mouse_deadzone") == "13" &&
                      value("right_stick_mouse_speed") == "2400");
            CTM_CHECK(value("rebind_16").empty() && value("rebind_3").empty());
            CTM_CHECK(std::string(p->label) == "default_windows_config");
            CTM_CHECK(ctm_presets::suits(*p, "ds5") && ctm_presets::suits(*p, "ds5_edge") &&
                      ctm_presets::suits(*p, "ds4") && ctm_presets::suits(*p, "xbox"));
            CTM_CHECK(std::string(default_config::kName) == p->name);
        }
    }

    section("default_windows_config: made at any install, the first controller's turn after a fresh one only");
    {
        using default_config::First;
        // ⭐ Fresh is the installer's word: no copy installed as it started,
        // which a reinstall after an uninstall is too.
        CTM_CHECK(default_config::fresh(true, true));      // a new stamp, and the installer says fresh
        CTM_CHECK(!default_config::fresh(true, false));    // an upgrade
        CTM_CHECK(!default_config::fresh(false, true));    // no install this start
        CTM_CHECK(default_config::installer_says_fresh("install = fresh"));
        CTM_CHECK(default_config::installer_says_fresh("install = fresh\r"));
        CTM_CHECK(default_config::installer_says_fresh(" install = fresh "));
        CTM_CHECK(!default_config::installer_says_fresh("install = upgrade"));
        CTM_CHECK(!default_config::installer_says_fresh(""));   // an installer from before
        CTM_CHECK(std::string(default_config::kInstallFresh) == "install = fresh" &&
                  std::string(default_config::kInstallUpgrade) == "install = upgrade");
        // The first controller that takes a config has the turn; one auto linked keeps its own.
        CTM_CHECK(default_config::first_controller(true, true, false) == First::Claim);
        CTM_CHECK(default_config::first_controller(true, true, true) == First::Leave);
        // A device that takes no config leaves the turn for a controller; none waiting, nothing.
        CTM_CHECK(default_config::first_controller(true, false, false) == First::None);
        CTM_CHECK(default_config::first_controller(false, true, false) == First::None);
        CTM_CHECK(default_config::first_line() == "default_windows_config_first_controller = 1\n");
        CTM_CHECK(default_config::parse_first("1") && !default_config::parse_first("0") &&
                  !default_config::parse_first(""));
    }

    section("default_windows_config: a copy made before is brought up to date only if nobody edited it (2026-11-12)");
    {
        using default_config::Copy;
        const default_config::Pairs before = {{"rebind_0", "Enter"}, {"touchpad_scroll", "2"}};
        const default_config::Pairs now = {{"rebind_0", "Enter"}, {"touchpad_scroll", "2"}, {"rebind_8", "Tab"}};
        // As it shipped, with the reader's folding and a blank left behind: unedited.
        CTM_CHECK(default_config::copy_state({{"REBIND_0", "enter"}, {"touchpad_scroll", "2"}, {"rebind_9", ""}},
                                             now, before) == Copy::Unedited);
        // Already the preset now: nothing to do.
        CTM_CHECK(default_config::copy_state(now, now, before) == Copy::Current);
        // A value changed, a key added or one taken away: edited, left alone.
        CTM_CHECK(default_config::copy_state({{"rebind_0", "Space"}, {"touchpad_scroll", "2"}}, now, before) ==
                  Copy::Edited);
        CTM_CHECK(default_config::copy_state({{"rebind_0", "Enter"}, {"touchpad_scroll", "2"}, {"rebind_3", "KeyA"}},
                                             now, before) == Copy::Edited);
        CTM_CHECK(default_config::copy_state({{"rebind_0", "Enter"}}, now, before) == Copy::Edited);
        // ⭐ The real preset as it shipped reads as unedited against the preset now.
        default_config::Pairs shipped, current;
        for (const auto &s : ctm_presets::kDefaultWindowsConfigV1) shipped.emplace_back(s.key, s.value);
        const ctm_presets::Preset *p = ctm_presets::find(default_config::kName);
        CTM_CHECK(p != nullptr);
        if (p != nullptr) {
            for (size_t i = 0; i < p->count; ++i) current.emplace_back(p->settings[i].key, p->settings[i].value);
            CTM_CHECK(default_config::copy_state(shipped, current, shipped) == Copy::Unedited);
            CTM_CHECK(default_config::copy_state(current, current, shipped) == Copy::Current);
            // Nothing it shipped with has gone, so bringing it up to date clears nothing.
            CTM_CHECK(default_config::dropped_keys(current, shipped).empty());
        }
        // A key the preset no longer has is cleared, as it was written; a
        // blank one, or one only written in another case, is not.
        const std::vector<std::string> gone = default_config::dropped_keys(
            {{"REBIND_0", "Space"}}, {{"rebind_0", "Enter"}, {"Touchpad_Scroll", "2"}, {"rebind_9", ""}});
        CTM_CHECK_EQ(gone.size(), static_cast<size_t>(1));
        CTM_CHECK(!gone.empty() && gone[0] == "Touchpad_Scroll");
    }

    section("default_windows_config: Desktop Mode's hand-over reads it for that bridge alone (2026-11-12)");
    {
        using default_config::StartWhy;
        // ⭐ Handed over, the config there: it, for this bridge, over any auto link.
        auto s = default_config::start_link(true, true, "touchpad_to_mouse", "");
        CTM_CHECK(s.config == "default_windows_config" && s.thisBridgeOnly && s.why == StartWhy::DesktopMode);
        s = default_config::start_link(true, true, "", "");
        CTM_CHECK(s.config == "default_windows_config" && s.thisBridgeOnly && s.why == StartWhy::DesktopMode);
        // ⓘ Over the first controller's link as well: the hand-over decides this bridge.
        s = default_config::start_link(true, true, "", "default_windows_config");
        CTM_CHECK(s.config == "default_windows_config" && s.thisBridgeOnly && s.why == StartWhy::DesktopMode);
        // Not handed over: the auto link, kept, as ever.
        s = default_config::start_link(false, true, "touchpad_to_mouse", "");
        CTM_CHECK(s.config == "touchpad_to_mouse" && !s.thisBridgeOnly && s.why == StartWhy::AutoLink);
        // Handed over with no default_windows_config (archived): as without the word.
        s = default_config::start_link(true, false, "touchpad_to_mouse", "");
        CTM_CHECK(s.config == "touchpad_to_mouse" && !s.thisBridgeOnly && s.why == StartWhy::AutoLink);
        // The first controller's link for this bridge, with no auto link and no hand-over.
        s = default_config::start_link(false, true, "", "default_windows_config");
        CTM_CHECK(s.config == "default_windows_config" && s.thisBridgeOnly && s.why == StartWhy::FirstController);
        // Nothing at all: the controller's own buttons.
        s = default_config::start_link(false, false, "", "");
        CTM_CHECK(s.config.empty() && !s.thisBridgeOnly && s.why == StartWhy::None);
    }

    section("presets: a label names a button as {btn:N}, for the page to draw");
    {
        // ⭐ As a preset's words do (rhoquinn8217, 2026-10-28, asked whether
        // New's list should show the legend's symbols too: "2. yes").
        const char *const want[][2] = {
            { "gyro-to-stick-L2-aiming", "gyro-to-stick (on {btn:6} for aiming)" },
            { "gyro-to-mouse-r3-hold", "gyro-to-mouse (on {btn:11})" },
            { "gyro-to-mouse-L2-aiming", "gyro-to-mouse (on {btn:6} for aiming)" } };
        for (const auto &w : want) {
            const ctm_presets::Preset *p = ctm_presets::find(w[0]);
            CTM_CHECK(p != nullptr);
            if (p) CTM_CHECK(std::string(p->label) == w[1]);
        }
    }

    section("presets: every mouse mode shares the desktop bindings");
    {
        const char *const names[] = { "gyro-to-mouse-always-on", "touchpad-to-mouse",
                                      "stick-to-mouse" };
        for (const char *name : names) {
            const ctm_presets::Preset *p = ctm_presets::find(name);
            CTM_CHECK(p != nullptr);
            bool enter = false, escape = false, keyboard = false;
            bool arrows = false, click = false;
            for (size_t k = 0; k < p->count; ++k) {
                const std::string key = p->settings[k].key;
                const std::string value = p->settings[k].value;
                if (key == "rebind_0" && value == "Enter") enter = true;
                if (key == "rebind_1" && value == "Escape") escape = true;
                // ⭐ Square opens OUR on-screen keyboard (2026-09-02). It was
                // deliberately unbound while the only option was Steam's, which
                // a rebound pad could not drive.
                if (key == "rebind_2" && value == "KeyboardDS5_USBIP") keyboard = true;
                if (key == "rebind_12" && value == "ArrowUp") arrows = true;
                if (key == "rebind_7" && value == "MouseLeft") click = true;
            }
            CTM_CHECK(enter);
            CTM_CHECK(escape);
            CTM_CHECK(keyboard);         // Square opens the keyboard
            CTM_CHECK(arrows);
            CTM_CHECK(click);
        }
    }

    section("presets: each mouse mode drives the cursor its own way");
    {
        auto has = [](const char *presetName, const char *key, const char *value) {
            const ctm_presets::Preset *p = ctm_presets::find(presetName);
            if (p == nullptr) return false;
            for (size_t k = 0; k < p->count; ++k) {
                if (std::string(p->settings[k].key) == key &&
                    std::string(p->settings[k].value) == value) return true;
            }
            return false;
        };
        auto mentions = [](const char *presetName, const char *key) {
            const ctm_presets::Preset *p = ctm_presets::find(presetName);
            if (p == nullptr) return false;
            for (size_t k = 0; k < p->count; ++k) {
                if (std::string(p->settings[k].key) == key) return true;
            }
            return false;
        };

        // ⓘ T-241: "always on" is the type with NO button -- a gate nothing can
        // close -- so this preset names one key where it used to name one value.
        CTM_CHECK(has("gyro-to-mouse-always-on", "gyro_to_mouse_gate_type", "until_held"));
        CTM_CHECK(!mentions("gyro-to-mouse-always-on", "gyro_to_mouse_gate_button"));
        // ⭐⭐ SCROLL IS THE LEFT STICK, AND THIS ASSERTION IS REVERSED
        // (rhoquinn8217, 2026-09-10). It used to check the opposite, guarding a
        // decision from 2026-09-03 that scroll belonged on the touchpad so that
        // neither stick was spent. ⓘ That check did its job: it failed the
        // moment the preset changed, which is how a reversal should be noticed.
        //
        // ➡️ What changed is who the preset is for. A gyro belongs to plenty of
        // controllers with no touchpad, and a preset that needs one cannot serve
        // them. The DualSense-only shapes now say so in their names, and this
        // one is deliberately not among them.
        CTM_CHECK(has("gyro-to-mouse-always-on", "left_stick_mode", "scroll"));
        CTM_CHECK(has("gyro-to-mouse-always-on", "left_stick_no_passthrough", "true"));
        CTM_CHECK(!mentions("gyro-to-mouse-always-on", "right_stick_mode"));
        // ⛔ And it must not reach for a touchpad at all, which is the whole
        // point of the change.
        CTM_CHECK(!mentions("gyro-to-mouse-always-on", "touchpad_scroll"));

        // ⭐ EACH PRESET HIDES ITS OWN SOURCE AND NOBODY ELSE'S. A single
        // setting could not say "hide the gyro but leave my sticks alone",
        // which is why there are three (rhoquinn8217, 2026-09-03).
        CTM_CHECK(has("gyro-to-mouse-always-on", "gyro_no_passthrough", "true"));
        CTM_CHECK(!mentions("gyro-to-mouse-always-on", "right_stick_no_passthrough"));
        CTM_CHECK(!mentions("gyro-to-mouse-always-on", "touchpad_no_passthrough"));

        CTM_CHECK(has("touchpad-to-mouse", "touchpad_no_passthrough", "true"));
        CTM_CHECK(!mentions("touchpad-to-mouse", "gyro_no_passthrough"));

        // ⓘ The DualSense one scrolls with ONE finger now. Both thumbs are free
        // in it -- the triggers press and the gyro points -- so nothing is
        // competing for the pad and two fingers buy nothing.
        CTM_CHECK(has("gyro-to-mouse-DS5-AT", "touchpad_scroll", "1"));

        CTM_CHECK(has("stick-to-mouse", "right_stick_no_passthrough", "true"));
        CTM_CHECK(has("stick-to-mouse", "left_stick_no_passthrough", "true"));
        CTM_CHECK(!mentions("stick-to-mouse", "gyro_no_passthrough"));

        // ⛔ And the superseded single key is gone from every preset.
        CTM_CHECK(!mentions("gyro-to-mouse-always-on", "mouse_exclusive"));
        CTM_CHECK(!mentions("touchpad-to-mouse", "mouse_exclusive"));
        CTM_CHECK(!mentions("stick-to-mouse", "mouse_exclusive"));

        CTM_CHECK(has("touchpad-to-mouse", "touchpad_to_mouse", "true"));
        // ⓘ Two fingers here -- one finger cannot scroll while one finger is
        // already pointing. The gyro preset's ONE is checked above.
        CTM_CHECK(has("touchpad-to-mouse", "touchpad_scroll", "2"));
        // ⓘ The borrow rule -- gyro does not suppress the touchpad -- is
        // asserted with the other suppression checks above.
        // ⭐ T-242: the one bool became two keys, because it hard-coded TWO
        // actions and a single remap target cannot carry both.
        CTM_CHECK(has("touchpad-to-mouse", "touchpad_one_finger_tap", "MouseLeft"));
        // ⛔ RIGHT, not left. The bool meant one finger left and TWO FINGERS
        // RIGHT; setting this to MouseLeft as well would keep the key and
        // quietly lose the right click the preset has always had.
        CTM_CHECK(has("touchpad-to-mouse", "touchpad_two_finger_tap", "MouseRight"));
        CTM_CHECK(has("touchpad-to-mouse", "touchpad_press_touch_drag", "MouseLeft"));
        // ⓘ And the superseded bools are gone from the preset, though the
        // listener still READS them so an older config keeps its behaviour.
        CTM_CHECK(!mentions("touchpad-to-mouse", "touchpad_tap_click"));
        CTM_CHECK(!mentions("touchpad-to-mouse", "touchpad_click_drag"));
        // The hand is on the pad here, so the sticks are left alone.
        CTM_CHECK(!mentions("touchpad-to-mouse", "left_stick_mode"));
        CTM_CHECK(!mentions("touchpad-to-mouse", "right_stick_mode"));

        // ⭐ Each stick says what IT does, rather than a job naming a stick.
        CTM_CHECK(has("stick-to-mouse", "right_stick_mode", "mouse"));
        CTM_CHECK(has("stick-to-mouse", "left_stick_mode", "scroll"));
    }

    section("presets: the two gyro modes differ ONLY in the gate (T-235)");
    {
        // gyro-to-mouse-r3-hold is a hand copy of gyro-to-mouse-always-on with
        // one line changed, because a Preset points at one settings array and
        // cannot say "that one, but gated". So the copy DRIFTS: a setting added
        // to one and forgotten in the other is invisible until someone uses the
        // preset. This compares them key by key and names the gate as the one
        // allowed difference.
        const ctm_presets::Preset *always = ctm_presets::find("gyro-to-mouse-always-on");
        const ctm_presets::Preset *r3 = ctm_presets::find("gyro-to-mouse-r3-hold");
        CTM_CHECK(always != nullptr);
        CTM_CHECK(r3 != nullptr);
        if (always == nullptr || r3 == nullptr) return 0;

        // ⚠️ T-241: THE COUNTS NO LONGER MATCH, AND THAT IS CORRECT. The gate
        // is a type plus a button, and "always on" needs no button -- so the R3
        // copy carries one key its twin does not. Comparing counts would now
        // fail on the one difference the presets are ALLOWED to have.
        // ➡️ So compare everything that is NOT the gate, in order, which is the
        // drift this section exists to catch, and pin the gate separately below.
        auto without_gate = [](const ctm_presets::Preset *p) {
            std::vector<std::pair<std::string, std::string>> out;
            for (size_t k = 0; k < p->count; ++k) {
                const std::string key = p->settings[k].key;
                if (key.rfind("gyro_to_mouse_gate", 0) == 0) continue;
                out.push_back(std::make_pair(key, std::string(p->settings[k].value)));
            }
            return out;
        };
        const auto rest_always = without_gate(always);
        const auto rest_r3 = without_gate(r3);
        CTM_CHECK_EQ(static_cast<int>(rest_r3.size()), static_cast<int>(rest_always.size()));
        if (rest_r3.size() == rest_always.size()) {
            for (size_t k = 0; k < rest_always.size(); ++k) {
                CTM_CHECK_EQ(rest_r3[k].first, rest_always[k].first);
                CTM_CHECK_EQ(rest_r3[k].second, rest_always[k].second);
            }
        }

        // And the gate, which is the one difference they are allowed.
        auto value_of = [](const ctm_presets::Preset *p, const char *key) {
            for (size_t k = 0; k < p->count; ++k) {
                if (std::string(p->settings[k].key) == key) return std::string(p->settings[k].value);
            }
            return std::string();
        };
        CTM_CHECK_EQ(value_of(always, "gyro_to_mouse_gate_type"), std::string("until_held"));
        CTM_CHECK_EQ(value_of(always, "gyro_to_mouse_gate_button"), std::string());
        CTM_CHECK_EQ(value_of(r3, "gyro_to_mouse_gate_type"), std::string("while_held"));
        CTM_CHECK_EQ(value_of(r3, "gyro_to_mouse_gate_button"), std::string("r3"));

        // ⓘ That R3 is a gate the parser knows is gyro_mouse_test's job, and
        // that the schema OFFERS it is schema_json_test's. Both would otherwise
        // be checked here against a copy of the string.
    }

    section("presets: a trigger steadies the gyro cursor for the click (T-235)");
    {
        // ⭐ Why both gyro presets carry four trigger settings: a gyro cursor
        // DRIFTS while a finger works a trigger, so the click lands somewhere
        // other than where you were pointing. "immediate" freezes it from the
        // first movement, and press_at 10 -- the schema's minimum -- registers
        // the click as early in the travel as it can.
        const char *const gyroPresets[] = { "gyro-to-mouse-always-on",
                                            "gyro-to-mouse-r3-hold" };
        for (const char *name : gyroPresets) {
            const ctm_presets::Preset *p = ctm_presets::find(name);
            CTM_CHECK(p != nullptr);
            if (p == nullptr) continue;
            std::string lsteady, rsteady, lat, rat;
            for (size_t k = 0; k < p->count; ++k) {
                const std::string key = p->settings[k].key;
                if (key == "left_trigger_steady_cursor_pull") lsteady = p->settings[k].value;
                if (key == "right_trigger_steady_cursor_pull") rsteady = p->settings[k].value;
                if (key == "left_trigger_press_at") lat = p->settings[k].value;
                if (key == "right_trigger_press_at") rat = p->settings[k].value;
            }
            CTM_CHECK_EQ(lsteady, std::string("immediate"));
            CTM_CHECK_EQ(rsteady, std::string("immediate"));
            CTM_CHECK_EQ(lat, std::string("10"));
            CTM_CHECK_EQ(rat, std::string("10"));
        }
        // ⛔ The L2 aiming preset is the exception and must stay one: it is used
        // WHILE PLAYING, and steadying the cursor there would take the triggers
        // from the game.
        const ctm_presets::Preset *aim = ctm_presets::find("gyro-to-mouse-L2-aiming");
        CTM_CHECK(aim != nullptr);
        if (aim) {
            for (size_t k = 0; k < aim->count; ++k) {
                const std::string key = aim->settings[k].key;
                CTM_CHECK(key.find("_trigger_") == std::string::npos);
            }
        }
    }

    section("presets: no tuning numbers, on purpose");
    {
        // Speeds, curves and sensitivities are left to the measured defaults;
        // a number written here would be a guess competing with them.
        const char *const tuning[] = {
            "gyro_mouse_px_per_360", "gyro_mouse_min_sens", "gyro_mouse_max_sens",
            // ⚠️ Per stick now. The old shared names would still be listed here
            // and match nothing, so this test would pass while checking nothing
            // (2026-09-03).
            "right_stick_mouse_speed", "right_stick_mouse_curve",
            "right_stick_mouse_deadzone", "right_stick_scroll_speed",
            "left_stick_mouse_speed", "left_stick_mouse_curve",
            "left_stick_mouse_deadzone", "left_stick_scroll_speed",
            "touchpad_mouse_speed", "touchpad_scroll_speed"
        };
        // ⭐ ONE EXCEPTION, AND IT IS NOT A GUESS: default_windows_config's
        // right stick is Desktop Mode's, copied from the TV so a controller it
        // hands over moves the pointer as it did (rhoquinn8217, 2026-11-12).
        // Only those three keys, and only at those values.
        const auto desktopMode = [](const std::string &preset, const std::string &key, const std::string &value) {
            return preset == default_config::kName &&
                   ((key == "right_stick_mouse_curve" && value == "sqrt") ||
                    (key == "right_stick_mouse_deadzone" && value == "13") ||
                    (key == "right_stick_mouse_speed" && value == "2400"));
        };
        for (size_t i = 0; i < ctm_presets::preset_count(); ++i) {
            const ctm_presets::Preset &p = ctm_presets::kPresets[i];
            for (size_t k = 0; k < p.count; ++k) {
                if (desktopMode(p.name, p.settings[k].key, p.settings[k].value)) continue;
                for (const char *bad : tuning) {
                    CTM_CHECK(std::string(p.settings[k].key) != bad);
                }
            }
        }
    }

    section("config store: copy keeps the settings and DROPS the claim");
    {
        std::string error;
        write_config("original",
            "# original\r\n"
            "# a hand-written note that must survive\r\n"
            "[config]\r\nkind = ds5\r\nauto_link = 001122334455\r\n\r\n"
            "[ds5]\r\nspeaker_volume = 55\r\n# commented_key = 1\r\n");
        CTM_CHECK(cs::copy_config("original", "duplicate", &error));

        cs::ConfigFile orig, dup;
        CTM_CHECK(cs::find_config("original", &orig));
        CTM_CHECK(cs::find_config("duplicate", &dup));

        // Settings ride across, under the copy's own namespaced section.
        CTM_CHECK_EQ(units::device_config_int("cfg:duplicate", "speaker_volume", -1), 55);
        // ...and the original is untouched.
        CTM_CHECK_EQ(units::device_config_int("cfg:original", "speaker_volume", -1), 55);

        // \u26d4 THE CLAIM DOES NOT COME ALONG. Two configs claiming one serial is
        // an ambiguity no controller's own file can make; a copy must not create it.
        CTM_CHECK_EQ(cs::auto_link_for("001122334455", "ds5"), std::string("original"));
        CTM_CHECK(contains(read_config("duplicate"), "auto_link ="));
        CTM_CHECK(!contains(read_config("duplicate"), "auto_link = 001122334455"));

        // Comments and layout survive -- it is a file copy, not a regeneration.
        CTM_CHECK(contains(read_config("duplicate"), "a hand-written note that must survive"));
        CTM_CHECK(contains(read_config("duplicate"), "# commented_key = 1"));
        // The header names the copy, not the original it came from.
        CTM_CHECK(contains(read_config("duplicate"), "# duplicate"));

        // And a name already in use is refused rather than overwriting.
        CTM_CHECK(!cs::copy_config("original", "duplicate", &error));
        CTM_CHECK(!cs::copy_config("nosuch", "somewhere", &error));
    }

    section("config store: rename refuses to overwrite or take a reserved name");
    {
        std::string error;
        CTM_CHECK(cs::create_config("other", &error));
        // ⛔ Renaming onto a name in use would silently destroy the other one.
        CTM_CHECK(!cs::rename_config("newname", "other", &error));
        CTM_CHECK(contains(error, "already exists"));
        // Each refusal says which rule: the configs window shows it to the
        // person who typed the name.
        CTM_CHECK(!cs::rename_config("newname", "shared", &error));
        CTM_CHECK_EQ(error, std::string("shared is a reserved name"));
        CTM_CHECK(!cs::rename_config("newname", "bad name", &error));
        CTM_CHECK_EQ(error, std::string("name must be letters, digits, _ or - (max 48)"));
        CTM_CHECK(!cs::copy_config("newname", "Archive", &error));
        CTM_CHECK_EQ(error, std::string("Archive is a reserved name"));
        CTM_CHECK(!cs::create_config("shared", &error));
        CTM_CHECK_EQ(error, std::string("shared is a reserved name"));
        // the original survived every refusal
        cs::ConfigFile still;
        CTM_CHECK(cs::find_config("newname", &still));
    }

    section("config store: archive moves rather than deletes, and never overwrites");
    {
        std::string error, movedTo;
        CTM_CHECK(cs::archive_config("fresh", &error, &movedTo));
        CTM_CHECK(contains(movedTo, "archive"));
        CTM_CHECK(std::filesystem::exists(movedTo));       // nothing destroyed
        cs::ConfigFile gone;
        CTM_CHECK(!cs::find_config("fresh", &gone));       // out of the listing

        // ⭐ Recreate and archive again: the first archived copy must survive.
        CTM_CHECK(cs::create_config("fresh", &error));
        std::string secondMove;
        CTM_CHECK(cs::archive_config("fresh", &error, &secondMove));
        CTM_CHECK(secondMove != movedTo);
        CTM_CHECK(std::filesystem::exists(movedTo));
        CTM_CHECK(std::filesystem::exists(secondMove));
    }

    section("config store: archived configs are not reloaded");
    {
        cs::reload_all();
        cs::ConfigFile gone;
        CTM_CHECK(!cs::find_config("fresh", &gone));
    }

    section("config store: a reload drops values from a deleted file");
    {
        write_config("temp",
            "[config]\r\nkind = ds5\r\nauto_link =\r\n\r\n[ds5]\r\nspeaker_volume = 77\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:temp", "speaker_volume", -1), 77);
        std::error_code ignored;
        std::filesystem::remove("configs\\temp.txt", ignored);
        cs::reload_all();
        // ⚠️ Stale values surviving a delete would be worse than the delete
        // failing -- the file would say one thing and the controller do another.
        CTM_CHECK_EQ(units::device_config_int("cfg:temp", "speaker_volume", -1), -1);
    }

    section("config store: the shared section survives a config reload");
    {
        // ⛔ device_config_invalidate() once cleared the WHOLE map, wiping every
        // config section on each bridge and each save of the shared file. This
        // guards the other direction too: a config reload must leave the shared
        // section alone.
        std::ofstream shared("ctm-device-config.txt", std::ios::binary | std::ios::trunc);
        shared << "[ds5]\r\nspeaker_volume = 33\r\n";
        shared.close();
        units::device_config_invalidate();
        CTM_CHECK_EQ(units::device_config_int("ds5", "speaker_volume", -1), 33);

        write_config("alive",
            "[config]\r\nkind = ds5\r\nauto_link =\r\n\r\n[ds5]\r\nspeaker_volume = 99\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:alive", "speaker_volume", -1), 99);
        CTM_CHECK_EQ(units::device_config_int("ds5", "speaker_volume", -1), 33);

        // ...and the config section survives an invalidate of the shared file
        units::device_config_invalidate();
        CTM_CHECK_EQ(units::device_config_int("cfg:alive", "speaker_volume", -1), 99);
    }

    section("config store: ⭐ a deleted key really disappears on reload");
    {
        // ⛔ device_config_load_locked() only INSERTS -- it never clears -- so a
        // reload alone keeps a key that was deleted from the file. That is how
        // an emptied ctm-device-config.txt kept reporting speaker_volume=33
        // while the file on disk was bare. Anything that rereads must erase
        // first; this guards the config-file side of that rule.
        write_config("vanish",
            "[config]\r\nkind = ds5\r\nauto_link =\r\n\r\n"
            "[ds5]\r\nspeaker_volume = 55\r\nheadset_volume = 44\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:vanish", "speaker_volume", -1), 55);
        CTM_CHECK_EQ(units::device_config_int("cfg:vanish", "headset_volume", -1), 44);

        // rewrite with one key removed
        write_config("vanish",
            "[config]\r\nkind = ds5\r\nauto_link =\r\n\r\n"
            "[ds5]\r\nspeaker_volume = 55\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:vanish", "speaker_volume", -1), 55);
        CTM_CHECK_EQ(units::device_config_int("cfg:vanish", "headset_volume", -1), -1);
    }

    section("config store: a config changed is read at once, on the thread that read it before");
    {
        // ⭐ Each thread keeps a copy of the settings it has looked up (code
        // review, 2026-10-05), and every reload here must drop it, or a pad
        // would keep answering with what it read before the change: a file
        // rewritten, a setting written by the store as the page does, and a
        // thread that read before the change reading after it.
        write_config("cached",
            "[config]\r\nauto_link =\r\n\r\n[settings]\r\nspeaker_volume = 65\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:cached", "speaker_volume", -1), 65);
        write_config("cached",
            "[config]\r\nauto_link =\r\n\r\n[settings]\r\nspeaker_volume = 70\r\n");
        CTM_CHECK_EQ(units::device_config_int("cfg:cached", "speaker_volume", -1), 70);
        std::string error;
        CTM_CHECK(cs::set_setting("cached", "speaker_volume", "75", &error));
        CTM_CHECK_EQ(units::device_config_int("cfg:cached", "speaker_volume", -1), 75);

        std::atomic<int> phase{0};
        int before = 0, after = 0;
        std::thread reader([&]() {
            before = units::device_config_int("cfg:cached", "speaker_volume", -1);
            phase.store(1);
            while (phase.load() != 2) std::this_thread::sleep_for(std::chrono::milliseconds(1));
            after = units::device_config_int("cfg:cached", "speaker_volume", -1);
        });
        while (phase.load() != 1) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        CTM_CHECK(cs::set_setting("cached", "speaker_volume", "80", &error));
        phase.store(2);
        reader.join();
        CTM_CHECK_EQ(before, 75);
        CTM_CHECK_EQ(after, 80);
    }

    // ⭐ A CONTROLLER'S OWN SETTINGS (controller_settings.inl; rhoquinn8217,
    // 2026-11-08): audio, rumble and haptics, kept by serial whatever config the
    // controller reads.
    section("controller settings: eighteen keys of the controller's own, and nothing else");
    {
        namespace ctl = units::controller_settings;
        CTM_CHECK_EQ(sizeof(ctl::kKeys) / sizeof(ctl::kKeys[0]), static_cast<size_t>(18));
        // its device tag since 2026-11-10: the choice, and the custom tag
        CTM_CHECK(ctl::is_key("device_tag_mode") && ctl::is_key("device_tag"));
        // and its auto link the same day: the config it reads at every bridge
        CTM_CHECK(ctl::is_key("auto_link"));
        // and whether its mouse uses the TV's cursor (2026-12-17)
        CTM_CHECK(ctl::is_key("tv_cursor"));
        CTM_CHECK(ctl::is_key("speaker_volume") && ctl::is_key("audio_output") &&
                  ctl::is_key("rumble_floor") && ctl::is_key("audio_haptics_mode") &&
                  ctl::is_key("audio_latency_ms") && ctl::is_key("force_echo_cancel"));
        CTM_CHECK(!ctl::is_key("rebind_0") && !ctl::is_key("mic_muted") &&
                  !ctl::is_key("polling_rate") && !ctl::is_key(""));
    }

    section("controller settings: a file by serial, or this bridge's alone");
    {
        namespace ctl = units::controller_settings;
        CTM_CHECK(ctl::keep_for("aabbccddeeff", false) == ctl::Keep::InFile);
        CTM_CHECK(ctl::keep_for("", false) == ctl::Keep::ForThisBridge);              // no serial
        CTM_CHECK(ctl::keep_for("aabbccddeeff", true) == ctl::Keep::ForThisBridge);   // another has it
        CTM_CHECK(cs::normalise_serial("000000000000").empty());                       // all zeros: none
        CTM_CHECK(ctl::kept_section("aabb") == "ctl:aabb" && ctl::bridge_section("ds5_usb_1") == "ctl~ds5_usb_1");
        CTM_CHECK(ctl::is_kept_section("ctl:aabb") && !ctl::is_kept_section("ctl~x") &&
                  ctl::is_bridge_section("ctl~x") && !ctl::is_kept_section("cfg:aabb"));
    }

    section("controller settings: a file keeps a controller's keys alone, and reads back as written");
    {
        namespace ctl = units::controller_settings;
        const std::map<std::string, std::string> m = ctl::parse(
            "# a comment\r\nSpeaker_Volume = 80\r\nrebind_0 = Enter\r\n\r\nrumble_floor=20\r\nno equals\r\n");
        CTM_CHECK(m.size() == 2 && m.count("speaker_volume") && m.at("speaker_volume") == "80" &&
                  m.count("rumble_floor") && m.at("rumble_floor") == "20");
        CTM_CHECK(ctl::parse(ctl::format("aabb", m)) == m);
    }

    section("controller settings: claimed, set, read and released; a second of one serial keeps its own for the bridge");
    {
        namespace ctl = units::controller_settings;
        std::string why, error;
        const std::string a = ctl::claim("aabbccddeeff", "ds5_usb_1", &why);
        CTM_CHECK(a == "ctl:aabbccddeeff");
        CTM_CHECK(ctl::set(a, "speaker_volume", "70", &error));
        CTM_CHECK(!ctl::set(a, "rebind_0", "Enter", &error));          // not a controller's
        CTM_CHECK(!ctl::set("cfg:couch", "speaker_volume", "70", &error)); // not a controller's section
        CTM_CHECK_EQ(units::device_config_int(a.c_str(), "speaker_volume", -1), 70);
        // ⭐ A second controller with that serial, bridged now: its own, for this bridge.
        const std::string b = ctl::claim("aabbccddeeff", "ds5_usb_2", &why);
        CTM_CHECK(b == "ctl~ds5_usb_2");
        CTM_CHECK_EQ(units::device_config_int(b.c_str(), "speaker_volume", -1), -1);
        CTM_CHECK(ctl::set(b, "speaker_volume", "30", &error));
        CTM_CHECK_EQ(units::device_config_int(b.c_str(), "speaker_volume", -1), 30);
        CTM_CHECK_EQ(units::device_config_int(a.c_str(), "speaker_volume", -1), 70);
        // The file is written, and a reload of the shared file keeps both sections.
        CTM_CHECK(std::filesystem::exists("controllers\\aabbccddeeff.txt"));
        units::device_config_invalidate();
        CTM_CHECK_EQ(units::device_config_int(a.c_str(), "speaker_volume", -1), 70);
        CTM_CHECK_EQ(units::device_config_int(b.c_str(), "speaker_volume", -1), 30);
        // Released: this bridge's goes; the file is read back at the next claim.
        ctl::release("aabbccddeeff", "ds5_usb_2");
        ctl::release("aabbccddeeff", "ds5_usb_1");
        CTM_CHECK(ctl::get(b).empty());
        const std::string again = ctl::claim("aabbccddeeff", "ds5_usb_3", &why);
        CTM_CHECK(again == a);
        CTM_CHECK_EQ(units::device_config_int(again.c_str(), "speaker_volume", -1), 70);
        // An empty value puts it back to its default.
        CTM_CHECK(ctl::set(again, "speaker_volume", "", &error));
        CTM_CHECK_EQ(units::device_config_int(again.c_str(), "speaker_volume", -1), -1);
        ctl::release("aabbccddeeff", "ds5_usb_3");
        // No usable serial: this bridge's alone.
        CTM_CHECK(ctl::claim("", "hid_1", &why) == "ctl~hid_1");
        ctl::release("", "hid_1");
    }

    section("controller settings: audio and rumble are the controller's, not its config's");
    {
        // ⭐ A linked config's speaker_volume is not read for the controller; its
        // own section's is (controller_settings_section).
        CTM_CHECK(units::controller_settings_section("ds5", "ctl:aabb") == "ctl:aabb");
        CTM_CHECK(units::controller_settings_section("ds5", "") == "ds5");   // none claimed yet: its kind's
        CTM_CHECK(units::controller_settings_section(nullptr, "").empty());
    }

    wipe_configs();
    return 0;
}
