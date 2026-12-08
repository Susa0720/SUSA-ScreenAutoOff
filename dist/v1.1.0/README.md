# 灯！光！管！制！ / Screen auto-off

> 在指定时段内，把 Windows 的「关闭显示器」超时改成你设定的分钟数；时段一过，自动还原成接管前的原值。
>
> v1.1 起每条规则还可以选「调整亮度」：时段内把屏幕压到你设定的百分比，出时段还原。两种动作各算各的，互不干扰。

## 这是什么

一个 410 KB 的 Windows 小工具：它不改硬件、不接管键鼠、**从不自己关屏**，只在你设定的时间段里修改系统电源方案里的「显示器关闭超时」，让屏幕在你想要的时候自动熄灭。

两种动作，每条规则二选一：

- **关闭屏幕**：时段内把系统「关闭显示器」超时改成你设定的分钟数，之后交给 Windows 自己熄屏。可以填多条，同时命中取最短的那个阈值。
- **调整亮度**：时段内把屏幕亮度直接调到设定百分比（1–100），进时段立刻生效、出时段立刻还原，不等空闲。多条同时命中取最暗的那个。

## 怎么用

1. 双击 `ScreenAutoOff.exe`。首次运行会在桌面生成一个「灯！光！管！制！」快捷方式（只生成一次，删掉不会再冒出来）。
2. 打开右上角的**总开关**。
3. 在列表里填规则：`起始时间 — 截止时间`，然后在右侧选**执行动作**：选「关闭屏幕」就填空闲阈值（分钟，1–180），选「调整亮度」就拖滑块或点百分比数字直接输入（1–100）。点 `+ 添加规则` 加行，可以加多条。
4. 状态文字会告诉你现在在干什么：`总开关关闭` / `生效中` / `未在时段内`。
5. 关掉设置窗口只是关窗口，程序继续在托盘里工作；要真退出就右键托盘图标 → `退出`，此时才会把系统超时和屏幕亮度还原成接管前的值。

### 四种启动方式

| 参数 | 行为 |
|---|---|
| 不带参数（双击） | 守护进程没在跑：先起守护，再打开设置窗口；已经在跑：直接打开设置窗口 |
| `--daemon` | 只跑守护进程：驻留托盘、每 300 毫秒判定一次，不开设置窗口 |
| `--settings` | 只开设置窗口：读配置、改配置、存配置，不碰引擎、不碰系统超时 |
| `--startup` | 开机自启入口：起守护进程；如果「静默启动」是关的，顺带把设置窗口也弹出来 |

额外还有一个诊断参数 `--selftest`：只读系统当前值，打印一行 `MONITOR_TIMEOUT_SECONDS=<秒>`（0 表示「从不关闭」）后退出，不改任何设置。

### 托盘

- 悬停提示：`灯！光！管！制！`
- 双击左键，或右键菜单 → `打开设置`：打开设置窗口
- 右键菜单 → `退出`：真正退出，并还原系统超时

### 开机自启

