/**
 * @file    elm327_history.c
 *
 * @brief   ELM327 OBD-II Data History Implementation
 * 
 * @author  castlebbs
 * 
 */

#define LOG_TAG "ELM327/History"

#include "elm327_history.h"
#include "elm327.h"
#include "wm_osal.h"
#include "wm_log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

// Task priority (same range as other demo tasks: 32-39)
#define ELM327_HISTORY_TASK_PRIO    34
#define ELM327_HISTORY_TASK_STACK_SIZE  512  // Stack size in u32 words

// Task stack (statically allocated)
static OS_STK elm327_history_task_stk[ELM327_HISTORY_TASK_STACK_SIZE];

// Ring buffer storage
static struct {
    elm327_history_entry_t entries[ELM327_HISTORY_SIZE];
    int write_index;    // Next position to write
    int count;          // Number of valid entries
    tls_os_mutex_t *mutex;  // Protect concurrent access
    bool task_running;
} elm327_history = {0};

/**
 * @brief Parse RPM from OBD-II response
 * Response format: "41 0C XX XX" where RPM = (256*A + B) / 4
 */
static int parse_rpm(const char *response)
{
    unsigned int a, b;

    // Look for "41 0C" response
    if (sscanf(response, "%*x %*x %x %x", &a, &b) == 2) {
        return (256 * a + b) / 4;
    }

    return 0;
}

/**
 * @brief Parse speed from OBD-II response
 * Response format: "41 0D XX" where Speed = A km/h
 */
static int parse_speed(const char *response)
{
    unsigned int speed;

    // Look for "41 0D" response
    if (sscanf(response, "%*x %*x %x", &speed) == 1) {
        return speed;
    }

    return 0;
}

/**
 * @brief Parse coolant temperature from OBD-II response
 * Response format: "41 05 XX" where Temp = A - 40 degrees C
 */
static int parse_coolant_temp(const char *response)
{
    unsigned int temp;

    // Look for "41 05" response
    if (sscanf(response, "%*x %*x %x", &temp) == 1) {
        return (int)temp - 40;
    }

    return -40;  // Default to minimum temp
}

/**
 * @brief Sample OBD-II PIDs and add to ring buffer
 */
static void sample_obd_pids(void)
{
    char response[ELM327_MAX_RESPONSE_LEN];
    elm327_history_entry_t *entry;
    int ret;
    u16 rpm = 0;
    u8 speed = 0;
    s8 coolant_temp = -40;

    // Query RPM (PID 0x0C)
    ret = elm327_send_command("01 0C", response, sizeof(response), ELM327_DEFAULT_TIMEOUT);
    if (ret > 0) {
        rpm = parse_rpm(response);
    } else {
        wm_log_warn("Failed to read RPM: %d", ret);
    }

    // Query Speed (PID 0x0D)
    ret = elm327_send_command("01 0D", response, sizeof(response), ELM327_DEFAULT_TIMEOUT);
    if (ret > 0) {
        speed = parse_speed(response);
    } else {
        wm_log_warn("Failed to read speed: %d", ret);
    }

    // Query Coolant Temperature (PID 0x05)
    ret = elm327_send_command("01 05", response, sizeof(response), ELM327_DEFAULT_TIMEOUT);
    if (ret > 0) {
        coolant_temp = parse_coolant_temp(response);
    } else {
        wm_log_warn("Failed to read coolant temp: %d", ret);
    }

    // Acquire mutex to safely update ring buffer
    tls_os_mutex_acquire(elm327_history.mutex, 0);

    // Get next entry in ring buffer
    entry = &elm327_history.entries[elm327_history.write_index];

    // Fill entry
    entry->timestamp = tls_os_get_time();
    entry->rpm = rpm;
    entry->speed = speed;
    entry->coolant_temp = coolant_temp;
    entry->valid = 1;

    // Update write index (wrap around)
    elm327_history.write_index = (elm327_history.write_index + 1) % ELM327_HISTORY_SIZE;

    // Update count (max = buffer size)
    if (elm327_history.count < ELM327_HISTORY_SIZE) {
        elm327_history.count++;
    }

    tls_os_mutex_release(elm327_history.mutex);

    wm_log_info("Sampled: RPM=%u, Speed=%u km/h, Coolant=%d C",
                rpm, speed, coolant_temp);
}

