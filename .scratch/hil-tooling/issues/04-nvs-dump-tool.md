# 04: NVS 查看工具 tools/nvs_dump.py

Status: ready-for-agent

**背景：** 排查配对丢失（`.scratch/ble-bond-loss/issues/01-slot-bond-keys-lost.md`）需要看 NVS 里每个槽位的配对记录（`nimble_bond`、`ble_bond_0..2`）。上次是先用 esptool 读出分区，再临时写解析器。

**要做的：** 新增 `tools/nvs_dump.py`：

- 默认通过 esptool 读出 NVS 分区：`python -m esptool --port <port> read_flash 0x9000 0x5000 <file>`。偏移和大小从 `partitions` 文件或 `platformio.ini` 里找；找不到就用这组默认值，并在 `--help` 里写明。也可以用 `--file nvs.bin` 直接解析已经读出来的文件。读 flash 前要先确认串口没被占用（可以复用 03 的 pid/lsof 检查，不强求）。
- 解析 NVS 格式：
  - 每页 4096 字节。页头 32 字节，前 4 字节是页状态：`0xFFFFFFFF` 空、`0xFFFFFFFE` 活动、`0xFFFFFFFC` 已满、`0xFFFFFFF8` 回收中。
  - 偏移 32～63 是条目状态位图，每个条目 2 bit：`0b11` 空、`0b10` 已写入、`0b00` 已擦除。
  - 偏移 64 起是 126 个 32 字节的条目：`ns(1) type(1) span(1) chunkIndex(1) crc32(4) key(16) data(8)`。
  - `ns == 0` 的条目是命名空间定义：`key` 是命名空间名，`data[0]` 是它的索引。
  - 类型：`0x01/0x11/0x02/0x12/0x04/0x14/0x08/0x18` 分别是 u8/i8/u16/i16/u32/i32/u64/i64；`0x21` 字符串；`0x42` blob 数据块；`0x48` blob 索引。字符串和 blob 数据块的 `data[0:2]` 是长度，内容在后面 `span-1` 个条目里。
  - 只认已写入的条目。
- 输出：按命名空间分组，每个 key 一行，列出类型、长度和值的预览。对 NimBLE 的记录（`peer_sec_*`、`our_sec_*`、`cccd_sec_*`、`csfc_sec_*`、`local_irk_*`），把开头的地址（第 1～7 字节：类型 1 字节加 6 字节小端地址）格式化成 `aa:bb:cc:dd:ee:ff`。
- `--ns REGEX`：只看匹配的命名空间。`--pages`：输出每页的状态和已写入、已擦除、空条目的数量。
- 不输出 Wi-Fi 密码这类敏感值：`nvs.net80211` 命名空间只列 key，不列值。

在 `.scratch/ble-bond-loss/issues/01-slot-bond-keys-lost.md` 的"复现线索"里，把手工读 flash 的说明换成这个工具。这个文件在 `ble-bond-loss` 分支上；如果当前分支上没有，就在本 ticket 的 Comments 里记一笔，留给那个分支处理。

**Blocked by:** 无

- [x] 对着真板子运行，能看到 `ble_bond_0..2` 和 `nimble_bond` 下面每个 `peer_sec_1` 的对端地址。
- [x] `--pages` 输出 5 页的状态。
- [x] `--file` 解析一个已经读出的 bin 文件，结果和直接读板子一致。

## Comments

- `.scratch/ble-bond-loss/issues/01-slot-bond-keys-lost.md` 不在当前分支（`tools/hil-hardening`）上，在 `ble-bond-loss` 分支上。留给那个分支处理：把"复现线索"第一条"读 NVS 的方法：`esptool --port <port> read_flash 0x9000 0x5000 nvs.bin`，然后按 NVS 页格式解析……"换成"读 NVS：`~/.platformio/penv/bin/python tools/nvs_dump.py --ns 'bond'`（`--help` 看参数）"。
- 额外加了 `--save FILE`：读板子时顺便把分区镜像存下来，之后可以用 `--file` 再解析。验收第 3 条就是这样核对的：`--save` 存下的文件用 `--file` 解析，输出和直接读板子完全一致。
- 实测（2026-12-12）：`ble_bond_0..2` 和 `nimble_bond` 下面都有 `peer_sec_1`，对端地址分别是 2c:6d:c1:e6:f8:6f、1c:f6:4c:50:6f:bd、14:b5:cd:80:f2:8e；`nimble_bond` 和当前槽位 1 的记录一样。`--pages` 输出 5 页：full、full、full、empty、active。
