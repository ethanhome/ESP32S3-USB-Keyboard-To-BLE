# 02: KeyboardLock 改名为 InputLock

**What to build:** 为“输入锁定”同时挡住鼠标做准备，先把术语和代码对齐，行为不变。

`GLOSSARY.md` 已经把“键盘锁定”改成了**输入锁定（Input Lock）**。这个 ticket 要同步修改：
- 锁定模块的类名改为 `InputLock`；
- 配置开关 `ENABLE_KEYBOARD_LOCK` 改为 `ENABLE_INPUT_LOCK`；
- 对应的 native 测试；
- 日志前缀；
- README 里的用户说明。

这里只改名，不加鼠标相关的行为（鼠标相关的放在 06）。

**Blocked by:** None (can start immediately)

**Status:** ready-for-agent

- [ ] 代码和测试里不再出现 `KeyboardLock` 和 `ENABLE_KEYBOARD_LOCK`
- [ ] README 里不再用“键盘锁定”，统一叫“输入锁定”，和 `GLOSSARY.md` 一致
- [ ] 现有锁定测试的逻辑不变，只跟着改名，`pio test -e native` 全部通过
- [ ] 固件能编译
