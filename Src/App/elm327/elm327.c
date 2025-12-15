/**
 * @file    elm327.c
 *
 * @brief   ELM327 OBD-II Interface Implementation
 * 
 * @author  castlebbs
 *
 */

#define LOG_TAG "ELM327/Driver"

#include "elm327.h"
#include "wm_uart.h"
#include "wm_osal.h"
#include "wm_log.h"
#include <string.h>
#include <stdio.h>

#if (TLS_CONFIG_ELM327_SIMULATION == CFG_ON)
#include "elm327_sim.h"
#endif

// Internal state
static struct {
    bool initialized;
    tls_os_mutex_t *cmd_mutex;     // Serializes concurrent access to ELM327
    tls_os_sem_t *response_sem;    // Signals when response complete
    char rx_buffer[ELM327_MAX_RESPONSE_LEN];
    int rx_len;
    bool response_ready;
#if (TLS_CONFIG_ELM327_SIMULATION == CFG_ON)
    bool simulation_enabled;       // Enable simulation mode
#endif
} elm327_ctx = {0};

/**
 * @brief Check if command is an AT command (should go to real hardware)
 */
static bool is_at_command(const char *cmd)
{
    if (!cmd || strlen(cmd) < 2)
        return false;

    // Check if command starts with "AT" (case insensitive)
    return (cmd[0] == 'A' || cmd[0] == 'a') &&
           (cmd[1] == 'T' || cmd[1] == 't');
}

/**
 * @brief RX callback - called from interrupt context when data arrives
 */
static s16 elm327_rx_callback(u16 len)
{
    int available;
    char ch;

    // Read available data
    while (len > 0) {
        // Read one byte at a time to check for prompt
        available = tls_uart_read(TLS_UART_1, (u8*)&ch, 1);
        if (available <= 0)
            break;

        len--;

        // Check for ELM327 prompt '>' which signals end of response
        if (ch == '>') {
            elm327_ctx.rx_buffer[elm327_ctx.rx_len] = '\0';
            elm327_ctx.response_ready = true;

            // Signal waiting thread
            if (elm327_ctx.response_sem) {
                tls_os_sem_release(elm327_ctx.response_sem);
            }
            break;
        }

        // Filter out carriage returns for cleaner output
        if (ch == '\r') {
            continue;
        }

        // Buffer overflow protection
        if (elm327_ctx.rx_len >= ELM327_MAX_RESPONSE_LEN - 1) {
            // Overflow - discard and reset
            elm327_ctx.rx_len = 0;
            continue;
        }

        // Append to buffer
        elm327_ctx.rx_buffer[elm327_ctx.rx_len++] = ch;
    }

    return WM_SUCCESS;
}

int elm327_init(void)
{
    wm_log_info("Initializing ELM327...");
    tls_uart_options_t uart_opts;
    int ret;

    if (elm327_ctx.initialized) {
        wm_log_info("ELM327 already initialized");
        return WM_SUCCESS;  // Already initialized
    }

    memset(&elm327_ctx, 0, sizeof(elm327_ctx));

    // Configure UART1: 38400 8N1
    uart_opts.baudrate = 38400;
    uart_opts.charlength = TLS_UART_CHSIZE_8BIT;
    uart_opts.paritytype = TLS_UART_PMODE_DISABLED;
    uart_opts.stopbits = TLS_UART_ONE_STOPBITS;
    uart_opts.flow_ctrl = TLS_UART_FLOW_CTRL_NONE;

    // Initialize UART port
    ret = tls_uart_port_init(TLS_UART_1, &uart_opts, 0);
    if (ret != WM_SUCCESS) {
        wm_log_error("UART init failed");
        return ret;
    }

    // Create mutex for serializing concurrent access
    ret = tls_os_mutex_create(0, &elm327_ctx.cmd_mutex);
    if (ret != TLS_OS_SUCCESS) {
        wm_log_error("Mutex creation failed");
        return WM_FAILED;
    }

    // Create semaphore for response synchronization
    ret = tls_os_sem_create(&elm327_ctx.response_sem, 0);
    if (ret != TLS_OS_SUCCESS) {
        wm_log_error("Semaphore creation failed");
        tls_os_mutex_delete(elm327_ctx.cmd_mutex);
        return WM_FAILED;
    }

    // Register RX callback
    tls_uart_rx_callback_register(TLS_UART_1, elm327_rx_callback);

#if (TLS_CONFIG_ELM327_SIMULATION == CFG_ON)
    // Initialize simulator (enabled by default in simulation build)
    elm327_ctx.simulation_enabled = true;
    elm327_sim_init();
    wm_log_info("Simulation mode enabled");
#endif

    elm327_ctx.initialized = true;

    wm_log_info("Initialized on UART1 @ 38400 baud");
    return WM_SUCCESS;
}

