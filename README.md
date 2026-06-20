# Mini BMC Platform Monitor

一個可在 Windows 本機編譯的 C11 學習專案，用固定且可重現的 fault
injection，展示 BMC 韌體常見的 sensor health、事件紀錄與 power-on
安全策略。

這不是 OpenBMC、不是完整 IPMI／Redfish 實作，也沒有控制真實 Server
主機板。它的目的，是用小而可深入說明的程式證明我理解 BMC 核心責任，
並能處理 C 韌體常見的狀態、邊界與錯誤路徑。

## 30 秒介紹

> 我用 C 做了一個 Mini BMC Platform Monitor。它模擬 CPU 溫度與風扇
> 轉速，對讀值做有效性、retry、timeout、threshold 與 hysteresis
> 判斷，再用 bitmask 聚合系統健康狀態。只有狀態轉換才會寫入固定容量
> event ring buffer，避免同一故障持續洗版；當 sensor 尚未初始化、
> stale 或 critical 時，power-on interlock 會拒絕開機。專案有 deterministic
> fault injection 和 8 個自動測試。

## 為什麼選這個方案

在實作前比較了三個方向：

| 方案 | BMC 辨識度 | 4–6 小時可完成性 | 主要問題 |
|---|---:|---:|---|
| Sensor health + event log + power interlock | 高 | 高 | 需要明確控制範圍 |
| 完整 host power state machine | 高 | 中 | 沒有 GPIO／時序訊號時容易只剩故事 |
| Redfish-like JSON 或簡化 IPMI parser | 中 | 中 | 容易把時間花在上層格式與 command parsing |

選擇第一案，因為它同時能展示：

- BMC 相關概念：sensor availability、threshold、health aggregation、
  event severity、power safety policy。
- C 基礎：`struct`、`enum`、bitmask、固定陣列、pointer、ring buffer、
  wraparound 與輸入驗證。
- 真實可重現問題：threshold flapping、event storm、stale data、
  log full 與未初始化資料。

Redfish 保留為未來的輸出 adapter，而不是核心。OpenBMC 的
`bmcweb` 本身就是 D-Bus 到 Redfish 的轉譯層；先把下層狀態與錯誤語意
做對，比手刻 JSON 更能呈現韌體判斷能力。

## 架構

![Mini BMC Platform Monitor 架構](docs/diagrams/readme_01_flowchart_architecture.png)

[Mermaid 原始檔](docs/diagrams/readme_01_flowchart_architecture.mmd)

資料流：

```text
Simulated sensor sample
        |
        v
Validation -> retry/timeout -> threshold + hysteresis state machine
        |                                  |
        |                                  +--> transition-only event log
        v
Health bitmask + overall health
        |
        +--> power-on allow/block policy
        |
        +--> console status
```

## 最小功能

- CPU 溫度：high-is-bad warning／critical threshold。
- Fan RPM：low-is-bad warning／critical threshold。
- `UNKNOWN`、`NORMAL`、`WARNING`、`CRITICAL`、`STALE` 狀態。
- NaN／Infinity 拒絕、連續讀取失敗、stale timeout 與成功後 recovery。
- Warning／critical 各自具有 hysteresis。
- Health flags 使用 `uint32_t` bitmask。
- 只有 state change 才新增 event，持續故障不重複洗 log。
- 8 筆固定容量 ring buffer；滿載時覆蓋最舊事件並累計 overwrite count。
- Sensor unknown、stale 或 critical 時阻擋 power-on。

## 建置與執行

需求：

- Windows PowerShell
- GCC；目前已以 MinGW GCC 6.3.0 驗證

```powershell
cd E:\myProgram\learn\mini-bmc-platform-monitor
.\build.ps1 -Clean -Test
.\build\mini_bmc_demo.exe all
```

單獨展示情境：

```powershell
.\build\mini_bmc_demo.exe overtemp
.\build\mini_bmc_demo.exe stale
.\build\mini_bmc_demo.exe ring
```

編譯使用 `-std=c11 -Wall -Wextra -Wpedantic -Werror`。

