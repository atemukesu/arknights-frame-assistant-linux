# AFA Linux · 明日方舟帧操小助手

面向 Linux 上 Wine 版《明日方舟》PC 客户端的 C++20 助手，移植自 [AFA v2.3.5](https://github.com/CloudTracey/arknights-frame-assistant/tree/d747205cccca3f0fd85d8cac81c9fcd191ef61f0)。

支持 Wayland、X11 和 XWayland。界面使用 Qt 6 Widgets，跟随桌面的控件风格、字体和配色。

![常规作战页面](docs/combat.png)

## 功能

- 过帧、暂停选中、暂停技能与撤退、视角切换
- 一键技能与撤退、倍速切换、卫戍协议和快捷操作
- 最多 12 项自定义坐标点击，支持在游戏画面拾取坐标
- 按区服导入游戏原键，支持自动识别帧率和手动调整时序
- 托盘控制热键、随游戏启停、独立调节游戏音量

## 安装发行包

在仓库的 **Releases** 页面下载适合系统的 x86-64 安装包和 `SHA256SUMS`。在下载目录校验后，按发行版选择一条安装命令。安装完成后运行 `afa`。

```sh
sha256sum --check --ignore-missing SHA256SUMS

sudo apt install ./afa-linux_*_amd64.deb          # Debian 13 等
sudo dnf install ./afa-linux-*.x86_64.rpm        # Fedora
sudo pacman -U ./afa-linux-*-x86_64.pkg.tar.zst  # Arch Linux
```

发行包在 Debian 13 上构建，依赖 Qt 6.8+、Wine 和提供 `pactl` 的软件包。较旧的系统可尝试本地构建。

### 验证触控补丁

发布流程直接打包仓库中的 [wine/afa-touch.bin](wine/afa-touch.bin)，不拉取 Wine 源码，也不运行 `wine/build-runner.sh`。CI 会从每种安装包中提取该文件，与发布提交中的文件逐字节比较。Wine 开发工具仅用于编译本项目的输入后端。

安装后可在本地仓库中独立验证。将下方标签换成所安装的 Release 标签，`cmp` 无输出且退出码为 0 表示完全一致。

```sh
git fetch --tags
git show v2.3.5:wine/afa-touch.bin | cmp - /usr/lib/afa-linux/afa-touch.bin
```

校验对象是安装包内的补丁文件。助手随后为游戏前缀生成的 `user32.dll` 会有不同的哈希值。

## 构建

需要 x86-64 Linux、支持 C++20 的 GCC、GNU Make 4.3+、GNU ld.bfd、pkg-config、Qt 6 Widgets 开发文件，以及包含 wineg++、winebuild、头文件和 Winelib 库的 Wine。本机使用 Wine 11.23。音量控制另需 pactl。

```sh
make -j2
./build/afa
```

构建使用本机依赖，无需联网或 root。更换 Wine 版本后请重新构建。分发时请保留 `build/` 下的主程序、两个 Wine 输入后端文件、`afa-touch.bin` 和 `logo.png`。

版本号统一在 `Makefile` 顶部的 `VERSION` 中维护（不带 `v` 前缀），程序窗口、安装包和 Release 标签都读取此值。修改后运行 `make` 会重新编译主程序；运行 `make -s print-version` 可查看当前版本。本地打包运行 `bash packaging/package.sh`，需要先安装构建依赖、nfpm 和 bsdtar。

## 自动发布

向 GitHub 任一分支推送时，只要本次新增的任一提交消息包含 `[release ci-please]`，[发布工作流](.github/workflows/release.yml) 就会对推送后的分支顶端运行一次 `make test`，通过后打包并上传到 GitHub Release。新建分支或无法取得推送前的提交时，仅检查最新提交。普通推送只检查标记。

每次发布前先更新 `Makefile` 中的 `VERSION`，Release 标签使用 `v<版本号>`，例如 `v2.3.5`；同一版本只能发布一次。发布说明列出上一次已发布的非草稿 Release 到当前提交之间的提交标题和短哈希，首次发布列出全部可达提交。附件包含三种安装包和记录它们及 `afa-touch.bin` 哈希值的 `SHA256SUMS`。

## 首次使用

1. 在「其他设置 → 启动与退出」选择游戏的 Wine 前缀目录，目录内应有 `system.reg`、`user.reg` 和 `drive_c`。
2. 在「其他设置 → 通用」选择区服，导入或核对游戏原键。
3. 点击「应用设置」，切回游戏。进入「常规作战」或「快捷操作」启用常规方案，进入「卫戍协议」切换方案。
4. 先在演习中验证按键和时序。需要随游戏启停时，在「启动与退出」勾选登录时启动检测并应用。

## 默认热键

| 操作 | 热键 |
| --- | --- |
| 按下暂停 / 松开暂停 | F / 空格 |
| 暂停选中 / 切换倍速 | W / D |
| 技能 / 撤退 | S / A |
| 一键技能 / 一键撤退 | E / Q |
| 暂停技能 / 暂停撤退 | 鼠标前侧键 / 后侧键 |
| 过帧 | R / T |

绑定可在界面修改。鼠标热键默认使用 Raw Input，原始按键也会传给游戏。

## 触控补丁

暂停选中、暂停技能、暂停撤退和视角切换需要游戏能读取触点数据。原版 DW-Proton 11.0-14 缺少该功能。

对匹配的前缀，可在「其他设置 → 启动与退出」安装、更新或还原补丁。安装会生成前缀专用的 `user32.dll`，并在 `user.reg` 中为游戏和助手设置加载顺序。操作前请退出游戏、启动器并停止助手。旧版补丁请通过「更新或还原补丁」更新。若提示缺少注册表时间戳，可使用「修复注册表」。

也可使用[独立兼容运行器](wine/README.md)。触控发送和游戏采样仍受调度影响，无法保证每次动作都停留在同一逻辑帧。

## 使用与测试

- [使用与测试指南](docs/usage.md)涵盖配置、启动与退出、时序、兼容性和排查。
- [触控运行器说明](wine/README.md)介绍补丁范围与复现构建。

```sh
make test
```

测试包括核心逻辑、离屏界面和启动生命周期。会移动鼠标或发送模拟输入的集成测试需在隔离桌面和专用前缀中运行，详见指南。

## 项目结构

| 路径 | 内容 |
| --- | --- |
| [src/](src/) | 界面、输入后端、动作时序、前缀管理 |
| [tests/](tests/) | 核心、前缀补丁和启动生命周期测试 |
| [wine/](wine/) | 触控补丁与运行器构建脚本 |
| [docs/](docs/) | 使用指南与界面截图 |

## 许可证

项目沿用上游 GPL-3.0 许可证，见 [LICENSE](LICENSE)。Wine 补丁的许可见 [wine/README.md](wine/README.md)。
