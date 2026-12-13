# 02: MouseMerger 改为 int16 输入，鼠标回调传解码后的结构

Status: ready-for-agent

**What to build:** 让 16 位位移不在入口处被截断，并让 Bridge 不再关心原始报告格式。这个 ticket 不改变任何现有鼠标的行为。

- `MouseMerger::onReport` 的 x/y/wheel 参数从 int8 放宽到 int16。内部仍用 int32 累加，取出时截断到 ±127，余量留到后续报告。
- 定义解码后的鼠标报告结构：按键（uint8）、X、Y、滚轮（int16）。如果 01 已经定义了它，就复用 01 的；否则在这里定义，01 跟着用。
- `MouseReportCallback` 和 `Bridge::onMouseReport` 改为接收这个结构。`USBManager` 暂时仍按 boot 格式把原始字节转成这个结构，行为和现在一样。
- 串口注入的 `mouse` / `mouseN` 命令改为直接构造这个结构，走同一个入口。
- 输入锁定的判断仍只看按键字节。

参考：`.scratch/mouse-report-protocol/spec.md` 的“对其他模块的影响”一节。

**Blocked by:** 无

- [x] native 单测：`MouseMerger` 新增 int16 输入用例（例如单条 X +300 分成多条发出，总和为 300；负方向同理），现有用例保持通过
- [x] `pio test -e native` 通过，固件能编译
- [x] HIL（`tools/hil/run_tests.py`）全部通过
- [x] （人工）有线鼠标移动、点击、滚轮和改动前一样
