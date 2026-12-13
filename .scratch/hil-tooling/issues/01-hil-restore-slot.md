# 01: HIL 切换测试失败后恢复槽位，setup 能看出板子在哪个槽位

Status: ready-for-agent

**现状（`tools/hil/run_tests.py`）：**

- `make_switch_test` 先发 `switch {target}`，等到 `Starting on device slot {target}`，然后发 `switch {home}` 切回来。如果切回这一步的 `expect` 超时，就直接抛 `Failure`，板子留在 target 槽位。
- `main()` 先调用 `mac.wait_for_device()`，再从 Mac 上看到的设备名（`USB-BLE Dev N`）里解析出 `home`，最后才打开串口。板子在别的槽位时，Mac 永远等不到设备，setup 只报 "never showed up… no Input Monitoring permission"。

**要做的：**

- 切换测试里，切回 `home` 的那一步放进 `try/finally`：无论前面成功还是失败，都要尝试切回去。切回失败时重试一次（先 drain，再发 `switch {home}`，等 `Starting on device slot {home}`）。重试也失败，就在失败信息里写明"板子可能停在槽位 N"。
- 每次成功识别出 `home` 后，写入 `.pio/hil/home_slot`。
- setup 阶段等 Mac 设备超时，或者 Mac 设备一直没出现时：打开串口，从开机日志里读出 `Starting on device slot N`（打开串口会让板子重启，现有代码已经在处理这一点）。如果 N 和 `.pio/hil/home_slot` 不一致，就发 `switch {home}`，然后再等一次 Mac；如果没有缓存的 home，就报"板子在槽位 N，这台 Mac 配对的是哪个槽位？用 `switch M` 切回"。
- 同步更新 `tools/hil/README.md` 里切换测试那一段的说明。

**Blocked by:** 无

- [x] 人为制造这种情况：用串口把板子切到另一个槽位，然后跑 `run_tests.py --skip-switch`。脚本能自动切回本机槽位并继续测试，或者给出写明槽位号的提示。
- [x] 正常情况下 `run_tests.py` 全部通过（包括切换测试），跑完后板子仍在本机槽位。
- [x] `python -m py_compile tools/hil/run_tests.py` 通过。
