#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <cerrno>

// Keep the existing Linux binding order for migration.
enum Action {
    PressPause,
    ReleasePause,
    GameSpeed,
    PauseSelect,
    Skill,
    Retreat,
    SwitchView,
    Frame16,
    Frame33,
    Frame166,
    OneClickSkill,
    OneClickRetreat,
    PauseSkill,
    PauseRetreat,
    AutoBeginPauseSwitch,
    AutoBeginSpeedSwitch,
    AutoBeginPauseHold,
    LButtonClick,
    Harvest,
    CeaseOperations,
    Skip,
    CollectCollectibles,
    Back,
    CheckEnemies,
    DispatchCenter,
    Freeze,
    Refresh,
    Ready,
    StrongHoldProtocolLButtonClick,
    Upgrade,
    Sell,
    StrongHoldProtocolRetreat,
    StrongHoldProtocolOneClickRetreat,
    OneClickSell,
    OneClickPurchase,
    StrongHoldProtocolBack,
    SwitchMode,
    ToggleKeys,
    VolumeUp,
    VolumeDown,
    VolumeMute,
    Custom,
    Count = Custom + 12
};
enum Group { Combat, Quick, Strong, Global };
struct Binding {
    const char *label;
    Group group;
    int key;
};
constexpr Binding bindings[] = {
    {"按下时暂停", Combat, 'F'},
    {"松开时暂停", Combat, 32},
    {"切换倍速", Combat, 'D'},
    {"暂停时选中", Combat, 'W'},
    {"技能", Combat, 'S'},
    {"撤退", Combat, 'A'},
    {"视角切换", Combat, 0},
    {"前进 16ms", Combat, 0},
    {"前进 33ms", Combat, 'R'},
    {"前进 166ms", Combat, 'T'},
    {"一键技能", Combat, 'E'},
    {"一键撤退", Combat, 'Q'},
    {"暂停技能", Combat, 6},
    {"暂停撤退", Combat, 5},
    {"开局自动暂停开关", Global, 0},
    {"开局自动二倍速开关", Global, 0},
    {"按住开局暂停", Global, 0},
    {"模拟左键点击", Quick, 0},
    {"基建快速收取", Quick, 0},
    {"放弃行动", Quick, 0},
    {"跳过招募动画/剧情", Quick, 0},
    {"肉鸽收取道具", Quick, 0},
    {"返回上级菜单", Quick, 0},
    {"查看敌人", Strong, 0},
    {"调度中心", Strong, 0},
    {"冻结", Strong, 0},
    {"刷新", Strong, 0},
    {"准备就绪", Strong, 0},
    {"模拟左键点击", Strong, 0},
    {"升级", Strong, 0},
    {"出售/销毁", Strong, 0},
    {"单位撤退", Strong, 0},
    {"一键撤退", Strong, 0},
    {"一键出售/销毁", Strong, 0},
    {"一键购买", Strong, 0},
    {"返回上级菜单", Strong, 0},
    {"切换作战 / 卫戍方案", Global, 0},
    {"启用 / 禁用热键", Global, 0},
    {"提高游戏音量", Global, 0},
    {"降低游戏音量", Global, 0},
    {"切换游戏静音", Global, 0},
};
static_assert(std::size(bindings) == Custom);
enum Output {
    Speed,
    Cast,
    Withdraw,
    Pause,
    Leave,
    Reroll,
    Lock,
    LevelUp,
    Shop,
    Confirm,
    Sale,
    Enemy,
    Outputs
};
constexpr const char *outputs[] = {"倍速", "技能", "撤退",     "暂停", "放弃行动", "刷新",
                                   "冻结", "升级", "调度中心", "就绪", "出售",     "查看敌人"};
constexpr int fps[] = {30, 60, 90, 120, 144, 165, 180, 240};
constexpr int frameMs[] = {34, 17, 12, 9, 8, 7, 6, 5};
constexpr int wheel = 256, keyLimit = 260, restore = -1, moveTo = -2, burst = -3, burstView = -4;
inline int autoDelay(int hz) {
    return hz <= 0 ? 17 : hz >= 120 ? 9 : (1000 + hz - 1) / hz;
}
inline bool allowedInWeb(int a) {
    return a == Back || a == StrongHoldProtocolBack || (a >= SwitchMode && a <= VolumeMute);
}
struct Spot {
    int x = 500000, y = 500000, group = Global;
}; // millionths of client area
struct Config {
    int version = 3, rate = -1, click = 50000, skip[3] = {16000, 30000, 165000}; // microseconds
    int strong = 0, guard = 0, autoPause = 0, autoSpeed = 0, backLeave = 1;
    int keys[Count]{};
    int out[Outputs] = {'F', 'E', 'Q', 32, 'V', 'D', 'S', 'G', 'A', 'C', 'X', 'W'};
    Spot spots[12];
    int server = 0;
    int interceptMouse = 0;
    Config() {
        for (int i = 0; i < Custom; ++i)
            keys[i] = bindings[i].key;
    }
    int group(int i) const { return i < Custom ? int(bindings[i].group) : spots[i - Custom].group; }
    bool active(int i, bool mode) const { return group(i) == Global || (group(i) == Strong) == mode; }
    bool conflict(int i) const {
        if (!keys[i])
            return false;
        for (int j = 0; j < Count; ++j)
            if (j != i && keys[j] == keys[i] &&
                ((active(i, false) && active(j, false)) || (active(i, true) && active(j, true))))
                return true;
        return false;
    }
    bool valid() const {
        if (interceptMouse != 0 && interceptMouse != 1)
            return false;
        if (version != 3 || rate < -1 || rate >= 8 || click < 0 || click > 500000 || server < 0 ||
            server > 4)
            return false;
        for (int d : skip)
            if (d < 1000 || d > 500000)
                return false;
        for (int k : out)
            if ((k && k < 8) || k > 254)
                return false;
        if (out[Pause] == 27 || (backLeave && out[Leave] == 27))
            return false;
        if (keys[AutoBeginPauseHold] >= wheel)
            return false;
        for (int i = 0; i < Count; ++i)
            if (keys[i] < 0 || keys[i] == 1 || keys[i] >= keyLimit || conflict(i))
                return false;
        for (auto p : spots)
            if (p.x < 0 || p.x > 1000000 || p.y < 0 || p.y > 1000000 || p.group < 0 || p.group > 3)
                return false;
        return true;
    }
};
inline int pixel(int ratio, int size) {
    return std::min(size - 1, int((int64_t(ratio) * size + 500000) / 1000000));
}

