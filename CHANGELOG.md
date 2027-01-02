# 更新日志 (Changelog)

本项目遵循语义化版本号，记录每个版本的功能更新与问题修复。

## v0.5.2 (2027-01-02)

### 新特性
- **直接导入战网客户端账号**：
  - 「导入数据」改为直接一键导入当前战网客户端已登录账号与历史记住账号（`SavedAccountNames`），自动识别区服、生成备注并采集免密登录态。
  - 「去登录」自动将对应账号预填回战网登录框；「保存当前」自动预填推荐备注与账号名。
- **更新检测开关与传输加固**：
  - 托盘新增「自动检查更新」开关，可随时关闭联网检测；WinHTTP 显式限定 TLS 1.2+ 并禁用自动重定向，严格 3 段 SemVer 与 URL/标签消毒。

### 修复与安全加固
- **修复「全部」筛选标签无法点击的问题**：
  - 修复 `Filter` 与 `HideFloat` 枚举撞号导致点击「全部」无法切回且误关桌面浮框的缺陷（新增编译期 `static_assert` 与单元测试防撞）。
  - 修复吸附动画最后一帧结束未刷新点击热区、`WM_DPICHANGED` 穿透进 `WM_ACTIVATE` 的问题。
- **文件系统与导入安全（H-01 / H-02 / M-01）**：
  - 在 `deleteDirRecursive`、`copyDirBestEffort`、`copyFileBestEffort`、`hasAnyFile`、`pruneBackups`、`ensureDir` 及导入器入口全面拒绝顶层与子级重解析点（junction / symlink），删除仅移除链接本身。
  - 导入账号 ID 强制小写并大小写不敏感查重，禁止 NTFS 大小写别名或重复 ID 静默覆盖已有可用快照；`decode` 拒绝重复 ID。
  - 新增 `resolveDirectChildDir()` 与 `isSafeSinglePathSegment()` 封堵 `accounts.json` 路径穿越与源目录 junction；清理未使用的第三方路径死代码；导入复制增加 `CopyBudget` 配额（512 MB / 10,000 文件 / 单文件 64 MB）。
