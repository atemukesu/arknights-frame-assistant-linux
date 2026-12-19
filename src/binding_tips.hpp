#pragma once
#include "core.hpp"
#include <QtWidgets>

inline QString bindingTip(int action) {
    switch (action) {
    case PressPause:
        return "按下时切换暂停";
    case ReleasePause:
        return "松开时切换暂停，还原模拟器“点击”的手感";
    case GameSpeed:
        return "切换游戏倍速（1倍/2倍）";
    case PauseSelect:
        return "暂停时，鼠标移动到想选中的单位上，点击选中";
    case Skill:
        return "点击技能键";
    case Retreat:
        return "点击撤退键";
    case SwitchView:
        return "暂停时，鼠标移动到单位上，点击后即可将摄像头中心切换到该单位上";
    case Frame16:
        return "暂停时使用，游戏时间向前推进 {1} ms";
    case Frame33:
        return "暂停时使用，游戏时间向前推进 {1} ms";
    case Frame166:
        return "暂停时使用，游戏时间向前推进 {1} ms";
    case OneClickSkill:
        return "鼠标移动到想要开技能的单位上，按下后自动选中并开启技能";
    case OneClickRetreat:
        return "鼠标移动到想要撤退的单位上，按下后自动选中并撤退";
    case PauseSkill:
        return "暂停时，鼠标移动到想要开技能的单位上，按下后自动选中并开启技能";
    case PauseRetreat:
        return "暂停时，鼠标移动到想要撤退的单位上，按下后自动选中并撤退";
    case LButtonClick:
        return "模拟按下鼠标左键";
    case Harvest:
        return "点击屏幕左下角的基建收取按钮收取产物";
    case CeaseOperations:
        return "放弃当前作战";
    case Skip:
        return "快速移动鼠标点击右上角的跳过按钮";
    case CollectCollectibles:
        return "快速移动鼠标点击集成战略的“收下”按钮";
    case Back:
        return "模拟点击ESC键，返回上一级菜单";
    case CheckEnemies:
        return "查看敌人信息";
    case DispatchCenter:
        return "打开调度中心（商店）";
    case Freeze:
        return "冻结调度中心（商店）";
    case Refresh:
        return "刷新调度中心（商店）";
    case Ready:
        return "确认准备就绪";
    case StrongHoldProtocolLButtonClick:
        return "模拟按下鼠标左键";
    case Upgrade:
        return "升级调度中心（商店）";
    case Sell:
        return "出售干员/销毁装备";
    case StrongHoldProtocolRetreat:
        return "撤退选中单位";
    case StrongHoldProtocolOneClickRetreat:
        return "点击鼠标位置单位后自动撤退";
    case OneClickSell:
        return "点击鼠标位置干员/装备后自动出售/销毁";
    case OneClickPurchase:
        return "模拟双击左键，购买调度中心商店中的单位";
    case StrongHoldProtocolBack:
        return "模拟点击ESC键，返回上一级菜单";
    case AutoBeginPauseSwitch:
        return "切换「开局自动暂停」的开关";
    case AutoBeginSpeedSwitch:
        return "切换「开局自动二倍速」的开关";
    case AutoBeginPauseHold:
        return "在关卡加载时按住，进入关卡后会自动暂停（不受「启用开局自动暂停」勾选与否的影响）";
    case SwitchMode:
        return "在常规方案与卫戍协议方案之间切换";
    case VolumeUp:
        return "提高游戏客户端在系统混音器中的音量";
    case VolumeDown:
        return "降低游戏客户端在系统混音器中的音量";
    case VolumeMute:
        return "切换游戏客户端的静音状态";
    case ToggleKeys:
        return "启用或禁用所有热键";
    default:
        return "点击修改绑定，使用 BACKSPACE 或 DELETE 清除";
    }
}
