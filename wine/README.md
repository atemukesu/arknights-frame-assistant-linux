# DW-Proton-AFA-Touch

这是单独的 Lutris 运行器副本，基于本机 DW-Proton 11.0-14。仅将副本的 64 位 user32.dll 换成从 [Valve Wine proton_11.0](https://github.com/ValveSoftware/wine/tree/957ac7cfa4f533fe995b3cccdddf9646b25f16f0) 构建的版本，并改了显示名、去掉副本的 ProtonPlus 更新标记。保留原版供切回。没有改动游戏文件。自编译的 user32 可能缺少 DW-Proton 自有的其他补丁。

## 使用

1. 退出游戏及启动器。若 Lutris 没有刷新运行器列表，重启 Lutris。
2. 在游戏的「配置 → 运行器选项 → Wine 版本」选择 DW-Proton-AFA-Touch，再启动游戏。沿用原来的 Wine 前缀。此操作会让 Proton 按常规流程更新前缀中的内置库链接。
3. 重新启动新版 AFA，查看「其他设置 → 日志」。应显示「暂停触控：Wine 触控」。若提示「Wine 未实现触点读取接口」，检查游戏是否仍在使用旧运行器。只更新 AFA 无法改变已运行游戏的 user32。
4. 在演习中暂停并将鼠标放在单位上按 W。日志中的「已提交」只代表发送完成。观察干员面板及战斗状态，并检查游戏 Player.log 是否又出现新的 GetPointerTouchInfo 错误。要恢复原版，退出游戏后将 Wine 版本切回 DW-Proton Latest。

## 范围

[补丁](afa-touch.patch) 在 GetMessageW 或 PeekMessageW 移出消息时按线程记录 AFA 使用的 0xafa 触点。GetPointerTouchInfo 读取当前样本，GetPointerTouchInfoHistory 支持先查询数量再取回样本。每次触摸都包含按下、更新和抬起。每条消息独立，历史长度为 1。只实现对应的单触点读取，未实现通用多触点、输入合并或其他游戏的触控支持。补丁按 Wine 源文件的 LGPL-2.1-or-later 许可提供。

## 复现构建

需要本机 DW-Proton Latest 对应的版本号为 dwproton-11.0-14，以及 git、Autoconf、GNU Make、GCC、Clang、LLD、LLVM、Flex、Bison、Python 3。先在仓库根目录准备临时源码目录。此步骤单独联网，常规 make 无需联网。

```bash
src=$(mktemp -d)
git -C "$src" init
git -C "$src" fetch --depth=1 https://github.com/ValveSoftware/wine.git 957ac7cfa4f533fe995b3cccdddf9646b25f16f0
git -C "$src" checkout --detach FETCH_HEAD
bash wine/build-runner.sh "$src" "$HOME/.local/share/lutris/runners/wine/DW-Proton Latest" "$PWD/build/DW-Proton-AFA-Touch"
```

输出目录必须不存在。把生成的整个目录放到 ~/.local/share/lutris/runners/wine/ 下即可。不要把单个 DLL 放入游戏目录。测试需要在隔离桌面设置临时 WINEPREFIX、用副本的 files/bin/wine 和 files/bin/wineserver 设置 WINELOADER 和 WINESERVER 后运行 `./build/afa-input.exe --self-test` 和 `./build/afa-input.exe --self-test-peek`。两种方式都应报告 readable=39/39 和 mismatch=0。
