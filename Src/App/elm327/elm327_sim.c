/**
 * @file    elm327_sim.c
 *
 * @brief   ELM327 OBD-II Simulator Implementation
 * 
 * @author  castlebbs
 *
 * Provides simulated OBD-II responses for testing without a vehicle connection.
 * Supports common Mode 01 PIDs with both static and dynamic responses.
 *
 * Simulated Fault Codes (DTCs):
 * - Mode 03: Reports 3 stored DTCs:
 *   - P0171: System Too Lean (Bank 1)
 *   - P0300: Random/Multiple Cylinder Misfire Detected
 *   - P0442: EVAP System Leak Detected (small leak)
 * - Mode 07: Reports 1 pending DTC:
 *   - P0131: O2 Sensor Circuit Low Voltage (Bank 1, Sensor 1)
 * - Mode 04: Clear DTCs (acknowledged but DTCs remain in simulator)
 *
 * Vehicle Information (Mode 09):
 * - VIN: 1HGBH41JXMN109186 (Honda Accord example)
 * - Calibration ID: CAL123456
 * - ECU Name: ECU_SIM_UNIT
 *
 * MIL (Check Engine Light): ON with 3 DTCs stored
 * Distance traveled with MIL on: 75 km
 */

#define LOG_TAG "ELM327/SIM"

#include "elm327_sim.h"
#include "wm_log.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/******************************************************************************
 * Vehicle State (for dynamic responses)
 *****************************************************************************/
static struct {
    bool engine_running;
    uint16_t rpm;              // Current RPM (0-8000)
    uint8_t speed;             // Current speed in km/h (0-255)
    int8_t coolant_temp;       // Coolant temperature in °C (-40 to 215)
    uint8_t throttle_pos;      // Throttle position 0-100%
    uint16_t maf_rate;         // MAF sensor g/s (scaled)
    uint8_t fuel_level;        // Fuel level 0-100%
    uint32_t update_counter;   // For time-based variations
} vehicle_state;

/******************************************************************************
 * Static PID Response Tables
 *
 * Format: Mode 01 responses (show current data)
 * Command format: "01 XX" where XX is the PID
 * Response format: "41 XX [data bytes]"
 *****************************************************************************/

typedef struct {
    const char *pid;           // PID code (e.g., "00", "0C")
    const char *response;      // Static response (NULL = dynamic)
    bool is_dynamic;           // Generate response dynamically
} pid_entry_t;

static const pid_entry_t mode01_pid_table[] = {
    // PID 00: Supported PIDs 01-20
    {"00", "41 00 BE 3F B8 13", false},

    // PID 01: Monitor status since DTCs cleared
    // MIL on (bit 7=1), 3 DTCs stored (bits 0-6 = 0x03)
    {"01", "41 01 83 07 65 04", false},

    // PID 03: Fuel system status
    {"03", "41 03 02 00", false},  // Closed loop, using O2 sensor

    // PID 04: Calculated engine load (dynamic)
    {"04", NULL, true},

    // PID 05: Engine coolant temperature (dynamic)
    {"05", NULL, true},

    // PID 06: Short term fuel trim - Bank 1
    {"06", "41 06 80", false},  // 0% (centered)

    // PID 07: Long term fuel trim - Bank 1
    {"07", "41 07 80", false},  // 0% (centered)

    // PID 0A: Fuel pressure
    {"0A", "41 0A B4", false},  // 540 kPa

    // PID 0B: Intake manifold pressure
    {"0B", "41 0B 63", false},  // 99 kPa

    // PID 0C: Engine RPM (dynamic)
    {"0C", NULL, true},

    // PID 0D: Vehicle speed (dynamic)
    {"0D", NULL, true},

    // PID 0E: Timing advance
    {"0E", "41 0E 7C", false},  // 14 degrees before TDC

    // PID 0F: Intake air temperature
    {"0F", "41 0F 54", false},  // 44°C

    // PID 10: MAF air flow rate (dynamic)
    {"10", NULL, true},

    // PID 11: Throttle position (dynamic)
    {"11", NULL, true},

    // PID 13: O2 sensors present
    {"13", "41 13 03", false},

    // PID 1C: OBD standard
    {"1C", "41 1C 01", false},  // OBD-II (California ARB)

    // PID 1F: Run time since engine start
    {"1F", "41 1F 00 8C", false},  // 140 seconds

    // PID 20: Supported PIDs 21-40
    {"20", "41 20 80 01 80 01", false},

    // PID 21: Distance traveled with MIL on
    {"21", "41 21 00 4B", false},  // 75 km with MIL on

    // PID 2F: Fuel tank level (dynamic)
    {"2F", NULL, true},

    // PID 33: Barometric pressure
    {"33", "41 33 65", false},  // 101 kPa

    // PID 40: Supported PIDs 41-60
    {"40", "41 40 40 00 00 00", false},

    // PID 42: Control module voltage
    {"42", "41 42 32 E8", false},  // 13.05V

    // PID 51: Fuel Type
    {"51", "41 51 01", false},  // Gasoline
};

