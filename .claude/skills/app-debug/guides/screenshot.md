# 截图

`screenshot.take --animation` 使用切页动画的截图保护接口；加密正文区域只保留背景，周边界面正常保留。
返回 `protected` 表示当前窗口是否启用截图保护，也可通过 `app.info` 的 `screenshotProtected` 查询。

## `screenshot.take`

截取当前选定窗口并保存为 WebP（质量 40，保留原尺寸）。CLI 自动生成路径 `build/screenshots/shot-<时间戳>.webp`，
时间戳包含微秒，连续截图分别保存；路径由 CLI 生成。

```text
screenshot.take
```

**前提**：必须有可见窗口。默认使用主窗口，`control.window <窗口标识>` 可选择其他顶层窗口；关闭目标后恢复主窗口。

截图走 `QWidget::grab()`，抓窗口自身渲染内容，被其他窗口遮挡时同样可用；
OpenGL 渲染的区域可能不完整。

消息气泡等自绘内容位于控件树之外，验证这类视觉效果要靠截图，配合
`control.list` / `control.click` 做前置导航。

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

直接保存已绘制的光栅缓冲，适合检查残影和动画阶段。该模式只读取缓冲；系统材质合成使用 `--screen`，独立弹窗另行选择目标截图。

## `screenshot.take --screen`

从屏幕拷贝选定窗口所在区域，包含云母、亚克力等系统材质和窗口阴影，用于核对材质效果。
拷贝的是屏幕上实际显示的像素：窗口必须可见，被其他窗口遮挡的部分会一并截入。Windows 上返回的 `covered` 为 true 时截图不可信；`active` 表示窗口是否处于激活状态，
失焦时材质颜色会变化。本模式保持当前焦点与层级，需要时请用户把窗口切到前台。

## `screenshot.take --popup`

仅截取当前活动的浮动菜单，用于检查菜单分隔、圆角和子菜单。嵌入菜单从宿主截图裁切，保留真实背景。
先打开菜单并等待展开动画结束，再执行截图。没有活动菜单时报错，主窗口截图仍走 `screenshot.take`。
默认不传 `--popup` 时截取选定窗口及其内部菜单，路径与图片格式不变。
