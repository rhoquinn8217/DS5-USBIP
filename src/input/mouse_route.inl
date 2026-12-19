// Where a controller's mouse goes: Windows' cursor, or the TV's.
//
// ⭐ THEIR ASK (rhoquinn8217, 2026-12-17): *"I want to add a settings option for
// each controller. A toggle switch to turnto make the controller's mouse
// binding to use the TV cursor or not."* Off by default (*"2. off by
// default."*), and *"need to make sure that when the controller uses the TV
// cursor, the cursor can click the compact and pin buttons when the stats are
// show on the stream."*
//
// A controller's mouse is the gyro, a stick, the touchpad, and every button
// bound to a mouse button or the wheel. Normally all of it goes to the virtual
// USB mouse (mouse_device.inl), which moves Windows' cursor. For a controller
// whose tv_cursor setting is on, bridged from a TV whose cursor is on (the TV
// says so in a TV_CURSOR message, bridge.inl), it goes to that TV instead, in
// POINTER messages on the bridge's own connection. The TV moves its cursor and
// tells Windows where it is, as for a mouse plugged into the TV, and a click
// tries the TV's own buttons first: the stats card's pin and compact. ⓘ That
// is why clicks go there too. A click Windows gets can never reach a button
// the TV draws.
//
// ⭐ A BUTTON BELONGS TO THE SIDE THAT SAW IT GO DOWN, UNTIL IT COMES UP.
// - A route that changes while a button is held does not move the button: a
//   press on one side and its release on the other is a click nobody made.
// - When the route leaves the TV, one last message lets go of everything the
//   TV holds, and a button still held then is nobody's until it comes up.
// - ⭐ A press while Window Select holds Alt is Windows': its click has to
//   land before Alt goes up (window_select.inl), and the TV's way round is a
//   network trip longer. Movement keeps the route: Windows' cursor follows
//   the TV's, a network trip behind.
// - ⭐ SO A WINDOWS CLICK ON THE TV'S ROUTE WAITS FOR WINDOWS' CURSOR (the
//   code review of 2026-12-17: one made just after a move landed where the
//   cursor had been). The TV is sent the movement before it at once and
//   nothing after it until it has gone, and it goes once Windows' cursor has
//   been still kSettleMs (settle(), from the virtual mouse's pump). Window
//   Select keeps Alt down until then (rebind.inl).
//
// ⭐ THE TOUCHPAD'S PUT-BACK (touch_mouse.inl) reads and places Windows'
// cursor. On the TV's route it reads a running sum of what was sent the TV's
// way instead, and a put-back is the difference, sent as movement: the TV
// moves its cursor by exactly what it is sent, so the sum stays true except
// where the TV stops the cursor at the screen's edge.
//
// ⓘ Bookkeeping only, with no Windows and no socket, so its tests can drive
// it. The device decides the route and sends what take() hands it
// (usbip/device.inl).

#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>