#define NUM_MODE01_PIDS (sizeof(mode01_pid_table) / sizeof(pid_entry_t))

/******************************************************************************
 * Mode 09 Vehicle Information
 *****************************************************************************/

// Simulated VIN: 5TDKRKEC7PS142916 (17 characters - Toyota Sienna example)
#define SIMULATED_VIN "5TDKRKEC7PS142916"

// Simulated Calibration ID
#define SIMULATED_CAL_ID "CAL123456"

// Simulated ECU Name
#define SIMULATED_ECU_NAME "ECU_SIM_UNIT"

/******************************************************************************
 * Helper Functions
 *****************************************************************************/

/**
 * @brief Normalize command string (remove spaces, convert to uppercase)
 */
static void normalize_command(const char *cmd, char *normalized, int max_len)
{
    int i = 0, j = 0;

    while (cmd[i] && j < max_len - 1) {
        char c = cmd[i++];

        // Skip spaces
        if (c == ' ')
            continue;

        // Convert to uppercase
        if (c >= 'a' && c <= 'z')
            c = c - 'a' + 'A';

        normalized[j++] = c;
    }
    normalized[j] = '\0';
}

/**
 * @brief Extract PID from normalized command (e.g., "010C" -> "0C")
 */
static bool extract_pid(const char *normalized_cmd, char *pid_out)
{
    int len = strlen(normalized_cmd);

    // Mode 01 commands: "01XX" where XX is PID
    if (len >= 4 && normalized_cmd[0] == '0' && normalized_cmd[1] == '1') {
        pid_out[0] = normalized_cmd[2];
        pid_out[1] = normalized_cmd[3];
        pid_out[2] = '\0';
        return true;
    }

    // Also support "01 XX" already normalized to "01XX"
    if (len == 4 && normalized_cmd[0] == '0' && normalized_cmd[1] == '1') {
        pid_out[0] = normalized_cmd[2];
        pid_out[1] = normalized_cmd[3];
        pid_out[2] = '\0';
        return true;
    }

    return false;
}

/**
 * @brief Generate dynamic RPM response based on vehicle state
 */
static int generate_rpm_response(char *response, int max_len)
{
    // Response format: "41 0C XX YY"
    // RPM = ((XX * 256) + YY) / 4
    uint16_t rpm_value = vehicle_state.rpm;
    uint16_t encoded = rpm_value * 4;  // Encode for OBD

    return snprintf(response, max_len, "41 0C %02X %02X",
                    (encoded >> 8) & 0xFF, encoded & 0xFF);
}

/**
 * @brief Generate dynamic speed response based on vehicle state
 */
static int generate_speed_response(char *response, int max_len)
{
    // Response format: "41 0D XX"
    // Speed in km/h = XX
    return snprintf(response, max_len, "41 0D %02X", vehicle_state.speed);
}

