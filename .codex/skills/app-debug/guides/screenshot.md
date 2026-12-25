# 截图

`screenshot.take --animation` 使用切页动画的截图保护接口；加密正文区域只保留背景，周边界面正常保留。
返回 `protected` 表示当前窗口是否启用截图保护，也可通过 `app.info` 的 `screenshotProtected` 查询。

## `screenshot.take`

截取当前选定窗口并保存为 WebP（质量 40，保留原尺寸）。CLI 自动生成路径 `build/screenshots/shot-<时间戳>.webp`，
时间戳包含微秒，连续截图分别保存；路径由 CLI 生成。

```text
screenshot.take
```

**前提**：必须有可见、非最小化、未被 DWM 隐藏的窗口。默认使用主窗口，`control.window <窗口标识>` 可选择其他顶层窗口；关闭目标后恢复主窗口。

Windows 10 1903 及以上默认通过 Windows Graphics Capture（`CreateForWindow` 与 free-threaded 帧池）在后台线程按 HWND 捕获系统合成画面：
- 包含云母、亚克力等 DWM 系统材质、圆角、透明边缘以及 OpenGL / QRhi 渲染内容；
- 不激活窗口、不改变 Z 序，被其他窗口遮挡时仍捕获目标窗口自身内容；
- 先在主线程提交界面重绘并 `DwmFlush()`，只接受会话启动后的新系统帧（超时 5 秒），窗口尺寸或边界在捕获中变化时明确报错；
- 返回 `source="system-window"`、`capture_api="windows-graphics-capture"`、`captured_at`、`system_relative_time_100ns`、`render_ready`、`rendered_at`、`content_size`、`native_bounds`、`frame_bounds`、`cursor_capture_enabled` 与 `captureExcluded`。开启主播模式或系统截图保护时，`captureExcluded` 为 true，系统按保护策略排空像素。

非 Windows 或系统不支持 WGC 时回退到 `QWidget::grab()`（`source="qt-widget"`）。

消息气泡等自绘内容位于控件树之外，验证这类视觉效果要靠截图，配合
`control.list` / `control.click` 做前置导航。

## `screenshot.sequence`

串行连续截取多帧截图，用于配合 `anim.speed` 观察过渡动画和闪烁问题。

```text
screenshot.sequence --count 8 --interval-ms 80
```

`--count` 范围 1 至 60，`--interval-ms` 为上一帧捕获与编码完成后的额外等待毫秒数；可选 `--popup` 与 `--high-quality`。
WGC 模式下会校验相邻帧的 `system_relative_time_100ns` 严格递增并报告 `interval_since_previous_ms`。

## `screenshot.take --high-quality`

用户要求高质量、高清或原图时使用，保存为原尺寸无损 PNG，路径为 `build/screenshots/shot-<时间戳>.png`。
PNG 保留全部像素，压缩级别只影响文件体积；本选项可与下列任一截图模式组合，截图范围和保护规则相同。

```text
screenshot.take --high-quality
```

高清 PNG 及其转换、裁切或缩小后的副本仅供用户查看，回复中提供原图链接。
助手检查界面时使用另行截取的普通 WebP 图片。

## `screenshot.take --notification [--bg #RRGGBB]`

截取应用自绘通知（`core.nativeNotifications` 为 `false` 时出现的那种）。它们是独立的透明顶层窗口，
只在 `--notification` 模式下合成；本模式按通知标识收集可见窗口，按屏幕位置合成到 `--bg` 底色上，
用来检查圆角、透明和阴影。底色缺省 `#5b6b7f`，换成浅色或深色可分别核对亮暗两种背景。

## `screenshot.take --buffer`

直接保存已绘制的光栅缓冲，适合检查残影和动画阶段。该模式只读取缓冲，不包含系统材质与 OpenGL 表面。

## `screenshot.take --screen`

从桌面屏幕拷贝选定窗口所在区域，包含任务栏等外部窗口叠加效果，用于核对全屏任务栏避让等桌面级合成。
拷贝的是屏幕上实际显示的像素：窗口必须可见，被其他窗口遮挡的部分会一并截入。Windows 上返回的 `covered` 为 true 时截图不可信；`active` 表示窗口是否处于激活状态。核对云母、亚克力等窗口自身材质直接使用默认 `screenshot.take`。

## `screenshot.take --popup`

仅截取当前活动的浮动菜单，用于检查菜单分隔、圆角、材质和子菜单。Windows 上独立材质菜单直接按自身 HWND 走 WGC 捕获；内嵌菜单从宿主窗口的 WGC 合成帧按物理坐标裁切，保留真实背景。
先打开菜单并等待展开动画结束，再执行截图。没有活动菜单时报错，主窗口截图仍走 `screenshot.take`。
