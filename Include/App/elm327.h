/**
 * @file    elm327.h
 *
 * @brief   ELM327 OBD-II Interface Module
 *
 * This module provides a simple command-response interface for communicating
 * with an ELM327 chip over UART1. The ELM327 is connected at 38400 baud 8N1.
 */
#ifndef ELM327_H
#define ELM327_H

#include "wm_type_def.h"

#define ELM327_MAX_RESPONSE_LEN  512
#define ELM327_DEFAULT_TIMEOUT   2000  // 2 seconds

/**
 * @brief          Initialize ELM327 communication on UART1
 *
 * @retval         WM_SUCCESS    success
 * @retval         WM_FAILED     failed
 *
 * @note           Configures UART1 at 38400 baud, 8N1, no flow control
 */
int elm327_init(void);

/**
 * @brief          Send command to ELM327 and wait for response
 *
 * @param[in]      cmd          Command string to send (e.g., "ATZ", "01 0D")
 * @param[out]     response     Buffer to store response
 * @param[in]      max_len      Maximum length of response buffer
 * @param[in]      timeout_ms   Timeout in milliseconds
 *
 * @retval         >0           Number of bytes in response (success)
 * @retval         -1           Not initialized
 * @retval         -2           Invalid parameters
 * @retval         -3           UART send failed
 * @retval         -4           Timeout waiting for response
 *
 * @note           The function automatically appends '\r' if not present in cmd
 * @note           Response includes the '>' prompt at the end
 */
int elm327_send_command(const char *cmd, char *response,
                        int max_len, u32 timeout_ms);

/**
 * @brief          Cleanup ELM327 resources
 *
 * @retval         None
 *
 * @note           Unregisters callbacks and deletes semaphore
 */
void elm327_deinit(void);

#if (TLS_CONFIG_ELM327_SIMULATION == CFG_ON)
/**
 * @brief          Enable or disable simulation mode
 *
 * @retval         None
 *
 * @note           When simulation is enabled, OBD-II commands return simulated
 *                 responses. AT commands always go to real hardware.
 * @note           Only available when compiled with TLS_CONFIG_ELM327_SIMULATION
 */
void elm327_set_simulation_mode(bool enable);

/**
 * @brief          Check if simulation mode is enabled
 *
 * @retval         true         Simulation is enabled
 * @retval         false        Using real hardware
 *
 * @note           Only available when compiled with TLS_CONFIG_ELM327_SIMULATION
 */
bool elm327_is_simulation_enabled(void);

/**
 * @brief          Set simulated engine state (running/stopped)
 *
 * @param[in]      running      true = engine on, false = engine off
 *
 * @retval         None
 *
 * @note           Affects simulated RPM, temperature, and other dynamic values
 * @note           Only available when compiled with TLS_CONFIG_ELM327_SIMULATION
 */
void elm327_set_engine_state(bool running);
#endif

#endif // ELM327_H
