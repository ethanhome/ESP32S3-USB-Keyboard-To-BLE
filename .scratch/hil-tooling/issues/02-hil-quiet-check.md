# 02: HIL 注入前先静听，检测到实体输入就立即失败

Status: ready-for-agent

**现状：** 观察者（`tools/hil/observer.swift`）只按 VID/PID 匹配桥接器，所以接在桥接器上的实体键盘鼠标产生的事件也会被记录下来。测试期间有人动鼠标时，`check()` 会因为多出来的位移而失败，报错看起来像固件 bug。

**要做的：**

- 在 `main()` 发 `inject on`、开始跑注入测试之前，先 `mac.drain()`，然后静听约 2 秒（时长做成常量）。这段时间里只要收到任何事件，就抛 `Failure`，信息写成："检测到来自桥接器的实体输入（例：x +12, y -3），测试期间不要动接在板子上的键盘鼠标"，并列出前几个事件。
- 复用 `Observer` 现有的读事件接口，不改 `observer.swift`（如果确实需要改，在 ticket 里说明原因）。
- 在 `tools/hil/README.md` 注明：测试期间不要碰实体键盘和鼠标。

**Blocked by:** 01（同一个文件，按顺序改）

- [x] 跑 `run_tests.py` 的同时动一下实体鼠标：脚本在注入前就失败，并给出上面的提示。
- [x] 不碰鼠标时 `run_tests.py` 全部通过。

## Comments

- 2026-12-13 实现：`expect_no_physical_input()` 放在 setup 末尾、跑任何测试之前，而不只是在 `inject on` 之前。否则 `test_key_refused_while_inject_off`（断言 Mac 什么都收不到）会先被实体输入弄挂，报错看起来像固件 bug。
- 只有按键、按钮、位移算实体输入；静听期间的 `device` 事件（桥接器重连）不算，否则板子刚重启完就会误报。
- 没用 `Observer.changes()`：它收到第一个变化后就不再看截止时间，鼠标一直在动时会一直挂着。新加了 `Observer.first_changes()`，最多读 `PHYSICAL_INPUT_LISTED` 条、收到第一条后 0.3 秒内返回；`observer.swift` 没改。
- 单元测试通过（`python -m unittest tools/hil/test_run_tests.py`，18 项）。硬件验收：不碰鼠标时完整 `run_tests.py`（含切换测试）PASS；持续动鼠标时在静听阶段报 `检测到来自桥接器的实体输入（例：y -16, x +35, y -25, x +71, y -17）…`，一个测试都没跑。
