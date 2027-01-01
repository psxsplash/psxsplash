// Host tests for the player's action table and the stick-direction buttons
// (src/world/playeractions.hh), compiled natively.
//
// The built-in bindings must move, turn and look exactly as the controls did
// before the table existed; a stick direction must press and release with
// hysteresis; a binding set from Lua must replace the built-in one.

#include <stdint.h>

#include "world/playeractions.hh"

#include "testing.hh"

using namespace psxsplash;
using namespace psxsplash::playeractions;

namespace {

struct Axes {
    int32_t walkX, walkY, turnX, lookY;
};

// The controls before the action table (controls.cpp updateSticks +
// HandleControls at 858656c), as axes after the 0x30 deadzone.
Axes legacy(bool analog, uint32_t buttons, const Sticks& s) {
    auto held = [&](int b) { return (buttons >> b) & 1; };
    int32_t lx = 0, ly = 0, rx = 0, ry = 0;
    auto dpad = [&](int32_t& x, int32_t& y) {
        x = y = 0;
        if (held(button::Up)) y = -127;
        if (held(button::Down)) y = 127;
        if (held(button::Left)) x = -127;
        if (held(button::Right)) x = 127;
    };
    if (!analog) {
        dpad(lx, ly);
        if (held(button::R1)) rx = 90;
        if (held(button::L1)) rx = -90;
    } else {
        lx = s.lx, ly = s.ly, rx = s.rx, ry = s.ry;
        if (__builtin_abs(lx) < 0x30 && __builtin_abs(ly) < 0x30) {
            int32_t dx, dy;
            dpad(dx, dy);
            if (dx != 0 || dy != 0) lx = dx, ly = dy;
        }
    }
    auto dz = [](int32_t v) { return __builtin_abs(v) > 0x30 ? v : 0; };
    return {dz(lx), dz(ly), dz(rx), dz(ry)};
}

Axes table(bool analog, const Bindings& b, uint32_t buttons, const Sticks& s) {
    auto axis = [&](Action neg, Action pos, int32_t bv) {
        return strength(b.get(pos, analog), buttons, s, bv) - strength(b.get(neg, analog), buttons, s, bv);
    };
    return {axis(StrafeLeft, StrafeRight, STICK_FULL), axis(Forward, Back, STICK_FULL),
            axis(TurnLeft, TurnRight, BUTTON_TURN), axis(LookUp, LookDown, BUTTON_TURN)};
}

// At most one D-pad direction per axis and one of L1/R1: holding both ends of
// an axis is where the old code let one side win and the table cancels them.
bool oneSided(uint32_t buttons) {
    auto h = [&](int b) { return (buttons >> b) & 1; };
    return !(h(button::Up) && h(button::Down)) && !(h(button::Left) && h(button::Right)) &&
           !(h(button::L1) && h(button::R1));
}

const int32_t kStick[] = {-128, -127, -100, -49, -48, -47, -10, 0, 10, 47, 48, 49, 100, 127};
constexpr int kN = sizeof(kStick) / sizeof(kStick[0]);

}  // namespace

TEST(defaults_match_old_controls) {
    const int relevant[] = {button::Up, button::Down, button::Left, button::Right, button::L1, button::R1};
    Bindings b;
    long cases = 0;
    for (int analog = 0; analog < 2; analog++) {
        for (uint32_t combo = 0; combo < 64; combo++) {
            uint32_t buttons = 0;
            for (int i = 0; i < 6; i++)
                if (combo & (1u << i)) buttons |= bit(relevant[i]);
            if (!oneSided(buttons)) continue;
            for (int a = 0; a < kN; a++)
                for (int c = 0; c < kN; c++) {
                    Sticks s{};
                    if (analog) s = {kStick[a], kStick[c], kStick[(a + 3) % kN], kStick[(c + 5) % kN]};
                    // With the stick out of its deadzone the old code ignored the
                    // D-pad; the table takes the stronger of the two.
                    bool stickOut = __builtin_abs(s.lx) >= 0x30 || __builtin_abs(s.ly) >= 0x30;
                    if (analog && stickOut && (buttons & 0xf0)) continue;
                    Axes o = legacy(analog, buttons, s);
                    Axes n = table(analog, b, buttons, s);
                    cases++;
                    if (!CHECK_EQ(n.walkX, o.walkX) || !CHECK_EQ(n.walkY, o.walkY) || !CHECK_EQ(n.turnX, o.turnX) ||
                        !CHECK_EQ(n.lookY, o.lookY))
                        return;
                }
        }
    }
    // 27 one-sided button sets x 196 stick pairs on the digital pad alone.
    CHECK(cases > 27 * kN * kN);
}

