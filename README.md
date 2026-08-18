# simple-neofetch

> 一个用 C++17 编写的 neofetch 克隆 —— 单文件、单二进制、零第三方依赖。
> 在终端里展示系统信息与发行版 ASCII logo，并可将系统信息导出为 **txt / csv / html / pdf** 文档（HTML 为可交互页面），一键导出系统**全部**信息。

[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-blue.svg)](src/simple-neofetch.cpp)

```
            .-/+oossssoo+/-.               a@a
        `:+ssssssssssssssssss+:`           OS           : Ubuntu 26.04 LTS
      -+ssssssssssssssssssyyssss+-         Host         : N85_N87,HJ,HJ1,HK1
    .ossssssssssssssssssdMMMNysssso.       Kernel       : x86_64 Linux 7.0.0-29-generic
   /ssssssssssshdmmNNmmyNMMMMhssssss/      Uptime       : 2 hours, 19 mins
  +sssssssshmdyyyyyyyyyhmNMMMMMNyysss+     Packages     : 2747 (dpkg)
 /ssssssshdmmNNNNNNNmhysssshmNNMMMyysss/   Shell        : bash
+ssssssshmNNMMMMmmNMMMMMMMNhssssssyysss+   Resolution   : 1920x1080
:ssssssshNMMMMMMMMMMMMMMMNhsssssssyyysss:  DE           : GNOME
+ssssssshmNNMMMMmmNMMMMMMMNhssssssyysss+   WM           : Mutter
 /ssssssshdmmNNNNNNNmhysssshmNNMMMyysss/   WM Theme     : Adwaita
  +sssssssshmdyyyyyyyyyhmNMMMMMNyysss+     Theme        : Yaru-blue-dark
   /ssssssssssshdmmNNmmyNMMMMhssssssso/    Icons        : Yaru-blue-dark
    .ossssssssssssssssssdMMMNysssso.       Terminal     : GNOME Terminal
      -+ssssssssssssssssssyyssss+-         Terminal Font: Ubuntu Sans Mono 11
        `:+ssssssssssssssssss+:`           CPU          : Intel(R) Core(TM) i7-7700HQ CPU @ 2.80GHz (8) @ 3.8GHz
            .-/+oossssoo+/-.               GPU          : Intel HD Graphics 630, NVIDIA GeForce GTX 1050 Mobile
                                           Memory       : 3.8GiB / 22.7GiB (16%)
                                           Disk         : 68.5GiB / 456.3GiB (15%)
                                           Battery      : 100% [Full]
                                           Local IP     : 192.168.1.108
```

---

## 目录

