# T07 图形同步实验 · 2026-12-28

建议先在 bridge/gles.cpp 的 canGroup 中仅加入 glActiveTexture 的 GL_TEXTURE0 和 GL_TEXTURE1。保留未知参数逐次检查、来宾 glGetError、帧末检查和出错后严格模式。GL_LIGHT0 可独立开关，合入前验证灯光状态过滤及错误语义。暂缓更多函数重写。

Android 17 emulator-5586，x86_64，1280×720，T06 独立诊断包，首关左右视角教学静止。顺序切换，每档 SurfaceFlinger 约 10 秒。查询为桥内 driverError 的墙钟时间，取末两组各 120 帧均值，包含驱动等待，未计 engine/egl.cpp 的额外查询。

|顺序 / F5 模式|FPS|查询次数/帧|查询 ms/帧|
|---|---:|---:|---:|
|0 基线|52.48|13|8.074|
|1 纹理单元 0/1|59.90|5|3.115|
|2 GL_LIGHT0 开关|58.80|9|5.547|
|3 两者合并|60.00|1|0.615|
|0 回切|51.01|13|8.364|

最终实验进程 SandEngine 警告中未匹配 err= 或 failed。合并模式截图可见场景、人物、武器与中文 HUD。此前另一版实验跨绘制复用顶点数组出现缺景和严格模式降速，已弃用，不在本脚本中。仅省内部重复绑定的初测为 49.20 → 50.18 FPS，收益未超出波动范围。

## 复测

从项目根运行 python research/glstudy.py，再用 PowerShell 7 执行 ./out/glstudy/build.ps1 -Phone60 -X64。安装 out/MC1-GL-Lab.apk 到测试模拟器，独立包 local.sand.glstudy。使用独立角色进入同一场景，初始模式 0，每次 F5 切换一档，等待 2 秒后运行 ./out/glstudy/measure.ps1 -Device emulator-5586 -Preview60 -Live。按进程查看 SandStudy 日志。原始数据为 out/glstudy/q0 至 q4 的 json 和 txt，截图为 both.png。

60 FPS 上限遮蔽了额外收益。只测一轮静态教学，无法外推 ARM64 真机。下一轮应测真机连续转向、交火、切后台恢复、帧间隔 P95/P99，以及非法参数能否在来宾查询时正确返回错误。