/**
 * @brief Periodic task that samples OBD-II data every 10 seconds
 */
static void elm327_history_task(void *param)
{
    wm_log_info("ELM327 history task started");

    while (elm327_history.task_running) {
        // Sample OBD-II PIDs
        sample_obd_pids();

        // Wait for next sample interval
        tls_os_time_delay(ELM327_HISTORY_INTERVAL_MS / 1000 * HZ);
    }

    wm_log_info("ELM327 history task stopped");
}

int elm327_history_init(void)
{
    int ret;

    if (elm327_history.task_running) {
        wm_log_info("ELM327 history already initialized");
        return WM_SUCCESS;
    }

    // Clear ring buffer
    memset(&elm327_history, 0, sizeof(elm327_history));

    // Create mutex for thread-safe access
    ret = tls_os_mutex_create(0, &elm327_history.mutex);
    if (ret != TLS_OS_SUCCESS) {
        wm_log_error("Failed to create history mutex");
        return WM_FAILED;
    }

    // Create periodic sampling task
    elm327_history.task_running = true;
    ret = tls_os_task_create(NULL,
                             "elm327_hist",
                             elm327_history_task,
                             NULL,
                             (void *)elm327_history_task_stk,
                             ELM327_HISTORY_TASK_STACK_SIZE * sizeof(u32),
                             ELM327_HISTORY_TASK_PRIO,
                             0);

    if (ret != TLS_OS_SUCCESS) {
        wm_log_error("Failed to create history task");
        tls_os_mutex_delete(elm327_history.mutex);
        elm327_history.task_running = false;
        return WM_FAILED;
    }

    wm_log_info("ELM327 history initialized (sampling every %d ms)",
                ELM327_HISTORY_INTERVAL_MS);
    return WM_SUCCESS;
}

int elm327_history_get_count(void)
{
    int count;

    if (!elm327_history.mutex) {
        return 0;
    }

    tls_os_mutex_acquire(elm327_history.mutex, 0);
    count = elm327_history.count;
    tls_os_mutex_release(elm327_history.mutex);

    return count;
}

const elm327_history_entry_t* elm327_history_get_entry(int index)
{
    const elm327_history_entry_t *entry = NULL;
    int actual_index;
    int oldest;

    if (!elm327_history.mutex) {
        return NULL;
    }

    tls_os_mutex_acquire(elm327_history.mutex, 0);

    // Validate index
    if (index < 0 || index >= elm327_history.count) {
        tls_os_mutex_release(elm327_history.mutex);
        return NULL;
    }

    // Calculate actual ring buffer index
    // oldest = (write_index - count + SIZE) % SIZE
    oldest = (elm327_history.write_index - elm327_history.count + ELM327_HISTORY_SIZE)
             % ELM327_HISTORY_SIZE;
    actual_index = (oldest + index) % ELM327_HISTORY_SIZE;

    entry = &elm327_history.entries[actual_index];

    tls_os_mutex_release(elm327_history.mutex);

    return entry;
}

void elm327_history_deinit(void)
{
    if (!elm327_history.task_running) {
        return;
    }

    // Stop task
    elm327_history.task_running = false;

    // Wait a bit for task to exit
    tls_os_time_delay(HZ / 10);  // 100ms

    // Delete task by priority
    tls_os_task_del(ELM327_HISTORY_TASK_PRIO, NULL);

    // Delete mutex
    if (elm327_history.mutex) {
        tls_os_mutex_delete(elm327_history.mutex);
        elm327_history.mutex = NULL;
    }

    wm_log_info("ELM327 history deinitialized");
}
