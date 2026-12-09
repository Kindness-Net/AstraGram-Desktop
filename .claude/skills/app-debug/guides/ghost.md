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
`ghostModeSettings.<账号编号>.*` 指定账号；开关按账号独立保存。

主播模式同样按账号保存，当前账号用 `streamer.enabled`，指定账号用
`streamerModeSettings.<账号编号>.enabled`；设置导入导出的账号范围只作用于目标账号。

`settings.account <账号编号> [ghost.enabled|streamer.enabled true|false]` 可显式查询或保存指定账号；
保存结果通过 `job.status` 查询，未登录账号只写本地设置，适合在独立离线配置检查持久化。

## `ghost.feed-events`

分步调用当前账号的正式 `Api::FeedEvents` 接口，检查 `ghost.sendReadMessages` 对被动信息流事件的控制。
省略动作等同于 `state`，已登录即可只读查询；其余动作同时要求独立 profile、`simulationMode: true` 和 `offline: true`。

| 动作 | 作用 |
|---|---|
| `state` | 查询内存队列、真实 prefs 队列及正在发送状态。 |
| `add` | 用模拟 `channel` 加入一条 `OpenMedia` 图片事件。 |
| `timed` | 通过事件流开始一条 `OpenMedia` 图片计时事件；同一时间只保留一个待结束样本。 |
| `finish` | 向前一次 `timed` 的事件流交付实际经过的毫秒数；没有待结束样本时报错。 |
| `hold` | 持有一条 `OpenMedia` 图片事件，返回正式接口生成的 `holdId`。 |
| `hold-rating` | 持有一条显式 `LikePost` 评分事件，检查隐身开关是否保留该事件。 |
| `release <holdId>` | 沿正式接口释放指定事件；评分进入 `ratings`，被动事件仍受隐身开关控制。 |
| `drop <holdId>` | 沿正式接口丢弃指定持有事件。 |
| `flush` | 调用 `isQuitPrevent()` 执行最终发送检查，并返回 `quitPrevent`。 |

事件来源为 `Api::EventSurface::Channel`。`timed` 使用固定正消息编号 2，其他新增事件使用 1，
紧邻的 `add` 和 `timed` 因此各自独立入队；重复执行同一 `add` 仍遵循正式去重逻辑。
计时事件流由当前 session 持有，销毁 session 时释放；变更动作发现 session 切换时清除旧流。

每次成功动作均返回以下字段：

| 字段 | 含义 |
|---|---|
| `action` / `userId` / `sendReadMessages` | 实际动作、当前账号和已读上报开关。 |
| `pending` / `ratings` | 内存中的被动事件与显式评分数量。 |
| `held` / `timed` | 内存中持有事件与计时订阅数量；`held` 包含被动和评分事件。 |
| `savedPending` / `savedRatings` | 正式 outbox prefs 中的被动事件与评分数量。 |
| `savedHeld` | 正式 held prefs 中的事件总数。 |
| `sending` | 是否有被动事件上报请求。 |
| `holdId` | `hold` / `hold-rating` 的返回编号，或 `release` / `drop` 的输入编号；其余动作返回 0。被动持有被阻止时也返回 0。 |
| `durationPending` | 调试事件流是否仍等待 `finish`；生产订阅被隐身开关清除后，该流仍可触发以检查旧回调。 |

`finish` 另含 `durationMs`，`flush` 另含 `quitPrevent`。`holdId` 是 JSON 无符号 64 位整数，
传回 CLI 时保留完整十进制数字；`release` / `drop` 接受 1 至 18446744073709551615。
队列保存和计时订阅清理由正式事件循环调度，动作返回后的 `state` 用于确认最终数量。

先记录原来的 `ghost.sendReadMessages`，进入独立离线配置后分步验证：

```text
app.start --no-focus --offline --profile feed-events + simulation.enter
ghost.status + ghost.feed-events
settings.set ghost.sendReadMessages true
ghost.feed-events add + ghost.feed-events timed + ghost.feed-events hold
ghost.feed-events hold-rating
settings.set ghost.sendReadMessages false
ghost.feed-events state + ghost.feed-events finish + ghost.feed-events flush
ghost.feed-events state
```

分别记下媒体事件和评分事件的 `holdId`。关闭开关后核对 `pending`、`timed`、`savedPending` 为 0，
`held` / `savedHeld` 仍保留评分，`sending` 为 false；`finish` 和 `flush` 后被动队列继续为空。
关闭状态下再分别执行 `add`、`timed`、`finish`、`hold`，确认被动事件入队与持有均被阻止。

