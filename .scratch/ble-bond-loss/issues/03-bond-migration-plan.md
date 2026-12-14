# 03: 迁移规划模块：把旧的槽位备份合并成新布局

**What to build:** 一个纯逻辑模块，输入从 NVS 读进内存的记录，输出迁移计划。见 spec 的"迁移规划模块"一节。

- **输入：**
  - 当前配对存储和三个槽位备份里的所有记录，每条是"命名空间、key、blob"；
  - 当前槽位。
- **数据来源：** 当前槽位从当前配对存储取，其他槽位从各自的备份取。
- **完整的标准：** 同一台电脑的 `our_sec` 和 `peer_sec` 都在，本槽位 MAC 的 `local_irk` 也在。这台电脑的 CCCD、CSFC、`rpa_rec` 有就一起带上。
- **输出：**
  - 要写进配对存储的记录。按 NimBLE 的 key 命名规则（`our_sec_N`、`cccd_sec_N` 这类）重新编号，编号从 1 开始连续，不能冲突。
  - 归属表，格式按 02 定的来；如果 02 还没定，先在本模块里用"槽位 → 地址"的结构，04 接线时再对齐。
  - 被跳过的槽位，以及每个槽位缺了哪些记录。

记录的 blob 里开头几个字节是地址：类型 1 字节，加 6 字节小端地址。具体格式参考 `tools/nvs_dump.py` 的解析方式。

迁移确认成功后，这个模块会在 06 里整体删除，所以要和 02 的模块分开。

**Blocked by:** 无（可以立即开始，和 02 并行）

**Status:** done

- [x] `pio test -e native` 用这次现场的真实结构做测试数据：当前槽位是 2，槽位 2 只有 `local_irk_1` 和 `peer_sec_1`，槽位 1 和槽位 3 完整。结果是槽位 1 和槽位 3 被迁移，槽位 2 被跳过，原因写明缺了 `our_sec`。
- [x] 覆盖以下场景：当前槽位从配对存储取而不是从备份取、重新编号后没有冲突、没有任何槽位可以迁移。
- [x] 模块不包含任何 NimBLE 或 NVS 的头文件。

## Comments

### 模块接口

模块在 `lib/BondMigration/`，测试在 `test/test_bond_migration/`。入口是 `BondMigration::plan(records, currentSlot, slotAddresses)`：

- `records`：`nimble_bond` 和 `ble_bond_0..2` 里的所有记录（命名空间、key、blob）。其他命名空间的记录会被忽略。
- `slotAddresses[N]`：板子在槽位 N 上的 public 地址（类型 0，`val` 低字节在前）。`local_irk` 按这个地址区分，所以模块需要它，ticket 原文的输入里没有这一项。
- 返回 `Plan`：`writes` 是要写进 `nimble_bond` 的记录；`owners` 直接用 02 的 `SlotBonds::Owners`；`slots[N]` 写明槽位 N 迁移了哪台电脑，或者缺了哪些记录（`our_sec`、`peer_sec`、`local_irk`）。

### 实现时定下的规则

- `rpa_rec` 开头是电脑的 RPA，身份地址在第 7～13 字节，按后者归到电脑名下。
- 旧布局里，一个槽位的备份可能还留着被替换掉的旧电脑。有几台完整的电脑时，取 `our_sec` 里 `bond_count`（偏移 8，2 字节小端）最大的那台，其余的不迁移。
- 同一台电脑在两个槽位都完整时（不支持的用法），只迁移到编号小的槽位，另一个槽位跳过，`sameComputerAs` 写明是哪个槽位。
- 被跳过的槽位什么都不迁移，`local_irk` 也不迁。这个槽位下次启动时，NimBLE 会重新生成本机 IRK，反正这个槽位本来就要重新配对。
- 每个槽位的记录按槽位顺序写入，每类记录分别从 1 开始连续编号。blob 原样拷贝，不做修改。

### 给 04 接线的注意事项

- 板子在各槽位的地址：`BLEManager` 把 base MAC 的最低 4 位设成槽位号，BT 地址是 base MAC + 2。04 要按同样的方法算出三个槽位的地址，传给 `plan`；可以在开机日志里打出来，和 `nvs_dump` 里 `local_irk` 的地址对一下。
- 迁移后的 `our_sec`/`peer_sec` 来自不同的命名空间，`bond_count` 会有重复（比如都是 1）。NimBLE 只用 `bond_count` 给记录排序、决定溢出时删哪台，而溢出由 02 的模块决定，所以影响不大。
- 三台电脑各 4 条 CCCD，迁移后是 `cccd_sec_1..12`。NimBLE 默认 CCCD 上限是 8，只读 `cccd_sec_1..8`，多出的会被悄悄忽略。所以 spec 里的容量调整（CCCD 上限 16、配对上限 4）必须和迁移一起上，或者更早。
- 因为同一台电脑已在别的槽位而被跳过的槽位，`missing` 是空的，原因在 `sameComputerAs` 里，打日志时要单独处理。
