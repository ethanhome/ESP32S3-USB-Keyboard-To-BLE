# 0001：把 ESP32_USB_Host_HID 复制进项目自己打补丁

- 状态：已采纳
- 日期：2026-12-08

## 背景

桥接器用 `ESP32_USB_Host_HID`（esp32beans 把 Espressif `usb_host_hid` 移植到 Arduino 的版本）读取 USB HID 设备，原来通过 `platformio.ini` 从 git 拉取。

为了支持鼠标，键盘和鼠标要接在同一个 Hub 后面同时打开。spike（`spike/mouse-probe` 分支，commit `6fff7bb`）在真机上发现：这个库只按端点地址查找接口，而键盘和鼠标的输入端点都是 EP 0x81。两个设备同时打开后，`in_xfer_done()` 会找到另一个设备的接口，触发断言，芯片重启。

spike 的补丁让查找同时匹配端点地址和所属设备，真机上验证过：打上补丁后键盘和鼠标可以同时工作。上游仓库最后一次提交是 2024 年 6 月，不能指望上游合入修复。

## 决定

把上游 commit `e5cc02275155ddfa8a3d087a8094a865b5d07b17` 的源文件复制到 `lib/ESP32_USB_Host_HID/`，打上按设备匹配的补丁，`platformio.ini` 不再从 git 拉取这个库。

- `hid_host.c` 文件头写明上游地址、commit 和每个补丁；补丁处用 `PATCH(vendor)` 标出，方便搜索。
- 只复制编译需要的源文件和 `LICENSE`（Apache-2.0），不复制 examples 和图片。
- 后来又加了一处补丁：新增 `hid_host_device_get_config_descriptor()`，返回接口所属设备的配置描述符。`USBManager` 用它判断同一设备上有没有 boot 键盘接口，从而跳过 Cherry 那种假鼠标接口（ticket 04）。它只是新增的读取接口，不改驱动逻辑，所以不算“再改第二处驱动逻辑”。

## 考虑过的其他方案

**改用 Espressif 官方的 `usb_host_hid` 组件。** 官方组件由 Espressif 维护。没有选它，因为：

- 复制加打补丁改动最小，补丁已经在真机上验证过；官方组件的 API 和这个移植版不完全一样，`USBManager` 要跟着改，还要重新在真机上验证。
- 项目用的是 Arduino/pioarduino。在这个环境里接入 IDF 组件（组件管理器、`idf_component.yml`、和 Arduino 核心自带的 USB Host 配置的冲突）工作量和风险都不确定。

**保留 git 依赖，构建时自动打补丁**（比如用 PlatformIO 的 extra script）。补丁不在代码里，读代码的人看不到实际编译的是什么；上游一旦改动，补丁会静默失效。不选。

**Fork 上游仓库，从 fork 拉取。** 多一个要维护的外部仓库，构建还要联网，换来的好处只是能直接看上游 diff。用文件头记下上游 commit 已经够用。不选。

## 什么时候重新评估

出现以下任一情况，值得考虑换回官方 `usb_host_hid` 组件：

- 需要的补丁越来越多（比如再改第二处驱动逻辑），自己维护这份副本的成本明显上升；
- 需要这个移植版没有、而官方组件有的功能；
- pioarduino 对 IDF 组件有了成熟的支持，接入官方组件不再需要绕过 Arduino 核心；
- 升级 Arduino/ESP-IDF 版本后，这份副本编译不过或行为异常，要改的地方不少。
