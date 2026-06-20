# Interview Guide

## 30 秒版本

> 我做了一個 C 語言的 Mini BMC Platform Monitor，模擬 CPU 溫度與
> 風扇轉速。核心不是畫面，而是 sensor health：包含無效值、retry、
> timeout、threshold、hysteresis 與 recovery。狀態用 bitmask 聚合，
> 只有狀態轉換才寫入固定容量 event ring buffer；sensor unknown、
> stale 或 critical 時會阻擋 power-on。我用 fault injection 做了
> 8 個自動測試，這是學習型 simulator，不是真正 OpenBMC。

## 3 分鐘展示順序

### 0:00–0:30：定位

- 說明它是 portable C11 simulator，不是真實 Server BMC。
- 主軸是 sensor health 與 event lifecycle。
- OpenBMC 概念參考：dbus-sensors、phosphor-logging、power control。

### 0:30–1:20：Threshold noise

執行：

```powershell
.\build\mini_bmc_demo.exe overtemp
```

說明：

- 輸入刻意在 90°C 上下震盪。
- 單一 threshold 會切換 6 次。
- 加入 hysteresis 後只切換 2 次。
- Critical 持續期間不重複寫 event，只記錄 transition。

### 1:20–2:10：Stale sensor 與 power interlock

執行：

```powershell
.\build\mini_bmc_demo.exe stale
```

說明：

- 第一次 failed read 保留 last-known value，但累計 failure。
- 到 retry limit 或 timeout 後改成 `STALE`。
- `STALE` 不可被當成 0 RPM 或正常值。
- Health flags 變成 critical，power-on request 被阻擋並寫入事件。

### 2:10–2:40：Ring buffer 邊界

執行：

```powershell
.\build\mini_bmc_demo.exe ring
```

說明：

- 固定 8 筆，注入 11 筆事件。
- 採 overwrite oldest，保留 ID 4–11。
- `head` 與 index 使用 modulo wraparound，另存 `count` 避免 full／empty
  混淆。

### 2:40–3:00：驗證與限制

- `.\build.ps1 -Clean -Test`：8 tests，0 failed。
- 尚未做 D-Bus、持久化、完整 power sequence、Redfish/IPMI protocol。
- 下一步會把 simulated input 換成 I2C／hwmon adapter。

## 三個真實問題故事

### 1. Threshold flapping 與 event storm

**現象**：90°C 附近的序列讓單門檻 critical mode 反覆切換，也可能讓
event log 洗版。

**原因**：進入與離開使用相同門檻，沒有狀態記憶；若每次 critical
sample 都 log，持續故障也會重複紀錄。

**選擇**：

- 進入 critical：`value >= 90`。
- 離開 critical：`value <= 85`。
- 只在 `previous_state != current_state` 時新增 event。

**結果**：同一輸入下，critical mode transitions 從 6 次降為 2 次；
持續 critical samples 不增加 event count。

**限制**：門檻是 demo 常數；真實平台應依 sensor 規格與散熱驗證設定。

### 2. 未初始化、NaN 與 stale 被誤當成健康

**現象**：如果 API 只回傳數值，讀取失敗可能被當成 0，NaN 的比較結果
也可能意外落入 normal；初始值尚未取得時若預設 health OK，可能錯誤
允許開機。

**原因**：數值與資料可信度沒有分開表達。

**選擇**：

- `SensorSample` 同時帶 `read_ok`、value、timestamp。
- 非 finite value 視為 failed read。
- 保留 last-known value，但另外維護 failure count 與 `STALE` 狀態。
- `UNKNOWN`／`STALE` 都視為 unavailable，power-on fail-safe block。

**結果**：NaN 測試不會進入 normal；第二次 failed read／timeout 後進入
`STALE`；未初始化或 stale 時 power-on 都被拒絕。

**限制**：目前所有 sensor 共用阻擋政策；真實產品可能只有特定
boot-critical sensor 需要阻擋。

### 3. Event log 滿載

**現象**：固定陣列滿時，head／tail 很容易 wrap 錯誤，或把 full 和
empty 都表示成相同 index。

**原因**：只保存 head/tail，沒有明確的滿載語意。

**選擇**：保存 `head + count`，滿載時覆蓋 oldest，並保留 monotonic ID
與 overwrite counter。

**結果**：容量 8 寫入 11 筆後，count 仍為 8、overwritten 為 3，
oldest/newest ID 為 4/11。

**限制**：正式 BMC 的重要事件可能需要持久化、不可覆蓋等級或遠端
轉送。

## 高機率追問

### 為什麼不做 Redfish JSON？

OpenBMC 的 `bmcweb` 是把內部 D-Bus 狀態轉成 Redfish。三天內手刻 JSON
會增加字串處理，但不會讓 sensor validity、state transition 或錯誤政策
更扎實。因此先把可被上層消費的核心狀態做對；JSON adapter 是合理下一步。

### 這算 SEL 或 SDR 嗎？

不是規範相容實作。`SensorConfig` 類似 SDR 中一小部分 sensor metadata，
`EventEntry` 與 ring buffer 類似 SEL 的事件與固定資源概念，但沒有
IPMI record layout、command、timestamp 規格或 persistence。

### 為什麼滿載時覆蓋 oldest？

在固定記憶體下保留近期事件，demo 行為也容易驗證。替代方案是 reject
newest、依 severity 保留、先持久化再刪除；正式需求若要求 audit，
單純 overwrite 不夠。

### 為什麼用 `count`？

只用 `head == tail` 無法同時表示 empty 與 full，除非浪費一格。
`count` 讓可用容量完整保留，條件也比較容易在紙上與測試中證明。

### Timestamp subtraction overflow 怎麼辦？

使用 unsigned `uint32_t` subtraction，在時間間隔小於半個計數範圍且
單調計時器正常時，可跨一次 wrap 計算 elapsed。真實系統仍要定義 tick
頻率、最大 timeout 與 clock reset 行為。

### 為什麼 warning 可以開機，critical／unavailable 不行？

這是一個 demo policy：warning 表示仍可用但需注意；critical 或資料不可信
時採 fail-safe。正式產品會依 sensor 是否 boot-critical、冗餘設計與
平台規格決定，不能把這個 policy 寫死成通則。

### 和你的 ESP32／I2C 經驗怎麼連接？

我在 ESP32 + BNO055 做過實際 sensor 讀取。這個 demo 把 hardware read
與 health policy 分離：未來 I2C adapter 只要產生 `SensorSample`，後面的
retry、timeout、state、event 與測試不需要綁死特定裝置。我不會把它說成
控制過 Server 主機板，也不會把學長的 nRF52840 韌體算成自己的成果。

### 如果有更多 sensor，現在設計會怎麼改？

- 由 board configuration 建立 sensor table。
- Health flags 不再手寫 CPU/FAN bits，而是每個 sensor 保存 severity、
  availability 與 boot-critical policy。
- Event source 使用 inventory path 或穩定 sensor ID。
- Input 改成 adapter interface，分別支援 hwmon、I2C、GPIO 或 D-Bus。

## 一句話限制聲明

> 這個作品驗證的是 BMC 核心判斷與 C 邊界處理，不是協定相容性，也不代表
> 我操作過真實 Server power sequence；我會把它當作進入實機與 OpenBMC
> 模組開發前的可測試核心。