int elm327_send_command(const char *cmd, char *response,
                        int max_len, u32 timeout_ms)
{
    int cmd_len;
    int ret;
    u8 err;

    if (!elm327_ctx.initialized) {
        return -1;  // Not initialized
    }

    if (!cmd || !response || max_len <= 0) {
        return -2;  // Invalid parameters
    }

#if (TLS_CONFIG_ELM327_SIMULATION == CFG_ON)
    // Check if we should simulate this command
    if (elm327_ctx.simulation_enabled && !is_at_command(cmd)) {
        // Simulate OBD-II response (non-AT commands)
        wm_log_info("Req (SIM): %s", cmd);

        // Update vehicle state for dynamic simulation
        elm327_sim_update_state();

        ret = elm327_sim_generate_response(cmd, response, max_len);

        if (ret > 0) {
            wm_log_info("Res (SIM): %s", response);
        } else {
            wm_log_info("Res (SIM): (empty/error)");
        }

        return ret;
    }
    // AT commands or simulation disabled - fall through to real hardware
#endif

    // Acquire mutex to serialize access to ELM327
    // This ensures only one command is in-flight at a time
    tls_os_mutex_acquire(elm327_ctx.cmd_mutex, 0);

    // Reset RX state
    elm327_ctx.rx_len = 0;
    elm327_ctx.response_ready = false;
    memset(elm327_ctx.rx_buffer, 0, sizeof(elm327_ctx.rx_buffer));

    // Flush any pending RX data
    tls_uart_read(TLS_UART_1, (u8*)elm327_ctx.rx_buffer,
                  ELM327_MAX_RESPONSE_LEN);
    elm327_ctx.rx_len = 0;

    // Send command (ELM327 expects \r terminator)
    cmd_len = strlen(cmd);

    // Log the command being sent
    wm_log_info("Req: %s", cmd);

    ret = tls_uart_write(TLS_UART_1, (char*)cmd, cmd_len);
    if (ret != WM_SUCCESS) {
        wm_log_error("Send failed");
        tls_os_mutex_release(elm327_ctx.cmd_mutex);
        return -3;
    }

    // Send carriage return if not already present
    if (cmd[cmd_len - 1] != '\r') {
        tls_uart_write(TLS_UART_1, "\r", 1);
    }

    // Wait for response with timeout
    err = tls_os_sem_acquire(elm327_ctx.response_sem, timeout_ms);
    if (err != TLS_OS_SUCCESS) {
        wm_log_error("Timeout waiting for response\n");
        tls_os_mutex_release(elm327_ctx.cmd_mutex);
        return -4;  // Timeout
    }

    // Copy response to user buffer
    if (elm327_ctx.rx_len > 0) {
        char *src = elm327_ctx.rx_buffer;
        int src_len = elm327_ctx.rx_len;

        // Remove echoed command if present at beginning (ECHO ON case)
        // Compare against command without trailing \r
        int cmd_cmp_len = cmd_len;
        if (cmd_cmp_len > 0 && cmd[cmd_cmp_len - 1] == '\r') {
            cmd_cmp_len--;
        }

        // Check if response starts with the command
        if (src_len >= cmd_cmp_len &&
            memcmp(src, cmd, cmd_cmp_len) == 0) {
            // Skip past the echoed command
            src += cmd_cmp_len;
            src_len -= cmd_cmp_len;
        }

        // Copy remaining response to user buffer
        if (src_len > 0) {
            int copy_len = (src_len < max_len) ? src_len : max_len - 1;
            memcpy(response, src, copy_len);
            response[copy_len] = '\0';

            // Log the response received
            wm_log_info("Res: %s", response);

            tls_os_mutex_release(elm327_ctx.cmd_mutex);
            return copy_len;
        }
    }

    // Log empty response
    wm_log_info("Res: (empty)");

    tls_os_mutex_release(elm327_ctx.cmd_mutex);
    return 0;  // Empty response
}

void elm327_deinit(void)
{
    if (!elm327_ctx.initialized)
        return;

    // Unregister callback
    tls_uart_rx_callback_register(TLS_UART_1, NULL);

    // Delete mutex
    if (elm327_ctx.cmd_mutex) {
        tls_os_mutex_delete(elm327_ctx.cmd_mutex);
        elm327_ctx.cmd_mutex = NULL;
    }

    // Delete semaphore
    if (elm327_ctx.response_sem) {
        tls_os_sem_delete(elm327_ctx.response_sem);
        elm327_ctx.response_sem = NULL;
    }

    elm327_ctx.initialized = false;
}

#if (TLS_CONFIG_ELM327_SIMULATION == CFG_ON)
void elm327_set_simulation_mode(bool enable)
{
    elm327_ctx.simulation_enabled = enable;
    wm_log_info("Simulation mode %s", enable ? "enabled" : "disabled");
}

bool elm327_is_simulation_enabled(void)
{
    return elm327_ctx.simulation_enabled;
}

void elm327_set_engine_state(bool running)
{
    elm327_sim_set_engine_state(running);
}
#endif
