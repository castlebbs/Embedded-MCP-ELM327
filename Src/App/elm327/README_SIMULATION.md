# ELM327 OBD-II Simulator

## Overview

The ELM327 simulator provides simulated OBD-II responses for testing without a vehicle connection. This allows development and testing when the ELM327 is powered on but not connected to a vehicle's OBD-II port.

## Key Features

- **AT Commands**: Always passed through to real ELM327 hardware
- **OBD-II Commands**: Simulated responses when not connected to vehicle
- **Dynamic Values**: Realistic time-varying data for RPM, speed, temperature
- **Easy Toggle**: Enable/disable simulation at runtime or compile time

## Architecture

```
┌─────────────────────────────────────────┐
│   MCP Tool / Application Layer          │
│   (transparent - no changes needed)     │
└──────────────────┬──────────────────────┘
                   │
                   ↓
┌─────────────────────────────────────────┐
│   ELM327 Driver (elm327.c)              │
│   elm327_send_command()                 │
│                                         │
│   ┌─────────────────────────────────┐  │
│   │ Command Classifier               │  │
│   │ - AT command? → Real hardware    │  │
│   │ - OBD-II? → Simulator            │  │
│   └─────────────────────────────────┘  │
│                                         │
│   ┌──────────────┐  ┌─────────────┐   │
│   │ UART/HW      │  │ Simulator   │   │
│   │ (elm327.c)   │  │ (elm327_sim)│   │
│   └──────────────┘  └─────────────┘   │
└─────────────────────────────────────────┘
```

## Configuration

### Compile-Time Configuration

Edit `Include/wm_config.h`:

```c
/** ELM327 OBD-II **/
#define TLS_CONFIG_ELM327_SIMULATION    CFG_ON   // Enable simulator
// or
#define TLS_CONFIG_ELM327_SIMULATION    CFG_OFF  // Disable (production)
```

When `CFG_OFF`, simulation code is completely excluded from the build.

### Runtime Control

When compiled with simulation support, you can control it at runtime:

```c
#include "elm327.h"

// Enable simulation
elm327_set_simulation_mode(true);

// Disable simulation (use real hardware)
elm327_set_simulation_mode(false);

// Check status
if (elm327_is_simulation_enabled()) {
    // Currently simulating
}
```

## Supported PIDs

The simulator supports multiple OBD-II modes:

### Mode 01: Show Current Data

#### Static PIDs
- `01 00` - Supported PIDs 01-20
- `01 01` - Monitor status since DTCs cleared
- `01 03` - Fuel system status
- `01 06` - Short term fuel trim
- `01 07` - Long term fuel trim
- `01 0A` - Fuel pressure
- `01 0B` - Intake manifold pressure
- `01 0E` - Timing advance
- `01 0F` - Intake air temperature
- `01 13` - O2 sensors present
- `01 1C` - OBD standard
- `01 1F` - Run time since engine start
- `01 20` - Supported PIDs 21-40
- `01 21` - Distance with MIL on
- `01 33` - Barometric pressure
- `01 40` - Supported PIDs 41-60
- `01 42` - Control module voltage
- `01 51` - Fuel type

#### Dynamic PIDs (Time-Varying)
- `01 04` - Calculated engine load
- `01 05` - Engine coolant temperature
- `01 0C` - Engine RPM
- `01 0D` - Vehicle speed
- `01 10` - MAF air flow rate
- `01 11` - Throttle position
- `01 2F` - Fuel tank level

### Mode 03: Show Stored DTCs

- `03` - Request stored Diagnostic Trouble Codes
  - Returns 3 simulated DTCs:
    - `P0171` - System Too Lean (Bank 1)
    - `P0300` - Random/Multiple Cylinder Misfire Detected
    - `P0442` - EVAP System Leak Detected (small leak)

### Mode 04: Clear DTCs

- `04` - Clear Diagnostic Trouble Codes
  - Acknowledges clear command (DTCs remain in simulator for testing)

### Mode 07: Show Pending DTCs

- `07` - Request pending Diagnostic Trouble Codes
  - Returns 1 pending DTC:
    - `P0131` - O2 Sensor Circuit Low Voltage (Bank 1, Sensor 1)

### Mode 09: Request Vehicle Information

- `09 00` - Supported PIDs (returns available vehicle info PIDs)
- `09 02` - **Vehicle Identification Number (VIN)**
  - Returns: `1HGBH41JXMN109186` (Honda Accord example)
  - Format: 17 ASCII characters encoded as hex bytes
- `09 04` - **Calibration ID**
  - Returns: `CAL123456`
  - Identifies the ECU calibration version
- `09 0A` - **ECU Name**
  - Returns: `ECU_SIM_UNIT`
  - Human-readable ECU identification

## Usage Examples

### Basic Usage

