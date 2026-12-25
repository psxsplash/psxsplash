#pragma once

#include <stdint.h>

// The player's action table and the stick-direction buttons, free of psyqo so
// that tests/host/test_playeractions.cpp compiles this exact code natively.
//
// An INPUT is a pad button (0..15, psyqo::AdvancedPad::Button) or one of the
// eight stick directions (16..23). A BINDING is a mask over those 24 inputs.
// Each action reads as a strength from 0 to 127: the strongest of its bound
// inputs. A stick direction gives its deflection past the movement deadzone,
// so movement stays proportional to the stick; a button gives the full value.

namespace psxsplash {
namespace playeractions {

static constexpr int BUTTON_COUNT = 16;
static constexpr int INPUT_COUNT = 24;

/// The stick directions, numbered after the pad buttons.
enum StickInput : uint8_t {
    LS_UP = 16,
    LS_DOWN,
    LS_LEFT,
    LS_RIGHT,
    RS_UP,
    RS_DOWN,
    RS_LEFT,
    RS_RIGHT,
};

enum Action : uint8_t {
    Forward,
    Back,
    StrafeLeft,
    StrafeRight,
    TurnLeft,
    TurnRight,
    LookUp,
    LookDown,
    Jump,
    Sprint,
    Interact,  ///< use the Interactable in range; unset = each object's own button
    ACTION_COUNT
};

enum class SprintMode : uint8_t {
    Hold,    ///< sprint while the button is held
    Toggle,  ///< a press starts it; a second press, or stopping, ends it
};

static constexpr uint32_t bit(int input) { return 1u << input; }

// psyqo::AdvancedPad::Button values, repeated here to keep this header psyqo-free.
// tests/host/test_playeractions.cpp does not see psyqo; controls.cpp
// static_asserts these against the real enum.
namespace button {
static constexpr int Select = 0, L3 = 1, R3 = 2, Start = 3, Up = 4, Right = 5, Down = 6, Left = 7;
static constexpr int L2 = 8, R2 = 9, L1 = 10, R1 = 11, Triangle = 12, Circle = 13, Cross = 14, Square = 15;
}  // namespace button

/// A button held down turns or looks at this stick value: the rate L1/R1 turn a
/// digital pad at.
static constexpr int32_t BUTTON_TURN = 90;
static constexpr int32_t STICK_FULL = 127;
/// Below this deflection a stick moves and turns nothing.
static constexpr int32_t MOVE_DEADZONE = 0x30;
/// Default deflection at which a stick direction becomes a button press.
static constexpr uint8_t DEFAULT_THRESHOLD = 64;

/// The built-in bindings, which are what the controls did before the table
/// existed. They depend on the pad: a digital pad turns with L1/R1 and sprints
/// with Square; an analog pad turns and looks with the right stick, moves with
/// the left stick or the D-pad, and sprints with L3. L1/R1 do not turn on an
/// analog pad.
constexpr uint32_t defaultBinding(Action a, bool analog) {
    switch (a) {
        case Forward: return bit(button::Up) | (analog ? bit(LS_UP) : 0);
        case Back: return bit(button::Down) | (analog ? bit(LS_DOWN) : 0);
        case StrafeLeft: return bit(button::Left) | (analog ? bit(LS_LEFT) : 0);
        case StrafeRight: return bit(button::Right) | (analog ? bit(LS_RIGHT) : 0);
        case TurnLeft: return analog ? bit(RS_LEFT) : bit(button::L1);
        case TurnRight: return analog ? bit(RS_RIGHT) : bit(button::R1);
        case LookUp: return analog ? bit(RS_UP) : 0;
        case LookDown: return analog ? bit(RS_DOWN) : 0;
        case Jump: return bit(button::Cross);
        case Sprint: return analog ? bit(button::L3) : bit(button::Square);
        // Interact has no table default: until it is set, each Interactable
        // answers to the button it was exported with (interactInputs()).
        default: return 0;
    }
}

/// What the game has set. An action the game never set keeps the built-in
/// binding for whatever pad is plugged in; a set action reads the same on any
/// pad, and an empty mask switches it off.
struct Bindings {
    uint32_t mask[ACTION_COUNT] = {};
    uint16_t custom = 0;  ///< bit per action: set from Lua

