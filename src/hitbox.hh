#pragma once

// Hit boxes: which objects touch which others, for onCollision. A hit box is a
// box, sphere or upright cylinder on an object, with the groups it is in and
// the groups it hits. Free of psyqo, so that tests/host/test_hitbox.cpp
// compiles this exact code natively. All positions are raw fp12 world units.
//
// A frame is one update(), which finds the pairs that touch, then one
// dispatch(), which reports what changed since the frame before. The boxes are
// kept sorted by their left side, which moves little from frame to frame, so a
// box is only held against those that overlap it on X, and of those only against
// the ones it hits or is hit by.

#include <stdint.h>

#include "triggershape.hh"

namespace psxsplash {

struct HitBox {
    enum Flags : uint8_t {
        ACTIVE = 1 << 0,          // its object was on at the last update
        RESET = 1 << 1,           // it was switched off before that: its contacts are over
        QUIET = 1 << 2,           // its groups changed since: over, without an event
        TOUCHES_PLAYER = 1 << 3,  // touched the player at the last update
        PLAYER_NEW = 1 << 4,      // and not at the one before
    };

    int32_t localLo[3], localHi[3];  // relative to the object's position
    int32_t lo[3], hi[3];            // in the world, at the last update
    uint16_t object;
    uint8_t groups;  // the groups it is in
    uint8_t hits;    // the groups it hits, and HITS_PLAYER
    uint8_t shape;   // triggershape::Shape
    uint8_t flags;
    uint8_t reserved[2];
};
static_assert(sizeof(HitBox) == 56, "HitBox must be 56 bytes");

class HitBoxes {
  public:
    static constexpr int MAX = 128;
    static constexpr uint8_t GROUPS = 0x7f;       // groups A to G
    static constexpr uint8_t HITS_PLAYER = 0x80;  // in HitBox::hits only

    /// Bytes attach() needs for `capacity` boxes. A multiple of 4.
    static constexpr uint32_t bytesFor(int capacity) {
        return uint32_t(capacity) * (sizeof(HitBox) + sizeof(Entry) + 2 * sizeof(uint32_t) * wordsFor(capacity));
    }

    /// Takes over `storage` (4-byte aligned, bytesFor(capacity) long), empty.
    void attach(void* storage, int capacity) {
        uint8_t* p = static_cast<uint8_t*>(storage);
        m_capacity = capacity;
        m_words = wordsFor(capacity);
        m_count = 0;
        m_boxes = reinterpret_cast<HitBox*>(p);
        p += uint32_t(capacity) * sizeof(HitBox);
        m_now = reinterpret_cast<uint32_t*>(p);
        p += uint32_t(capacity * m_words) * sizeof(uint32_t);
        m_was = reinterpret_cast<uint32_t*>(p);
        p += uint32_t(capacity * m_words) * sizeof(uint32_t);
        m_sorted = reinterpret_cast<Entry*>(p);
        for (int i = 0; i < capacity * m_words; i++) m_now[i] = m_was[i] = 0;
        m_anyNow = m_anyWas = false;
    }
    void detach() { *this = HitBoxes(); }

    int count() const { return m_count; }
    const HitBox& box(int index) const { return m_boxes[index]; }

    void add(uint16_t object, const int32_t localLo[3], const int32_t localHi[3], uint8_t shape, uint8_t groups,
             uint8_t hits) {
        if (m_count >= m_capacity) return;
        m_sorted[m_count] = {OFF, 0, uint16_t(m_count)};
        HitBox& b = m_boxes[m_count++];
        for (int i = 0; i < 3; i++) {
            b.localLo[i] = b.lo[i] = localLo[i];
            b.localHi[i] = b.hi[i] = localHi[i];
        }
        b.object = object;
        b.groups = groups & GROUPS;
        b.hits = hits;
        b.shape = shape;
        b.flags = 0;
        b.reserved[0] = b.reserved[1] = 0;
    }

    /// The box on `object`, or -1.
    int find(uint32_t object) const {
        for (int i = 0; i < m_count; i++) {
            if (m_boxes[i].object == object) return i;
        }
        return -1;
    }

    /// Changes the groups. What it touches now is forgotten without an event,
    /// and starts again if the new groups match.
    void setMasks(int index, uint8_t groups, uint8_t hits) {
        HitBox& b = m_boxes[index];
        groups &= GROUPS;
        if (b.groups == groups && b.hits == hits) return;
        b.groups = groups;
        b.hits = hits;
        b.flags |= HitBox::QUIET;
    }