底栏的「开机自动启动」开关直接写注册表 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`，值名 `ScreenAutoOff`，内容为 `"<exe 完整路径>" --startup`。关掉开关会删除该值。挪动 exe 位置后，下次启动会自动更新路径。

## 行为解释（改的是系统电源设置，不是自己拦截关机）

- 程序调用 `powrprof.dll` 的 `PowerWriteACValueIndex` 修改当前电源方案的 `SUB_VIDEO / VIDEOIDLE`（显示器关闭超时），写入值 = 分钟 × 60 秒；改完再调 `PowerSetActiveScheme` 才真正落地。
- 因此「到点关屏」「动鼠标立刻亮」都是 Windows 自己在做。程序没有钩子、没有拦截、没有常驻的关屏计时器，空闲 CPU 占用接近 0。
- 首次接管前先把系统**原值**记下来，写进 `%APPDATA%\ScreenAutoOff\restore.txt`，然后才改系统 —— 顺序反了，改到一半崩溃就找不回原值。
- 离开时段、关掉总开关、从托盘退出，都会把原值写回系统并删掉 `restore.txt`。原值如果是 `0`（从不关闭），就原样写回 `0`，不会替换成某个默认值。
- 万一被强杀或崩溃，`restore.txt` 会留到下次启动；程序启动第一件事就是按它把系统值还原，再开始正常工作。
- 不需要管理员权限：改的是当前用户的电源方案，不是组策略。

## 亮度支持范围（哪些屏调得了）

「调整亮度」走两条完全不同的通道，程序会两条都试一遍，能用的那条生效：

| 屏幕 | 通道 | 说明 |
|---|---|---|
| 笔记本内屏（eDP） | **WMI**（`root\WMI` 的 `WmiMonitorBrightness` / `WmiMonitorBrightnessMethods`） | 绝大多数笔记本都支持，等同于键盘上的亮度键 |
| 外接显示器 | **DDC/CI**（`dxva2.dll`） | 要看显示器固件是否实现，且需要显示器菜单里没有关掉 DDC/CI |

实机结论（记下来省得反复试）：

- 内屏 CSW1652（1920×1080）：WMI 正常，可读可写。
- 外接 SKY F24G3（1680×1050）：`GetMonitorCapabilities` 直接失败、`SetMonitorBrightness` 返回 0 —— 硬件层面就没有亮度通道，这类屏只能靠显示器自己的按钮调。
- 老式的 `\\.\LCD` + `IOCTL_VIDEO_SET_DISPLAY_BRIGHTNESS` 通道在本机返回 `ERROR_NOT_SUPPORTED`(50)，程序不走这条路。

程序只认「有亮度能力」的屏：枚举时如果 `GetMonitorCapabilities` 失败或没声明亮度能力位，这块屏就被排除，不会去写。这条检查是为了防「假成功」——内屏走 DDC 时接口会返回成功、读回值也跟着变，但面板亮度根本不动。

所以：**内屏基本都能调；外接屏要看它支不支持 DDC/CI**。调不了的时候程序不会报错，滑块照拖、屏幕不变，属于静默降级。

亮度也有自己的恢复点 `%APPDATA%\ScreenAutoOff\brightness.txt`：首次接管前把原亮度记下来，正常退出或下次启动时还原。被强杀也不会留下「屏幕永远是暗的」。

## 配置文件

路径：`%APPDATA%\ScreenAutoOff\config.json`（UTF-8 无 BOM），与 `restore.txt`、`brightness.txt` 同目录。

```json
{
  "masterOn": true,
  "minimizeToTaskbar": true,
  "runAtStartup": true,
  "silentStart": true,
  "rules": [
    { "enabled": true, "startMinute": 1380, "endMinute": 420, "action": 0, "idleMinutes": 5, "brightness": null },
    { "enabled": true, "startMinute": 480, "endMinute": 540, "action": 1, "idleMinutes": 5, "brightness": 35 }
  ]
}
```

上面两条规则：23:00–07:00 关屏（阈值 5 分钟），08:00–09:00 把亮度压到 35%。规则本身默认是关着的 —— 打开左边那个开关才开始生效。三个底部开关默认全开。

| 字段 | 类型 | 默认 | 说明 |
|---|---|---|---|
| `masterOn` | bool | true | 总开关 |
| `minimizeToTaskbar` | bool | true | 关闭窗口时收进任务栏（不退出） |
| `runAtStartup` | bool | true | 开机自动启动 |
| `silentStart` | bool | true | 自启时不显示设置窗口 |
| `rules[].enabled` | bool | false（预设行） | 该行是否启用 |
| `rules[].startMinute` / `endMinute` | int? | null | 起止时点，0–1439，一天中的第几分钟；null = 未填 |
| `rules[].action` | int | 0 | 执行动作：`0` = 关闭屏幕，`1` = 调整亮度（其它值按 0 处理） |
| `rules[].idleMinutes` | int | 5 | 空闲阈值，1–180；仅 `action=0` 时使用 |
| `rules[].brightness` | int? | null | 亮度百分比，1–100；仅 `action=1` 时使用，`null` = 未设置 |

旧版（v1.0）的配置里没有 `action` 和 `brightness`，直接读也没问题：缺 `action` 按 0（关屏）处理，缺 `brightness` 视为未设置。不需要手动迁移。

判定规则：

- 多条规则同时命中时，**关屏类取最小阈值**（最快熄屏）、**亮度类取最暗**（最小百分比）；两类各算各的，同一时刻可以既管超时又管亮度。
- 起止时间相同视为全天生效；起始大于截止表示跨零点（如 23:00–07:00）。
- 时段是闭区间：填到 07:00 就管到 07:00 整。
- 时刻重叠的提示按动作分色：两条**关屏**规则重叠是红字，两条**亮度**规则重叠是黄字。**不同动作之间的重叠不提示**——两条都照样生效，没什么要改的。

写入是原子的（先写 `config.json.tmp`，再 `MoveFileEx` 替换）。文件损坏时会备份成 `config.bad.json`，然后用默认值继续跑，不弹窗、不崩。

## 为什么是单文件双进程

同一个 exe，戴两顶帽子：

- 设置窗口（`--settings`）是个普通窗口程序，常驻约 **34 MB**。这 34 MB 基本是 Windows 的固定开销：创建并显示一个窗口要吃掉的 GDI/User 句柄、DWM 合成缓冲、字体与主题缓存。换成任何 Win32 程序开一个窗口都差不多，跟本程序画了什么关系不大。
- 把设置窗口拆成独立进程，并且只在你要改设置时才存在，常驻的那个守护进程（`--daemon`）就只需要一个 message-only 窗口加一个托盘图标，实测约 **2.4 MB**。
- 两个进程之间没有 IPC 协议：设置窗口存盘，守护进程每 300 毫秒比对 `config.json` 的修改时间戳，变了就重载。所以你改完关掉设置窗口，守护进程下一跳就按新规则执行；反过来，设置窗口崩了也不影响守护进程。

## 系统要求

- Windows 10（1903 及以上）/ Windows 11，x64
- 静态链接的单文件 exe，不依赖 VC++ 运行库，不需要安装任何东西
- 不需要管理员权限
- 高 DPI 100%–300% 自适应（按 `GetDpiForWindow` 缩放）

## 从源码重新构建

源码在 `cpp\src\`，图标资源在 `cpp\res\`。需要 MinGW-w64 的 g++（x86_64，≥ 8；本项目用 w64devkit 的 GCC 16.2.0 验证）。

最简单的方式是直接跑 `cpp\build.bat`，它会把图标资源一起编好、输出到 `..\_build\ScreenAutoOff-cpp\`：

```bat
set W64DEVKIT=C:\w64devkit\bin
cd /d <仓库目录>\cpp
build.bat
```

> `W64DEVKIT` 只想一次的话，默认值是 `C:\w64devkit\bin`，按你的实际安装位置改。
> **注意**：w64devkit 装在带空格的路径里（比如 `D:\AI programming\...`）会让 `windres` 调不动预处理器，建议用目录联接避开空格：`mklink /J C:\w64devkit "<实际路径>"`。
> **注意（v1.1）**：`build.bat` 的源文件列表还没加上 `brightness.cpp`，直接跑脚本会链接失败。用下面的手工命令，或者自己往脚本第 29–31 行补上 `"%SRC%\brightness.cpp"`。

不想用脚本的话，等价的手工命令（在 `cpp\src\` 下执行）：

```bat
windres -O coff --target=pe-x86-64 -i ..\res\app.rc -o ..\res\app.res