namespace mouse_route {

// One POINTER message (bridge.inl's CtmBridgeProtocol::Pointer).
struct Pointer {
    int16_t dx = 0;        // host pixels, + right: what the virtual mouse would have moved
    int16_t dy = 0;        // host pixels, + down
    uint8_t buttons = 0;   // the whole state held now: bit 0 left, bit 1 right, bit 2 middle
    int8_t wheel = 0;      // clicks since the last message, + up
};

// Movement goes at most this often. A button or the wheel goes at once, and
// takes the movement waiting with it, so a click lands after the move before it.
constexpr long long kMoveEveryMs = 4;
// A tap's click is held this long, then let go before the next, as the virtual
// mouse holds one (mouse_device.inl): the TV's own buttons are read by a poll,
// and a press and a release in one message would be no press at all.
constexpr long long kClickHoldMs = 30;
// The recentre's first move: as far up and left as there is. The TV stops its
// cursor at the screen's corner, and half the screen from there is the middle.
constexpr int16_t kPinCorner = -32767;
// ⭐ A Windows click on the TV's route goes once Windows' cursor has been still
// this long: the TV moves it a network trip after its own, in steps a frame or
// so apart, and is sent nothing new meanwhile. ⓘ And no later than
// kSettleMaxMs after the press, whatever the cursor does: another mouse may be
// moving it.
constexpr long long kSettleMs = 50;
constexpr long long kSettleMaxMs = 300;
// Movement sent the TV's way this recently may still be on its way to
// Windows' cursor. A click with none sent for this long goes at once.
constexpr long long kInFlightMs = 300;

inline int16_t clamp16(long v)
{
    if (v > 32767) return 32767;
    if (v < -32767) return -32767;
    return static_cast<int16_t>(v);
}

inline int8_t clamp8(int v)
{
    if (v > 127) return 127;
    if (v < -127) return -127;
    return static_cast<int8_t>(v);
}

class Router {
public:
    // ⭐ The route, decided once per report by the device before the mouse
    // hooks run: true = this pad's mouse goes to the TV (its TV's cursor is on
    // AND its tv_cursor setting is on). `held` is what the pad holds from the
    // report before. True when the route changed, for the log.
    bool set_route(const void *pad, bool toTv, uint8_t held)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = pads_.find(pad);
        if (it == pads_.end()) {
            if (!toTv) return false;   // Windows, as always, and nothing to keep
            it = pads_.emplace(pad, Pad()).first;
        }
        Pad &p = it->second;
        if (p.toTv == toTv) return false;
        p.toTv = toTv;
        // ⓘ Waiting movement, wheel and taps were meant for the other side.
        p.accX = 0;
        p.accY = 0;
        p.wheel = 0;
        p.clickQueue = 0;
        p.pin = false;
        if (toTv) {
            // ⛔ Held now means pressed for Windows: the virtual mouse may
            // already have sent it, and it keeps it until it comes up.
            p.winBits = static_cast<uint8_t>(p.winBits | (held & ~p.deadBits));
            p.movedAt = -1;
        } else {
            // ⛔ The TV is let go of them (take()), and they come back to
            // neither side until they come up.
            p.deadBits = static_cast<uint8_t>(p.deadBits | p.tvBits);
            p.tvBits = 0;
            // ⓘ A Windows click waiting for Windows' cursor goes now: the
            // cursor is Windows' own from here.
            clicksDue_ = static_cast<uint8_t>(clicksDue_ | p.waitClicks);
            p.waitClicks = 0;
            p.waitBits = 0;
            p.waitFrom = -1;
        }
        return true;
    }

