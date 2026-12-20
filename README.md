# RTX-HDR-Toggle

一键开关 NVIDIA **RTX Video HDR** 的原生 Windows 小工具。单个 exe、无需 PowerShell / C#、不联网、不提权，点击后约 0.1 秒生效。

> 非 NVIDIA 官方项目。它调用的是 NVIDIA App 自带的 `nvcpl.dll` 里未公开的 `NvCplApi*` 接口，NVIDIA App 更新后接口若变更可能导致失效。

## 功能

- **双击 exe**：在「开 ↔ 关」之间切换 RTX Video HDR。
- **命令行参数**：`RTX-HDR-Toggle.exe on` 强制开启，`RTX-HDR-Toggle.exe off` 强制关闭（不区分大小写）；不带参数则切换。
- **右下角提示窗**：显示当前结果（已开启 / 已关闭 / 失败原因），约 2.4 秒后自动消失；出错时显示 6 秒。
- **单进程实现**：不启动 `cmd` / PowerShell，不在运行时编译 C#，也不再依赖旁边的 `.cmd` 脚本。

## 系统要求

- Windows 10 / 11 x64
- 已安装 **NVIDIA App**（提供 `%ProgramW6432%\NVIDIA Corporation\NVIDIA App\NvCpl\nvcpl.dll`）
- 显卡与驱动支持 RTX Video HDR

## 使用

1. 从 [Releases](../../releases) 下载最新的 `RTX-HDR-Toggle-vX.Y.Z.zip` 并解压。
2. 双击 `RTX-HDR-Toggle.exe` 即可切换；也可以右键固定到「开始」或任务栏。
3. 需要固定状态时用参数：`RTX-HDR-Toggle.exe on` / `RTX-HDR-Toggle.exe off`。

压缩包里同时附带 `RTX-HDR-Switch.cmd`（早期的 PowerShell 混合脚本版本）和 `RTX-HDR.ico`，仅作备用，正常运行只需要 exe。

## 安全设计

这个工具需要加载一个系统 DLL 并调用其中的未公开接口，因此做了以下限制：

- **只认固定路径**：`%ProgramW6432%\NVIDIA Corporation\NVIDIA App\NvCpl\nvcpl.dll`（找不到 `ProgramW6432` 时退回 `ProgramFiles`），不搜索 `PATH` 或当前目录。
- **拒绝符号链接 / 联接点**：目标文件带 `FILE_ATTRIBUTE_REPARSE_POINT` 时直接拒绝。
- **校验 NVIDIA 数字签名**：用 `WinVerifyTrust` 校验嵌入签名，并要求签名者包含 `NVIDIA Corporation`；校验与加载期间以「只共享读」方式打开文件，防止被替换。
- **严格 DLL 搜索顺序**：`LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32)`，依赖只能来自 DLL 自身目录和 System32。
- **加载后核对路径**：确认实际映射进进程的模块就是刚校验过的那个文件。
- **不联网、不写注册表、不提权**：清单为 `asInvoker`；签名校验使用 `WTD_REVOKE_NONE` + `WTD_CACHE_ONLY_URL_RETRIEVAL`，不做在线吊销检查，避免卡顿。

## 构建

需要 Visual Studio 的 C++ 生成工具（MSVC）和 Windows SDK。在「x64 Native Tools Command Prompt」中运行：

```bat
build\build.bat
```

脚本内容等价于：

```bat
cd res
rc /nologo /fo app.res res.rc
cd ..
cl /nologo /std:c++17 /O1 /MT /EHsc /utf-8 ^
   /DUNICODE /D_UNICODE /DWIN32_LEAN_AND_MEAN /DNOMINMAX ^
   /D_WIN32_WINNT=0x0A00 /DWINVER=0x0A00 ^
   src\main.cpp res\app.res /Fe:RTX-HDR-Toggle.exe ^
   /link /SUBSYSTEM:WINDOWS /MANIFEST:NO ^
   kernel32.lib user32.lib gdi32.lib advapi32.lib ole32.lib shell32.lib ^
   crypt32.lib wintrust.lib gdiplus.lib
```

版本号在 `res/res.rc` 的 `FILEVERSION` / `PRODUCTVERSION` 中修改。

## 目录结构

```
src/main.cpp                  全部源码（C++17，Win32 + GDI+）
res/res.rc, res/app.ico       图标与版本资源
legacy/RTX-HDR-Switch.cmd     早期 PowerShell 混合脚本版本（备用）
build/build.bat               MSVC 构建脚本
```

## 已知限制

- 只支持 x64 Windows 10/11；未在 ARM64 上测试。
- 依赖 NVIDIA App 的未公开接口，NVIDIA App 大版本更新后可能需要适配。
- 提示窗使用 GDI+ 分层窗口，在远程桌面或某些多显示器缩放环境下位置可能略有偏差。

## 许可

本项目以 [GNU General Public License v3.0](LICENSE) 发布。你可以自由使用、修改和再分发；如果分发修改后的版本，需要同样以 GPL-3.0 开源并提供对应源码。
