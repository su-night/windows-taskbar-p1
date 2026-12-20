# Taskbar Flyout Anchor P1

任务栏浮层定位/动画伴随 MOD：让通知与日历、快捷设置、输入法选择面板跟随任务栏对应按钮；为通知面板加入与快捷设置一致的滑入/滑出动画。

- MOD ID：`taskbar-flyout-anchor-p1`（本地安装通常显示为 `local@taskbar-flyout-anchor-p1`）
- 版本：`0.2.14`
- 注入进程：`explorer.exe`
- 源码：`flyout-anchor-p1.wh.cpp`

## 文件

| 文件 | 说明 |
| --- | --- |
| `flyout-anchor-p1.wh.cpp` | Windhawk 主 MOD 源码：浮层感知、定位、动画、输入守卫 |
| `SecondaryAnchorProbe.cs` | 副屏时钟锚点采样 helper 源码（.NET Framework 4 + UIAutomation） |
| `bin/SecondaryAnchorProbe.exe` | 预编译 helper（约 7.5KB，可自行重建） |
| `build-helper.ps1` | 用系统 `csc.exe` 重建 helper；`-Deploy` 同时安装到 `%LOCALAPPDATA%\TaskbarP1\` |

## 前置依赖

1. `Taskbar Layout P1` 已启用：它把主屏时钟/控制中心中心写入 `%TEMP%\p1-flyout-anchors.txt`（UTF-16LE，格式 `<explorerPid> <clockCenterDIP> <controlCenterDIP>`）。
2. `SecondaryAnchorProbe.exe` 可运行并可写 `%TEMP%`。**主 MOD 在 `Wh_ModInit` 会自动启动它**（若未运行）；路径为 `%LOCALAPPDATA%\TaskbarP1\SecondaryAnchorProbe.exe`。

## 行为

| 浮层 | 目标中心 | 实现 |
| --- | --- | --- |
| 通知中心 + 日历 | 所属任务栏的时钟按钮中心 | 主屏：`clockCenter`（Layout fork 导出）；副屏：helper 给出的物理屏幕坐标时钟中心 |
| 快捷设置 | `controlCenter`（网络/音量/电池组的中心） | `MoveCentered`：目标 X = center − windowWidth/2 |
| 输入法“键盘布局”面板 | 输入法指示器组中心 | `controlCenter − 81.5 DIP`；主屏 150% 之外都按 1:1 DIP 验证，当前主屏 100% |

### 主屏 / 副屏识别

- 不对屏幕坐标正负或分辨率做猜测：通知窗口用 `MonitorFromWindow` 取所属显示器，再用 `GetMonitorInfoW().dwFlags & MONITORINFOF_PRIMARY` 判断主屏。
- 副屏时钟由 helper 明确读取 `Shell_SecondaryTrayWnd` 的唯一 `SystemTray.OmniButton`（时钟）的 UIA `BoundingRectangle`，并换算成虚拟桌面物理坐标中心。
- helper 输出 `%TEMP%\p1-secondary-clock-anchor.txt`（UTF-16LE BOM）：`<explorerPid> <physicalCenterX> <scale>`。主 MOD 会校验 explorer PID。

### 动画（通知中心 + 日历）

- 主屏窗口原生尺寸约 360×1392；副屏 150% 缩放时为 540×1368。宽度检查接受 300–600 DIP，按所属显示器工作区裁切（`MonitorFromWindow` 返回的 `rcWork`，副屏底边 1368，而非主屏 1392）。
- 弹出：原生窗口先被藏到任务栏下方（`y=屏幕高+64`）等待原生淡入 190ms，然后以 ease-out cubic 从 `y=769`（主屏 782）滑到 `0`，约 265ms。
- 收起：按实测的快捷设置关闭曲线从 `0` 加速滑到 `y=1357`（主屏 1381），约 165ms，然后移到屏外并 `WM_CLOSE`。
- 打开完成后安装低级键盘/鼠标 hook：Esc 或点击通知窗口外部会走自定义下滑，防止 Shell 先做原位淡出。
- 快捷设置保持系统原生动画，只改横向位置；输入法面板同样只改横向位置。

## 安装

```powershell
# 管理员 PowerShell
pwsh .\taskbar-flyout-anchor-p1\build-helper.ps1 -Deploy
$cli = 'C:\Program Files\Windhawk\windhawk-cli.exe'
& $cli mod install --file .\taskbar-flyout-anchor-p1\flyout-anchor-p1.wh.cpp --disabled
& $cli mod enable local@taskbar-flyout-anchor-p1
```

若已安装过旧版本可直接用 `--disabled` 重装再启用；更改后需确认 `SecondaryAnchorProbe` 正在运行（任务管理器或 `Get-Process SecondaryAnchorProbe`）。也可先 `Stop-Process -Name SecondaryAnchorProbe` 再重载 MOD，验证自动拉起。

构建 helper（不部署）：`pwsh .\taskbar-flyout-anchor-p1\build-helper.ps1`。

## 已知限制

- 输入法面板的 `81.5 DIP` 偏移由当前 Layout P1 的输入组位置（两按钮并集中心相对 ControlCenter 中心）实测得到；若修改输入指示器宽度/间距，需要同步更新 `kInputCenterFromControl` 并重编译。
- 通知窗口的打开/关闭动画依赖 `explorer.exe` 内低级 hook 与 `SetWindowPos`；非 Esc/外部点击导致的 Shell 原生隐藏可能直接走 fallback（`notify cloaked while open`）。
- helper 依赖 .NET Framework 4 的 `UIAutomationClient`；若 Windows 更新改变副屏时钟 UIA 树，helper 会找不到时钟并在修复前保持 0 输出。
- 本 MOD 与 Layout P1 的锚点文件/输入偏移是成对校准的，不能单独套用到其它主题。
- 目前只在 Windows 11 26H2 build 26300 + Windhawk 2.0-alpha 上验证；不保证上游 MOD 更新或其它显示器排列。
