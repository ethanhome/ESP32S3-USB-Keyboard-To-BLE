# 06: 输入锁定也挡住鼠标

**What to build:** 按锁定组合键（Scroll Lock + L）进入输入锁定后，鼠标的移动、点击、滚轮也都不发给电脑。上锁那一刻如果鼠标键正被按着，电脑上会被松开。锁定期间点击鼠标时指示灯闪一下，单纯移动不闪。解锁仍然只能用键盘上的锁定组合键。

**`InputLock`**
- 新增鼠标入口：输入鼠标的按键字节，返回“放行”“拦截”或“拦截并闪灯”。
- 未锁定时放行。
- 锁定时，有新的按键按下就返回“拦截并闪灯”；只有移动和滚轮时返回“拦截”。
- 鼠标报告不会改变锁定状态。

**Bridge 层**
- 鼠标报告先交给输入锁定判断：被拦截就丢掉，需要时请求闪灯；放行才交给合并模块。
- 上锁那一刻，除了现有的键盘全松开报告，还要清空合并模块，并发一条鼠标全松开报告。
- 判断逻辑和执行动作分开写，方便以后抽出 InputRouter。

**README**：说明输入锁定也覆盖鼠标。

参考：`.scratch/mouse-support/spec.md` 的“输入锁定”和“Bridge 层的交互”两节。

**Blocked by:** 02（KeyboardLock 改名为 InputLock）、05（合并鼠标报告）

**Status:** done

- [x] native 单测覆盖以下情况：
  - 未锁定时鼠标报告放行；
  - 锁定时移动被拦截且不闪灯；
  - 锁定时有新按键按下会闪灯；
  - 鼠标报告既不能加锁，也不能解锁；
  - 现有的键盘锁定测试仍然通过。
- [x] 自动化：锁定后注入鼠标移动、点击、滚轮，观察者什么都收不到；解锁后又能收到
- [x] 自动化：注入鼠标按键按下，再注入锁定组合键，观察者收到鼠标松开
- [x] `pio test -e native` 通过，固件能编译
- [x] （人工，或看串口日志）锁定期间点击鼠标时指示灯闪一下，单纯移动时不闪

## Comments

- 实现：`InputLock::onMouseReport(buttons)` 返回 `Forward`/`Block`/`BlockAndFlash`。上一次的鼠标按键在未锁定时也会记录，所以上锁前就按着、锁定后仍按着的键不算新按下、不闪灯。多个鼠标共用这一份记录，两个鼠标交替按键时闪灯可能多一次或少一次，只影响指示灯。
- Bridge：`applyInputLock`（键盘）和 `applyInputLockToMouse`（鼠标）只负责判断，执行统一放在 `actOnInputLock(Action)`。上锁时先打印 `[Lock] Input locked` 并 `Serial.flush()`，再发键盘松开、清空 MouseMerger 并发鼠标松开（`releaseMouse`）。鼠标断开不经过输入锁定：上锁时合并模块已清空，被拦截的报告也不会进入合并模块，所以锁定期间断开不会发出任何报告。
- HIL 新增 `test_input_lock_blocks_mouse`、`test_locking_releases_mouse_buttons`。上锁会连发两条通知，NimBLE 的调试日志（`CORE_DEBUG_LEVEL=4`）会插进串口行中间，所以固件先 flush 锁定日志，脚本在锁定后等 0.3 s 再发下一条命令。
- HIL（`--skip-switch`）全部通过（2026-12-08）。之后两次重跑时有人在用真实鼠标，`test_key_refused_while_inject_off` 收到了真实移动，`test_usb_interfaces` 有一次没等到开机日志，都和本次改动无关。
- 指示灯检查由用户确认通过（2026-12-08）：锁定期间点击鼠标闪一下，单纯移动不闪。
- 完整 HIL（含切换测试）全部通过（2026-12-09），也确认了 ticket 05 改过的 `releaseMouse`：切换前先松开鼠标按键。
- Review 记录（不修）：鼠标报告的锁定判断在 `_mouseMutex` 外面做。打开注入时，loop 任务和 USB 任务可能交错，导致上锁后又有一次按下漏到电脑上。真实键鼠都在 `hid_task` 上，不受影响；键盘注入路径原本就有同样的非同步问题。
