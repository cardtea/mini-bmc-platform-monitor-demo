# Test Results

驗證日期：2026-06-20  
環境：Windows、MinGW GCC 6.3.0  
命令：

```powershell
.\build.ps1 -Clean -Test
```

結果：

```text
[PASS] high threshold hysteresis
[PASS] low threshold hysteresis
[PASS] stale detection and recovery
[PASS] non-finite reading rejected
[PASS] transition-only event logging
[PASS] ring buffer overwrites oldest
[PASS] power-on health interlock
[PASS] invalid inputs rejected

Tests: 8 run, 0 failed
```

展示程式的關鍵量化結果：

```text
Critical-mode transitions: single threshold=6, with hysteresis=2
Power-on with stale sensor: BLOCKED
Event log: count=8 overwritten=3
Expected retained IDs: 4..11; actual: 4..11
```

## 測試覆蓋

1. High-is-bad sensor 的 warning／critical 進入與 hysteresis 離開邊界。
2. Low-is-bad sensor 的反向 threshold 與 hysteresis。
3. Failed read、retry limit、timeout、stale 與 recovery。
4. NaN 被視為失敗資料，不可落入 `NORMAL`。
5. Event 只在 state change 寫入，持續 critical 不洗版。
6. Ring buffer full／wraparound／overwrite oldest。
7. 未初始化與 stale sensor 的 power-on interlock。
8. Null pointer、越界 sensor ID 與 event index。
