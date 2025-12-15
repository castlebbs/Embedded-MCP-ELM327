/**
 * @file    elm327_history.h
 *
 * @brief   ELM327 OBD-II Data History Module
 *
 * This module periodically collects OBD-II PID values (RPM, Speed, Coolant Temp)
 * and stores them in a ring buffer for historical analysis via MCP streaming.
 */
#ifndef ELM327_HISTORY_H
#define ELM327_HISTORY_H

#include "wm_type_def.h"

// Configuration
#define ELM327_HISTORY_SIZE         200     // Ring buffer capacity
#define ELM327_HISTORY_INTERVAL_MS  10000   // 10 seconds between samples

/**
 * Single history entry containing OBD-II PID values
 */
typedef struct {
    u32 timestamp;      // System time when sampled (in ticks)
    u16 rpm;            // Engine RPM (0-16383)
    u8  speed;          // Vehicle speed in km/h (0-255)
    s8  coolant_temp;   // Coolant temperature in Celsius (-40 to +215)
    u8  valid;          // 1 if entry is valid, 0 if empty
} elm327_history_entry_t;

/**
 * @brief          Initialize ELM327 history module
 *
 * Creates periodic task that samples OBD-II PIDs every 10 seconds.
 *
 * @retval         WM_SUCCESS    success
 * @retval         WM_FAILED     failed
 *
 * @note           Requires elm327_init() to be called first
 */
int elm327_history_init(void);

/**
 * @brief          Get total number of entries in history
 *
 * @retval         Number of valid entries (0 to ELM327_HISTORY_SIZE)
 */
int elm327_history_get_count(void);

/**
 * @brief          Get a specific history entry by index
 *
 * @param[in]      index        Entry index (0 = oldest, count-1 = newest)
 *
 * @retval         Pointer to entry, or NULL if index out of range
 *
 * @note           Returned pointer is valid until next sample is taken
 */
const elm327_history_entry_t* elm327_history_get_entry(int index);

/**
 * @brief          Stop the periodic sampling task
 *
 * @retval         None
 */
void elm327_history_deinit(void);

#endif // ELM327_HISTORY_H
