/*
 * wdg_tracker.h
 *
 *  Created on: Dec 24, 2026
 *      Author: nurhakim
 */

#ifndef SAFETY_WDG_WDG_TRACKER_H_
#define SAFETY_WDG_WDG_TRACKER_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>
#include <stdbool.h>

/* Konfigurasi */
#define WDG_TRACKER_MAGIC_KEY       (0xA55A1234U)
#define WDG_TRACKER_MAX_RESET_LIMIT (5U)

/* Status hasil pengecekan saat boot */
typedef enum {
    WDG_TRACKER_OK = 0,           /* Boot normal / POR / recovery masih di bawah batas */
    WDG_TRACKER_FAULT_REPEATED,   /* Reset watchdog berulang >= WDG_TRACKER_MAX_RESET_LIMIT */
    WDG_TRACKER_FAULT_RAM_CORRUPT /* Korupsi pada struktur dual-inverted RAM */
} wdg_tracker_status_t;

/**
 * @brief  Mengecek penyebab reset di awal booting dan memperbarui counter .noinit.
 *         Wajib dipanggil di awal main() sebelum inisialisasi peripheral yang berisiko hang.
 * @retval wdg_tracker_status_t Status reset saat ini.
 */
wdg_tracker_status_t WDG_Tracker_CheckOnBoot(void);

/**
 * @brief  Menaikkan counter watchdog secara manual (misal saat HAL_IWDG_Refresh gagal)
 *         sebelum memanggil NVIC_SystemReset().
 * @retval wdg_tracker_status_t WDG_TRACKER_FAULT_REPEATED jika sudah >= batas maksimal.
 */
wdg_tracker_status_t WDG_Tracker_Increment(void);

/**
 * @brief  Mereset counter watchdog ke 0 setelah sistem terbukti berjalan stabil
 *         (misal: setelah melewati 5 detik tanpa fault/reset).
 */
void WDG_Tracker_ClearOnStable(void);

/**
 * @brief  Membaca jumlah reset watchdog berturut-turut saat ini.
 * @retval Jumlah reset (0 jika normal, 0xFFFFFFFFU jika data korup).
 */
uint32_t WDG_Tracker_GetCount(void);

#ifdef __cplusplus
}
#endif

#endif /* SAFETY_WDG_WDG_TRACKER_H_ */