/**
 * @brief Generate dynamic coolant temperature response
 */
static int generate_coolant_temp_response(char *response, int max_len)
{
    // Response format: "41 05 XX"
    // Temperature = XX - 40 (in °C)
    uint8_t encoded = (uint8_t)(vehicle_state.coolant_temp + 40);
    return snprintf(response, max_len, "41 05 %02X", encoded);
}

/**
 * @brief Generate dynamic engine load response
 */
static int generate_engine_load_response(char *response, int max_len)
{
    // Response format: "41 04 XX"
    // Load = XX * 100 / 255 (percentage)
    // Estimate load from RPM and throttle
    uint8_t load = 0;

    if (vehicle_state.engine_running) {
        // Simple estimation: base on RPM and throttle
        load = (vehicle_state.throttle_pos * 2 + vehicle_state.rpm / 100) / 3;
        if (load > 100)
            load = 100;

        // Encode: percentage to 0-255 scale
        load = (load * 255) / 100;
    }

    return snprintf(response, max_len, "41 04 %02X", load);
}

/**
 * @brief Generate dynamic MAF response
 */
static int generate_maf_response(char *response, int max_len)
{
    // Response format: "41 10 XX YY"
    // MAF rate (grams/sec) = ((XX * 256) + YY) / 100
    uint16_t maf = vehicle_state.maf_rate;

    return snprintf(response, max_len, "41 10 %02X %02X",
                    (maf >> 8) & 0xFF, maf & 0xFF);
}

/**
 * @brief Generate dynamic throttle position response
 */
static int generate_throttle_response(char *response, int max_len)
{
    // Response format: "41 11 XX"
    // Throttle position = XX * 100 / 255 (percentage)
    uint8_t encoded = (vehicle_state.throttle_pos * 255) / 100;
    return snprintf(response, max_len, "41 11 %02X", encoded);
}

/**
 * @brief Generate dynamic fuel level response
 */
static int generate_fuel_level_response(char *response, int max_len)
{
    // Response format: "41 2F XX"
    // Fuel level = XX * 100 / 255 (percentage)
    uint8_t encoded = (vehicle_state.fuel_level * 255) / 100;
    return snprintf(response, max_len, "41 2F %02X", encoded);
}

/**
 * @brief Generate Mode 09 PID 00 response (supported PIDs)
 */
static int generate_mode09_supported_pids(char *response, int max_len)
{
    // PIDs 02, 04, 0A supported
    // Bit 5 (02), Bit 3 (04), Bit 13 (0A)
    return snprintf(response, max_len, "49 00 54 40 00 00");
}

/**
 * @brief Generate Mode 09 PID 02 response (VIN)
 *
 * VIN is 17 characters, response format:
 * 49 02 01 [ASCII bytes for VIN]
 *
 * The response includes:
 * - 49: Mode 09 response
 * - 02: PID 02 (VIN)
 * - 01: Number of data items (always 1 for VIN)
 * - Next bytes: ASCII values of VIN characters
 */
static int generate_vin_response(char *response, int max_len)
{
    const char *vin = SIMULATED_VIN;
    int vin_len = strlen(vin);
    char *ptr = response;
    int remaining = max_len;
    int written;

    // Start with "49 02 01"
    written = snprintf(ptr, remaining, "49 02 01");
    if (written >= remaining) return written;
    ptr += written;
    remaining -= written;

    // Add each VIN character as hex ASCII value
    for (int i = 0; i < vin_len && remaining > 0; i++) {
        written = snprintf(ptr, remaining, " %02X", (uint8_t)vin[i]);
        if (written >= remaining) break;
        ptr += written;
        remaining -= written;
    }

    return (int)(ptr - response);
}

/**
 * @brief Generate Mode 09 PID 04 response (Calibration ID)
 */
