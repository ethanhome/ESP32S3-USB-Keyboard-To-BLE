# 板上自动化测试（串口注入 + Mac 观察者）

不需要人在旁边按键：脚本通过板子的 COM 口往固件里注入键盘和鼠标报告，同时在这台 Mac 上记录蓝牙那一端实际收到的按键和鼠标事件，再逐步比对。

```bash
~/.platformio/penv/bin/python tools/hil/run_tests.py           # 用当前固件
~/.platformio/penv/bin/python tools/hil/run_tests.py --flash   # 先编译并刷机
```

用 PlatformIO 自带的 Python，它已经装了 pyserial。`-v` 打印板子串口的每一行和观察者的每个事件。最后一行是 `PASS`，或者每个失败测试一行 `FAIL <测试名>: <期望> / <实际>`，退出码非 0。

## 前提（人工，一次性）

- 板子的 COM 口（UART，不是接键盘的原生 USB 口）用数据线接在这台 Mac 上。只接了一个串口设备时脚本会自动找到它，否则用 `--port` 指定。
- 桥接器已和这台 Mac 配对，并且当前处在这台 Mac 的槽位上。脚本从蓝牙设备名（`USB-BLE Dev N`）判断这台 Mac 是哪个槽位。
- **输入监控权限**：系统设置 → 隐私与安全性 → 输入监控，打开运行脚本的 App（Terminal、iTerm，或者在 VS Code 终端里跑时是 Visual Studio Code）。没授权时观察者报 `open failed: 0xe00002e2`。授权后新启动的进程就能用，不需要重启 App。
- 有 Xcode 命令行工具（`swiftc`）。观察者在第一次运行时编译到 `.pio/hil/observer`。

## 测试期间不要碰实体键盘和鼠标

观察者只按 VID/PID 认桥接器，分不出事件是注入的还是接在板子上的实体键盘鼠标打出来的。测试期间动了实体鼠标，注入测试会因为多出来的位移失败，看起来像固件 bug。

所以脚本在跑任何测试之前先静听约 2 秒（`PHYSICAL_INPUT_LISTEN_S`）。这段时间里 Mac 收到任何按键、按钮或位移，就在 setup 阶段直接失败，一个测试都不跑；一直有输入时也会在约 2 秒内报错，不会等你停手。桥接器重连这类非输入事件不算：

```
FAIL setup: 检测到来自桥接器的实体输入（例：x +12, y -3），测试期间不要动接在板子上的键盘鼠标
```

只能挡住开测前的输入；静听通过之后再动鼠标，注入测试仍然会失败。

## 测试内容

| 测试 | 做什么 | 期望 |
|---|---|---|
| `test_usb_interfaces` | 读板子开机时的串口日志 | Cherry 的鼠标接口被跳过（`Skipping mouse interface (...): its device also has a boot keyboard`），真实鼠标被打开（`Mouse input started`）。需要 Hub 上同时接着 Cherry 键盘和鼠标，否则用 `--skip-usb` 跳过 |
| `test_key_refused_while_inject_off` | 不开注入就发 `key` | 串口回复拒绝原因，Mac 什么都收不到 |
| `test_plain_keys_arrive` | 注入 F13，再注入 Shift+F19 | Mac 收到同样的按下和松开 |
| `test_mouse_reports_arrive` | 不开注入时发 `mouse` 被拒；打开后注入移动、滚轮、按键 5 按下和松开 | Mac 收到同样的位移、滚轮和按键变化 |
| `test_fast_movement_is_not_lost` | 不等回显，连续注入 40 条 X +100、Y -100，再反方向来一遍 | Mac 收到的位移总和分别是 +4000/-4000 和反向，没有其他事件（报告被合并，条数会少于 40） |
| `test_gone_mouse_releases_its_buttons` | 注入鼠标 1 和鼠标 2 都按住按键 5，依次发 `mouse2 gone`、`mouse1 gone` | 鼠标 2 断开时还有鼠标 1 按着，什么都不收；鼠标 1 断开时收到按键 5 松开 |
| `test_input_lock_blocks_injection` | 注入锁定组合键，再注入 F13；解锁后再注入 F13 | 锁定时什么都收不到，解锁后收到 |
| `test_input_lock_blocks_mouse` | 锁定后注入移动、滚轮、按键 5 按下和松开；解锁后再注入移动和按键 5 | 锁定时什么都收不到，解锁后收到 |
| `test_locking_releases_mouse_buttons` | 注入按键 5 按下，再注入锁定组合键 | 上锁时 Mac 收到按键 5 松开；锁定期间再松开按键什么都收不到 |
| `test_inject_off_releases_held_keys` | 注入 F13 按下和鼠标按键 5 按下后发 `inject off` | Mac 收到 F13 和按键 5 松开（关闭注入时固件补发松开） |
| `test_switch_N_sends_signal_key` | 注入鼠标按键 5 按下，再发 `switch N` | Mac 依次收到按键 5 松开、对应的信号键按下和松开 |

切换测试之后板子会重启到槽位 N。脚本再发 `switch <本机槽位>` 切回来，等这台 Mac 重新连上，所以可以反复跑。切回来时，槽位 N 的电脑会收到一个信号键，那台电脑要开机，或者用 `--switch-to` 换一个开着的槽位（默认是槽位 1；本机就是槽位 1 时用槽位 2）。`--skip-switch` 跳过这个测试。

