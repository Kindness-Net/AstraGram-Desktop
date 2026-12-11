# 隐身模式

## `ghost.status`

返回当前会话的隐身模式状态 JSON：

- `userId` — 当前设置所属的账号编号
- `account` — 该账号独立保存的设置对象
  - `sendReadMessages` / `sendReadStories` / `sendOnlinePackets` / `sendUploadProgress`
  - `sendOfflinePacketAfterOnline` / `markReadAfterAction` / `useScheduledMessages`
  - `shouldSendWithoutSound` — 发送时是否静音（枚举）
  - `suggestGhostModeBeforeViewingStory` — 查看 Story 前提示
  - 五个 `*Locked` 只读锁位

```text
ghost.status
```

**前提**：必须已登录（`hasSession: true`），否则返回 `error: "no active session"`。

改隐身模式开关用 `settings.set`（见 `settings.md`），`ghost.*` 作用于当前账号，
`ghostModeSettings.<账号编号>.*` 指定账号；不再提供全局开关。

主播模式同样按账号保存，当前账号用 `streamer.enabled`，指定账号用
`streamerModeSettings.<账号编号>.enabled`；设置导入导出的账号范围只作用于目标账号。

`settings.account <账号编号> [ghost.enabled|streamer.enabled true|false]` 可显式查询或保存指定账号；
保存结果通过 `job.status` 查询，未登录账号没有协议或窗口副作用，适合在独立离线配置检查持久化。

## 资讯已读与阅读统计

| 指令 | 核对内容 |
|---|---|
| `ghost.news-read [state\|read [消息编号 [Unix 秒]]]` | 查看 Added 已读位置，或走正式接口尝试标记模拟消息已读。 |
| `ghost.feed-events [state\|add\|timed\|finish\|hold\|hold-rating\|release <holdId>\|drop <holdId>\|flush]` | 查看内存和持久队列；分步模拟被动媒体或显式点赞事件。`release`、`drop` 使用对应的 `holdId`。 |
| `ghost.read-metrics [state\|add\|flush]` | 查看统计队列、定时器和在途请求；添加或结算模拟阅读样本。 |

省略动作时读取 `state`；其余动作在独立离线模拟配置中执行。先记录服务端已确认的 Added 已读位置，再构造待发或在途样本。
关闭已读上报应取消未确认的已读位置，保留服务端已确认的位置；同时清除被动事件和统计，已持有的显式点赞仍可释放。
单独到达的服务端已读更新仍生效；自动翻译独立处理。验证后恢复原设置。