使用记录的评分编号执行 `release <holdId>`，核对 `ratings` 和后续 `savedRatings`；
另建一条 `hold-rating` 后执行 `drop <holdId>`，核对持有数量减少。
离线请求仍待服务器确认，`flush` 的 `quitPrevent` 在仍有评分时可以为 true。
需要验证恢复时，保留独立配置并由正常退出、重启和再次 `simulation.enter` 检查正式持久队列；
完成后结束待处理的计时样本、恢复原开关，并按运行指南处理独立实例。

## `ghost.news-read`

`ghost.news-read [state|read [messageId [date]]]` 查询或推进正式动态流已读入口。
`state` 只读；`read` 要求独立、离线、模拟配置，使用模拟 `channel` 的编号，已读只落在模拟数据上。
消息编号默认 1，日期默认当前 Unix 秒；显式值均为 1 至 2147483647。

结果中的 `pending`、`sending`、`retry` 分别表示待发位置、在途请求和重试定时器。
`readTill`、`issuedTill` 为实际已读和已发位置，格式为 `{ peer, msg, date }`；空位置全为 0。
`read` 另返回输入位置 `requested`。允许上报时执行两次递增位置的 `read`，再关闭
`ghost.sendReadMessages`，确认待发、在途、重试均清空，实际位置回到服务端已确认位置。
关闭上报时再次 `read`，实际位置保持原值。结束后恢复原开关。

```text
ghost.news-read
settings.set ghost.sendReadMessages true
ghost.news-read read 1 1700000000 + ghost.news-read read 2 1700000000
settings.set ghost.sendReadMessages false
ghost.news-read state + ghost.news-read read 3 1700000000
```

## `ghost.read-metrics`

`ghost.read-metrics [state|add|flush]` 调用当前账号的正式 `Api::ReadMetrics` 接口。
省略动作等同于 `state`，已登录即可只读查询；`add`、`flush` 同时要求独立 profile、
`simulationMode: true` 和 `offline: true`。

| 动作 | 作用 |
|---|---|
| `state` | 只读查询待发样本数、在途请求数和两个定时器状态。 |
| `add` | 为模拟 `channel` 的消息 1 加入一条阅读样本，随机 `viewId`、当前时间、阅读与活跃时长均为 1000 毫秒，两个比例均为 1000，来源为 `Feed`。 |
| `flush` | 调用 `isQuitPrevent()`，让当前 tracker 结算并执行最终发送检查，另返回 `quitPrevent`。 |

每次成功动作均返回 `action`、`userId`、`sendReadMessages`，以及以下只读字段：

| 字段 | 含义 |
|---|---|
| `pending` | 尚未交给 MTProto 的阅读样本总数。 |
| `inflight` | 已交给 MTProto 的请求数，包含离线等待发送的请求。 |
| `timer` | 批量发送或限流重试定时器是否活动。 |
| `ageTimer` | 在途请求的过期清理定时器是否活动。 |

先记录原开关，保持界面未打开频道，连续执行下面的命令：

```text
app.start --no-focus --offline --profile read-metrics + simulation.enter
ghost.status + ghost.read-metrics
settings.set ghost.sendReadMessages true
ghost.read-metrics add + ghost.read-metrics flush + ghost.read-metrics add
settings.set ghost.sendReadMessages false + ghost.read-metrics state
ghost.read-metrics add + ghost.read-metrics flush + ghost.read-metrics state
settings.set ghost.sendReadMessages true + ghost.read-metrics state
```

首次 `add` 后应有 `pending: 1`、`timer: true`；`flush` 后应有 `inflight: 1`、
`ageTimer: true`、`quitPrevent: true`，紧接的 `add` 让待发样本与离线请求同时存在。
关闭后 `pending`、`inflight` 均为 0，`timer`、`ageTimer` 均为 false；关闭状态下继续
`add`、`flush` 仍保持清空且 `quitPrevent: false`，重新允许上报时旧样本仍保持清空。

tracker 回归显式使用 `simulation.open channel --view alternate + window.activation active`，
该视图与动态流共用 `ReadMetricsTracker`。让帖子可见超过 300 毫秒；关闭上报后执行
`ghost.read-metrics flush`，上述数量仍应清空。
重新允许上报后再停留超过 300 毫秒，执行 `window.activation inactive`；普通失焦仍应结算，
`inflight` 应大于 0。完成后先关闭上报清理离线请求、离开频道，再恢复原开关并按运行指南结束实例。