切回本机槽位这一步不管测试本身成功还是失败都会做；板子没有重启到本机槽位时再重试一次，还不行就在失败信息里写明板子可能停在槽位 N。测试在切换发生前就失败时，板子还在本机槽位上，固件对 `switch <本机槽位>` 只回 `[BLE] Already on slot N`、不重启，这也算切回成功。

### 连续切换槽位测试（默认不跑）

```bash
~/.platformio/penv/bin/python tools/hil/run_tests.py --switch-soak
```

回归测试切换槽位弄丢配对的问题（`docs/adr/0003-keep-all-slot-bonds-in-one-nimble-store.md`）。指定 `--switch-soak` 时只跑 `test_switch_soak`，不跑上面那些测试：

1. 先读一次 NVS，记下归属表（`usb-ble` 里的 `owner_N`），并检查每个有主槽位的配对是否完整。
2. 从本机槽位出发，按 1 → 2 → 3 → 1 … 的顺序连续切换 20 次（`SOAK_SWITCHES`）。每次切换后读出 NVS 分区，检查：
   - 归属表和开始时一样；
   - 每个有主槽位的电脑，在 `nimble_bond` 里都有 `our_sec`、`peer_sec` 和至少一条 CCCD。不检查 `local_irk`：NimBLE 只会新写入一条，迁移后新配对的槽位没有。
3. 切回本机槽位，确认板子日志里有 `[BLE] Authentication: encrypted=1 bonded=1`，再注入 F13，确认 Mac 收到按下和松开。

失败信息写明第几次切换、切到哪个槽位、哪个槽位的电脑缺了哪些记录，例如 `switch 7 of 20, to slot 1: slot 1 (2c:6d:c1:e6:f8:6f): missing cccd_sec`。不管成功还是失败，最后都和切换测试一样切回本机槽位。

读 NVS 用的是 `tools/nvs_dump.py` 的 esptool 读取，esptool 和脚本不能同时打开串口，所以每次读之前脚本先关掉串口，读完再打开、等板子重新启动。每次切换加读 NVS，板子要重启好几次，整个测试要几分钟。

默认不跑，因为每次切换都要写 flash（"当前槽位"），每次都会消耗一点 flash 寿命；另外每次离开某个槽位，那个槽位的电脑都会收到信号键（F16–F18），所以三台电脑开着时它们都会收到。和切换测试一样，没独占桥接器时这台 Mac 上的 monctl 在整个测试期间暂停。改了切换、配对存储相关的固件后再跑。

### 板子停在别的槽位时

每次运行认出本机槽位后，脚本把它记在 `.pio/hil/home_slot`。setup 阶段等不到这台 Mac 上的桥接器时，脚本打开串口（板子随之重启），从开机日志的 `[Config] Starting on device slot N` 读出板子当前的槽位：

- N 和记下的本机槽位不同：发 `switch <本机槽位>`，再等这台 Mac 连上，然后照常测试。
- N 就是本机槽位：再等一次；还等不到，就报板子在本机槽位上但 Mac 没看到它（没和这台 Mac 配对，或者没有输入监控权限）。
- 没有记录（从没成功跑过）：报板子在槽位 N，让你自己确认这台 Mac 配对的是哪个槽位，在串口上用 `switch M` 切回去。

观察者报 `open failed`（缺输入监控权限）时，说明它已经匹配到桥接器、板子就在本机槽位上，脚本不走上面这套恢复，直接报缺权限。

改了 `run_tests.py` 里的槽位恢复逻辑后，可以先跑单元测试（不需要板子）：`~/.platformio/penv/bin/python -m unittest tools/hil/test_run_tests.py`。

打开串口会让这块板子重启（macOS 下设置 DTR/RTS 也挡不住），脚本会等它重新启动、蓝牙重新连上以后再开始测。重启后注入自动关闭，脚本每次都会重新发 `inject on`，结束时发 `inject off`。

## 独占（seize）：结论是不可行

观察者尝试用 `kIOHIDOptionsTypeSeizeDevice` 独占桥接器，让测试按键不进入 Mac 当前的应用。macOS 不允许普通用户进程独占键盘，返回 `0xe00002c1`（`kIOReturnNotPrivileged`），即使已经授予输入监控权限也一样。观察者会退回到普通的只读监听，注入的按键**会**真正打进 Mac。因此：

- 普通按键测试只用在 macOS 上没有作用的键：F13、F19，以及 Shift 加这些键。不用 F14/F15（macOS 的亮度键），也不用 F16–F18（monctl 的信号键）。
- 鼠标测试只用按键 5（“前进”），不用左键、右键，免得点到光标下面的东西。移动和滚轮都是先走一步再走回来，光标最后回到原处。
- 切换测试必然发出信号键。没独占时，脚本在这一项测试期间退出本机的 monctl，测完（包括失败时）用 `open -a monctl` 重新打开。如果脚本被强行杀掉，需要手动重新打开 monctl。
- 用 root 运行时也许可以独占，但没有验证过。观察者输出的 `seized` 字段会显示实际结果；独占成功时脚本不再暂停 monctl。

## 观察者

`observer.swift` 用 IOHIDManager，只匹配 VID `0x05AC`、PID `0x8210` 的设备（`BLEManager` 里 `setPnp` 设的 PnP ID），所以 Mac 自带的键盘和触控板（VID 为 0 的 SPU 设备）、其他外接键盘和鼠标都不会被记录。它记录键盘按键、鼠标按键 1–5、X/Y 位移和滚轮；位移为 0 时不输出。单独运行：

```bash
swiftc -O tools/hil/observer.swift -o .pio/hil/observer && .pio/hil/observer
```

每行输出一个 JSON 事件，格式见源文件开头的注释。
