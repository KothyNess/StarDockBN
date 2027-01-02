# StarDockBN · 星渡战网账号侧栏

轻量级原生 Windows 战网桌面伴侣与多账号跨区切换工具（C++17 / Win32 / GDI+ / DPAPI），单文件约 420 KB，零第三方运行时依赖。

## 主要特性

- **桌面小浮框 + 60 FPS 磁吸吸附动画**：
  - 战网未打开或最小化到托盘时，在桌面显示可拖动的「打开战网」小浮框（可随时在托盘勾选开关，全屏游戏/视频时自动避让）。
  - 战网启动后，浮框自动滑行并变形吸附至战网客户端一侧，展开为完整的「我的账号」侧栏。
- **非聚焦常显与智能贴边**：
  - 只要战网窗口在屏幕上可见（即使未聚焦），侧栏始终紧贴战网保持显示；同时精准对齐战网 Z 序，不强行挡住覆盖其上的游戏或全屏应用。
  - 默认贴在战网右侧，靠右放不下时自动贴到左侧，战网最大化时自动收拢为窄标签。
- **完整登录态快照与一键免密跨区切号**：
  - 支持 **国服 (CN) / 亚洲 (KR) / 美洲 (US) / 欧洲 (EU)** 四个区服筛选与跨区无缝切换。
  - 切号时自动备份当前活跃账号最新登录态 → 自动退出全部战网与 Agent 进程（无需手动退托盘）→ 原子恢复目标账号配置、本地状态与认证快照 → 自动重新拉起战网。
- **登录新号 & 本地数据导入**：
  - 一键清空当前会话并打开指定区服的全新登录页，登录后即可保存采集。
  - 支持只读导入本机已有的常见账号快照目录、通用 JSON 账号清单、配置备份目录及星渡本地备份，认证信息自动用 Windows DPAPI 重新加密。
- **首次启动引导与托盘快捷操作**：
  - 首次启动自动弹出同风格使用说明对话框（可随时在托盘「使用说明」再次查看）。
  - 托盘右键支持启动战网、快速切号、切区登录新号、导入本地数据、浮框开关与开机自启。

## 安全与隐私说明

- 账号列表（`%LOCALAPPDATA%\StarDockBN\profiles.dat`，附带滚动备份 `profiles.dat.bak`）及每个账号的认证注册表快照（`sessions\<id>\Registry\auth.dat`）均通过当前 Windows 用户的 **DPAPI (`CryptProtectData`)** 加密保护，不存储明文密码。
- 会话快照中的 `Battle.net.config`、`Local\Account`、`CachedData.db` 与浏览器缓存按原样存放在 `%LOCALAPPDATA%\StarDockBN` 下（已显式收紧目录 DACL 仅允许当前用户、`SYSTEM` 与 `Administrators` 访问，其中 Cookie 本身为 Chromium `v10` 密文）。
- 清空本地状态与认证前，会在 `%LOCALAPPDATA%\StarDockBN\backups` 分别保留最近 5 份 `local_`、`reg_` 及 `cfg_` 滚动备份；备份失败时立即中止清理。
- 所有文件系统删除/复制与导入流程均拒绝并跳过重解析点（junction / symlink），导入仅允许直接子目录与 `Software\Blizzard Entertainment\Battle.net\*` 注册表路径，且原生 `auth.dat` 导入时会解密校验并重新 DPAPI 加密。
- 进程关闭严格校验完整路径与进程创建时间，绝不按裸文件名误杀其他软件的 `Agent.exe` 或无关进程。
- 启动 12 秒后及每 6 小时仅向 `api.github.com` 发起只读 HTTPS GET 检查新版本（不携带任何账号或路径信息），可在托盘菜单随时关闭「自动检查更新」。

## 目录结构

