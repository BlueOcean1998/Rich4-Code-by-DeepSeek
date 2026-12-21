#include "game/slotmachine.h"

namespace r4 {

SlotRun runSlotMachine(const std::function<int()> &rand, bool big, int pull) {
    if (pull < 1) pull = 1;
    const int first = big ? 0 : 1;
    int pos[4] = {0, 0, 0, 0};
    int slow = 0, tick = 0, stopping = 0;
    int calls = 0;

    auto draw = [&](int mask, int k) -> bool {
        if (k) {
            bool go = slow != 0;
            if (stopping != k && (pos[4 - k] & 1)) {
                slow = 1;
                tick = 0;
                stopping = k;
                go = true;
            }
            if (go) {
                if (slow <= tick) { tick = 0; slow++; }
                tick++;
            }
        }
        for (int r = 3, bit = 1; r >= first; --r, bit <<= 1) {
            if (!(mask & bit)) continue;
            if (4 - r == k && slow > tick) continue;
            pos[r] = (pos[r] + 1 >= 20) ? 0 : pos[r] + 1;
        }
        if (slow == 8) { slow = 0; tick = 0; return true; }
        return false;
    };

    SlotRun out;
    out.big = big;
    out.pull = pull;
    int state = 1, count = 0;
    for (int f = 0;; ++f) {
        if (state < 3 && count % 10 == 0) {
            for (int r = 0; r < 4; ++r) {
                pos[r] = (rand() % 10) * 2 + 1;
                ++calls;
            }
        }
        count++;
        if (state == 1 && f >= pull) state = 2;
        switch (state) {
            case 1: draw(15, 0); break;
            case 2: draw(15, 0); state = 3; count = 0; break;
            case 3:
                draw(15, 0);
                if (count == 4) { state = 4; out.leverUp = f; }
                break;
            case 4: if (draw(15, 1)) { state = 5; out.stopped[3] = f; } break;
            case 5: if (draw(14, 2)) { state = 6; out.stopped[2] = f; } break;
            case 6: if (draw(12, 3)) { state = big ? 7 : 8; out.stopped[1] = f; } break;
            case 7: if (draw(8, 4)) { state = 8; out.stopped[0] = f; } break;
            case 8:
                out.amount = (pos[2] >> 1) * 10 + (pos[3] >> 1) + (pos[1] >> 1) * 100 +
                             (big ? (pos[0] >> 1) * 1000 : 0);
                state = 9;
                count = 0;
                out.result = f;
                break;
            case 9:
                if (count == 40) state = 10;
                break;
            default: break;
        }
        out.reels.push_back({pos[0], pos[1], pos[2], pos[3]});
        if (state >= 10) {
            out.end = f;
            for (int i = 0; i < 4; ++i) out.digits[i] = pos[i] >> 1;
            out.randCalls = calls;
            return out;
        }
    }
}

} // namespace r4