    void set(Action a, uint32_t inputs) {
        mask[a] = inputs & ((1u << INPUT_COUNT) - 1);
        custom |= 1u << a;
    }
    void reset() {
        custom = 0;
        for (auto& m : mask) m = 0;
    }
    bool isSet(Action a) const { return (custom >> a) & 1; }
    uint32_t get(Action a, bool analog) const { return isSet(a) ? mask[a] : defaultBinding(a, analog); }
};

/// The inputs that use an Interactable whose exported button is `objectButton`
/// (0..15): the Interact binding once a script has set it (an empty one turns
/// interaction off), else that object's own button.
inline uint32_t interactInputs(const Bindings& b, uint8_t objectButton) {
    return b.isSet(Interact) ? b.mask[Interact] : bit(objectButton & (BUTTON_COUNT - 1));
}

/// The four stick axes, centred at 0, in [-128, 127]; 0 on a pad with no sticks.
struct Sticks {
    int32_t lx = 0, ly = 0, rx = 0, ry = 0;
};

/// Signed deflection of a stick direction: positive when the stick points that way.
constexpr int32_t directionValue(int input, const Sticks& s) {
    switch (input) {
        case LS_UP: return -s.ly;
        case LS_DOWN: return s.ly;
        case LS_LEFT: return -s.lx;
        case LS_RIGHT: return s.lx;
        case RS_UP: return -s.ry;
        case RS_DOWN: return s.ry;
        case RS_LEFT: return -s.rx;
        case RS_RIGHT: return s.rx;
        default: return 0;
    }
}

/// The stick directions as button bits (16..23), with hysteresis: a direction
/// presses at `threshold` and releases below three quarters of it, so a stick
/// resting on the threshold does not chatter. `held` is last frame's result.
constexpr uint32_t stickButtons(const Sticks& s, uint8_t threshold, uint32_t held) {
    int32_t press = threshold == 0 ? 1 : threshold;
    int32_t release = press - (press >> 2);
    uint32_t out = 0;
    for (int in = LS_UP; in <= RS_RIGHT; in++) {
        int32_t v = directionValue(in, s);
        bool wasHeld = (held >> in) & 1;
        if (v >= press || (wasHeld && v >= release)) out |= bit(in);
    }
    return out;
}

/// How strongly an action is pushed, 0..128 (a stick pushed all the way up or
/// left reads 128, as it did before the table). `buttons` are the held pad buttons
/// (bits 0..15); `sticks` the raw axes. A button counts as `buttonValue`.
constexpr int32_t strength(uint32_t binding, uint32_t buttons, const Sticks& s, int32_t buttonValue) {
    int32_t best = 0;
    if (binding & buttons & 0xffffu) best = buttonValue;
    for (int in = LS_UP; in <= RS_RIGHT; in++) {
        if (!((binding >> in) & 1)) continue;
        int32_t v = directionValue(in, s);
        if (v > MOVE_DEADZONE && v > best) best = v;
    }
    return best;
}

/// Whether any input of a binding is held: the pad buttons, plus the stick
/// direction bits from stickButtons().
constexpr bool held(uint32_t binding, uint32_t inputsHeld) { return (binding & inputsHeld) != 0; }

/// One frame of sprint state. `pressed` is the sprint action's press edge,
/// `down` whether it is held, `moving` / `wasMoving` whether the player is being
/// moved this frame and was last frame. A toggle survives standing still (press
/// sprint, then walk); it ends on a second press or when the player stops.
constexpr bool sprintStep(SprintMode mode, bool sprinting, bool pressed, bool down, bool moving, bool wasMoving) {
    if (mode == SprintMode::Hold) return down;
    if (wasMoving && !moving) sprinting = false;
    return pressed ? !sprinting : sprinting;
}

}  // namespace playeractions
}  // namespace psxsplash
