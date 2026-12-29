# 构建 Sandstorm 3.4.2

建议在 Windows x64 上使用 PowerShell 7.3 或更新版本。将本仓库和 [RetroDroid](https://github.com/Yoshino-JF/RetroDroid/tree/a3bb8ce36e9dbfc10ee85fb8ad5b0436e8d34417) 并排放置。对应的兼容层版本为 v0.9.0-dev。先按该仓库的说明准备 Rust、Android SDK、NDK、JDK 和原生依赖，运行 `./rd.ps1 Doctor` 和 `./rd.ps1 Setup`。

## 输入

- 在同级的 `资源/MC1-3.4.2` 目录放置自行取得的 HD 3.4.2 原始文件 `Modern-Combat-Sandstorm-HD.apk` 和 `Modern-Combat-Sandstorm-HD.zip`。其他路径可以用 `-Inputs` 指定。
- 汉化使用 Python 3 和 fontTools。默认字体为 Windows 的 NotoSansSC-VF.ttf，可用环境变量 `SAND_NOTO_SC` 指定字体路径。字体许可见 [OFL.txt](localization/OFL.txt)。
- 使用自己的签名文件。发布源码从环境变量读取密码，未包含发布者的密钥。自签名安装包无法直接覆盖其他签名的版本，建议用独立测试设备。

## ARM64

在本仓库根目录执行。首次构建创建自己的签名文件，之后请保管好它和对应密码。

```powershell
python -m pip install --target out/fonttools fonttools==4.69.1
New-Item -ItemType Directory -Force out | Out-Null
$env:MC1_KEYSTORE_PASSWORD = Read-Host -MaskInput 'Keystore password'
if (!(Test-Path out/lab.jks)) {
    keytool -genkeypair -keystore out/lab.jks -alias lab -keyalg RSA -validity 10000 -storepass:env MC1_KEYSTORE_PASSWORD -keypass:env MC1_KEYSTORE_PASSWORD -dname 'CN=Local Build'
}
./build.ps1 -Release
Remove-Item Env:MC1_KEYSTORE_PASSWORD
```

输出为 `out/Sandstorm-3.4.2-R2-arm64.apk`。可用 `-RetroDroid` 指向兼容层根目录。模拟器构建追加 `-X64`，需要对应的 Rust Android x86_64 标准库。

## 验证

```powershell
python -m unittest discover -s tests
python localization/verify.py out/Sandstorm-3.4.2-R2-arm64.apk ../资源/MC1-3.4.2/Modern-Combat-Sandstorm-HD.zip
```

独立的 C++ 回归用例位于 `tests/wide_hud.cpp`、`tests/nameplates.cpp` 和 `tests/weapon_hud.cpp`。使用支持 C++17 的编译器分别编译运行。图形回放另需本地提取的 HUD 图集。
