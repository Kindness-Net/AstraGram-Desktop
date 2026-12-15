# 定制业务命令

## 过滤规则

- `filter.list`：全部规则，编号采用十六进制。
- `filter.put <json>`：新增规则；带已有 `id` 时更新。字段为 `text`、`enabled`、
  `reversed`、`caseInsensitive`、`dialogId`；`dialogId: null` 表示全局。
- `filter.remove <id>`：移除指定规则与关联排除项。
- `filter.exclusions`：列出排除项。
- `filter.exclude <id> <peerId> <true|false>`：设置全局规则对指定会话是否排除。
- `filter.check <peerId> <messageId>`：经过真实过滤逻辑查询消息结果。
- `filter.visible <peerId> [true|false]`：查询／修改被过滤消息的临时显示状态。

规则保存后会重建缓存并通知界面。规则中的 dialogId 沿用数据库编号；命令的 peerId 则使用 `chat.list` 返回值，两者来源不同，按字段名区分使用。

## 文本与翻译

`text.process <send|edit|receive|auto-space|zalgo> <text> [entitiesJson]`
验证文本处理。前三种按当前开关执行，后两种直接调用对应处理器。
实体格式为 `[{"type":数字,"offset":0,"length":2,"data":""}]`，
偏移与长度使用 UTF-16 单位；结果返回文本和处理后的实体。

`text.glyphs <utf8File> [fallbackFamily...]` 逐个码点用界面字体排版，返回各字体负责的码点区间与缺字区间。
`styles` 同时报告界面、消息正文、富消息正文、代码和表格的实际字号、代码行高及界面缩放；数值为缩放后的样式像素。
附加字体排在现有替换字体之后、系统回退之前，用于比较回退方案；文件路径使用 `E:/...` 形式。

Windows 下用 `page.list 字体渲染` 定位 `chat/font-rendering`。打开后用 `control.click fontRendering/enhanced` 等切换预览，保存并重启后生效。`settings.get experimental.font-rendering` 读取已保存值，`settings.set experimental.font-rendering <模式>` 直接写入。`default` 沿用原有实验选项，对比系统默认时关闭 `experimental.freetype` 和 `experimental.high-dpi-downscale`。
启动前设置 `ASTRAGRAM_FONT_RENDERING` 可临时覆盖已保存值，支持同样的五个模式名。未设置或值不识别时读取已保存值。`text.glyphs` 的 `styles.fontRendering` 为本次启动模式，`fontRenderingOverride` 表示环境变量覆盖是否生效。
候选模式都使用 FreeType 灰度抗锯齿：`gray` 沿用引擎默认微调，`unhinted` 不微调，`vertical` 仅垂直微调，`enhanced` 在垂直微调上增强常规字重的不透明汉字文本段。
`text.glyphs` 返回的 `styles` 包含正文的 `noSubpixelAntialias`、`hintingPreference`（0 默认、1 无、2 垂直）与 `hanStrokeBoost`。字形参数用这些字段核对，最终像素用 `window.material x y` 采样，布局用 `cache.layout` 对照。

`translate.start <language> <text>` 按当前翻译服务发起请求，返回任务编号。
官方翻译服务要求真实登录。验证限于已授权账号，文字可能发送到所选翻译服务。
`translate.clear-cache` 清空应用的翻译缓存。

## 表情包

`emoji.list` 返回当前包、已安装包和预设。
`emoji.import <fontPath>` 导入本地字体；`emoji.install <presetId>` 下载并安装预设；
`emoji.select <id>` 切换已安装包；`emoji.cancel <presetId>` 取消预设下载。

导入、下载与切换返回任务编号。使用 `job.status <id>` 查询进度或结果，
终态为 `succeeded/failed`；`job.forget <id>` 清理已结束的查询记录。
服务端提交异步工作后继续处理主线程事件，结果通过任务查询返回。

## 左上角图标

`logo.import <imagePath>` 与设置页“选择图片”相同：文件不超过 10 MB，裁掉透明边距后等比缩到 256px 内另存到 `tdata`，
返回保存的文件名与尺寸；`logo.reset` 恢复默认图标并删除已保存的图片。主题色开关用 `settings.set customLogoTint true`。

## 消息截图与转发

消息截图先从消息右键菜单点击“选择”，再点击顶部 `selection.messageShot`。
也可用 `message.shot <peerId> <messageId>...` 直接打开同一截图预览。
用 `control.mouse "#0" <x> <y> right` 打开菜单；截图像素按截图宽度与 `#0` 宽度之比换算坐标。
预览打开后用控件指令调整并保存；截图设置可通过 `messageShotSettings.*` 修改。

`forward.status <peerId>` 查询转发任务，`forward.cancel <peerId>` 取消正在进行的任务。
定制复制转发沿用 `forward.status` 的进度；其状态只反映本地进度，逐条确认另查服务器结果。
发起转发、重复发送和更多消息动作可通过消息右键菜单操作，保留原有选项与目标确认流程。

`feature.status` 返回隐私遮挡开关、窗口材质实际生效状态、支持的材质、翻译服务和当前表情包。

消息气泡翻译可直接调用业务入口：

- `message.translate <peerId> <messageId>`：按当前服务和目标语言翻译消息。
- `message.show-original <peerId> <messageId>`：恢复原文，同时取消当前消息待处理的翻译结果。
- `message.inspect <peerId> <messageId>`：查询结果；`translationRequested` 表示请求中，`translationFailed` 表示失败，`translationShown` 表示显示译文。

命令返回当前状态，完成与失败分别用 `translationShown` 和 `translationFailed` 核对；失败详情写入应用日志。菜单和命令共用消息翻译管理器，界面命中、菜单布局仍需单独验证。真实账号的消息可能被发送给所选翻译服务，测试优先使用模拟模式。
