# 01: 槽位的配对密钥丢失，电脑连上就断开

Status: needs-triage

**现象：** 用 Scroll Lock + 1 切到槽位 1（Win10）后，键盘鼠标都不能用。串口日志显示 Win10（`2c:6d:c1:e6:f8:6f`）大约每秒连上一次，随即主动断开，一直没有出现 `[BLE] Authentication: encrypted=1 bonded=1`：

```
[BLE] Connected: 2c:6d:c1:e6:f8:6f
[BLE] Disconnected, reason: 531
```

531 = 0x213，即 HCI 0x13（对端用户终止连接）。在 Win10 上删掉 "USB-BLE Dev 1" 再重新配对后恢复正常。用户之前也重新配对过一次，说明这个问题会反复出现。

槽位切换本身没有问题：日志里有 `Switching from slot 2 to slot 1`，随后重启并打出 `Starting on device slot 1`，USB 键盘和鼠标也都正常打开。

**和鼠标 report protocol 的改动无关：** 把改动前的固件（`26b3f90`）烧进去，同样是 531 循环；那次改动也没有碰 BLE 和 NVS。

## 2026-12-12 的现场

在重新配对之前，用 `esptool read_flash 0x9000 0x5000` 读出 NVS 分区，按命名空间列出各 key：

| 命名空间 | 对端 | 有哪些记录 |
|---|---|---|
| `ble_bond_0`（槽位 1） | Win10 `2c:6d:c1:e6:f8:6f` | `cccd_sec_1`、`local_irk_1`、`rpa_rec_1`；**没有 `peer_sec_1`、`our_sec_1`** |
| `ble_bond_1`（槽位 2） | Mac `1c:f6:4c:50:6f:bd` | 完整：`peer_sec_1`、`our_sec_1`、`cccd_sec_1..4`、`csfc_sec_1`、`local_irk_1`、`rpa_rec_1` |
| `ble_bond_2`（槽位 3） | `14:b5:cd:80:f2:8e` | 完整，和槽位 2 一样 |

- `peer_sec`/`our_sec` 存的是 LTK。板子找不到 Win10 的密钥，Win10 拿旧密钥加密失败，于是主动断开。
- 丢的只有这两条 88 字节的 blob，16、23、14 字节的小记录都还在。如果是 NimBLE 删除整个 peer（`ble_store_util_delete_peer`），CCCD 也会一起被删掉，所以更像是单独丢了 sec 记录。
- NVS 共 5 页，一页空闲，其余页加起来约 240 条有效记录、260 条已擦除记录，看不出空间不足。页序号已经到了 315，说明擦写非常频繁。

丢失的时间点只能确定一个上限：当天第一次跑 HIL 切换测试（`switch 1`）时，板子在槽位 1 已经是 531 循环。也就是说，在那之前 `ble_bond_0` 就已经缺了这两条记录。

## 2026-12-14 第二次现场：槽位 2（Mac mini）

从槽位 1（Win10）切回槽位 2，Mac mini（`1c:f6:4c:50:6f:bd`）连不上。Mac 的蓝牙设置里还有 "USB-BLE Dev 2"。

`tools/nvs_dump.py` 读出的 NVS：

| 命名空间 | 有哪些记录 |
|---|---|
| `ble_bond_0`（槽位 1，Win10，已重新配对） | 完整 |
| `ble_bond_1`（槽位 2，Mac） | 只有 `local_irk_1`、`peer_sec_1`；**没有 `our_sec_1`、`cccd_sec_1..4`、`csfc_sec_1`、`rpa_rec_1`** |
| `ble_bond_2`（槽位 3） | 完整 |
| `nimble_bond` | 和 `ble_bond_1` 一模一样（开机时从它恢复） |

`--pages`：page 0 full（61 条已写入 / 65 条已擦除），page 1 active（剩 40 个空条目），page 2 empty，page 3 full（68 / 58），page 4 full（3 / 123）。只剩一个空闲页。

最后一次从槽位 2 往外保存，是 2026-12-13 01:11:13 的 HIL `switch 1`：板子刚开机，Mac 正在重连（`Authentication: encrypted=1 bonded=1`）。那次连接能加密，说明当时 `nimble_bond` 里还有 `our_sec`，所以是这次保存拷出了残缺的 `ble_bond_1`。

