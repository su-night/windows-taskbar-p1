# 安装与回退指南

## 前置条件

- Windows 11（在 26H2 / build 26300 系列实测），x64。
- [Windhawk](https://windhawk.net/) 2.x，且安装 Windhawk 的编译工具链（开发工具）。
- 管理员 PowerShell：`windhawk-cli.exe` 默认在 `C:\Program Files\Windhawk\windhawk-cli.exe`，写入 MOD 设置需要管理员权限。
- 若使用 Layout P1：先禁用原版 `windows-11-taskbar-styler` 和/或 `taskbar-styler-lite`（同一时间只保留一个 Taskbar Styler 类 / XAML 诊断消费者）。
- 建议先在 Windhawk 里导出当前配置 / 备份注册表，并记录任务栏可接受的回退方式。

## 目录约定

以下命令默认当前目录是本仓库根目录，且 `$cli` 已设为 `windhawk-cli.exe` 完整路径：

```powershell
$cli = 'C:\Program Files\Windhawk\windhawk-cli.exe'
```

## 1. Taskbar Layout P1

这是本仓库体量最大的 fork；它需要**源码 + 设置快照**两部分，只有源码只会得到上游 Taskbar Styler 的基础能力。

```powershell
# 禁用相似的 XAML 消费者（如已安装）
& $cli mod disable windows-11-taskbar-styler
& $cli mod disable taskbar-styler-lite

# 安装为禁用态，再写设置，最后启用
& $cli mod install --file .\taskbar-layout-p1\taskbar-layout-p1.wh.cpp --disabled
pwsh .\tools\import-settings.ps1 -SettingsFile .\taskbar-layout-p1\settings\taskbar-layout-p1.settings.json
& $cli mod enable local@taskbar-layout-p1
```

`import-settings.ps1` 支持两种输入：
- 本仓库的 plain settings map：`taskbar-layout-p1.settings.json`（推荐）
- Windhawk 导出/`mod settings get ... --json` 的 wrapper：`{"schemaVersion":1,"success":true,"data":{"settings":{...}}}`

它会把每个 key/value 用 `windhawk-cli mod settings set` 写入。若 `mod list --json` 中实际 id 不是 `local@taskbar-layout-p1`，传入 `-ModId <实际id>`。

### 可选伴随 MOD

作者的完整桌面还启用了：`taskbar-clock-customization`、`windows-11-notification-center-styler`、`windows-11-start-menu-styler`。它们不在这两个自研 MOD 的依赖内；其中 `taskbar-layout-p1` 的时钟字体/单行布局假定时钟定制为 14px 单行日期格式。没有时钟 MOD 时仍可使用，但时钟文案与 81px 悬停宽度可能需微调。

## 2. Taskbar Flyout Anchor P1

先确保 Layout P1 已启用；然后部署 helper 并安装 MOD：

```powershell
# 编译/部署 %LOCALAPPDATA%\TaskbarP1\SecondaryAnchorProbe.exe
pwsh .\taskbar-flyout-anchor-p1\build-helper.ps1 -Deploy

& $cli mod install --file .\taskbar-flyout-anchor-p1\flyout-anchor-p1.wh.cpp --disabled
& $cli mod enable local@taskbar-flyout-anchor-p1
```

MOD 在初始化时会自己启动 helper，因此手工仅复制 exe 也可。确认：

```powershell
Get-Process SecondaryAnchorProbe
Get-Content "$env:TEMP\p1-flyout-anchor.log" -Encoding Unicode -Tail 10
Get-Content "$env:TEMP\p1-secondary-clock-anchor.txt" -Encoding Unicode
```

注意：运行中的 `SecondaryAnchorProbe.exe` 会占用文件；更新源码前先 `Stop-Process -Name SecondaryAnchorProbe`，再重建并重新启用 MOD 让其自动启动。

## 3. Taskbar Styler Lite（独立可选）

它与前两个 MOD 互斥（也是 Taskbar Styler / XAML 诊断消费者）。在 `taskbar-styler-lite/` 中：

```powershell
cd .\taskbar-styler-lite
pwsh .\scripts\build.ps1
pwsh .\scripts\install.ps1
# 再按该目录 README 使用 scripts\set-theme.ps1 切主题
```

其开发/安装细节见 [taskbar-styler-lite/README.md](../taskbar-styler-lite/README.md) 与 `taskbar-styler-lite/docs/03-开发与测试指南.md`。

## 验证清单

1. Power/shell 无错误；`windhawk-cli mod list --json` 中目标 MOD 为 enabled。
2. Layout：时钟/开始/应用区居中成一个胶囊；鼠标真实移动（非仅 `SetCursorPos`）到时钟/显示桌面线时应出现对应 hover。
3. DND on：新增铃铛图标，时钟悬停底板居中、不压铃铛。
4. 副屏：125% / 150% 等缩放的任务栏应仍紧凑居中；加减任务按钮时胶囊自动增减宽度。
5. 点击主屏/副屏时钟：通知/日历分别居中在对应时钟上方，通知从下方滑入；Esc 或点击外部收起。
6. 点击网络/音量组：快捷设置居中到控制中心；点击输入法指示组：语言选择面板居中。

## 回退 / 卸载

```powershell
$cli = 'C:\Program Files\Windhawk\windhawk-cli.exe'
& $cli mod disable local@taskbar-flyout-anchor-p1
& $cli mod disable local@taskbar-layout-p1
# 恢复原版 Taskbar Styler（如需要）
& $cli mod enable windows-11-taskbar-styler
```

若要删除：`windhawk-cli mod remove local@taskbar-flyout-anchor-p1` / `... local@taskbar-layout-p1`。helper 可用 `Stop-Process -Name SecondaryAnchorProbe` 停掉，并删除 `%LOCALAPPDATA%\TaskbarP1\`。

### 重装/升级注意

- 修改 Layout P1 的源码后启用前先 disable，避免正在注入的 DLL 被替换导致 Explorer 重启/托盘图标暂时消失。
- 不要直接覆盖上游 m417z Taskbar Styler；本 fork 的 hook 与样式引擎已被修改，上游更新需人工合并。
