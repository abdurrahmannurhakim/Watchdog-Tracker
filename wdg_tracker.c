/*
 * wdg_tracker.c
 *
 *  Created on: Dec 24, 2026
 *      Author: nurhakim
 */

#include "wdg_tracker.h"
#include "stm32l4xx.h"

/* Struktur dengan dual-inverted untuk integritas SIL 2 */
typedef struct {
    uint32_t magic;
    uint32_t count;
    uint32_t count_inv;
} wdg_reset_tracker_t;

/* Ditempatkan di section .noinit agar tidak di-zero-fill oleh Reset_Handler */
__attribute__((section(".noinit"), aligned(4)))
static volatile wdg_reset_tracker_t g_wdg_tracker;

static inline void tracker_write(uint32_t val)
{
    g_wdg_tracker.magic     = WDG_TRACKER_MAGIC_KEY;
    g_wdg_tracker.count     = val;
    g_wdg_tracker.count_inv = ~val;
}

static inline bool tracker_is_valid(void)
{
    return (g_wdg_tracker.magic == WDG_TRACKER_MAGIC_KEY) &&
           (g_wdg_tracker.count == (~g_wdg_tracker.count_inv));
}

wdg_tracker_status_t WDG_Tracker_CheckOnBoot(void)
{
    uint32_t csr = RCC->CSR;
    bool is_iwdg = ((csr & RCC_CSR_IWDGRSTF) != 0U);
    bool is_wwdg = ((csr & RCC_CSR_WWDGRSTF) != 0U);
    bool is_bor  = ((csr & RCC_CSR_BORRSTF)  != 0U);

    /* Bersihkan flag reset di RCC->CSR setelah dibaca */
    RCC->CSR |= RCC_CSR_RMVF;

    /* 1. Jika magic key belum pernah ada (cold boot / habis flash via ST-Link / power baru nyala) */
    if (g_wdg_tracker.magic != WDG_TRACKER_MAGIC_KEY)
    {
        tracker_write(0U);
        return WDG_TRACKER_OK;
    }

    /* 2. Magic key valid, tapi komplemen rusak -> benar-benar RAM korup */
    if (g_wdg_tracker.count != (~g_wdg_tracker.count_inv))
    {
        if (is_bor && !is_iwdg && !is_wwdg)
        {
            tracker_write(0U);
            return WDG_TRACKER_OK;
        }
        tracker_write(1U);
        return WDG_TRACKER_FAULT_RAM_CORRUPT;
    }

    /* 3. RAM valid -> cek saja apakah sudah mencapai batas, TANPA increment di sini */
    if (g_wdg_tracker.count >= WDG_TRACKER_MAX_RESET_LIMIT)
    {
        return WDG_TRACKER_FAULT_REPEATED;
    }

    return WDG_TRACKER_OK;
}

wdg_tracker_status_t WDG_Tracker_Increment(void)
{
    if (!tracker_is_valid())
    {
        tracker_write(1U);
        return WDG_TRACKER_FAULT_RAM_CORRUPT;
    }

    uint32_t next_count = g_wdg_tracker.count;
    if (next_count < 0xFFFFFFFFU)
    {
        next_count++;
    }
    tracker_write(next_count);

    if (next_count >= WDG_TRACKER_MAX_RESET_LIMIT)
    {
        return WDG_TRACKER_FAULT_REPEATED;
    }

    return WDG_TRACKER_OK;
}

void WDG_Tracker_ClearOnStable(void)
{
    tracker_write(0U);
}

uint32_t WDG_Tracker_GetCount(void)
{
    if (!tracker_is_valid())
    {
        return 0xFFFFFFFFU; /* Indikator data tidak valid */
    }
    return g_wdg_tracker.count;
}
