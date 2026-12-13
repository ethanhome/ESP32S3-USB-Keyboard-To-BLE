# 03: 串口日志工具 tools/serial_log.py

Status: resolved

**背景：** 调试时经常要做这几件事：复位板子，按时长录带时间戳的日志，只看 `[USB]`、`[BLE]` 这类行，往板子发 `switch 2`、`inject off` 等命令。之前每次都临时写 pyserial 脚本，后台监听也停不干净。

已知的板子特性：
- 串口一般是 `/dev/cu.usbmodem*`，只有一个；
- 打开串口时板子有时会重启，有时不会；
- 复位方法：`dtr=False`，`rts=True`，等 0.2 秒，再 `rts=False`；
- 开机日志前面有大段芯片和内存信息表（`Memory`、`Size`、`║` 等），读日志时一般想跳过。

**要做的：** 新增 `tools/serial_log.py`（不放在 `tools/hil/` 下，它是通用工具），参数如下：

- `--port`：默认自动找 `/dev/cu.usbmodem*`；找到 0 个或多个时报错，并列出找到的端口。
- `--reset`：打开串口后先复位板子。
- `--seconds N`：录 N 秒后退出。不给就一直录到 Ctrl-C。
- `--send CMD`：可以给多次，打开串口（复位的话等复位完成）后依次发出，每条后面加 `\n`。
- `--grep REGEX`：只输出匹配的行。另加 `--no-banner`，过滤掉开机信息表。
- `--until REGEX`：看到匹配的行就退出，退出码 0；超时退出码 1。方便在脚本里等某条日志。
- 每行前加 `HH:MM:SS`。同时把完整日志追加写到 `.pio/logs/serial-<日期>.log`。
- 启动时写 `.pio/logs/serial_log.pid`。如果已有另一个实例在运行，就报错并给出它的 pid；加 `--kill` 时先结束旧实例。串口被其他进程占用时，用 `lsof` 找出占用的进程，在报错里给出 pid 和命令行。

在仓库根目录的 `CLAUDE.md` 加一行指针（遵守 `writing-for-agents` 的要求，一行，以触发条件开头），例如：`看板子串口日志、复位板子、给板子发串口命令：用 tools/serial_log.py（--help 看参数）`。

**Blocked by:** 无

- [x] `--reset --seconds 20 --grep '\[(USB|BLE|Config)\]'` 能输出开机后的 USB/BLE 日志。
- [x] `--send 'inject off' --until 'inject off' --seconds 5` 退出码为 0。
- [x] 一个实例在跑时再启动第二个，报错里给出 pid；加 `--kill` 后第二个能正常运行。
- [x] 运行 HIL 时串口被占用，报错能指出是哪个进程。

## Comments

实测不加 `--reset` 时，打开串口也会让板子重启，命令在开机期间发出会丢失。所以 `--send` 总是先等一下：打开后 1 秒内出现 `ESP-ROM:`，就等到 `After Setup End`（从 `ESP-ROM:` 算起最多 5 秒）再发；1 秒内没出现就直接发。到 `--seconds` 结束时还没发出的命令会打印 `! not sent ...`，退出码为 1。