## 可驗證結果

| 測試情境 | 預期 | 實際結果 |
|---|---|---|
| 90°C 附近有雜訊 | hysteresis 降低 critical mode 切換 | 單門檻 6 次，hysteresis 2 次 |
| Critical 持續多筆 | 不重複產生相同事件 | event count 不增加 |
| Fan 讀取連續失敗／timeout | 進入 `STALE` | 第二次失敗後進入 `STALE` |
| Sensor stale 時要求開機 | fail-safe 阻擋 | `POWER_ON_BLOCKED` |
| 尚未取得任何 sensor 值 | 不可視為健康 | health 為 critical，power-on 阻擋 |
| Sensor 回傳 NaN | 不可誤判為 normal | 當成 failed read |
| Event log 寫入 11 筆 | 容量維持 8，覆蓋最舊 3 筆 | 保留 ID 4–11 |

完整驗證紀錄見 [docs/TEST_RESULTS.md](docs/TEST_RESULTS.md)。

## 模組與資料結構

| 檔案 | 責任 |
|---|---|
| `include/mini_bmc.h` | 公開型別、bitmask、資料結構與函式介面 |
| `src/sensor.c` | Sensor validation、threshold、hysteresis、stale/recovery |
| `src/event_log.c` | 固定容量 ring buffer 與 monotonic event ID |
| `src/platform_monitor.c` | Health aggregation、事件產生、power interlock |
| `src/main.c` | Deterministic fault-injection demo |
| `tests/test_mini_bmc.c` | 邊界、故障與 recovery 自動測試 |

關鍵資料結構：

- `SensorConfig`：方向、warning／critical、hysteresis、retry 與 timeout。
- `Sensor`：最後有效值、時間、連續失敗次數與目前狀態。
- `EventEntry`：ID、時間、severity、event code、source、狀態轉換與 flags。
- `EventLog`：固定陣列、`head`、`count`、`next_id`、overwrite count。
- `PlatformMonitor`：兩個 sensors、event log、health flags、overall health、
  host power state。

## 與 OpenBMC 的概念對應

以下是設計參考，不代表本專案實作了 D-Bus 或 OpenBMC 元件。

- [`openbmc/dbus-sensors`](https://github.com/openbmc/dbus-sensors):
  sensor daemon 提供 value、warning／critical threshold、availability 與
  operational status；週期性讀值並在 property 變更時通知 consumer。
- [`openbmc/phosphor-logging`](https://github.com/openbmc/phosphor-logging):
  event log 是共同事件表示，可再轉成 Redfish 或 IPMI event log。
- [`openbmc/x86-power-control`](https://github.com/openbmc/x86-power-control):
  BMC 維護 host state，power request 若失敗應產生錯誤紀錄。
- [`openbmc/bmcweb`](https://github.com/openbmc/bmcweb):
  Redfish 是 D-Bus 到外部管理介面的轉譯層。

官方 repository 於 2026-06-20 查閱。

## 明確不做

- 不實作 D-Bus、Yocto recipe 或 OpenBMC image。
- 不宣稱符合 Redfish、IPMI SEL、SDR 或 FRU 規範。
- 不模擬完整 GPIO power sequence、POST complete、soft-off timeout。
- 不把 fan control 當主軸；hysteresis 用於 sensor state 穩定化。
- 不做 GUI、HTTP server、database 或動態記憶體容器。

## 已知限制與下一步

- Sensor 設定目前寫在程式內；真實平台會由 board／inventory 設定提供。
- Event log 只在 RAM，重啟會消失；正式 BMC 需要持久化與清除政策。
- `uint32_t` event ID 最終會 wrap；demo 未處理跨重啟唯一性。
- Power policy 是單一 interlock，不是完整 state machine。
- 所有 sensors 共用 unavailable flag；量產設計通常需要 per-sensor policy。
- 下一步可加一個 I2C／hwmon adapter，或在 Linux 上把狀態映射到 D-Bus。

面試講稿與追問綱要見
[docs/INTERVIEW_GUIDE.md](docs/INTERVIEW_GUIDE.md)。
