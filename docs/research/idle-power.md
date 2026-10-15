# 键盘闲置省电调查

目标读者是用移动电源给 COM 口供电的使用者。本文解释不按键仍耗电的原因、保留按键响应的改动方向，以及休眠的限制。用户已确认是移动电源实际耗电快，不是低负载自动断电。本轮只调查，不修改固件。

## 判断与现状

可以优化，但不能把“不按键”等同于“整机休眠”。在没有实测电流前，不能承诺续航提升比例。

- USB HID 输入启动后持续提交中断输入传输，完成回调再次提交；USB 主机仍按端点周期轮询，不按键也不代表 USB 停止。`SET_IDLE(0)` 抑制重复报告，不是让主机休眠。见 [USBManager.cpp](../../src/USBManager.cpp) 和 [本地 HID 驱动](../../.pio/libdeps/esp32s3_usb_ble/ESP32_USB_Host_HID/hid_host.c)。键盘、集线器若由这一路供电，耗电也计入移动电源负担。
- 连接时请求蓝牙连接间隔参数六至十二、延迟零，换算为七点五至十五毫秒；这是偏重响应速度的请求，实际参数由连接双方协商。见 [BLEManager.cpp](../../src/BLEManager.cpp) 和 [NimBLEServer.cpp](../../.pio/libdeps/esp32s3_usb_ble/NimBLE-Arduino/src/NimBLEServer.cpp)。
- 项目未显式设置 CPU 频率；本地板型配置与预编译框架默认均为二百四十兆赫。尚未读取实物运行频率，不能把配置值当作实测值。见 [platformio.ini](../../platformio.ini)、[板型配置](/tmp/esp32-platformio/platforms/espressif32/boards/esp32-s3-devkitc-1.json) 和 [框架配置](/tmp/esp32-platformio/packages/framework-arduinoespressif32-libs/esp32s3/sdkconfig)。
- 本地框架配置关闭 `CONFIG_PM_ENABLE` 和 `CONFIG_BT_CTRL_MODEM_SLEEP`，没有启用自动动态调频和蓝牙控制器休眠。自动电源管理需在框架构建时启用；仅添加应用宏不能重建预编译驱动。官方说明未启用前者时 `esp_pm_configure()` 返回不支持。见上述框架配置及 [IDF 五点五电源管理](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/system/power_management.html)。

## 推荐方向：保留任意按键响应

先测整机，再逐项改动和验证：

一、用 USB 电流表记录空板、加集线器、加键盘、键盘背光关闭、蓝牙连接和断开的稳定平均电流。测量应覆盖多个周期，不能拿瞬时读数推算续航。板载串口桥、稳压器、电源灯和键盘都有独立负担；五秒日志是否占主要耗电没有证据。

二、先验证一百六十兆赫，再验证八十兆赫，测闲置电流并检查快速输入、长按、组合键、插拔、重连和日志是否正常。保留 USB 和蓝牙运行，不直接调用休眠；收益以实测为准。

三、增加“活动”和“闲置”两套蓝牙连接参数，闲置延长连接间隔或允许跳过连接事件，收到有效按键后请求恢复。要记录协商后的实际参数，检查首次按键延迟和是否丢失；由于当前控制器休眠关闭，不能保证仅修改连接参数就明显省电。

四、如果前三步仍不足，再评估重建框架以启用蓝牙控制器休眠和动态调频。USB 时钟与驱动约束需独立验证；不能凭其他外设的电源锁说明认定 USB 已自动保护。IDF 五点五 [USB HCD 源码](https://raw.githubusercontent.com/espressif/esp-idf/v5.5/components/usb/hcd_dwc.c) 没有 `ESP_PM` 电源锁调用；[电源管理文档](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/system/power_management.html) 也没有给出 USB 驱动的动态调频保证。

## 为什么不直接深度休眠

手动轻度休眠和深度休眠都不能维持蓝牙连接；保持连接的方案需要驱动协调的控制器休眠与自动轻度休眠。普通 USB 按键中断不是已经验证的芯片休眠唤醒源。见 [IDF 五点五休眠说明](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/system/sleep_modes.html)。

当前五点五 [USB Host 文档](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/peripherals/usb_host.html) 明确外置集线器远程唤醒不支持，集线器没有设备时仍处于活动状态。本地 [usb_host.h](/tmp/esp32-platformio/packages/framework-arduinoespressif32-libs/esp32s3/include/usb/include/usb/usb_host.h) 没有公开挂起、恢复或远程唤醒接口。底层 HCD 有总线挂起实现，但不能据此保证上层 HID 栈和整机休眠可协作。

较新的 [ESP USB 文档](https://docs.espressif.com/projects/esp-usb/zh_CN/latest/esp32s3/usb_host.html) 描述全局挂起与恢复，是进一步升级研究的方向，不能直接套用到本项目现有框架。即使升级，也要检查键盘及集线器远程唤醒能力、驱动支持和实际首次按键行为。

如果接受按板上按钮或定时唤醒，可以考虑闲置后停止蓝牙与 USB，再休眠，唤醒重新枚举和连接。需要确认按钮对应可用唤醒引脚；若还要切断键盘电源，需核对硬件是否有可控 VBUS 开关。关闭 USB 主机协议端口不等于切断实物五伏供电。这个方向可能更省电，但普通键盘按键不能保证立即唤醒，恢复期间的输入也不能保证保留。
