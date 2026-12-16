# RCode 图标

- [银带](source/rcode-icon.svg) 用于应用和网页。桌面启动页、关于页和窗口标题栏共用内嵌的 `png/256.png`，绘制时去掉外圈透明留白。
- [留白](source/rcode-tray.svg) 用于菜单栏和托盘。macOS 使用黑色模板，系统根据背景着色。Windows 使用带深色细边的银白图形。

应用图标导出为 16、32、48、64、128、256、512、1024 像素的 PNG。macOS 的 `macos/AppIcon.icns` 包含标准和 Retina 尺寸，Windows 的 `windows/AppIcon.ico` 包含 16 到 256 像素的六档图标。Linux 安装 PNG 和 SVG。网页端的 `remote/web/icon.svg` 和 `remote/web/icon.png` 分别与银带源文件和 512 像素 PNG 一致。

`tray/template.rgba` 和 `tray/color.rgba` 均为 36 × 36 像素的 RGBA 原始数据。等待圆点和警告三角由系统托盘代码绘制。