TEST(defaults_l1_r1_do_not_turn_an_analog_pad) {
    Bindings b;
    Sticks s{};
    CHECK_EQ(table(true, b, bit(button::L1), s).turnX, 0);
    CHECK_EQ(table(false, b, bit(button::L1), s).turnX, -BUTTON_TURN);
    CHECK_EQ(b.get(Sprint, true), bit(button::L3));
    CHECK_EQ(b.get(Sprint, false), bit(button::Square));
    CHECK_EQ(b.get(Jump, true), bit(button::Cross));
}

TEST(set_action_replaces_and_disables) {
    Bindings b;
    // Strafe with L1 / R1 instead of the D-pad, on any pad.
    b.set(StrafeLeft, bit(button::L1));
    b.set(StrafeRight, bit(button::R1));
    Sticks s{};
    CHECK_EQ(table(true, b, bit(button::L1), s).walkX, -STICK_FULL);
    CHECK_EQ(table(false, b, bit(button::R1), s).walkX, STICK_FULL);
    CHECK_EQ(table(true, b, bit(button::Left), s).walkX, 0);
    // The other actions keep their built-in bindings: L1 still turns digital.
    CHECK_EQ(table(false, b, bit(button::L1), s).turnX, -BUTTON_TURN);
    // nil from Lua: an empty binding switches the action off.
    b.set(Jump, 0);
    CHECK_EQ(b.get(Jump, true), 0u);
    CHECK(!held(b.get(Jump, true), bit(button::Cross)));
    // A stick direction bound to an action stays proportional.
    b.set(StrafeLeft, bit(RS_LEFT));
    s.rx = -100;
    CHECK_EQ(table(true, b, 0, s).walkX, -100);
    s.rx = -40;  // inside the movement deadzone
    CHECK_EQ(table(true, b, 0, s).walkX, 0);
    // Out-of-range inputs are dropped.
    b.set(Forward, 0xffffffffu);
    CHECK_EQ(b.get(Forward, true), (1u << INPUT_COUNT) - 1);
    b.reset();
    CHECK_EQ(b.get(Jump, true), bit(button::Cross));
    CHECK_EQ(b.get(StrafeLeft, false), bit(button::Left));
}

