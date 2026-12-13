Status: ready-for-agent

# 硬件调试工具：HIL 不再被环境问题误导，串口和 NVS 可以直接查看

## 问题陈述

2026-12-12 实现鼠标 report protocol（ticket 03）时，大部分时间花在了排查环境问题上，而不是代码本身：

1. HIL 的槽位切换测试在"切回本机槽位"这一步失败后，板子停在了别的槽位。下一次运行 setup 报 `the bridge never showed up as a keyboard on this Mac (not connected, or no Input Monitoring permission)`，这条信息把排查方向引到了 Mac 蓝牙上，还因此烧旧固件做对比，最后靠 `system_profiler` 才发现板子在错误的槽位上。
2. 跑 HIL 时有人在动实体鼠标，有 5 项测试失败，报错看起来像固件 bug（注入的事件前后夹着大量位移）。花了好几轮才排除"鼠标自己发数据"。
3. 没有串口日志工具。临时写了大约 10 段 pyserial 脚本，用来复位、按时长录日志、过滤、发命令。有一个后台监听进程没停干净（脚本从 stdin 读入，`pkill -f usbmodem` 匹配不到它），一直占着串口，导致 esptool 连不上。
4. 查配对丢失（`.scratch/ble-bond-loss/`）时看不到 NVS 内容，只能临时写一个 NVS 页解析器。

## 解决方案

一个 ticket 对应一个问题，见 `issues/`：

1. `01`：HIL 切换测试失败后自动恢复槽位；setup 先看板子在哪个槽位，再给出明确的提示。
2. `02`：HIL 开始注入前先静听，发现实体输入就立即失败，并说明原因。
3. `03`：`tools/serial_log.py`，用于复位、录日志、发命令、过滤；并在 `CLAUDE.md` 加一行指针。
4. `04`：`tools/nvs_dump.py`，读出 NVS 分区并按命名空间列出各个 key。

01 和 02 都改 `tools/hil/run_tests.py`，按顺序做；03、04 和它们互相独立。

## 约束

- 工具都用 PlatformIO 自带的 Python（`~/.platformio/penv/bin/python`）运行，它已经装了 pyserial 和 esptool，不要引入新的依赖。
- 不改固件。
- 开发一个 spec 一个分支：所有 ticket 都提交到 `tools/hil-hardening`。
- 文档用中文。

## 不在范围内

- 修配对丢失本身（见 `.scratch/ble-bond-loss/`）。
- 新增 HIL 测试用例。