static int generate_calibration_id_response(char *response, int max_len)
{
    const char *cal_id = SIMULATED_CAL_ID;
    int cal_len = strlen(cal_id);
    char *ptr = response;
    int remaining = max_len;
    int written;

    // Start with "49 04 01"
    written = snprintf(ptr, remaining, "49 04 01");
    if (written >= remaining) return written;
    ptr += written;
    remaining -= written;

    // Add each character as hex ASCII value
    for (int i = 0; i < cal_len && remaining > 0; i++) {
        written = snprintf(ptr, remaining, " %02X", (uint8_t)cal_id[i]);
        if (written >= remaining) break;
        ptr += written;
        remaining -= written;
    }

    return (int)(ptr - response);
}

/**
 * @brief Generate Mode 09 PID 0A response (ECU Name)
 */
static int generate_ecu_name_response(char *response, int max_len)
{
    const char *ecu_name = SIMULATED_ECU_NAME;
    int ecu_len = strlen(ecu_name);
    char *ptr = response;
    int remaining = max_len;
    int written;

    // Start with "49 0A 01"
    written = snprintf(ptr, remaining, "49 0A 01");
    if (written >= remaining) return written;
    ptr += written;
    remaining -= written;

    // Add each character as hex ASCII value
    for (int i = 0; i < ecu_len && remaining > 0; i++) {
        written = snprintf(ptr, remaining, " %02X", (uint8_t)ecu_name[i]);
        if (written >= remaining) break;
        ptr += written;
        remaining -= written;
    }

    return (int)(ptr - response);
}

/******************************************************************************
 * Public API Implementation
 *****************************************************************************/

void elm327_sim_init(void)
{
    wm_log_info("Initializing ELM327 simulator");

    // Initialize vehicle state to realistic idle values
    memset(&vehicle_state, 0, sizeof(vehicle_state));

    vehicle_state.engine_running = true;   // Engine on for simulation
    vehicle_state.rpm = 800;               // Idle RPM
    vehicle_state.speed = 0;
    vehicle_state.coolant_temp = 20;       // 20°C ambient
    vehicle_state.throttle_pos = 0;
    vehicle_state.maf_rate = 250;          // 2.5 g/s idle
    vehicle_state.fuel_level = 75;         // 75% fuel
    vehicle_state.update_counter = 0;
}

void elm327_sim_reset_state(void)
{
    elm327_sim_init();
}

void elm327_sim_set_engine_state(bool running)
{
    vehicle_state.engine_running = running;

    if (running) {
        vehicle_state.rpm = 800;  // Idle
        vehicle_state.coolant_temp = 20;
        wm_log_info("Simulator: Engine started");
    } else {
        vehicle_state.rpm = 0;
        vehicle_state.speed = 0;
        vehicle_state.throttle_pos = 0;
        wm_log_info("Simulator: Engine stopped");
    }
}

void elm327_sim_update_state(void)
{
    vehicle_state.update_counter++;

    if (!vehicle_state.engine_running)
        return;

    // Simulate realistic variations over time
    // Add small random-like variations based on counter

    // RPM varies slightly at idle
    vehicle_state.rpm = 800 + ((vehicle_state.update_counter * 7) % 100) - 50;

    // Coolant temp gradually increases when engine running
    if (vehicle_state.coolant_temp < 90) {
        if (vehicle_state.update_counter % 10 == 0)
            vehicle_state.coolant_temp++;
    }

    // Simulate some throttle/speed variation (very simple)
    if (vehicle_state.update_counter % 50 == 0) {
        vehicle_state.throttle_pos = (vehicle_state.update_counter / 5) % 30;
        vehicle_state.speed = vehicle_state.throttle_pos * 2;
    }

    // MAF follows throttle roughly
    vehicle_state.maf_rate = 250 + (vehicle_state.throttle_pos * 5);
}

