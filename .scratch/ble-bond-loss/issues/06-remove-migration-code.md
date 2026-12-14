# 06: 删除迁移代码和旧的槽位备份代码

**What to build:** 迁移已经在真板上确认成功，固件里不再保留永远不会再跑的 NVS 代码。用单独一个提交删除以下内容：

- 迁移规划模块和它的测试；
- 迁移执行代码；
- 旧的命名空间拷贝工具，也就是保存、恢复槽位备份的那部分；
- "重启后恢复配对"标志的读写。

布局版本号要保留，不删。如果将来布局再变，还要靠它判断。

**Blocked by:** 04（迁移在真板上确认成功之后）

**Status:** done

- [x] 代码里不再出现旧的槽位备份命名空间，也不再出现"重启后恢复配对"标志。`nvs_dump` 的测试数据里出现的不算。
- [x] `pio run`、`pio test -e native` 都通过。
- [x] 刷新到真板后，三个槽位来回切换一轮，三台电脑都能连上，HIL 常规测试通过。

## Comments

- 2026-12-15：删除了 `lib/BondMigration`、`test/test_bond_migration`、`src/BondMigrationRun.*`、`src/NVSUtils.*`（`NVSUtils` 的整块拷贝和槽位备份读写已经没有调用方）。布局版本号 `bond_layout=2` 留在 NVS 里，代码不再读写它，`BondStore.h` 的注释写明了它的含义（code review 后去掉了开机补写，因为没迁移的旧板也会被盖上 2）。README 的升级说明改成：从按槽位拷贝的旧版本直接升级要重新配对，想保留配对就先刷 `283baa0`。
- 真板：`pio run`、`pio test -e native`（86 个）、`test_nvs_dump.py`、`tools/hil/test_run_tests.py` 都通过；HIL 常规测试 `--flash` 结果 PASS。切换 2→3→1→2，每个槽位都打出 `Authentication: encrypted=1 bonded=1`（槽位 3 连上的是 `14:b5:cd:80:f2:8e`）。`nvs_dump`：`bond_layout=2`，归属表三个槽位齐全，没有 `ble_bond_N` 和 `restore_bonds`。