**两次丢的条目不一样**：第一次丢的是 `peer_sec` 和 `our_sec`，`cccd` 还在；这次 `peer_sec` 还在，`our_sec`、`cccd`、`csfc`、`rpa_rec` 都丢了。NimBLE 删 peer 有固定顺序（`ble_store_util_delete_peer`：our_sec → peer_sec → cccd → …），配对时也是先写 `our_sec` 再写 `peer_sec`，哪种顺序都解释不了这两种组合。另外，已配对的电脑重连时，NimBLE 只在 RAM 里原地覆盖记录，条数不变，`ble_store_nvs.c` 的 persist 函数不会写 NVS。所以下面的方向 2、3 基本可以排除。

## 根因：`copyNamespace` 边遍历边写，NVS 回收页会把迭代器截断

`NVSUtils::copyNamespace` 用 `nvs_entry_find`/`nvs_entry_next` 遍历源命名空间，同时往同一个分区写目标命名空间。ESP-IDF v5.5 源码：

- `nvs_storage.cpp` `Storage::nextEntry`：迭代器只存一个页指针 `it->page`，沿着 `mPageList` 用 `++page` 往后走，直到 `mPageManager.end()`。
- `nvs_pagemanager.cpp` `PageManager::requestNewPage`：活动页写满、空闲页只剩一个时，选空闲条目最多的页回收。先把它的有效条目搬到新激活的页，再擦掉旧页，然后从 `mPageList` 摘下，`push_back` 到 `mFreePageList`。

如果迭代器这时正停在被回收的那页，`++page` 就会走到空闲链表的末尾，迭代提前结束。这一页及之后各页里剩下的源条目都没有被拷贝，没有报错，也不会崩溃；目标命名空间之前已经 `nvs_erase_all` 过了。被拷走的是哪些条目，取决于当时各条目落在哪一页，所以每次丢的组合都不同。

现场的条件都符合：只剩一个空闲页，page 4 几乎全是已擦除条目（会被优先回收），页序号很高。每次切换都要整块擦写 `ble_bond_N` 和 `nimble_bond`，所以回收很频繁。

**还没有在板子上专门复现。**结论来自对照源码推理，能解释两次现场的所有细节。

## 怀疑方向（第一次现场时写的；2、3 已被上面的分析排除）

1. **`NVSUtils::copyNamespace` 不检查任何返回值。** 切换槽位时会先 `nvs_erase_all` 清空目标命名空间，再逐条 `nvs_get_*`/`nvs_set_*` 拷贝。只要中途有一次写入失败，或者 malloc 失败，这条记录就会被静默丢掉，而清空已经执行了，无法回滚。
2. **`saveSlotBonds` 和 NimBLE 并发。** 保存发生在 `Bridge::switchToSlot` 里，这时 NimBLE 还在运行，可能正好在改写 `nimble_bond`（例如电脑正在重连、重新加密或重复配对）。
3. **NimBLE 主动删了 sec 记录。** 比如处理 repeat pairing 时，或者配对失败之后。
4. **HIL 切换测试会加速问题。** 每跑一次 `test_switch_N`，都会把 `nimble_bond` 和两个槽位命名空间各整块擦写一遍。

## 建议的第一步

先让问题下次出现时能被看到，再决定怎么修：

- `copyNamespace` 检查每一次 `nvs_get_*`、`nvs_set_*`、`nvs_commit`、`malloc`，出错时打一行日志，写明命名空间、key 和错误码。
- 加载和保存槽位配对记录时，各打一行汇总，例如 `[System] Saved 9 entries for slot 1 (peer_sec: yes)`，这样串口日志里能直接看出拷贝前后的记录数是否一致。
- 考虑在 NimBLE 停止之后再保存，或者每次配对成功后立即保存当前槽位，而不是只在切换时保存。

## 复现线索

- 读 NVS：`~/.platformio/penv/bin/python tools/nvs_dump.py --ns 'bond'`（`--help` 看参数）。
- 反复切换槽位（尤其是电脑正在重连时），然后检查各个 `ble_bond_N` 里 `peer_sec_1` 是否还在。
