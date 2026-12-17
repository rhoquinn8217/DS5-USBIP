// Where a controller's mouse goes: Windows' cursor, or the TV's (mouse_route.inl).
//
// ⭐ WHAT THESE PROTECT (rhoquinn8217, 2026-12-17): *"A toggle switch to
// turnto make the controller's mouse binding to use the TV cursor or not"*,
// off by default, and *"the cursor can click the compact and pin buttons when
// the stats are show on the stream."* The clicks have to reach the TV, a
// controller that never turned it on has to work exactly as before, and no
// click may be pressed on one side and let go on the other.
//
// WHAT THESE CANNOT DO. They cannot see the TV move its cursor or take a
// click: that is the TV's half, with its own tests. They drive the
// bookkeeping the device runs once a report (usbip/device.inl), one report at
// a time, with the clock passed in.

#include "harness.h"

#include <cstdint>

#include "input/mouse_route.inl"

using namespace ctmtest;

namespace {

// One report's end, as the device runs it: whose each new press is, and the
// message due now. Returns false when nothing is due.
bool report_end(mouse_route::Router &r, const void *pad, uint8_t held, long long now,
                mouse_route::Pointer *out, bool alt = false)
{
    *out = mouse_route::Pointer();
    return r.take(pad, held, alt, now, out);
}

}  // namespace

