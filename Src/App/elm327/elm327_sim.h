/**
 * @file    elm327_sim.h
 *
 * @brief   ELM327 OBD-II Simulator - Internal API
 * 
 * @author  castlebbs
 *
 * This module provides simulated OBD-II responses for testing without a vehicle.
 * AT commands are always passed through to real hardware.
 *
 * @note    This is an internal header, not exposed in public API
 */
#ifndef ELM327_SIM_H
#define ELM327_SIM_H

#include "wm_type_def.h"

/**
 * @brief          Initialize the ELM327 simulator
 *
 * @retval         None
 *
 * @note           Sets up initial vehicle state and internal data structures
 */
void elm327_sim_init(void);

/**
 * @brief          Generate simulated OBD-II response for a command
 *
 * @param[in]      cmd          OBD-II command string (e.g., "01 0C")
 * @param[out]     response     Buffer to store simulated response
 * @param[in]      max_len      Maximum length of response buffer
 *
 * @retval         >0           Number of bytes in response (success)
 * @retval         0            Empty response
 * @retval         -1           Command not supported (returns "NO DATA")
 *
 * @note           Simulates realistic responses with some dynamic behavior
 * @note           Common PIDs (RPM, speed, temp) have dynamic values
 */
int elm327_sim_generate_response(const char *cmd, char *response, int max_len);

/**
 * @brief          Update vehicle state for dynamic simulation
 *
 * @retval         None
 *
 * @note           Call periodically to simulate realistic vehicle behavior
 * @note           Updates RPM, speed, temperature, etc. over time
 */
void elm327_sim_update_state(void);

/**
 * @brief          Set vehicle engine state
 *
 * @param[in]      running      true = engine on, false = engine off
 *
 * @retval         None
 */
void elm327_sim_set_engine_state(bool running);

/**
 * @brief          Reset vehicle state to defaults
 *
 * @retval         None
 */
void elm327_sim_reset_state(void);

#endif // ELM327_SIM_H
