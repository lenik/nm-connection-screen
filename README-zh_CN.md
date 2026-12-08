# nm-connection-screen

面向触摸屏的 **NetworkManager** 连接管理器（GTK4）。

覆盖 NM 提供的各类连接（Wi-Fi、有线、VPN、蓝牙等），支持分组、使用频率统计、
自定义图标，以及类似 NetStumbler 的 Wi-Fi 扫描视图。

## 功能

- **分组** — 类型筛选、「常用 / 历史（附近无信号）/ 未分组」、自定义分组
- **最近使用** — 默认按最近连接时间排序；久未出现的 Wi-Fi 归入历史
- **自定义图标** — 按连接指定图片文件或主题图标
- **外观** — Style 对话框可选配色（对齐 observer 主题）
- **Wi-Fi 扫描** — 刷新按钮、AP 列表、信号随时间折线、信道占用图（2.4 / 5 / 6 GHz）

本地元数据保存在 `~/.config/nm-connection-screen/`，不会改写 NetworkManager
连接配置文件。

## 用法

```bash
nm-connection-screen [OPTION]...
```

选项：

- `-f`, `--fullscreen` — 全屏启动（广告机 / 工控屏）
- `-c`, `--compact` — 以仅图标菜单栏启动
- `-l`, `--large` — 更大界面字体与工具栏/菜单图标
- `-1`, `--once` — 只连接一次，成功后自动退出
- `-g`, `--group=GROUP` — 启动时只显示该筛选
  （`wireless`/`wifi`、`wired`/`ethernet`、`vpn`、`bluetooth`、`other`、
  `frequent`、`ungrouped`、`all`）
- `-v`, `--verbose` / `-q`, `--quiet`
- `-h`, `--help` / `--version`

左侧为分级菜单（类型 / 智能筛选 / 自定义分组）。右侧可在 **图标**（默认，
桌面式悬停高亮）与 **列表**（Name / Type / State / Uses 可排序）间切换。

## 构建

```bash
sudo apt install meson ninja-build gcc pkg-config asciidoctor \
  libbas-c-dev libgtk-4-dev libnm-dev libjson-glib-dev
meson setup /build
ninja -C /build
meson test -C /build
```

运行时需要 NetworkManager 与可用的 D-Bus。

## 许可证

Copyright (C) 2026 Lenik <nm-connection-screen@bodz.net>

采用 **AGPL-3.0-or-later** 许可。完整文本见 `LICENSE`。
