## Agent skills

### Issue tracker

Issues and specs live as local markdown files under `.scratch/<feature-slug>/`. See `docs/agents/issue-tracker.md`.

### Triage labels

Default five-role vocabulary (needs-triage, needs-info, ready-for-agent, ready-for-human, wontfix), recorded as a `Status:` line in each issue file. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context: `GLOSSARY.md` at the repo root, ADRs in `docs/adr/`. See `docs/agents/domain.md`.

## 板子调试

看板子串口日志、复位板子、给板子发串口命令：用 `~/.platformio/penv/bin/python tools/serial_log.py`（`--help` 看参数；系统 python3 没有 pyserial）。

看板子 NVS 里的配对记录、槽位等存储值：用 `~/.platformio/penv/bin/python tools/nvs_dump.py`（`--help` 看参数）。