int elm327_sim_generate_response(const char *cmd, char *response, int max_len)
{
    char normalized[32];
    char pid[4];
    int i;

    if (!cmd || !response || max_len <= 0)
        return -1;

    // Normalize command (remove spaces, uppercase)
    normalize_command(cmd, normalized, sizeof(normalized));

    // Check for Mode 03 (Read DTCs)
    if (strcmp(normalized, "03") == 0) {
        // Return 3 simulated DTCs:
        // P0171 - System Too Lean (Bank 1)
        // P0300 - Random/Multiple Cylinder Misfire Detected
        // P0442 - EVAP System Leak Detected (small leak)
        snprintf(response, max_len, "43 01 71 03 00 04 42");
        return strlen(response);
    }

    // Check for Mode 07 (Read pending DTCs)
    if (strcmp(normalized, "07") == 0) {
        // Return 1 pending DTC:
        // P0131 - O2 Sensor Circuit Low Voltage (Bank 1, Sensor 1)
        snprintf(response, max_len, "47 01 01 31");
        return strlen(response);
    }

    // Check for Mode 04 (Clear DTCs)
    if (strcmp(normalized, "04") == 0) {
        snprintf(response, max_len, "44");
        return strlen(response);
    }

    // Check for Mode 09 (Vehicle Information)
    if (strlen(normalized) >= 4 && normalized[0] == '0' && normalized[1] == '9') {
        // Extract PID from Mode 09 command
        char mode09_pid[4];
        mode09_pid[0] = normalized[2];
        mode09_pid[1] = normalized[3];
        mode09_pid[2] = '\0';

        if (strcmp(mode09_pid, "00") == 0) {
            // Supported PIDs
            return generate_mode09_supported_pids(response, max_len);
        } else if (strcmp(mode09_pid, "02") == 0) {
            // VIN
            return generate_vin_response(response, max_len);
        } else if (strcmp(mode09_pid, "04") == 0) {
            // Calibration ID
            return generate_calibration_id_response(response, max_len);
        } else if (strcmp(mode09_pid, "0A") == 0) {
            // ECU Name
            return generate_ecu_name_response(response, max_len);
        } else {
            // Unsupported Mode 09 PID
            snprintf(response, max_len, "NO DATA");
            return strlen(response);
        }
    }

    // Extract PID for Mode 01
    if (!extract_pid(normalized, pid)) {
        // Unsupported command format
        snprintf(response, max_len, "NO DATA");
        return strlen(response);
    }

    // Search PID table
    for (i = 0; i < NUM_MODE01_PIDS; i++) {
        if (strcmp(mode01_pid_table[i].pid, pid) == 0) {
            // Found matching PID
            if (mode01_pid_table[i].is_dynamic) {
                // Generate dynamic response
                int len = 0;

                if (strcmp(pid, "0C") == 0) {
                    len = generate_rpm_response(response, max_len);
                } else if (strcmp(pid, "0D") == 0) {
                    len = generate_speed_response(response, max_len);
                } else if (strcmp(pid, "05") == 0) {
                    len = generate_coolant_temp_response(response, max_len);
                } else if (strcmp(pid, "04") == 0) {
                    len = generate_engine_load_response(response, max_len);
                } else if (strcmp(pid, "10") == 0) {
                    len = generate_maf_response(response, max_len);
                } else if (strcmp(pid, "11") == 0) {
                    len = generate_throttle_response(response, max_len);
                } else if (strcmp(pid, "2F") == 0) {
                    len = generate_fuel_level_response(response, max_len);
                } else {
                    // Unknown dynamic PID - shouldn't happen
                    snprintf(response, max_len, "NO DATA");
                    len = strlen(response);
                }

                return len;
            } else {
                // Return static response
                snprintf(response, max_len, "%s", mode01_pid_table[i].response);
                return strlen(response);
            }
        }
    }

    // PID not found in table - return NO DATA
    snprintf(response, max_len, "NO DATA");
    return strlen(response);
}