    /// Whether the two touched at the last update, with one hitting the other.
    bool touching(int a, int b) const {
        if (a == b) return false;
        if (a > b) {
            const int t = a;
            a = b;
            b = t;
        }
        if ((m_boxes[a].flags | m_boxes[b].flags) & HitBox::QUIET) return false;
        return row(m_now, a)[b >> 5] >> (b & 31) & 1;
    }

    /// Moves every box to its object and finds what touches. place(object, at,
    /// wasOff) writes the object's position, sets wasOff when it was switched off
    /// since the last update, and returns whether it is on now. What an object
    /// touched before it was off it no longer does, wherever it is back on.
    /// playerLo and playerHi are the player's body box.
    template <typename Place>
    void update(Place&& place, const int32_t playerLo[3], const int32_t playerHi[3]) {
        uint32_t* const was = m_now;
        m_now = m_was;
        m_was = was;
        if (m_anyWas) {
            for (int i = 0; i < m_count * m_words; i++) m_now[i] = 0;
        }
        m_anyWas = m_anyNow;
        m_anyNow = false;

        for (int n = 0; n < m_count; n++) {
            HitBox& b = m_boxes[m_sorted[n].box];
            Entry e = {OFF, 0, m_sorted[n].box};
            int32_t at[3];
            bool wasOff = false;
            const bool on = place(uint32_t(b.object), at, wasOff);
            if (wasOff || !on) b.flags |= HitBox::RESET;
            if (!on) {
                b.flags &= ~(HitBox::ACTIVE | HitBox::TOUCHES_PLAYER | HitBox::PLAYER_NEW);
                insert(e, n);
                continue;
            }
            b.flags |= HitBox::ACTIVE;
            for (int k = 0; k < 3; k++) {
                b.lo[k] = b.localLo[k] + at[k];
                b.hi[k] = b.localHi[k] + at[k];
            }
            // One without groups on either side touches nothing.
            e.key = uint16_t(b.groups | (b.hits & GROUPS) << 8);
            if (e.key) e.left = b.lo[0];
            insert(e, n);

            const bool touched = (b.flags & HitBox::TOUCHES_PLAYER) && !(b.flags & (HitBox::RESET | HitBox::QUIET));
            b.flags &= ~(HitBox::TOUCHES_PLAYER | HitBox::PLAYER_NEW);
            if ((b.hits & HITS_PLAYER) && overlaps(b.lo, b.hi, playerLo, playerHi) &&
                triggershape::touches(b.shape, b.lo, b.hi, playerLo, playerHi)) {
                b.flags |= touched ? HitBox::TOUCHES_PLAYER : HitBox::TOUCHES_PLAYER | HitBox::PLAYER_NEW;
            }
        }
        for (int x = 0; x < m_count && m_sorted[x].left != OFF; x++) {
            const int i = m_sorted[x].box;
            const HitBox& a = m_boxes[i];
            const int32_t right = a.hi[0];
            const uint32_t wants = uint32_t(a.hits & GROUPS) | uint32_t(a.groups) << 8;
            for (int y = x + 1; y < m_count && m_sorted[y].left <= right; y++) {
                if (!(m_sorted[y].key & wants)) continue;
                const int j = m_sorted[y].box;
                if (!boxesTouch(a, m_boxes[j])) continue;
                if (i < j) {
                    row(m_now, i)[j >> 5] |= 1u << (j & 31);
                } else {
                    row(m_now, j)[i >> 5] |= 1u << (i & 31);
                }
                m_anyNow = true;
            }
        }
    }

