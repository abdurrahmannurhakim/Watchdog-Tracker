# Watchdog-Tracker

[![Target](https://img.shields.io/badge/MCU-STM32L4Q5-03234B?style=flat-square&logo=stmicroelectronics)](https://github.com/abdurrahmannurhakim/Watchdog-Tracker)
[![Standard](https://img.shields.io/badge/Standard-IEC%2061508%20SIL%202-critical?style=flat-square)](https://github.com/abdurrahmannurhakim/Watchdog-Tracker)
[![Language](https://img.shields.io/badge/Language-C99-A8B9CC?style=flat-square&logo=c)](https://github.com/abdurrahmannurhakim/Watchdog-Tracker)
[![Storage](https://img.shields.io/badge/Memory-.noinit%20SRAM-success?style=flat-square)](https://github.com/abdurrahmannurhakim/Watchdog-Tracker)

Minimalist watchdog reset-loop detector for STM32 (tested on **STM32L4Q5**). It tracks consecutive resets caused by hangs or firmware loops using a dual-inverted counter placed in `.noinit` SRAM so the value survives `IWDG`, `WWDG`, `PINRST` (external watchdog), and `NVIC_SystemReset()`.

If the counter reaches `WDG_TRACKER_MAX_RESET_LIMIT` before the application successfully refreshes the watchdog, the firmware escalates to a Safe State instead of rebooting endlessly.

---

## How It Works

```mermaid
flowchart TD
    A[MCU Boot / Reset] --> B[WDG_Tracker_CheckOnBoot]
    B --> C{magic == 0xA55A1234U?}
    C -- No: cold boot / first flash --> D[tracker_write 0U]
    D --> E[Return WDG_TRACKER_OK]
    C -- Yes --> F{count == ~count_inv?}
    F -- No: RAM corrupted --> G{BOR without IWDG/WWDG?}
    G -- Yes --> D
    G -- No --> H[tracker_write 1U & Return WDG_TRACKER_FAULT_RAM_CORRUPT]
    F -- Yes --> I{count >= MAX_RESET_LIMIT?}
    I -- Yes --> J[Return WDG_TRACKER_FAULT_REPEATED]
    I -- No --> E

    E --> K[WDG_Tracker_Increment in early init]
    K --> L[Peripheral Init & Main Loop]
    L --> M[Refresh_IWDG_EWDG]
    M --> N{HAL_IWDG_Refresh == HAL_OK?}
    N -- Yes --> O[WDG_Tracker_ClearOnStable -> count = 0]
    N -- No / Stuck in loop --> P[Watchdog Resets MCU]
    P --> A

    H --> Q[GUI_DeviceMalfunction & Enter_ToSafeState]
    J --> Q
```

### Design Rules
* **Single increment point:** `WDG_Tracker_CheckOnBoot()` only validates `.noinit` integrity and checks the threshold. Incrementing is done explicitly via `WDG_Tracker_Increment()` at early init so every reset before reaching `Refresh_IWDG_EWDG()` adds strictly **+1** (no double counting).
* **Explicit clearing:** `WDG_Tracker_ClearOnStable()` resets the counter to `0U` inside `Refresh_IWDG_EWDG()` only when `HAL_IWDG_Refresh(&hiwdg)` returns `HAL_OK`.
* **No silent zeroing:** The struct lives in `.noinit (NOLOAD)` so `Reset_Handler` never zeroes it on warm resets.
* **Cold boot vs. corruption:** Separating the `magic` check from the `~count_inv` check prevents first-time flashing or power-off cold boots from being misclassified as `WDG_TRACKER_FAULT_RAM_CORRUPT`.

---

## Memory Layout & Integrity

```c
typedef struct {
    uint32_t magic;      /* 0xA55A1234U */
    uint32_t count;      /* Reset counter */
    uint32_t count_inv;  /* Bitwise complement (~count) */
} wdg_reset_tracker_t;

__attribute__((section(".noinit"), aligned(4)))
static volatile wdg_reset_tracker_t g_wdg_tracker;
```

| Field / Macro | Default | Purpose |
| :--- | :--- | :--- |
| `WDG_TRACKER_MAGIC_KEY` | `0xA55A1234U` | Detects uninitialized RAM (cold boot / post-flash) |
| `WDG_TRACKER_MAX_RESET_LIMIT` | `5U` | Consecutive resets allowed before locking into Safe State |
| `count` / `count_inv` | `0U` / `~0U` | Dual-inverted check against bit-flips or partial SRAM corruption |

---

## Integration Guide

<details open>
<summary><b>1. Linker Script (<code>STM32L4Q5CGTX_FLASH_SIL2.ld</code>)</b></summary>

Add `.noinit (NOLOAD)` inside `SECTIONS { ... }` (outside `.bss`) in the **active** linker script configured under *Properties → C/C++ Build → Settings → MCU GCC Linker → General → Linker Script (-T)*:

```ld
  /* Uninitialized data section into "RAM" Ram type memory */
  . = ALIGN(4);
  .bss :
  {
    _sbss = .;
    __bss_start__ = _sbss;
    *(.bss)
    *(.bss*)
    *(COMMON)
    . = ALIGN(4);
    _ebss = .;
    __bss_end__ = _ebss;
  } >RAM

  /* ========================================================== */
  /* Watchdog Tracker: Non-initialized RAM (survives warm reset)*/
  /* ========================================================== */
  .noinit (NOLOAD) :
  {
    . = ALIGN(4);
    *(.noinit)
    *(.noinit.*)
    . = ALIGN(4);
  } >RAM
```

**Verification:** After building, open the generated `.map` file under `Debug/` and confirm `g_wdg_tracker` is mapped under `.noinit` in `0x2000xxxx`, not inside `.bss`.
</details>

<details open>
<summary><b>2. Full Example in <code>main.c</code></b></summary>

```c
#include "main.h"
#include "wdg_tracker.h"

extern IWDG_HandleTypeDef hiwdg;

void Refresh_IWDG_EWDG(void) {
    HAL_StatusTypeDef status_iwdg = HAL_ERROR;
    status_iwdg = HAL_IWDG_Refresh(&hiwdg);

    if (status_iwdg == HAL_OK) {
        WDG_Tracker_ClearOnStable(); // Clear counter when watchdog refresh succeeds
    }
}

int main(void) {
    HAL_Init();
    SystemClock_Config();

    /* 1. Check boot status & .noinit integrity BEFORE peripheral init */
    wdg_tracker_status_t wdg_st = WDG_Tracker_CheckOnBoot();

    if (wdg_st == WDG_TRACKER_FAULT_REPEATED) {
        (void)GUI_DeviceMalfunction(WDG_TRACKER_ERROR);
        (void)Enter_ToSafeState();
    } else if (wdg_st == WDG_TRACKER_FAULT_RAM_CORRUPT) {
        (void)GUI_DeviceMalfunction(WDG_INIT_ERROR);
        (void)Enter_ToSafeState();
    } else {
        /* Increment once on normal boot; cleared only if Refresh_IWDG_EWDG succeeds */
        (void)WDG_Tracker_Increment();
        (void)Sequential_ProsessVariable(PROCESS_SUCCESS);
    }

    /* 2. Peripheral initialization (if stuck here, watchdog resets & count increases) */
    MX_GPIO_Init();
    MX_IWDG_Init();
    /* ... other peripheral init ... */

    /* 3. Main loop */
    while (1) {
        /* Run application tasks & safety checks */

        /* Clear counter once watchdog refresh succeeds */
        Refresh_IWDG_EWDG();
    }
}
```
</details>

<details>
<summary><b>3. Header File (<code>wdg_tracker.h</code>)</b></summary>

```c
#ifndef SAFETY_WDG_WDG_TRACKER_H_
#define SAFETY_WDG_WDG_TRACKER_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

#define WDG_TRACKER_MAGIC_KEY       (0xA55A1234U)
#define WDG_TRACKER_MAX_RESET_LIMIT (5U)

typedef enum {
    WDG_TRACKER_OK = 0,
    WDG_TRACKER_FAULT_REPEATED,
    WDG_TRACKER_FAULT_RAM_CORRUPT
} wdg_tracker_status_t;

wdg_tracker_status_t WDG_Tracker_CheckOnBoot(void);
wdg_tracker_status_t WDG_Tracker_Increment(void);
void WDG_Tracker_ClearOnStable(void);
uint32_t WDG_Tracker_GetCount(void);

#ifdef __cplusplus
}
#endif

#endif /* SAFETY_WDG_WDG_TRACKER_H_ */
```
</details>

<details>
<summary><b>4. Core Logic Reference (<code>wdg_tracker.c</code>)</b></summary>

```c
#include "wdg_tracker.h"
#include "stm32l4xx.h"

typedef struct {
    uint32_t magic;
    uint32_t count;
    uint32_t count_inv;
} wdg_reset_tracker_t;

__attribute__((section(".noinit"), aligned(4)))
static volatile wdg_reset_tracker_t g_wdg_tracker;

static inline void tracker_write(uint32_t val) {
    g_wdg_tracker.magic     = WDG_TRACKER_MAGIC_KEY;
    g_wdg_tracker.count     = val;
    g_wdg_tracker.count_inv = ~val;
}

static inline bool tracker_is_valid(void) {
    return (g_wdg_tracker.magic == WDG_TRACKER_MAGIC_KEY) &&
           (g_wdg_tracker.count == (~g_wdg_tracker.count_inv));
}

wdg_tracker_status_t WDG_Tracker_CheckOnBoot(void) {
    uint32_t csr = RCC->CSR;
    bool is_iwdg = ((csr & RCC_CSR_IWDGRSTF) != 0U);
    bool is_wwdg = ((csr & RCC_CSR_WWDGRSTF) != 0U);
    bool is_bor  = ((csr & RCC_CSR_BORRSTF)  != 0U);

    RCC->CSR |= RCC_CSR_RMVF;

    /* 1. Cold boot / first flash: magic key not yet present */
    if (g_wdg_tracker.magic != WDG_TRACKER_MAGIC_KEY) {
        tracker_write(0U);
        return WDG_TRACKER_OK;
    }

    /* 2. Magic key valid, inverted complement mismatch -> RAM corruption */
    if (g_wdg_tracker.count != (~g_wdg_tracker.count_inv)) {
        if (is_bor && !is_iwdg && !is_wwdg) {
            tracker_write(0U);
            return WDG_TRACKER_OK;
        }
        tracker_write(1U);
        return WDG_TRACKER_FAULT_RAM_CORRUPT;
    }

    /* 3. Threshold check only (incrementing happens in early init) */
    if (g_wdg_tracker.count >= WDG_TRACKER_MAX_RESET_LIMIT) {
        return WDG_TRACKER_FAULT_REPEATED;
    }

    return WDG_TRACKER_OK;
}

wdg_tracker_status_t WDG_Tracker_Increment(void) {
    if (!tracker_is_valid()) {
        tracker_write(1U);
        return WDG_TRACKER_FAULT_RAM_CORRUPT;
    }

    uint32_t next_count = g_wdg_tracker.count;
    if (next_count < 0xFFFFFFFFU) {
        next_count++;
    }
    tracker_write(next_count);

    if (next_count >= WDG_TRACKER_MAX_RESET_LIMIT) {
        return WDG_TRACKER_FAULT_REPEATED;
    }

    return WDG_TRACKER_OK;
}

void WDG_Tracker_ClearOnStable(void) {
    tracker_write(0U);
}

uint32_t WDG_Tracker_GetCount(void) {
    if (!tracker_is_valid()) {
        return 0xFFFFFFFFU;
    }
    return g_wdg_tracker.count;
}
```
</details>

---

## API Reference

| Function | Return Type | Description |
| :--- | :--- | :--- |
| `WDG_Tracker_CheckOnBoot(void)` | `wdg_tracker_status_t` | Reads & clears `RCC->CSR`, validates `magic` and `~count_inv`, checks threshold without incrementing. |
| `WDG_Tracker_Increment(void)` | `wdg_tracker_status_t` | Safely increments `count` and updates `count_inv`. Saturates at `0xFFFFFFFFU`. |
| `WDG_Tracker_ClearOnStable(void)` | `void` | Resets `magic`, `count = 0U`, and `count_inv = ~0U`. |
| `WDG_Tracker_GetCount(void)` | `uint32_t` | Returns current reset count, or `0xFFFFFFFFU` if RAM data is invalid. |

### Return Codes (`wdg_tracker_status_t`)
* `WDG_TRACKER_OK` — Cold boot, post-flash boot, or valid counter below `WDG_TRACKER_MAX_RESET_LIMIT`.
* `WDG_TRACKER_FAULT_REPEATED` — `count >= WDG_TRACKER_MAX_RESET_LIMIT`; escalate to Safe State.
* `WDG_TRACKER_FAULT_RAM_CORRUPT` — `magic` matched, but `count != ~count_inv` outside a pure `BOR` event.

---

## Caveats & Hardware Notes
* **SRAM retention:** `.noinit` SRAM persists across resets as long as VDD remains powered. If power is removed completely, SRAM contents randomize and `magic` resets the counter to `0U` on the next boot. For persistence across power loss, use internal Flash, external SPI Flash, or `RTC->BKPxR` with `VBAT`.
* **External watchdog (`STWD100NYWY3F`):** If `WDO` drives `NRST`, ensure `Enter_ToSafeState()` either disables the external watchdog via its `EN` pin or services it inside a locked safe-state loop so the output doesn't glitch from repeated hard resets.