```text
.
├── .github/workflows/build.yml   # GitHub Actions 自动构建与单测工作流
├── source/
│   ├── switcher.cpp              # 主程序入口、窗口吸附、动画引擎、托盘与后台工作线程
│   ├── model.hpp                 # 账号模型、状态机、区服筛选与智能贴边定位算法
│   ├── view.hpp                  # 侧栏、小浮框、变形帧与首次启动引导页布局
│   ├── graphics.hpp              # GDI+ 双缓冲矢量绘制后端
│   ├── json.hpp                  # 零异常、保序 UTF-8 JSON 解析与序列化器
│   ├── preferences.hpp           # Battle.net.config 区服推断与跨区配置重写
│   ├── bnet_engine.hpp           # 战网多进程关闭/启动、本地状态与 DPAPI 认证快照引擎
│   ├── importer.hpp              # 本机常见账号数据与会话快照只读导入器
│   ├── store.hpp                 # DPAPI 账号持久化、偏好设置与开机自启
│   ├── updater.hpp               # 静默 GitHub Release 更新检测模块（WinHTTP，托盘内提示）
│   ├── tests.cpp                 # 离线单元测试（JSON、布局、命中区、迁移与状态机）
│   ├── app.rc / app.manifest     # 程序图标、版本信息与 PerMonitorV2 DPI 清单
│   ├── build.cmd / build.sh      # Windows / Unix 交叉编译构建脚本
│   └── BUILD.md                  # 构建说明
├── 星渡-使用说明.txt              # 用户使用说明
├── CHANGELOG.md                  # 版本更新日志
└── LICENSE                       # MIT License
```

## 更新日志

完整版本记录见 [CHANGELOG.md](CHANGELOG.md)。

### v0.5.2 (2027-01-02)
- **直接导入战网客户端账号**：一键读取当前战网已登录账号与历史记住账号，自动识别区服并预填登录邮箱与推荐备注。
- **修复「全部」筛选标签无法点击**：解决 `Filter` 与 `HideFloat` 枚举撞号导致无法切回全部且误关浮框的问题。
- **全面安全与可靠性加固**：拦截顶层/子级目录联接越界操作（H-01）、防 NTFS 大小写别名覆盖快照（H-02）、进程严格路径+创建时间校验防误杀（H-03）、封堵导入路径穿越与统一认证白名单重加密（M-01/M-02）、事务化切换恢复与回滚（M-03/M-04）、JSON 防 DoS 与严格 UTF-8（M-08）、显式私有 DACL 与 `profiles.dat.bak` 备份、托盘新增「自动检查更新」开关及全套回归测试。

### v0.5.1 (2027-01-02)
- **新增静默更新检测（托盘内提示，零弹窗打扰）**：启动后延迟静默查询 GitHub Releases 最新版本（支持系统代理、每 6 小时自动复检），发现新版本仅在托盘悬停文案与托盘右键菜单顶部提示「● 发现新版本 vX.Y.Z（点击前往下载）」，绝不弹出打扰弹窗。
- **修复战网未聚焦时侧栏无法直接点击的问题**：停靠态与浮框态点击可直接激活响应（包括选号、一键切换、编辑输入与滚轮），无需先点击战网再操作，同时自动贴边跟随仍不抢焦点。
- **修复开机自启偶发不生效的问题**：采用无需管理员权限的当前用户登录计划任务（登录后 2 秒并行启动，避免被 `HKCU\Run` 串行排队拖慢）+ 注册表 `Run` / `StartupApproved` 同步校验，并在两者受限时自动回退至启动文件夹快捷方式。
- **加固开机托盘与唤醒体验**：新增 `Shell_NotifyIconW` 托盘图标自动重试机制，修复 Windows 11 开机早期系统壳层窗口误触发全屏隐藏浮框的问题，双击已有实例可立即唤醒并校验托盘状态。

## 本地构建与测试

### 依赖
- [llvm-mingw](https://github.com/mstorsjo/llvm-mingw)（UCRT, `x86_64-w64-mingw32`）

### Windows 构建
将 `llvm-mingw` 的 `bin` 目录加入 `PATH`，在 `source/` 目录执行：

```bat
build.cmd
```

产物将生成在仓库根目录 `StarDockBN.exe`。

### 运行单元测试

```bat
cd source
x86_64-w64-mingw32-clang++ -std=c++17 -Wall -Wextra -Wpedantic -fno-exceptions -fno-rtti tests.cpp -o tests.exe
tests.exe
```

## 声明

本项目为非官方桌面辅助工具，与暴雪娱乐（Blizzard Entertainment）无任何关联，仅供个人学习与本地多账号管理使用。
