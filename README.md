# 明日方舟帧操小助手 · AFA Linux

移植 Atemukesu with GPT 6.3 Astra

面向通过 64 位 Wine 运行《明日方舟》PC 客户端的 C++20 工具，支持 Wayland、X11 和 XWayland。提供过帧、暂停选中、技能与撤退、卫戍协议和自定义坐标点击。

界面保留 AFA 的六个标签页和双列按键布局。Qt 6 Widgets 使用桌面的控件风格、字体和配色。在 KDE Plasma 中选择 Breeze 后，AFA 会跟随系统设置。

![Breeze 下的常规作战页](docs/combat.png)

## 构建与运行

需要 x86-64 Linux、支持 C++20 的 GCC、GNU Make、GNU ld.bfd、pkg-config、Qt 6 Widgets 开发文件，以及带有 wineg++、winebuild、头文件和 Winelib 库的 Wine。游戏音量控制另需 pactl。

```sh
make -j2
./build/afa
```

构建使用本机依赖，不会自动下载。程序无需 root。GNU Make 4.3 及以上版本可直接构建。运行文件和图标会自动放入 `build/`，移动程序时请保留同目录中的两个 Wine 后端文件和图标。

## 首次设置

1. 在「其他设置 → 启动与退出」选择游戏使用的 Wine 前缀，即包含 `system.reg` 和 `drive_c` 的目录。显示驱动默认跟随 Wine。
2. 在「其他设置 → 通用」选择区服，导入或手动核对游戏原键。
3. 点击「应用设置」，切回游戏。选中「常规作战」或「快捷操作」使用常规方案，切到「卫戍协议」立即切换方案。

要随游戏启停，在「其他设置 → 启动与退出」勾选「随明日方舟启动 AFA」和「游戏退出时关闭 AFA」，再应用设置。检测程序只匹配所选前缀的 `Arknights.exe`，不会把启动器当作游戏。详见[启动与退出](docs/usage.md#启动与退出)。

| 操作 | 默认按键 |
| --- | --- |
| 按下暂停 / 松开暂停 | F / 空格 |
| 暂停选中 / 切换倍速 | W / D |
| 一键技能 / 一键撤退 | E / Q |
| 暂停技能 / 暂停撤退 | 鼠标前侧键 / 后侧键 |
| 前进 30 ms / 165 ms | R / T |

暂停选中需要游戏能读取触点数据。原版 DW-Proton 11.0-14 缺少这项功能，需用 [DW-Proton-AFA-Touch 兼容运行器](wine/README.md) 启动游戏，再启动新版助手。三次触摸之间不等待，无法读取触点时会提示并跳过。游戏是否跨逻辑帧仍受采样和调度影响。鼠标热键默认使用 Raw Input，原按键同时传给游戏。详见[使用与测试指南](docs/usage.md)。

## 项目结构

| 路径 | 内容 |
| --- | --- |
| [src/](src/) | Qt 界面、Wine 输入后端、动作时序、按键提示与音量控制 |
| [tests/](tests/) | 动作顺序、绑定冲突、坐标和计时测试 |
| [docs/](docs/) | 配置说明、界面截图、兼容性限制和集成测试步骤 |
| `build/` | 自动生成的主程序、Wine 输入后端、测试程序和图标副本 |
| [Makefile](Makefile) | `make` 构建，`make test` 运行核心与离屏界面测试，`make clean` 清理产物 |

## 来源

根据 [CloudTracey/arknights-frame-assistant v2.3.5](https://github.com/CloudTracey/arknights-frame-assistant/tree/d747205cccca3f0fd85d8cac81c9fcd191ef61f0) 的本地源码移植，沿用上游图标和 GPL-3.0 许可证。参见 [LICENSE](LICENSE)。
