#include "core.hpp"
#include <cassert>
#include <cstdlib>

int main() {
    Config c;
    assert(c.valid());
    assert(c.keys[Frame33] == 'R' && c.keys[Frame166] == 'T');
    for (int i = 0; i < Count; i++) {
        auto p = plan(c, i);
        if (c.group(i) == Global && i < Custom) {
            assert(!p.size);
            continue;
        }
        assert(p.size && p.size <= 16);
        bool down[256]{};
        int prev = 0;
        for (int j = 0; j < p.size; ++j) {
            auto s = p.steps[j];
            assert(s.us >= prev);
            prev = s.us;
            if (s.key < 0)
                continue;
            assert(s.key > 0 && s.key < 256 && down[s.key] != s.down);
            down[s.key] = s.down;
        }
        for (bool d : down)
            assert(!d);
    }
    for (int i = 0; i < 3; i++) {
        auto p = plan(c, Frame16 + i);
        assert(p.size == 4 && p.steps[0].key == 27 && p.steps[1].key == 32);
        assert(p.steps[1].us == c.skip[i] && p.steps[2].us == 50000 + c.skip[i]);
        assert(p.steps[3].us == p.steps[2].us);
    }
    assert(c.active(AutoBeginPauseSwitch, true) && c.active(VolumeMute, false));
    assert(allowedInWeb(Back) && allowedInWeb(ToggleKeys) && !allowedInWeb(PauseSelect));
    assert(autoDelay(0) == 17 && autoDelay(30) == 34 && autoDelay(144) == 9 && autoDelay(75) == 14);
    auto p = plan(c, PauseSkill);
    assert(p.size == 4 && p.steps[0].key == touchBurst && p.steps[1].key == 'E' && p.steps[1].us == 50000);
    assert(p.steps[2].key == restore && p.steps[2].us == 50000 && p.steps[3].us == 100000);
    assert(plan(c, PauseSelect).steps[1].us == 25500);
    for (int hz : {30, 60, 120}) {
        auto select = plan(c, PauseSelect, hz);
        assert(select.touchAction == PauseSelect && select.size == 2 && select.steps[0].key == touchBurst);
        assert(select.steps[0].us == 0 && select.steps[1].key == restore);
        assert(select.steps[1].us == autoDelay(hz) * 1500);
    }
    for (int action : {PauseSkill, PauseRetreat, SwitchView}) {
        auto touch = plan(c, action);
        assert(touch.touchAction == action && touch.steps[0].key == touchBurst);
    }
    assert(!c.interceptMouse);
    auto view = plan(c, SwitchView);
    assert(view.size == 2 && view.steps[1].key == restore && view.steps[1].us == 25500);
    c.click = 1000;
    p = plan(c, PauseRetreat, 120);
    assert(p.steps[1].key == 'Q' && p.steps[2].us == 13500 && p.steps[3].us == 63500);
    assert(plan(c, OneClickPurchase).steps[2].us == 60000);
    c.keys[Freeze] = 'S';
    assert(c.valid());
    c.keys[Custom] = 'S';
    assert(!c.valid() && c.conflict(Skill) && c.conflict(Freeze));
    c.spots[0].group = Strong;
    assert(!c.conflict(Skill));
    c.keys[Freeze] = 0;
    assert(c.valid());
    c.out[Pause] = 27;
    assert(!c.valid());
    assert(pixel(1000000, 1920) == 1919 && pixel(0, 1) == 0);
    assert(pixel(plan(c, Skip).pos.x, 1920) == 1843);
    std::array<long long, 100> errors{};
    for (auto &e : errors) {
        auto t = nowNs() + 16000000;
        waitUntil(t);
        e = nowNs() - t;
        assert(e >= 0);
    }
    std::sort(errors.begin(), errors.end());
    printf("100 x 16ms timer lateness (us): median %.3f, p95 %.3f, max %.3f\n", errors[49] / 1e3,
           errors[94] / 1e3, errors.back() / 1e3);
}
