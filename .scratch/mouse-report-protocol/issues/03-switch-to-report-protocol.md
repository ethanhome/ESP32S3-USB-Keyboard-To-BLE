# 03: USBManager 按需切换到 report protocol

Status: ready-for-agent

**What to build:** 2.4G 无线鼠标接收器这类“boot 报告缺滚轮”的鼠标，滚轮通过桥接器也能用；boot 下有滚轮的鼠标行为不变。

- 鼠标接口照常以 boot 协议打开，打开后用 `hid_host_get_report_descriptor()` 取描述符，用 01 的库解析出布局。
- 按 MouseId 记录每个接口的布局和状态（`BOOT → 切换中 → REPORT`），接口断开时清掉。
- 收到第一条报告时调用 01 的切换决策。要切换时，接口回调只把请求放进队列，由 `hid_host_task` 发 SET_PROTOCOL(REPORT)：不 stop/start，不调用 GET_PROTOCOL，返回 `ESP_OK` 就算成功，否则留在 boot。
- 每条报告用 01 的解码规则转成解码后的结构，再交给鼠标回调；丢掉的报告不交给回调。
- 修正 01 的解码规则：Boot 状态（从没发过 SET_PROTOCOL）下，长度 ≥ 3 的报告都按 boot 解码，取前 4 字节（第 4 字节存在时是滚轮），和现在的行为一样；只有切换中才限定 3 或 4 字节，挡住过渡期里 report 协议的其他报告（如接收器 ID 5 的 7 字节厂商报告）。否则直接改用 `decodeMouseReport` 后，boot 模式下发 5 字节及以上报告的鼠标（HID 规范允许在 boot 报告后附加字节，有些游戏鼠标会这样做）会完全没反应。同步改 spec“每个鼠标接口的状态与解码”一节第 2 条和 `decodeMouseReport` 的注释。
- 日志按 spec 的“日志”一节：每个接口最多一行，逐条报告不打。切换后如果收到无法识别的报告，只打一次日志。

参考：`.scratch/mouse-report-protocol/spec.md`、`docs/adr/0002-switch-wheelless-boot-mice-to-report-protocol.md`；spike 的实现在分支 `spike/mouse-report-protocol`（commit `839acd3`），可以参考，但不要合并。

**Blocked by:** 01（MouseReportFormat）、02（int16 输入和解码后的结构）

- [x] native 单测：Boot 状态下 5 字节报告按 boot 解码（取前 4 字节）；切换中 5 字节报告被丢掉；现有用例保持通过
- [x] 固件能编译，`pio test -e native` 通过
- [x] HIL（`tools/hil/run_tests.py`）全部通过
- [x] （实机）2.4G 接收器插上后，滚动一下滚轮，日志出现切换行；Mac 上滚轮正常
- [x] （实机）接收器的移动、左键、右键、侧键正常
- [x] （实机）有线鼠标没有切换行，移动、点击、滚轮和改动前一样
- [x] （实机）拔插接收器后再次切换成功，滚轮正常
- [x] （实机）键盘、有线鼠标、接收器同时插着时都正常
- [x] （实机）输入锁定期间，接收器的滚轮和点击都不发给电脑
