# StarDockBN 0.5 · 构建与模块说明

C++17 / Win32、GDI+、DPAPI 单文件窗口程序，无外部运行时依赖。

## 构建

- 工具链：llvm-mingw UCRT（`x86_64-w64-mingw32`），静态链接运行库。
- Windows：将 llvm-mingw UCRT 的 `bin` 加入 `PATH`，在 `source` 目录执行 `build.cmd`，产物输出到上级目录 `StarDockBN.exe`。
- macOS / Linux：配置 `LLVM_MINGW=/path/to/llvm-mingw` 后在 `source` 目录执行 `sh build.sh`。
- 单元测试：
  ```bash
  x86_64-w64-mingw32-clang++ -std=c++17 -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti tests.cpp -o tests.exe && ./tests.exe
  ```

## 核心模块

- `json.hpp`：零异常、保序 UTF-8 JSON DOM 解析与序列化器。
- `preferences.hpp`：解析并重写 `Battle.net.config`（覆盖根级及每个安装哈希子对象的 `Client.LoginSettings.{AllowedRegions, AllowedLocales}` 与 `Services.{LastLoginAddress, LastLoginRegion, LastLoginTassadar}`，支持国服 CN / 亚洲 KR / 美洲 US / 欧洲 EU 跨区切换）。
- `bnet_engine.hpp`：
  - 进程控制：识别全部 `Battle.net*` 多进程（含 CEF 子进程）与 `Agent.exe`，优雅关闭超时后自动终止残留进程并等待句柄释放。
  - 会话快照：原子采集并恢复 `%APPDATA%\Battle.net\Battle.net.config`、`%LOCALAPPDATA%\Battle.net\{Account, BrowserCaches, Cache, CachedData.db}` 与 `HKCU\Software\Blizzard Entertainment\Battle.net\{UnifiedAuth, Identity, EncryptionKey, Launch Options\URI_TOKEN}`（注册表快照经 Windows DPAPI 加密保存）。
  - 自动离场刷新与最近 5 份滚动备份。
- `importer.hpp`：只读扫描并导入本机常见战网账号数据、通用 JSON 账号清单、完整会话快照目录及星渡本地备份，认证信息经白名单校验并用 DPAPI 重新加密。
- `model.hpp`、`store.hpp`：`StarDock/2` 格式（向后兼容读取 `StarDock/1`），DPAPI 加密保存账号列表与当前活跃账号，持久化浮框开关、浮框坐标与首次引导状态。
- `view.hpp`、`graphics.hpp`、`switcher.cpp`：单侧智能贴合账号栏、非聚焦常显与 Z 序对齐、可拖动桌面小浮框、60 FPS 磁吸变形动画、首次启动引导对话框及后台异步切换工作线程。