int run_mouse_route_tests()
{
    using mouse_route::Pointer;
    using mouse_route::Router;

    // ⓘ Stand-ins for two bridged controllers. Only the addresses matter.
    int edge = 0;
    int ds4 = 0;

    section("mouse route: a controller that never turned it on works as before");
    {
        Router r;
        CTM_CHECK(!r.set_route(&edge, false, 0));      // Windows, and nothing to keep
        CTM_CHECK(!r.move(&edge, 5, 3));               // the virtual mouse's, as before
        CTM_CHECK(!r.wheel(&edge, 1));
        CTM_CHECK(!r.click(&edge, 0x01));
        long x = 0;
        long y = 0;
        CTM_CHECK(!r.cursor_read(&edge, &x, &y));      // Windows' own cursor is read
        CTM_CHECK(!r.cursor_place(&edge, 1, 1));
        CTM_CHECK(!r.centre(&edge, 1920, 1080));
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x05), 0x05);   // every button, at once
        Pointer m;
        CTM_CHECK(!report_end(r, &edge, 0x05, 0, &m));
        CTM_CHECK_EQ((int)r.pad_count(), 0);           // ⭐ and no bookkeeping kept for it
        CTM_CHECK_EQ((int)r.messages(), 0);
    }

    section("mouse route: on the TV's route, movement goes to the TV, at most every 4 ms");
    {
        Router r;
        CTM_CHECK(r.set_route(&edge, true, 0));
        CTM_CHECK(r.to_tv(&edge));
        CTM_CHECK(r.move(&edge, 3, -2));
        Pointer m;
        CTM_CHECK(report_end(r, &edge, 0, 100, &m));   // the first goes at once
        CTM_CHECK_EQ((int)m.dx, 3);
        CTM_CHECK_EQ((int)m.dy, -2);
        CTM_CHECK_EQ((int)m.buttons, 0);
        CTM_CHECK(r.move(&edge, 1, 1));
        CTM_CHECK(!report_end(r, &edge, 0, 102, &m));  // 2 ms later: waits
        CTM_CHECK(r.move(&edge, 1, 1));
        CTM_CHECK(report_end(r, &edge, 0, 104, &m));   // 4 ms: both, summed
        CTM_CHECK_EQ((int)m.dx, 2);
        CTM_CHECK_EQ((int)m.dy, 2);
        CTM_CHECK(!report_end(r, &edge, 0, 200, &m));  // nothing waiting, nothing sent
    }

    section("mouse route: a button on the TV's route is the TV's, and Windows never sees it");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        // The rebinder holds left: before the report's end says whose it is,
        // the virtual mouse leaves it alone...
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x01), 0x00);
        CTM_CHECK(report_end(r, &edge, 0x01, 10, &m));
        CTM_CHECK_EQ((int)m.buttons, 0x01);
        // ...and after.
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x01), 0x00);
        CTM_CHECK(!report_end(r, &edge, 0x01, 14, &m));   // held, no change, no message
        CTM_CHECK(report_end(r, &edge, 0x00, 90, &m));    // up: it goes at once
        CTM_CHECK_EQ((int)m.buttons, 0x00);
    }

    section("mouse route: a click takes the movement before it, so it lands after the move");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        r.move(&edge, 1, 0);
        CTM_CHECK(report_end(r, &edge, 0, 0, &m));        // movement went at 0 ms
        r.move(&edge, 7, 0);
        CTM_CHECK(!report_end(r, &edge, 0, 1, &m));       // movement alone waits its 4 ms
        r.move(&edge, 2, 0);
        CTM_CHECK(report_end(r, &edge, 0x01, 2, &m));     // ⭐ the press does not wait
        CTM_CHECK_EQ((int)m.dx, 9);
        CTM_CHECK_EQ((int)m.buttons, 0x01);
    }

    section("mouse route: Window Select's click is Windows', and stays Windows' until it comes up");
    {
        // ⭐ Alt is held by DS5-USBIP's keyboard, straight to Windows, and goes
        // up 40 ms after the click (window_select.inl). The TV's way round is a
        // network trip longer, so the click would come after Alt.
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        CTM_CHECK(!report_end(r, &edge, 0x00, 0, &m, /*alt*/ true));
        CTM_CHECK(!r.click(&edge, 0x01));                 // a tap's click: Windows' too
        CTM_CHECK(!report_end(r, &edge, 0x01, 4, &m, true));   // the TV hears nothing
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x01), 0x01);  // the virtual mouse presses it
        // Alt goes up while the button is still held: it stays Windows'.
        CTM_CHECK(!report_end(r, &edge, 0x01, 50, &m, false));
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x01), 0x01);
        CTM_CHECK(!report_end(r, &edge, 0x00, 120, &m, false));    // and comes up there
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x00), 0x00);
        // The next press, with Alt up, is the TV's again.
        CTM_CHECK(report_end(r, &edge, 0x01, 200, &m, false));
        CTM_CHECK_EQ((int)m.buttons, 0x01);
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x01), 0x00);
    }

    section("mouse route: a button the TV holds, as the TV cursor goes off, is let go there and pressed nowhere");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        CTM_CHECK(report_end(r, &edge, 0x02, 0, &m));     // right, held on the TV
        CTM_CHECK_EQ((int)m.buttons, 0x02);
        CTM_CHECK(r.set_route(&edge, false, 0x02));       // the TV cursor goes off
        CTM_CHECK(report_end(r, &edge, 0x02, 4, &m));     // ⭐ one last message lets go
        CTM_CHECK_EQ((int)m.buttons, 0x00);
        CTM_CHECK_EQ((int)m.dx, 0);
        CTM_CHECK(!report_end(r, &edge, 0x02, 8, &m));    // and then nothing more
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x02), 0x00);   // ⛔ not pressed on Windows
        CTM_CHECK(!report_end(r, &edge, 0x00, 60, &m));   // it comes up
        CTM_CHECK_EQ((int)r.pad_count(), 0);              // plain Windows' again
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x02), 0x02);   // the next press is Windows'
    }

    section("mouse route: a button held as the route comes to the TV stays Windows' until it comes up");
    {
        Router r;
        Pointer m;
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x01), 0x01);   // held, on Windows
        CTM_CHECK(r.set_route(&edge, true, 0x01));
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x01), 0x01);   // ⭐ still Windows'
        CTM_CHECK(!report_end(r, &edge, 0x01, 0, &m));    // the TV is not pressed
        CTM_CHECK(!report_end(r, &edge, 0x00, 40, &m));   // up, on Windows
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x00), 0x00);
        CTM_CHECK(report_end(r, &edge, 0x01, 80, &m));    // the next press is the TV's
        CTM_CHECK_EQ((int)m.buttons, 0x01);
    }

    section("mouse route: a button held through off and on again is pressed nowhere until it comes up");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        CTM_CHECK(report_end(r, &edge, 0x01, 0, &m));
        r.set_route(&edge, false, 0x01);
        CTM_CHECK(report_end(r, &edge, 0x01, 4, &m));     // let go on the TV
        CTM_CHECK_EQ((int)m.buttons, 0x00);
        r.set_route(&edge, true, 0x01);                   // back on, still held
        CTM_CHECK(!report_end(r, &edge, 0x01, 8, &m));    // ⛔ not pressed on the TV again
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x01), 0x00);   // nor on Windows
        CTM_CHECK(!report_end(r, &edge, 0x00, 50, &m));
        CTM_CHECK(report_end(r, &edge, 0x01, 90, &m));    // a fresh press is the TV's
        CTM_CHECK_EQ((int)m.buttons, 0x01);
    }

    section("mouse route: a tap's click is held 30 ms, and let go before the next");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        CTM_CHECK(r.click(&edge, 0x01));
        CTM_CHECK(report_end(r, &edge, 0, 0, &m));
        CTM_CHECK_EQ((int)m.buttons, 0x01);
        CTM_CHECK(r.click(&edge, 0x01));                  // a second tap while it is held
        CTM_CHECK(!report_end(r, &edge, 0, 16, &m));      // still held
        CTM_CHECK(report_end(r, &edge, 0, 30, &m));       // 30 ms: let go...
        CTM_CHECK_EQ((int)m.buttons, 0x00);
        CTM_CHECK(report_end(r, &edge, 0, 34, &m));       // ...before the next goes down
        CTM_CHECK_EQ((int)m.buttons, 0x01);
        CTM_CHECK(report_end(r, &edge, 0, 64, &m));
        CTM_CHECK_EQ((int)m.buttons, 0x00);
        CTM_CHECK(!report_end(r, &edge, 0, 68, &m));
    }

    section("mouse route: a tap's click and a held button together");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        CTM_CHECK(report_end(r, &edge, 0x02, 0, &m));     // right held
        r.click(&edge, 0x01);
        CTM_CHECK(report_end(r, &edge, 0x02, 4, &m));
        CTM_CHECK_EQ((int)m.buttons, 0x03);
        CTM_CHECK(report_end(r, &edge, 0x02, 40, &m));
        CTM_CHECK_EQ((int)m.buttons, 0x02);               // the tap let go, right still held
    }

    section("mouse route: the wheel goes at once, in clicks, up positive");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        CTM_CHECK(r.wheel(&edge, 1));
        CTM_CHECK(r.wheel(&edge, 1));
        CTM_CHECK(report_end(r, &edge, 0, 0, &m));
        CTM_CHECK_EQ((int)m.wheel, 2);
        CTM_CHECK(r.wheel(&edge, -1));
        CTM_CHECK(report_end(r, &edge, 0, 1, &m));        // no 4 ms wait for the wheel
        CTM_CHECK_EQ((int)m.wheel, -1);
        CTM_CHECK(!report_end(r, &edge, 0, 2, &m));
        r.wheel(&edge, 300);                              // more than one message holds
        CTM_CHECK(report_end(r, &edge, 0, 3, &m));
        CTM_CHECK_EQ((int)m.wheel, 127);
        CTM_CHECK(report_end(r, &edge, 0, 4, &m));
        CTM_CHECK_EQ((int)m.wheel, 127);
        CTM_CHECK(report_end(r, &edge, 0, 5, &m));
        CTM_CHECK_EQ((int)m.wheel, 46);
    }

    section("mouse route: a big move is split, nothing lost");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        r.move(&edge, 40000, -40000);
        CTM_CHECK(report_end(r, &edge, 0, 0, &m));
        CTM_CHECK_EQ((int)m.dx, 32767);
        CTM_CHECK_EQ((int)m.dy, -32767);
        CTM_CHECK(report_end(r, &edge, 0, 4, &m));
        CTM_CHECK_EQ((int)m.dx, 40000 - 32767);
        CTM_CHECK_EQ((int)m.dy, -(40000 - 32767));
    }

    section("mouse route: the touchpad's put-back is the difference, sent as movement");
    {
        // ⭐ touch_mouse.inl reads where the cursor is, and later puts it back
        // there. On the TV's route both are the sum of what was sent.
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        long x = 0;
        long y = 0;
        CTM_CHECK(r.cursor_read(&edge, &x, &y));
        const long homeX = x;
        const long homeY = y;
        r.move(&edge, 12, 5);                             // the finger rolled as it tapped
        CTM_CHECK(report_end(r, &edge, 0, 0, &m));
        r.move(&edge, 3, 0);                              // and a little more, not sent yet
        CTM_CHECK(r.cursor_read(&edge, &x, &y));
        CTM_CHECK_EQ(x - homeX, 15L);
        CTM_CHECK_EQ(y - homeY, 5L);
        CTM_CHECK(r.cursor_place(&edge, homeX, homeY));   // put back
        CTM_CHECK(r.click(&edge, 0x01));                  // and the click
        CTM_CHECK(report_end(r, &edge, 0, 1, &m));        // one message: back, then press
        CTM_CHECK_EQ((int)m.dx, -12);                     // ⭐ 3 waiting + 15 back: net -12
        CTM_CHECK_EQ((int)m.dy, -5);
        CTM_CHECK_EQ((int)m.buttons, 0x01);
        CTM_CHECK(r.cursor_read(&edge, &x, &y));
        CTM_CHECK_EQ(x, homeX);
        CTM_CHECK_EQ(y, homeY);
    }

    section("mouse route: the gyro's recentre goes to the corner, then half the screen");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        r.move(&edge, 50, 50);                            // overtaken by the recentre
        CTM_CHECK(r.centre(&edge, 3840, 2160));
        CTM_CHECK(report_end(r, &edge, 0, 0, &m));
        CTM_CHECK_EQ((int)m.dx, -32767);
        CTM_CHECK_EQ((int)m.dy, -32767);
        CTM_CHECK(!report_end(r, &edge, 0, 2, &m));       // ⓘ a message apart
        CTM_CHECK(report_end(r, &edge, 0, 4, &m));
        CTM_CHECK_EQ((int)m.dx, 1920);
        CTM_CHECK_EQ((int)m.dy, 1080);
    }

    section("mouse route: what was waiting for one side does not land on the other");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        r.move(&edge, 9, 9);
        r.wheel(&edge, 2);
        r.set_route(&edge, false, 0);
        CTM_CHECK(!report_end(r, &edge, 0, 0, &m));       // nothing went to the TV
        r.set_route(&edge, true, 0);
        CTM_CHECK(!report_end(r, &edge, 0, 4, &m));       // nor waits for it to come back
    }

    section("mouse route: two controllers, one on each side");
    {
        Router r;
        r.set_route(&edge, true, 0);
        Pointer m;
        CTM_CHECK(r.move(&edge, 1, 0));
        CTM_CHECK(!r.move(&ds4, 1, 0));                   // the DS4's stays on Windows
        CTM_CHECK(report_end(r, &edge, 0x01, 0, &m));
        CTM_CHECK(!report_end(r, &ds4, 0x01, 0, &m));
        CTM_CHECK_EQ((int)r.windows_bits(&edge, 0x01), 0x00);
        CTM_CHECK_EQ((int)r.windows_bits(&ds4, 0x01), 0x01);
        r.forget(&edge);                                  // the Edge's bridge ends
        CTM_CHECK(!r.to_tv(&edge));
        CTM_CHECK_EQ((int)r.pad_count(), 0);
    }

    return 0;
}