- [特性](#特性)
- [安装](#安装)
- [快速上手](#快速上手)
- [命令行选项详解](#命令行选项详解)
- [配置文件详解](#配置文件详解)
- [信息项详解](#信息项详解)
- [导出功能详解](#导出功能详解)
- [工作原理（信息源）](#工作原理信息源)
- [常见问题](#常见问题)
- [许可证](#许可证)

---

## 特性

- 🖥️ **终端展示**：发行版 ASCII logo（19 种）＋ 20+ 项系统信息，颜色跟随发行版主题
- 🎨 **ANSI 颜色**：终端自动启用、管道/重定向自动关闭，可强制开关
- ⚙️ **配置文件**：`~/.config/simple-neofetch`（或 `/etc/simple-neofetch.conf`），默认**全部功能开启**，可显式关闭/调整
- 📄 **文档导出**：`--export txt|csv|html|pdf`，HTML 为**可交互页面**（实时搜索、折叠、复制、深色模式）
- 📚 **一键全量导出**：`--booker-all`，导出系统**全部**信息（硬件/分区/内核模块/网络/服务/用户/环境/设备…），默认 HTML
- 🔍 **智能检测**：纯 `/proc` `/sys` 解析优先，命令辅助兜底；GPU 双显卡、多电池、多显示器均正确合并展示
- 📦 **零依赖**：仅链接系统 libc/libstdc++，单个 200KB 左右二进制，可直接放入 `/usr/bin`

---

## 安装

### 方式一：直接使用 Release 二进制（推荐）

从 [Releases](https://github.com/Adriel-z/simple-neofetch/releases) 下载 `simple-neofetch-linux-x86_64`：

```bash
sudo install -m 755 simple-neofetch-linux-x86_64 /usr/bin/simple-neofetch
```

### 方式二：源码编译

需要 `g++`（支持 C++17，GCC 9+ 即可）：

```bash
make            # 或: g++ -std=c++17 -O2 -Wall -Wextra -o simple-neofetch src/simple-neofetch.cpp
sudo make install   # 安装到 /usr/local/bin；装到 /usr/bin: sudo make install PREFIX=/usr
```

### 方式三：生成默认配置（可选）

```bash
simple-neofetch --write-config   # 生成 ~/.config/simple-neofetch（带中文注释）
```

> 不生成配置文件也完全可用 —— 默认即开启全部功能。

---

## 快速上手

```bash
simple-neofetch                        # 终端展示（默认全部功能）
simple-neofetch --export txt           # 导出 txt 文档
simple-neofetch --export html          # 导出可交互 HTML 页面
simple-neofetch --booker-all           # 导出系统全部信息（默认 HTML）
simple-neofetch --booker-all pdf       # 全部信息导出为 PDF
simple-neofetch --off --info "os cpu"  # 不显示 logo，只显示两项
```

---

## 命令行选项详解

### 信息展示选项

| 选项 | 说明 |
|---|---|
| `--ascii_distro <name>` | 指定 ASCII logo 对应的发行版：`auto`（自动检测）/ `ubuntu` / `arch` / `debian` / `fedora` / `manjaro` / `mint` / `pop` / `kali` / `elementary` / `zorin` / `opensuse` / `gentoo` / `alpine` / `centos` / `nixos` / `void` / `linux`（通用 Tux）/ `none`（不显示）。`--ascii` 为其别名 |
| `--ascii_colors <list>` | 自定义 logo 颜色（0–7：黑红绿黄蓝紫青白；8–15：对应亮色），可多个循环使用，如 `"3 11"` |
| `--off` | 不显示 ASCII logo，只打印信息（等价配置 `ascii = off`） |
| `--color` | 强制开启 ANSI 颜色（输出重定向时默认关闭） |
| `--nocolor` | 强制关闭颜色 |
| `--info <list>` | 指定显示的信息项，空格或逗号分隔，如 `--info "os,cpu,memory"`（可用项见[信息项详解](#信息项详解)） |

### 导出选项

| 选项 | 说明 |
|---|---|
| `--export <fmt>` | 把当前展示的系统信息导出为文档，`fmt` ∈ `txt` \| `csv` \| `html` \| `pdf`。**HTML 为可交互页面**，详见[导出功能详解](#导出功能详解)。省略 `<fmt>` 时默认 `html` |
| `--booker-all [fmt]` | 导出系统**全部**信息（比终端展示多出 8 个扩展章节：硬件详情、存储与分区、内核与模块、网络、服务与软件、用户与会话、环境与本地化、设备列表）。省略 `[fmt]` 时默认 `html` |
| `-o, --output <file>` | 指定导出文件路径。默认生成在当前目录：`simple-neofetch-<时间戳>.<扩展名>`（如 `simple-neofetch-20260819-011409.html`） |

### 配置文件选项

| 选项 | 说明 |
|---|---|
| `--config <file>` | 使用指定路径的配置文件（默认 `~/.config/simple-neofetch`） |
| `--write-config` | 生成带中文注释的默认配置文件后退出 |

### 其他

| 选项 | 说明 |
|---|---|
| `-h, --help` | 显示帮助 |
| `-v, --version` | 显示版本号 |

> **优先级**：`/etc/simple-neofetch.conf`（系统级）< `~/.config/simple-neofetch`（用户级）< 命令行参数（最高）。命令行参数总会覆盖配置文件。

---

## 配置文件详解

配置文件路径：`~/.config/simple-neofetch`（也可放 `/etc/simple-neofetch.conf` 作为系统级默认）。
格式为 `key = value`，`#` 开头为注释，支持行内注释与引号。

```ini
# 是否显示 ASCII logo：auto（默认）| on | off
ascii = auto

# logo 对应的发行版：auto（自动检测）| ubuntu | arch | ... | linux | none
ascii_distro = auto

# logo 颜色（0-7 普通色，8-15 亮色），可多个循环使用；留空用发行版默认色
# ascii_colors = 3 11

# 是否输出 ANSI 颜色：auto（默认，非终端自动关闭）| on | off
color = auto

# 展示的信息项（空格或逗号分隔）；all = 全部开启（默认）
info = all
```

可用信息项：`title os host kernel uptime packages shell resolution de wm wmtheme theme icons terminal terminal_font cpu gpu memory disk battery local_ip`

---

## 信息项详解

| 信息项 | 含义 | 检测方式 |
|---|---|---|
| `title` | `用户名@主机名` | getpwuid + gethostname |
| `os` | 发行版名称与版本 | `/etc/os-release`（PRETTY_NAME），macOS 走 `sw_vers` |
| `host` | 主机/主板型号 | `/sys/devices/virtual/dmi/id/`，含无效值过滤 |
| `kernel` | 内核版本 | `uname`（架构 + 系统 + 版本） |
| `uptime` | 开机时长 | `/proc/uptime` |
| `packages` | 已安装软件包数 | 自动探测包管理器：dpkg（解析 `/var/lib/dpkg/status`）、pacman、rpm、apk、portage、flatpak、snap、nix，多管理器合并显示 |
| `shell` | 登录 Shell | `$SHELL` 或 passwd |
| `resolution` | 显示器分辨率 | `/sys/class/drm` 已连接接口的当前模式；回退 `xrandr` / `wlr-randr` |
| `de` | 桌面环境 | `$XDG_CURRENT_DESKTOP`；回退进程扫描（gnome-shell/plasmashell/xfce4…） |
| `wm` | 窗口管理器 | X11：`xprop` 读取 `_NET_SUPPORTING_WM_CHECK`；Wayland：进程扫描（mutter/kwin_wayland/sway/hyprland…，GNOME 的 Mutter 已特殊处理） |
| `wmtheme` | WM 主题 | `gsettings`（org.gnome.desktop.wm.preferences） |
| `theme` | GTK 主题 | `gsettings`；回退 `~/.config/gtk-3.0/settings.ini` |
| `icons` | 图标主题 | `gsettings`；回退 settings.ini |
| `terminal` | 终端模拟器 | `$TERM_PROGRAM`；否则沿 `/proc` 父进程链智能识别（跳过 bash/zsh 等 Shell 与系统进程） |
| `terminal_font` | 终端等宽字体 | `gsettings`（monospace-font-name） |
| `cpu` | CPU 型号/核数/最高频率 | `/proc/cpuinfo` + `/sys/devices/system/cpu/.../cpufreq` |
| `gpu` | 显卡型号（多卡合并） | `lspci -mm` 解析；回退 sysfs（DRIVER + PCI vendor 映射） |
| `memory` | 内存使用 | `/proc/meminfo`（MemTotal / MemAvailable） |
| `disk` | 磁盘使用 | `statvfs("/")`（root 分区） |
| `battery` | 电池电量/状态 | `/sys/class/power_supply/BAT*`（多电池合并；无电池自动隐藏该行） |
| `local_ip` | 本机 IPv4 | `getifaddrs`（首个非回环地址） |

---

## 导出功能详解

### `--export txt`
纯文本文档：标题 + 生成时间 + 分节信息（`标签 : 值` 对齐）。适合归档、diff、grep。

### `--export csv`
两列（`Label,Value`）或三列（`Section,Label,Value`，booker-all 时）CSV，遵循 RFC 4180 转义（含逗号/引号/换行的值自动加引号）。适合导入 Excel / 数据分析。

### `--export html`（⭐ 可交互）
生成**单个自包含 HTML 文件**（CSS/JS 全部内嵌，无外部 CDN，离线可用），交互功能：

- 🔍 **实时搜索**：按标签或值过滤，命中节自动保留、无结果提示
- 📂 **折叠/展开**：点击节标题收起/展开；工具栏可“展开全部 / 收起全部”
- ⧉ **一键复制**：每行可复制（`标签: 值`）、每节可“复制本节”、可“复制全文”
- 🌙 **深色模式**：一键切换深/浅主题
- 📊 页眉展示主机名、生成时间、节数/项数统计

### `--export pdf`
两种生成路径：

1. **浏览器渲染**（推荐，中文完美）：自动查找 `chromium-daily` / `chromium` / `google-chrome` / `firefox` / `wkhtmltopdf`（含 `~/.local/bin`），以无头模式把 HTML 渲染为 PDF；
2. **内建极简 PDF 生成器**（兜底）：无浏览器时仍可导出纯文本型 PDF（仅 ASCII，中文显示为 `?`）。

### `--booker-all`（一键全部信息）
在终端展示的 1 节「系统概况」之上，追加 **8 个扩展章节**：

| 章节 | 内容 |
|---|---|
| 硬件详情 | DMI 厂商/型号/BIOS/主板、CPU 与主板温度（thermal_zone）、Swap 分区 |
| 存储与分区 | `/proc/partitions` 块设备、`/proc/mounts` 真实挂载点、根分区与用户分区用量 |
| 内核与模块 | `/proc/cmdline` 内核参数、已加载模块列表与数量、AppArmor / SELinux 状态 |
| 网络 | 每个网卡的运行状态 / MAC / IPv4+IPv6 地址 |
| 服务与软件 | 软件包统计、systemd 服务（运行中/已安装/失败）、Snap 应用数 |
| 用户与会话 | 普通用户列表（uid≥1000）、当前登录会话（who） |
| 环境与本地化 | USER/HOME/SHELL/LANG/会话类型/桌面环境等环境变量、时区 |
| 设备列表 | 全部 USB 设备（lsusb）、全部 PCI 设备（lspci） |

示例：

```bash
simple-neofetch --booker-all                    # → simple-neofetch-<时间戳>.html（交互页面）
simple-neofetch --booker-all pdf                # → 全部信息 PDF
simple-neofetch --booker-all csv -o report.csv  # → 自定义路径 CSV
```

---

## 工作原理（信息源）

- **优先解析内核虚拟文件系统**：`/proc`（cpuinfo/meminfo/uptime/modules/partitions/mounts/swaps/cmdline/父进程链）、`/sys`（dmi、drm、class/net、class/power_supply、class/thermal、cpufreq）
- **命令辅助兜底**：`gsettings`（主题/图标/字体）、`lspci`/`lsusb`（设备名）、`xrandr`/`wlr-randr`（分辨率）、`systemctl`（服务统计）、`xprop`（X11 WM）
- **不发起任何网络请求**，全部本地读取，毫秒级完成

---

## 常见问题

**Q：为什么终端里没颜色？**
输出重定向到文件/管道时颜色自动关闭（ANSI 转义会污染文件）。终端内正常显示；管道场景可 `--color` 强制开启。

**Q：`--export pdf` 中文变 `?` 或导出失败？**
安装了 chromium/chrome/firefox/wkhtmltopdf 时走浏览器渲染（中文完美）；没有浏览器则回退内建极简 PDF（仅 ASCII）。安装任意上述浏览器即可获得最佳效果。

**Q：信息显示“Not Found”？**
对应信息源不可用（如无 WM 的纯 Wayland 会话、无电池的台式机）。battery 在无电池时整行自动隐藏。

**Q：如何永久只显示部分信息？**
编辑 `~/.config/simple-neofetch`：`info = os, cpu, memory` 即可。

**Q：`--booker-all` 名字的含义？**
“booker”（记录员）—— 把系统的全部信息“记录成册”，默认产出可交互 HTML 报告。

---

## 许可证

[MIT](LICENSE) © 2026 Adriel-z