TEST(stick_buttons_threshold_and_hysteresis) {
    Sticks s{};
    uint32_t held = 0;
    // Every direction, both sticks.
    struct Dir {
        int input;
        int32_t Sticks::*axis;
        int sign;
    } dirs[] = {{LS_UP, &Sticks::ly, -1},  {LS_DOWN, &Sticks::ly, 1},  {LS_LEFT, &Sticks::lx, -1},
                {LS_RIGHT, &Sticks::lx, 1}, {RS_UP, &Sticks::ry, -1}, {RS_DOWN, &Sticks::ry, 1},
                {RS_LEFT, &Sticks::rx, -1}, {RS_RIGHT, &Sticks::rx, 1}};
    for (auto& d : dirs) {
        s = Sticks{};
        held = 0;
        s.*d.axis = d.sign * 63;
        held = stickButtons(s, 64, held);
        CHECK_EQ(held, 0u);
        s.*d.axis = d.sign * 64;
        held = stickButtons(s, 64, held);
        if (!CHECK_EQ(held, bit(d.input))) return;
        // Back down to just above three quarters: still held.
        s.*d.axis = d.sign * 48;
        held = stickButtons(s, 64, held);
        CHECK_EQ(held, bit(d.input));
        s.*d.axis = d.sign * 47;
        held = stickButtons(s, 64, held);
        CHECK_EQ(held, 0u);
    }
    // A stick resting on the threshold with a little noise presses once.
    s = Sticks{};
    held = 0;
    int edges = 0;
    const int32_t noise[] = {62, 66, 63, 65, 61, 64, 60, 67, 63};
    for (int i = 0; i < 90; i++) {
        s.lx = noise[i % 9];
        uint32_t now = stickButtons(s, 64, held);
        if ((now & ~held) & bit(LS_RIGHT)) edges++;
        held = now;
    }
    CHECK_EQ(edges, 1);
    // Diagonals press both directions; a threshold of 0 still needs the stick moved.
    s = Sticks{-100, -100, 0, 0};
    CHECK_EQ(stickButtons(s, 64, 0), bit(LS_UP) | bit(LS_LEFT));
    s = Sticks{};
    CHECK_EQ(stickButtons(s, 0, 0), 0u);
}

TEST(sprint_modes) {
    // Hold: sprinting exactly while the button is down.
    CHECK(sprintStep(SprintMode::Hold, false, true, true, true, true));
    CHECK(!sprintStep(SprintMode::Hold, true, false, false, true, true));
    // Toggle: a press starts it and it survives letting go.
    bool sp = false;
    sp = sprintStep(SprintMode::Toggle, sp, true, true, true, true);
    CHECK(sp);
    sp = sprintStep(SprintMode::Toggle, sp, false, false, true, true);
    CHECK(sp);
    // A second press ends it.
    sp = sprintStep(SprintMode::Toggle, sp, true, true, true, true);
    CHECK(!sp);
    // Pressed while standing still, it starts when walking starts.
    sp = sprintStep(SprintMode::Toggle, false, true, true, false, false);
    CHECK(sp);
    sp = sprintStep(SprintMode::Toggle, sp, false, false, true, false);
    CHECK(sp);
    // Stopping ends it.
    sp = sprintStep(SprintMode::Toggle, sp, false, false, false, true);
    CHECK(!sp);
}

TEST(interact_binding) {
    Bindings b;
    // Unset: each Interactable answers to its own exported button, and only that one.
    CHECK_EQ(interactInputs(b, button::Cross), bit(button::Cross));
    CHECK_EQ(interactInputs(b, button::Circle), bit(button::Circle));
    CHECK(!b.isSet(Interact));
    // Setting it replaces every object's button with the list, stick directions included.
    b.set(Interact, bit(button::Triangle) | bit(LS_UP));
    CHECK_EQ(interactInputs(b, button::Cross), bit(button::Triangle) | bit(LS_UP));
    CHECK_EQ(interactInputs(b, button::Circle), bit(button::Triangle) | bit(LS_UP));
    CHECK(!(interactInputs(b, button::Cross) & bit(button::Cross)));
    // Nil (an empty mask) switches interaction off for every object.
    b.set(Interact, 0);
    CHECK_EQ(interactInputs(b, button::Cross), 0u);
    // It is its own action: movement and jump keep their bindings.
    CHECK_EQ(b.get(Jump, false), defaultBinding(Jump, false));
    CHECK_EQ(b.get(Forward, true), defaultBinding(Forward, true));
    // Reset goes back to the per-object buttons.
    b.reset();
    CHECK_EQ(interactInputs(b, button::Square), bit(button::Square));
    // Setting another action leaves Interact on the per-object buttons.
    b.set(Jump, bit(button::Triangle));
    CHECK_EQ(interactInputs(b, button::Cross), bit(button::Cross));
}

int main() { return psxsplash::test::runAll(); }
