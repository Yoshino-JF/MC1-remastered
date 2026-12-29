# 现代战争 1 · 沙漠风暴

**Modern Combat: Sandstorm HD 3.4.2** 的 Android ARM64 兼容适配。项目基于 [RetroDroid](https://github.com/Yoshino-JF/RetroDroid)，面向离线单人战役。

## 版本说明

[下载 ARM64 安装包](https://github.com/Yoshino-JF/MC1-remastered/releases/download/v3.4.2-R2/Sandstorm-3.4.2-R2-arm64.apk) · [发行说明与校验文件](https://github.com/Yoshino-JF/MC1-remastered/releases/tag/v3.4.2-R2) · [构建说明](BUILD.md)

手机安装请选 **Sandstorm-3.4.2-R2-arm64.apk**。上一正式版用户可直接覆盖安装，保留现有数据。若已有其他签名的版本，安装前请先备份存档。

- 应用显示名为 Sandstorm，使用原版士兵头像。
- 提供简体中文菜单、任务提示和角色名称。
- R2 将触控与界面统一到 854×480 坐标，3D 视野随屏幕加宽，界面横向拉伸，圆形摇杆会呈椭圆。保留原版移动速度。
- 适配宽屏下的移动摇杆、武器面板、瞄准按钮和多点触控。
- 目标为 60 FPS，正式版不显示帧率、时钟或调试面板。实际帧率取决于设备和场景。
- 支持在进程仍存活时从后台恢复游戏。系统回收进程后需从游戏存档继续。

## 兼容性

手机端面向 Android 10 及以上的 ARM64 设备。Android 17 x86_64 模拟器已验证从 3.4.2 升级到 R2 并进入中文标题界面，尚未完成 ARM64 真机全流程验证。此版本不承诺多人联网功能。

## 构建与验证

参阅[构建说明](BUILD.md)。适配源码不含原版游戏程序、数据包、签名文件或玩家存档。构建时需自行准备对应版本的原始文件。

本项目为非官方兼容适配。仅限非商业使用，禁止商业平台转载 APK。游戏程序、商标、图像、音频及第三方依赖的权利归各自权利人。详见[非商业使用与个人分享声明](LICENSE.md)。
