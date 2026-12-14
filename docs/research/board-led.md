# 板载灯每隔几秒闪一下的调查

目标读者是使用本项目固件、希望夜间减少灯光的板子使用者。本文先判断闪灯原因，再区分几种灯、给出实物确认方法，最后比较停止周期闪烁与始终无光的方案。本轮只调查，不修改固件。

## 判断

如果电源灯旁闪的是板上标为 TX 的串口活动灯，约每五秒闪一下最符合本项目周期性输出串口日志的行为。它表示串口正在发送数据，不能仅凭闪灯判断蓝牙已连接、键盘正在输入或闪存正在读写。

这个判断来自两条直接证据：

- 固件的 `Bridge::loop()` 每超过五千毫秒输出一次当前槽位和蓝牙状态，并调用 `USBManager::logStatus()` 输出 USB 设备数量及根端口状态。蓝牙已连接和等待配对都会执行这段输出。见 [Bridge.cpp](../../src/Bridge.cpp)、[USBManager.cpp](../../src/USBManager.cpp)。
- 仓库两份原理图均画有 CH343P、TX 灯和 RX 灯。TX 灯接 `U0TXD`，RX 灯接 `U0RXD`，对应 ESP32 的串口发送、接收线路；图中没有标为闪存读写状态的灯。见 [ESP32-S3-SCH.pdf](../../esp32doc/ESP32-S3-SCH.pdf)、[YD-ESP32-S3-SCH-V1.4.pdf](../../esp32doc/YD-ESP32-S3-SCH-V1.4.pdf)。

当前配置关闭原生 USB CDC，启动代码以一一五二〇〇波特率初始化 `Serial`。见 [platformio.ini](../../platformio.ini)、[main.cpp](../../src/main.cpp)。

## 不同灯的含义

| 灯 | 本项目中的证据与含义 |
| --- | --- |
| PWR | 原理图中的电源指示灯。 |
| TX、RX | 原理图接到 UART 收发线路的活动灯。周期日志和按键日志都会产生发送活动。 |
| GPIO2 反馈灯 | 固件配置为 GPIO2，仅在按下 Scroll Lock 加数字一、二、三触发槽位操作时输出对应次数的脉冲。启动只将其置低，没有每五秒闪灯逻辑。见 [Config.h](../../src/Config.h)、[Bridge.cpp](../../src/Bridge.cpp)、[main.cpp](../../src/main.cpp)。 |
| RGB 灯 | 两份原理图均显示为 GPIO48 控制的 WS2812B 灯；当前项目代码没有控制它的逻辑。原理图也没有把 GPIO2 接到板载灯。 |

[Readme.md](../../Readme.md) 中“GPIO2 灯闪烁表示当前槽位”描述的是槽位操作反馈，不能解释固定间隔的串口活动灯闪烁。实际板子是否有 GPIO2 灯还需要核对板型。

## 实物确认

仍未确认用户观察到的灯的丝印，也没有读取实际烧录版本及实时串口日志。因此以上结论以“当前固件、实物与仓库原理图相符、闪的是 TX 灯”为条件。

可以用以下方法核对：

- 看闪灯旁丝印是否为 TX 或 RX，以及间隔是否接近五秒。
- 以一一五二〇〇波特率打开 COM／UART 端口的串口监视器，观察闪灯是否与 `[Status]`、`[USB]` 输出同步。
- 按键时固件会输出 `[KB]` 日志；若该灯随按键增加闪烁，进一步支持它是发送活动灯。见 [Bridge.cpp](../../src/Bridge.cpp)。

若闪的是 RGB 灯、标为 RX 的灯，或周期不接近五秒，需要灯的丝印或板子照片及实际串口输出继续定位，不能直接套用上述判断。

## 能否关闭夜间闪烁

可以停止当前这种约五秒一次的规律闪烁。最小修改是让 `Bridge::loop()` 不再执行周期诊断块，包括 `[Status]` 输出和 `USBManager::logStatus()` 调用。该块只查询状态并打印，键盘转发在回调中完成，蓝牙、USB 事件处理也不靠该块推进；从代码看，关闭它不影响桥接、配对、槽位切换，只失去周期诊断信息。见 [Bridge.cpp](../../src/Bridge.cpp)、[USBManager.cpp](../../src/USBManager.cpp)。这是源码判断，尚未烧录验证。