    /// Reports the changes the last update found. isOn(object) tells whether an
    /// object is on and was all the time since the update.
    ///   begins(self, other)  self hits a group other is in, and they touch now
    ///   ends(self, other)    ... and no longer do; other may be off by now
    ///   player(self)         self hits the player, and touches it now
    /// Both sides of a pair are reported before the next pair, so a shot that
    /// turns itself off in its own begins() still reaches what it hit, and
    /// nothing after that. The callbacks may switch objects off and call
    /// setMasks; a pair not reported yet then waits for the next update.
    template <typename IsOn, typename Begins, typename Ends, typename Player>
    void dispatch(IsOn&& isOn, Begins&& begins, Ends&& ends, Player&& player) {
        // What came before the update; a QUIET the callbacks raise is for the next one.
        uint32_t off[MAX / 32] = {}, quiet[MAX / 32] = {};
        for (int i = 0; i < m_count; i++) {
            const uint8_t f = m_boxes[i].flags;
            if (f & HitBox::RESET) off[i >> 5] |= 1u << (i & 31);
            if (f & HitBox::QUIET) quiet[i >> 5] |= 1u << (i & 31);
            m_boxes[i].flags = f & ~(HitBox::RESET | HitBox::QUIET);
        }

        // Whether a box can still get or give an event.
        auto live = [&](int i) {
            return (m_boxes[i].flags & (HitBox::ACTIVE | HitBox::QUIET)) == HitBox::ACTIVE && isOn(uint32_t(m_boxes[i].object));
        };

        for (int i = 0; i < m_count && (m_anyNow || m_anyWas); i++) {
            uint32_t* const now = row(m_now, i);
            const uint32_t* const was = row(m_was, i);
            const bool offI = off[i >> 5] >> (i & 31) & 1;
            const bool quietI = quiet[i >> 5] >> (i & 31) & 1;
            for (int w = i >> 5; w < m_words; w++) {
                const uint32_t over = was[w] & (offI || quietI ? ~0u : ~now[w] | off[w] | quiet[w]);
                const uint32_t fresh = now[w] & (~was[w] | over);
                for (uint32_t left = over | fresh; left; left &= left - 1) {
                    const uint32_t bit = left & -left;
                    const int j = w * 32 + bitIndex(bit);
                    if ((over & bit) && !quietI && !(quiet[w] & bit) && !((m_boxes[i].flags | m_boxes[j].flags) & HitBox::QUIET)) {
                        const bool back = !(off[w] & bit) && reaches(j, i);
                        if (!offI && reaches(i, j) && live(i)) ends(m_boxes[i].object, m_boxes[j].object);
                        if (back && live(j)) ends(m_boxes[j].object, m_boxes[i].object);
                    }
                    if (fresh & bit) {
                        if (!live(i) || !live(j)) {
                            now[w] &= ~bit;  // no begins, so no ends either
                            continue;
                        }
                        const bool back = reaches(j, i);
                        if (reaches(i, j)) begins(m_boxes[i].object, m_boxes[j].object);
                        if (back) begins(m_boxes[j].object, m_boxes[i].object);
                    }
                }
            }
        }

        for (int i = 0; i < m_count; i++) {
            if ((m_boxes[i].flags & HitBox::PLAYER_NEW) && live(i)) player(m_boxes[i].object);
        }
    }

  private:
    // A box in the order of its left side; the ones that touch nothing are last.
    static constexpr int32_t OFF = 0x7fffffff;
    struct Entry {
        int32_t left;
        uint16_t key;  // groups, and hits << 8
        uint16_t box;
    };

    // Puts `e` in place among the first n + 1 entries, entry n being the free one.
    void insert(const Entry& e, int n) {
        for (; n > 0 && m_sorted[n - 1].left > e.left; n--) m_sorted[n] = m_sorted[n - 1];
        m_sorted[n] = e;
    }

    static constexpr int wordsFor(int capacity) { return (capacity + 31) >> 5; }
    static int bitIndex(uint32_t bit) {
        int n = 0;
        if (bit & 0xffff0000u) n += 16;
        if (bit & 0xff00ff00u) n += 8;
        if (bit & 0xf0f0f0f0u) n += 4;
        if (bit & 0xccccccccu) n += 2;
        if (bit & 0xaaaaaaaau) n += 1;
        return n;
    }

    uint32_t* row(uint32_t* bits, int index) const { return bits + index * m_words; }

    bool reaches(int self, int other) const {
        return m_boxes[self].hits & m_boxes[other].groups;
    }

    static bool overlaps(const int32_t aLo[3], const int32_t aHi[3], const int32_t bLo[3], const int32_t bHi[3]) {
        return aLo[0] <= bHi[0] && aHi[0] >= bLo[0] && aLo[2] <= bHi[2] && aHi[2] >= bLo[2] && aLo[1] <= bHi[1] &&
               aHi[1] >= bLo[1];
    }

    static bool boxesTouch(const HitBox& a, const HitBox& b) {
        if (!overlaps(a.lo, a.hi, b.lo, b.hi)) return false;
        if (a.shape == triggershape::BOX) return triggershape::touches(b.shape, b.lo, b.hi, a.lo, a.hi);
        if (b.shape == triggershape::BOX) return triggershape::touches(a.shape, a.lo, a.hi, b.lo, b.hi);
        return triggershape::roundsTouch(a.shape, a.lo, a.hi, b.shape, b.lo, b.hi);
    }

    HitBox* m_boxes = nullptr;
    uint32_t* m_now = nullptr;  // a row of m_words per box; bit j of row i (i < j) = they touch
    uint32_t* m_was = nullptr;  // the same, one update earlier
    Entry* m_sorted = nullptr;
    bool m_anyNow = false, m_anyWas = false;  // a bit is set in it
    int m_capacity = 0;
    int m_words = 0;
    int m_count = 0;
};

}  // namespace psxsplash