    bool to_tv(const void *pad) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = pads_.find(pad);
        return it != pads_.end() && it->second.toTv;
    }

    // Movement from one of the pad's mouse sources. False: not the TV's, and
    // the caller gives it to the virtual mouse as before.
    bool move(const void *pad, long dx, long dy)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        Pad *p = tv_pad(pad);
        if (p == nullptr) return false;
        p->accX += dx;
        p->accY += dy;
        p->odoX += dx;
        p->odoY += dy;
        return true;
    }

    bool wheel(const void *pad, int clicks)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        Pad *p = tv_pad(pad);
        if (p == nullptr) return false;
        p->wheel += clicks;
        return true;
    }

    // A tap's click, pressed and let go by take(). ⓘ Windows' while Window
    // Select holds Alt, as a held button is, once Windows' cursor has caught
    // up (settle()).
    bool click(const void *pad, uint8_t mask)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        Pad *p = tv_pad(pad);
        if (p == nullptr) return false;
        if (p->altHeld) {
            p->waitClicks = static_cast<uint8_t>(p->waitClicks | mask);
        } else {
            p->clickQueue = static_cast<uint8_t>(p->clickQueue | mask);
        }
        return true;
    }

    // The touchpad's "where is the cursor", on the TV's route: every move sent
    // the TV's way, summed. False: not the TV's, so read Windows' cursor.
    bool cursor_read(const void *pad, long *x, long *y) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = pads_.find(pad);
        if (it == pads_.end() || !it->second.toTv) return false;
        *x = it->second.odoX;
        *y = it->second.odoY;
        return true;
    }

    // ...and its put-back: the difference, as movement. ⓘ Movement still
    // waiting is in the sum already, so nothing is cleared first.
    bool cursor_place(const void *pad, long x, long y)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        Pad *p = tv_pad(pad);
        if (p == nullptr) return false;
        p->accX += x - p->odoX;
        p->accY += y - p->odoY;
        p->odoX = x;
        p->odoY = y;
        return true;
    }

    // The gyro's recentre (gyro_mouse.inl), for a screen this big in host
    // pixels: to the corner, then half the screen. Two messages, so the TV
    // stops the cursor at the corner before the second move starts from it.
    bool centre(const void *pad, long width, long height)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        Pad *p = tv_pad(pad);
        if (p == nullptr) return false;
        p->pin = true;
        p->accX = width / 2;
        p->accY = height / 2;
        return true;
    }

    // ⭐ For the virtual mouse's pump: which of this pad's held buttons it
    // presses. ⓘ On the TV's route a new press waits for take() to say whose
    // it is, a few microseconds, and a Windows one then for Windows' cursor
    // (settle()); on Windows' route it goes at once, as before.
    uint8_t windows_bits(const void *pad, uint8_t held) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = pads_.find(pad);
        if (it == pads_.end()) return held;
        const Pad &p = it->second;
        if (p.toTv) return static_cast<uint8_t>(held & p.winBits & ~p.waitBits);
        return static_cast<uint8_t>(held & ~p.deadBits);
    }

    // ⭐ For the pump, each pass while waiting() says so: Windows' cursor now
    // (have false: it could not be read), and back the Windows clicks due,
    // which the pump sends as it sends a tap's. A wait ends once Windows'
    // cursor has been still kSettleMs since it began, or kSettleMaxMs after it
    // began; a press still held is pressed from then (windows_bits()).
    uint8_t settle(long long nowMs, bool have, long x, long y)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (have && (!cursorKnown_ || x != cursorX_ || y != cursorY_)) {
            cursorKnown_ = true;
            cursorX_ = x;
            cursorY_ = y;
            cursorMovedAt_ = nowMs;
        }
        for (auto &entry : pads_) {
            Pad &p = entry.second;
            if (p.waitFrom < 0) continue;
            const long long stillFrom = cursorMovedAt_ > p.waitFrom ? cursorMovedAt_ : p.waitFrom;
            if (nowMs - stillFrom < kSettleMs && nowMs - p.waitFrom < kSettleMaxMs) continue;
            clicksDue_ = static_cast<uint8_t>(clicksDue_ | p.waitClicks);
            lastWaitMs_ = nowMs - p.waitFrom;
            ++waitsEnded_;
            p.waitClicks = 0;
            p.waitBits = 0;
            p.waitFrom = -1;
        }
        const uint8_t due = clicksDue_;
        clicksDue_ = 0;
        return due;
    }

    // Whether settle() has anything to do: a click waiting, or one due.
    bool waiting() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (clicksDue_ != 0) return true;
        for (const auto &entry : pads_) {
            if (entry.second.waitFrom >= 0) return true;
        }
        return false;
    }

    // Whether this pad's Windows click is waiting for Windows' cursor. ⓘ For
    // Window Select, whose Alt goes up only after the click (rebind.inl).
    bool windows_waiting(const void *pad) const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = pads_.find(pad);
        return it != pads_.end() && it->second.waitFrom >= 0;
    }

    // ⭐ Once per report, after every mouse hook: whose each new press is, and
    // the POINTER message due now, if any. `held` is every mouse button this
    // pad holds (all its levels), `altHeld` whether Window Select holds Alt
    // for it. True when *out is to be sent.
    bool take(const void *pad, uint8_t held, bool altHeld, long long nowMs, Pointer *out)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = pads_.find(pad);
        if (it == pads_.end()) return false;
        Pad &p = it->second;
        p.altHeld = altHeld;

        // ⓘ A Windows press let go while it waits for Windows' cursor is
        // still a click: it goes as one when the wait ends.
        p.waitClicks = static_cast<uint8_t>(p.waitClicks | (p.waitBits & ~held));
        p.waitBits = static_cast<uint8_t>(p.waitBits & held);
        // A button up is nobody's any more; a button down is the side's that
        // saw it go down.
        p.winBits = static_cast<uint8_t>(p.winBits & held);
        p.tvBits = static_cast<uint8_t>(p.tvBits & held);
        p.deadBits = static_cast<uint8_t>(p.deadBits & held);
        const uint8_t fresh = static_cast<uint8_t>(held & ~(p.winBits | p.tvBits | p.deadBits));
        if (p.toTv && !altHeld) {
            p.tvBits = static_cast<uint8_t>(p.tvBits | fresh);
        } else {
            p.winBits = static_cast<uint8_t>(p.winBits | fresh);
            // ⭐ Window Select's, on the TV's route: it waits for Windows'
            // cursor (below).
            if (p.toTv) p.waitBits = static_cast<uint8_t>(p.waitBits | fresh);
        }

        if (!p.toTv) {
            // ⛔ Off: one last message lets go of whatever the TV holds.
            p.click = 0;
            p.clickQueue = 0;
            if (p.sent != 0) {
                *out = Pointer();
                p.sent = 0;
                ++messages_;
                return true;
            }
            // ⓘ Nothing left of the TV's: the pad is plain Windows' again.
            if (p.deadBits == 0) pads_.erase(it);
            return false;
        }

        // ⭐ A WINDOWS CLICK WAITS FOR WINDOWS' CURSOR (see the top): the
        // movement before it goes now, and none after it until it has gone,
        // so Windows' cursor comes to rest where the click was made. ⓘ With
        // nothing sent for kInFlightMs, the cursor is there already, and the
        // click goes at once, as it always did.
        // ⛔ A wait the pump has not ended (no virtual mouse running to end
        // it) ends here, so the TV is never held back for long.
        if (p.waitFrom >= 0 && nowMs - p.waitFrom >= kSettleMaxMs + kSettleMs) {
            clicksDue_ = static_cast<uint8_t>(clicksDue_ | p.waitClicks);
            lastWaitMs_ = nowMs - p.waitFrom;
            ++waitsEnded_;
            p.waitClicks = 0;
            p.waitBits = 0;
            p.waitFrom = -1;
        }
        bool flush = false;
        if ((p.waitBits | p.waitClicks) != 0 && p.waitFrom < 0) {
            const bool inFlight = p.accX != 0 || p.accY != 0 || p.pin ||
                                  (p.movedAt >= 0 && nowMs - p.movedAt < kInFlightMs);
            if (inFlight) {
                p.waitFrom = nowMs;
                flush = true;
                ++waitsBegun_;
            } else {
                clicksDue_ = static_cast<uint8_t>(clicksDue_ | p.waitClicks);
                p.waitClicks = 0;
                p.waitBits = 0;
            }
        }
        const bool holdMoves = p.waitFrom >= 0 && !flush;

        // A tap's click: one at a time, held, then let go before the next.
        if (p.click != 0) {
            if (nowMs - p.clickAt >= kClickHoldMs) p.click = 0;
        } else if (p.clickQueue != 0) {
            p.click = p.clickQueue;
            p.clickQueue = 0;
            p.clickAt = nowMs;
        }
        const uint8_t buttons = static_cast<uint8_t>((held & p.tvBits) | p.click);

        Pointer m;
        m.buttons = buttons;
        if (p.pin && !holdMoves) {
            p.pin = false;
            m.dx = kPinCorner;
            m.dy = kPinCorner;
            p.movedAt = nowMs;
            p.sent = buttons;
            *out = m;
            ++messages_;
            return true;
        }
        const bool buttonsDue = buttons != p.sent;
        const bool wheelDue = p.wheel != 0;
        const bool moving = p.accX != 0 || p.accY != 0;
        const bool moveDue = moving && !holdMoves &&
                             (flush || buttonsDue || wheelDue || p.movedAt < 0 ||
                              nowMs - p.movedAt >= kMoveEveryMs);
        if (!buttonsDue && !wheelDue && !moveDue) return false;
        if (moveDue) {
            m.dx = clamp16(p.accX);
            m.dy = clamp16(p.accY);
            p.accX -= m.dx;
            p.accY -= m.dy;
            p.movedAt = nowMs;
        }
        m.wheel = clamp8(p.wheel);
        p.wheel -= m.wheel;
        p.sent = buttons;
        *out = m;
        ++messages_;
        return true;
    }

    // The pad has gone (the device's stop()). ⓘ Its TV lets go of what the
    // bridge held as the bridge ends: no message could reach it now.
    void forget(const void *pad)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pads_.erase(pad);
    }

    // For the tests and the log.
    std::size_t pad_count() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return pads_.size();
    }
    unsigned long long messages() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return messages_;
    }
    // Windows clicks that waited for Windows' cursor: begun, ended, and how
    // long the last one waited.
    unsigned long long waits_begun() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return waitsBegun_;
    }
    unsigned long long waits_ended() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return waitsEnded_;
    }
    long long last_wait_ms() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        return lastWaitMs_;
    }

