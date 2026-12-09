# 01: HID 库复制进项目并打补丁（附 ADR）

**What to build:** 让桥接器在 Hub 后面同时打开两个 HID 设备时不再重启。把 `ESP32_USB_Host_HID` 复制进项目的本地库目录，打上 spike（commit `6fff7bb`）的补丁：查找接口时同时匹配设备，不再只按端点地址查找。构建配置不再从 git 拉取这个库。复制进来的库在文件头写明上游 commit 和打过的补丁。外部行为不变，鼠标接口这时仍然不打开。

同时写第一篇 ADR，说明为什么把库复制进来自己打补丁，而不是改用 Espressif 官方的 `usb_host_hid` 组件。理由：
- 改动最小，补丁已经在真机上验证过；
- 在 Arduino/pioarduino 里接入官方 IDF 组件，工作量和风险都不确定。

ADR 里还要写明：以后什么情况下值得换回官方组件。

参考：`.scratch/mouse-support/spec.md` 的“USB 端”一节。

**Blocked by:** None (can start immediately)

**Status:** ready-for-agent

- [ ] 构建不再从 git 拉取 `ESP32_USB_Host_HID`，改用项目内复制的版本，并且已打上按设备匹配的补丁
- [ ] 复制进来的库在文件头写明上游 commit 和补丁内容
- [ ] ADR 0001 已写好：背景、决定、考虑过的其他方案、以后什么时候重新评估
- [ ] 固件能编译；`pio test -e native` 通过
- [ ] （真机，硬件保持连接）键盘照常工作，串口日志显示键盘开始工作
- [ ] （真机）临时把鼠标接口也打开时（可以像 spike 那样本地改一下，验证完撤掉），键盘和鼠标都开始工作，60 秒内没有重启