它解决稳定闲置时的规律闪烁，但不能保证任何时候都不闪：

| 触发场景 | 仍会输出的路径 |
| --- | --- |
| 上电、初始化、槽位切换和重启 | [main.cpp](../../src/main.cpp)、[Bridge.cpp](../../src/Bridge.cpp)、[BondStore.cpp](../../src/BondStore.cpp) 中的直接串口输出。 |
| 按键、松键 | [Bridge.cpp](../../src/Bridge.cpp) 中的 `[KB]` 日志。 |
| 蓝牙连接、断开、认证、订阅变化、通知失败 | [BLEManager.cpp](../../src/BLEManager.cpp) 中的回调和错误日志；电脑睡眠导致蓝牙断开也可能触发输出。 |
| USB 插拔、枚举、传输或队列错误 | [USBManager.cpp](../../src/USBManager.cpp) 中的事件及错误输出。 |
| 依赖库错误 | 本地 [HID 驱动源码](../../.pio/libdeps/esp32s3_usb_ble/ESP32_USB_Host_HID/hid_host.c) 含 `ESP_LOGE`；本地 [NimBLELog.h](../../.pio/libdeps/esp32s3_usb_ble/NimBLE-Arduino/src/NimBLELog.h) 另有库日志宏。 |

更实用的固件方案是增加诊断开关，默认关闭周期日志和按键日志，需要排障时再开启。若还希望蓝牙断开等正常事件不闪，应一并控制这些常规日志；保留错误日志意味着异常时仍可能闪灯。

## 哪些开关不能直接关掉 TX 灯

- `LED_FEEDBACK_PIN = -1` 只关闭 GPIO2 的槽位反馈，与 TX 灯无关。见 [Config.h](../../src/Config.h)、[Bridge.cpp](../../src/Bridge.cpp)。
- `CORE_DEBUG_LEVEL = 0` 不会屏蔽本项目的 `Serial.printf()`、`Serial.println()`。本地 Arduino 的 [esp32-hal-log.h](/tmp/esp32-platformio/packages/framework-arduinoespressif32/cores/esp32/esp32-hal-log.h) 用该宏控制日志宏，而 [HardwareSerial.cpp](/tmp/esp32-platformio/packages/framework-arduinoespressif32/cores/esp32/HardwareSerial.cpp) 的 `write()` 直接调用 UART 写入，没有该宏判断。
- `Serial.setDebugOutput(false)` 控制调试输出通道，不能替代关闭直接 `Serial` 调用。`Serial.end()` 会关闭 Arduino 串口，但源码明确说明不覆盖 IDF 日志，因此也不是完整静音方案。见上述 `HardwareSerial.cpp`。
- 两份原理图中 TX 灯直接接串口发送线路，没有独立关灯引脚。软件要让它不闪，需要停止该线路的数据活动，或改变串口输出路由；不能通过一个 LED 设置同时保留原串口日志并独立熄灯。见两份原理图。

## 始终无光与启动日志的边界

即使屏蔽应用层日志，上电、复位和烧录仍可能产生 UART 活动。官方说明 ESP32-S3 的 ROM 在每次复位后以一一五二〇〇波特率输出启动信息，这发生在应用运行前。见 [Espressif 启动模式说明](https://docs.espressif.com/projects/esptool/en/latest/esp32s3/advanced-topics/boot-mode-selection.html)。本地框架 [sdkconfig](/tmp/esp32-platformio/packages/framework-arduinoespressif32-libs/esp32s3/sdkconfig) 也显示 IDF 控制台使用 UART0、默认保留错误日志，启动加载器同样保留错误日志；只调整应用编译宏不等于重建预编译框架和启动加载器。

如果目标是睡觉时完全看不到灯光，使用不透光遮光贴或外壳更直接，也覆盖电源灯和上电短闪。拆灯或移除其电阻属于硬件改动，需要先确认实物板型；不建议为了当前五秒闪烁先做不可逆改板。本轮未改固件、未修改硬件，仍需实物确认闪的是 TX 灯。
