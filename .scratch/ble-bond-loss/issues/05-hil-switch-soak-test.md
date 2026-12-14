# 05: HIL 回归测试：连续切换槽位后配对完好

**What to build:** 在 HIL 脚本里新增一个测试，只有显式指定时才运行，不放进常规测试组，因为每跑一次都会消耗 flash 寿命。见 spec 的"测试决定"一节。

1. 从本机槽位出发，在三个槽位之间连续切换 20 次。
2. 每次切换后，用 `nvs_dump` 读出 NVS 分区，对每个有主的槽位（以归属表为准）检查：对应电脑的 `our_sec`、`peer_sec`、CCCD 都在。不检查 `local_irk`：NimBLE 只会新写入一条，迁移后新配对的槽位没有（见 ADR 0003）。
3. 最后切回本机槽位，确认 Mac 能加密连上并收到按键。

中途失败时，要沿用现有切换测试的槽位恢复逻辑，保证板子回到本机槽位。失败信息里写明是第几次切换、哪个槽位、缺了哪些记录。读 NVS 前要释放串口（esptool 和串口不能同时打开），参考 `tools/hil/run_tests.py` 和 `tools/nvs_dump.py` 现有的串口占用检查。

**Blocked by:** 04

**Status:** done

- [x] 在真板上显式运行这个测试，20 次切换全部通过，结束后板子在本机槽位，Mac 能收到按键。
- [x] 不指定时，常规 HIL 运行不包含这个测试。
- [x] `tools/hil/README.md` 里说明了这个测试做什么、怎么运行、为什么默认不跑。
- [x] `python -m py_compile tools/hil/run_tests.py` 和现有的 `test_run_tests.py` 都通过。

## Comments

- 2026-12-14：`run_tests.py --switch-soak` 只跑 `test_switch_soak`。除了工单要求的记录检查，还检查归属表和开始时一样，并要求开始时本机槽位有主，免得读错分区或归属表丢了时空跑通过。读 NVS 时先关串口、用 `nvs_dump.read_flash` 读、再重开等板子启动。
- 真板：`--switch-soak` 两次 PASS（20 次切换，三个槽位都有主，最后切回槽位 2，Mac 加密连上并收到 F13）；常规 HIL 两次 PASS，不含这个测试。