private:
    struct Pad {
        bool toTv = false;
        bool altHeld = false;      // Window Select held Alt at the last report
        uint8_t winBits = 0;       // held, pressed for Windows: the virtual mouse's until up
        uint8_t tvBits = 0;        // held, pressed for the TV: the TV's until up
        uint8_t deadBits = 0;      // held, the TV's when the route left it: nobody's until up
        uint8_t sent = 0;          // the buttons the TV last heard
        long accX = 0;             // movement the TV has not had yet
        long accY = 0;
        long odoX = 0;             // every move sent the TV's way, summed
        long odoY = 0;
        int wheel = 0;             // wheel clicks the TV has not had yet
        uint8_t click = 0;         // a tap's click the TV holds now
        uint8_t clickQueue = 0;    // taps waiting for it to come up
        long long clickAt = 0;
        long long movedAt = -1;    // when movement last went; -1 never
        bool pin = false;          // the recentre's corner move goes next
        uint8_t waitBits = 0;      // Windows' presses (in winBits) held back for Windows' cursor
        uint8_t waitClicks = 0;    // ...and clicks: a tap's, or a press let go meanwhile
        long long waitFrom = -1;   // when that wait began; -1 none
    };

    Pad *tv_pad(const void *pad)
    {
        const auto it = pads_.find(pad);
        if (it == pads_.end() || !it->second.toTv) return nullptr;
        return &it->second;
    }

    mutable std::mutex mutex_;
    std::map<const void *, Pad> pads_;
    unsigned long long messages_ = 0;
    uint8_t clicksDue_ = 0;        // Windows clicks for the pump, from any pad
    bool cursorKnown_ = false;     // Windows' cursor, as settle() last read it
    long cursorX_ = 0;
    long cursorY_ = 0;
    long long cursorMovedAt_ = -1;
    unsigned long long waitsBegun_ = 0;
    unsigned long long waitsEnded_ = 0;
    long long lastWaitMs_ = 0;
};

// The one the listener uses. ⓘ A function-local static, as shared_mailbox()
// is, so every file that includes this sees the same one.
inline Router &shared()
{
    static Router r;
    return r;
}

}  // namespace mouse_route