struct Step {
    int us, key;
    bool down;
};
struct Plan {
    Step steps[16]{};
    Spot pos;
    bool touchOnly = false;
    int size = 0, t = 0;
    void push(int k, bool down) { steps[size++] = {t, k, down}; }
    void tap(int k, int hold = 50000) {
        push(k, true);
        t += hold;
        push(k, false);
    }
    void target(Spot s, int before, int after) {
        pos = s;
        push(moveTo, false);
        t += before;
        tap(1, 0);
        t += after;
        push(restore, false);
    }
};
inline Plan plan(const Config &c, int a, int hz = 0) {
    Plan p;
    auto k = c.out;
    int frame = (c.rate < 0 ? autoDelay(hz) : frameMs[c.rate]) * 1000, hold = frame * 3 / 2;
    switch (a) {
    case PressPause:
        p.tap(27);
        break;
    case ReleasePause:
        p.tap(k[Pause]);
        break;
    case GameSpeed:
        p.tap(k[Speed]);
        break;
    case Skill:
        p.tap(k[Cast]);
        break;
    case Retreat:
    case StrongHoldProtocolRetreat:
        p.tap(k[Withdraw]);
        break;
    case Frame16:
    case Frame33:
    case Frame166:
        p.push(27, true);
        p.t += c.skip[a - Frame16];
        p.push(k[Pause], true);
        p.t += 50000;
        p.push(27, false);
        p.push(k[Pause], false);
        break;
    case PauseSelect:
    case PauseSkill:
    case PauseRetreat:
    case SwitchView: {
        p.push(a == SwitchView ? burstView : burst, false);
        if (a == SwitchView)
            break;
        if (a == PauseSelect) {
            p.touchOnly = true;
            p.t = hold;
            p.push(restore, false);
        } else {
            int actionKey = k[a == PauseSkill ? Cast : Withdraw];
            p.t = c.click;
            p.push(actionKey, true);
            p.t = std::max(hold, c.click);
            p.push(restore, false);
            p.t += 50000;
            p.push(actionKey, false);
        }
        break;
    }
    case OneClickSkill:
    case OneClickRetreat:
    case StrongHoldProtocolOneClickRetreat:
    case OneClickSell:
        p.tap(1, 0);
        p.t += c.click;
        p.tap(k[a == OneClickSkill ? Cast : a == OneClickSell ? Sale : Withdraw]);
        break;
    case OneClickPurchase:
        p.tap(1, 0);
        p.t += 60000;
        p.tap(1, 0);
        break;
    case Back:
    case StrongHoldProtocolBack:
        p.push(27, true);
        if (c.backLeave)
            p.push(k[Leave], true);
        p.t += 50000;
        p.push(27, false);
        if (c.backLeave)
            p.push(k[Leave], false);
        break;
    case CeaseOperations:
        p.tap(k[Leave]);
        break;
    case Harvest:
        p.target({129700, 952700}, 0, 40000);
        break;
    case Skip:
        p.target({959765, 50000}, 0, 40000);
        break;
    case CollectCollectibles:
        p.target({110400, 725000}, 0, 40000);
        break;
    case CheckEnemies:
        p.tap(k[Enemy]);
        break;
    case DispatchCenter:
        p.tap(k[Shop]);
        break;
    case Freeze:
        p.tap(k[Lock]);
        break;
    case Refresh:
        p.tap(k[Reroll]);
        break;
    case Ready:
        p.tap(k[Confirm]);
        break;
    case Upgrade:
        p.tap(k[LevelUp]);
        break;
    case Sell:
        p.tap(k[Sale]);
        break;
    case LButtonClick:
    case StrongHoldProtocolLButtonClick:
        p.tap(1, 0);
        break;
    default:
        if (a >= Custom && a < Count)
            p.target(c.spots[a - Custom], frame, frame);
    }
    return p;
}

inline int64_t nowNs() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return int64_t(ts.tv_sec) * 1000000000 + ts.tv_nsec;
}
inline void waitUntil(int64_t deadline) {
    auto wake = deadline - 150000;
    if (wake > nowNs()) {
        timespec ts{wake / 1000000000, wake % 1000000000};
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, nullptr) == EINTR) {
        }
    }
    while (nowNs() < deadline)
        __builtin_ia32_pause();
}