g++ -std=c++17 -O2 -municode -mwindows ^
  -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers ^
  -DUNICODE -D_UNICODE -DWIN32_LEAN_AND_MEAN -DNOMINMAX ^
  main.cpp config.cpp scheduler.cpp power.cpp engine.cpp brightness.cpp ^
  daemon.cpp autostart.cpp ui_main.cpp ui_picker.cpp ^
  ..\res\app.res ^
  -o ScreenAutoOff.exe ^
  -lgdiplus -lpowrprof -lshell32 -luser32 -ladvapi32 -lgdi32 -lole32 -luuid ^
  -static -static-libgcc -static-libstdc++ -s ^
  -Wl,--subsystem,windows
```

`windres` 必须带 `-O coff` 和 `--target=pe-x86-64`，否则链接器认不出生成的 `.res` 格式。

`-static -static-libgcc -static-libstdc++ -s` 是「单文件、无依赖、410 KB」的来源；去掉 `-s` 会保留符号表，体积翻倍。

dxva2 和 WMI 都不进链接库列表：`dxva2.dll` 是运行时 `LoadLibrary` 的，WMI 走 `ole32` + `uuid` 的 COM 接口（已经在列表里）。所以即使目标机没有 dxva2，程序也能启动，只是外接屏那条亮度路径自动消失。

## 卸载

从托盘退出程序（会把系统超时还原），然后在设置里关掉开机自启，删除 `ScreenAutoOff.exe` 和 `%APPDATA%\ScreenAutoOff\` 目录即可。

## 许可证

MIT License，见 [LICENSE](LICENSE)。Copyright (c) 2026 Susa0720