- **进程关闭安全（H-03）**：
  - 枚举与关闭进程严格校验完整路径位于 `\Battle.net\` 目录内，强杀前二次比对 `GetProcessTimes` 创建时间防 PID 复用，杜绝误杀无关 `Agent.exe` / `battle.net*`。
- **认证快照信任链与 JSON 防 DoS（M-02 / M-08）**：
  - 统一 `validateRegEntries()` 与 `isAllowedBattleNetRegKey()` 并强制用于保存、加载、恢复三端；原生 `auth.dat` 导入时改为先解密校验再重新 DPAPI 加密；`isSessionDirUsable()` 增加解密校验。
  - `json.hpp` 增加节点数（65,536）、对象键数（4,096）与字符串总量（8 MB）上限，使用 `unordered_map` 消除对象键 O(n²) 性能放大，拒绝孤立低代理项与非法 UTF-8。
- **事务恢复、隐私与并发健壮性（M-03 ~ M-07 / M-09 / M-10）**：
  - `clearBattleNetAuthRegistry` / `clearBattleNetLocalState` 备份失败立即中止清理且不 `prune`；`restoreSessionFrom` 改为预检 → 回滚点 → 逐步校验 → 失败自动回滚；`copyFileBestEffort` 改为临时文件原子替换并修正 `ReadFile` 循环；启动期自动恢复半提交 `.bak` 快照。
  - 离开账号备份核对 `SavedAccountNames` 首项与 `leavingLogin` 一致，防止手动换号后错写旧快照。
  - 检查 `WM_OP_DONE` 的 `writeAccounts` 返回值（失败回滚内存状态）与 `deleteAccountSnapshot` 返回值；保存工作线程句柄、处理 `WM_QUERYENDSESSION`、退出前等待完成，`model.busy` 期间禁用托盘退出与编辑快捷键并在任务启动前离开编辑页。
  - 数据目录显式设置当前用户私有 DACL（仅当前用户、`SYSTEM`、`Administrators`）；同步修正界面与文档关于 DPAPI 加密范围的表述。
- **体验与边界修复（L-01 ~ L-15）**：
  - 修复自启关闭假成功与 `StartupFolder` 禁用态识别；损坏 `Battle.net.config` 拒绝静默覆盖并先保留 `cfg_` 滚动备份；锁定态禁用切区登录；`profiles.dat` 改用唯一临时名并维护 `.bak` 回退备份。
  - 加强带 `+`/`-`/短号手机号脱敏；禁止登录名含逗号；新增账号查重提示；恢复托盘双击唤起；修复动画中暂停卡死与高 DPI 小工作区误折叠；删除账号保留当前区服筛选。
  - `tests.cpp` 全部改用不受 `-DNDEBUG` 影响的 `CHECK()` 宏并补充全套回归断言。

---

## v0.5.1 (2027-01-02)

### 新特性
- **静默 GitHub 更新检测（托盘内提示，无弹窗打扰）**：
  - 新增 `source/updater.hpp` 独立轻量模块，基于原生 WinHTTP（自动适配 Windows 系统代理，零第三方依赖），在启动 12 秒后及之后每 6 小时静默检查 `KothyNess/StarDockBN` 最新 Release。
  - 发现新版本时绝不弹出烦人弹窗，仅在托盘图标悬停提示与右键菜单顶部显示 `● 发现新版本 vX.Y.Z（点击前往下载）`，点击直达发布页；托盘底部也支持随时静默「检查更新」。

### 修复
- **修复战网未聚焦时侧栏无法直接点击激活的问题**：
  - 停靠态与浮框态不再锁死 `WS_EX_NOACTIVATE` / `MA_NOACTIVATE`（自动贴边跟随仍保持 `SWP_NOACTIVATE` 不抢焦点），当战网不在前台时直接点击星渡任意按钮、账号行、编辑输入框或滚轮均可立即激活并响应，同时将战网平滑带到侧栏后方联动展示。
- **修复随 Windows 启动偶发不生效的问题**：
  - 通过标准 COM `ITaskService` 注册无需管理员权限的当前用户登录计划任务（登录后 2 秒并行启动，避免被 Windows `HKCU\...\Run` 串行队列阻塞长达数十秒；支持电池供电运行且无运行时间上限）。
  - 同步维护 `HKCU\...\Run` 注册表项与 Windows 10/11 `StartupApproved\Run` 启用状态，正确识别并尊重任务管理器「启动应用」的禁用设置；若注册表与计划任务均受安全软件拦截，自动回退至用户启动文件夹快捷方式。
  - 若移动了 `StarDockBN.exe` 位置，下次启动时自动修复自启指向路径，并支持大小写不敏感的路径匹配。
- **修复开机早期托盘图标丢失的问题**：
  - 为 `Shell_NotifyIconW(NIM_ADD)` 增加定时重试机制（桌面任务栏未就绪时自动每 1.5 秒重试）以及 `TaskbarCreated`、`WM_DISPLAYCHANGE`、`WM_SETTINGCHANGE` 自动恢复与重新定位。
- **修复开机瞬间全屏检测误隐藏桌面浮框的问题**：
  - `isForegroundFullscreen()` 新增可见性、最小化与 `DWMWA_CLOAKED` 过滤，忽略 Windows 11 隐藏壳层窗口，避免误判全屏应用。
- **优化单实例重复启动体验**：
  - 手动再次双击 `StarDockBN.exe` 时自动发送唤醒消息（补建/校验托盘图标、解除暂停并展开提示），不再静默无反应；自启重复触发（`--autostart`）保持静默去重。

### 工程与测试
- 更新 `source/build.cmd` 与 `source/build.sh` 链接 `-loleaut32 -ltaskschd`。
- 新增自启命令行解析与路径归一化单元测试。

---

## v0.5.0 (2027-01-01)

### 新特性
- **桌面小浮框与 60 FPS 磁吸吸附动画**：未打开战网时显示可拖动小浮框，战网启动后平滑滑行变形吸附至客户端一侧；托盘支持随时切换浮框开关并持久化记忆。
- **非聚焦常显与精准 Z 序跟随**：战网窗口在屏幕上可见时侧栏保持常显，并与战网 Z 序对齐，不遮挡覆盖其上的游戏或全屏应用。
- **完整登录态快照与跨区一键切号**：支持国服 (CN) / 亚洲 (KR) / 美洲 (US) / 欧洲 (EU) 筛选与跨区切换，自动备份当前号、自动退出战网及 Agent 进程、原子恢复配置与 DPAPI 加密认证并重启战网。
- **首次启动使用说明**：首次启动弹出同风格功能引导对话框，可随时在托盘再次查看。
- **本机已有账号数据只读导入**：支持自动扫描与手动选择目录导入常见本地账号备份，认证信息统一采用当前用户 Windows DPAPI 重新加密存储。