```c
#include "elm327.h"

void test_elm327(void)
{
    char response[ELM327_MAX_RESPONSE_LEN];
    int ret;

    // Initialize ELM327 (simulation enabled by default if compiled in)
    elm327_init();

    // AT commands go to real hardware
    ret = elm327_send_command("ATZ", response, sizeof(response), 2000);
    // Real ELM327 will respond with version info

    // OBD-II commands are simulated
    ret = elm327_send_command("01 0C", response, sizeof(response), 2000);
    // Response: "41 0C 0F A0" (RPM data)
}
```

### Controlling Engine State

```c
// Start engine (affects RPM, temperature, etc.)
elm327_set_engine_state(true);

// Query RPM - will show idle RPM (~800)
elm327_send_command("01 0C", response, sizeof(response), 2000);

// Stop engine
elm327_set_engine_state(false);

// Query RPM - will show 0
elm327_send_command("01 0C", response, sizeof(response), 2000);
```

### Querying Vehicle Information

```c
#include "elm327.h"

void get_vehicle_info(void)
{
    char response[ELM327_MAX_RESPONSE_LEN];
    int ret;

    // Get VIN
    ret = elm327_send_command("09 02", response, sizeof(response), 2000);
    // Response: "49 02 01 31 48 47 42 48 34 31 4A 58 4D 4E 31 30 39 31 38 36"
    // Decodes to: "1HGBH41JXMN109186"

    // Get Calibration ID
    ret = elm327_send_command("09 04", response, sizeof(response), 2000);
    // Response: "49 04 01 43 41 4C 31 32 33 34 35 36"
    // Decodes to: "CAL123456"

    // Get ECU Name
    ret = elm327_send_command("09 0A", response, sizeof(response), 2000);
    // Response: "49 0A 01 45 43 55 5F 53 49 4D 5F 55 4E 49 54"
    // Decodes to: "ECU_SIM_UNIT"
}
```

### Testing MCP Integration

```bash
# With MCP server running and simulation enabled:

# AT command - goes to real ELM327
curl http://192.168.10.1/mcp -d '{"method":"diag/send_elm327_command","params":{"command":"ATZ"}}'

# OBD-II command - simulated response
curl http://192.168.10.1/mcp -d '{"method":"diag/send_elm327_command","params":{"command":"01 0C"}}'

# Get VIN - simulated response
curl http://192.168.10.1/mcp -d '{"method":"diag/send_elm327_command","params":{"command":"09 02"}}'
```

## Vehicle State Simulation

The simulator maintains internal state for realistic dynamic responses:

- **Engine Running**: Affects all dynamic PIDs
- **RPM**: Varies slightly at idle, increases with throttle
- **Coolant Temperature**: Gradually increases when engine running
- **Speed**: Varies based on throttle position
- **Throttle Position**: Simulated variations over time
- **MAF Rate**: Follows throttle position
- **Fuel Level**: Static (can be modified)

State updates happen automatically in `elm327_sim_update_state()` (called internally).

## Implementation Files

```
Src/App/elm327/
├── elm327.c              # Main driver with simulation integration
├── elm327_sim.c          # Simulation engine and data tables
├── elm327_sim.h          # Internal simulator API
├── Makefile              # Conditional compilation
└── README_SIMULATION.md  # This file

Include/App/
└── elm327.h              # Public API with simulation functions
```

## Adding New PIDs

To add support for additional PIDs, edit `elm327_sim.c`:

1. Add entry to `mode01_pid_table[]`:

```c
{"XX", "41 XX [data]", false},  // Static response
// or
{"XX", NULL, true},              // Dynamic response
```

2. For dynamic PIDs, add generator function:

```c
static int generate_custom_pid_response(char *response, int max_len)
{
    uint8_t value = /* calculate value */;
    return snprintf(response, max_len, "41 XX %02X", value);
}
```

3. Add case in `elm327_sim_generate_response()`:

```c
} else if (strcmp(pid, "XX") == 0) {
    len = generate_custom_pid_response(response, max_len);
```

## Disabling for Production

For production builds without simulation overhead:

1. Edit `Include/wm_config.h`:
   ```c
   #define TLS_CONFIG_ELM327_SIMULATION    CFG_OFF
   ```

2. Rebuild:
   ```bash
   cd Tools/GNU
   make clean
   make
   ```

The simulator code will be completely excluded from the binary.

## Logging

When simulation is active, log messages indicate simulated responses:

```
[ELM327/SIM] ELM327 Req (SIM): 01 0C
[ELM327/SIM] ELM327 Res (SIM): 41 0C 0F A0
```

Real hardware responses are logged without "(SIM)" marker:

```
[ELM327] ELM327 Req: ATZ
[ELM327] ELM327 Res: ELM327 v2.1
```
