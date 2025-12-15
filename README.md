# W600 Embedded OBD2 MCP Server

An embedded Model Context Protocol (MCP) server implementation for the W600 WiFi SoC, providing vehicle diagnostics capabilities through ELM327 OBD-II interface over HTTP.

> The MCP implementation can be easily ported to other MCUs running FreeRTOS. There is also a lwIP Raw API implementation of the MCP server (mcp_server_rawip.c), which can run on bare metal without an OS if you have this need.

## Hackathon

This was created as part of our submission for the Anthropic Gradio MCP's 1st Birthday hackathon: https://huggingface.co/spaces/MCP-1st-Birthday/Vehicle-Diagnostic-Assistant

This repository covers MCP Server. The AI Agent, which we also developed as part of this hackathon is accessible here: [https://github.com/castlebbs/Embedded-MCP-ELM327](https://github.com/castlebbs/Vehicle-Diagnostic-Assistant)

## Overview

This project implements an MCP server that runs directly on the W600 microcontroller. It also provides a ELM327 Driver, enabling vehicle diagnostic communication through the ELM327 OBD-II protocol. The server exposes MCP tools over HTTP, allowing AI assistants and other clients to query vehicle data, read diagnostic trouble codes (DTCs), and perform OBD-II operations wirelessly.

In order for an AI agent to diagnose a vehicle, we needed to create a MCP server, which can send commands via the vehicle's OBD-II port. The project implements a custom firmware running a MCP server, installed on an inexpensive OBD-II scanner (dongle).

> **Disclaimer**: We did this just for fun, just for the technical challenge and for the learning opportunity. We don't recommend letting an AI agent control your car directly without more controls.

## Features

- **MCP Server Implementation**: MCP HTTP Streamable transport (version 2025-06-18), JSON-RPC 2.0 based MCP server running on W600
- **ELM327 Support**: Complete ELM327 OBD-II command interface with UART communication
- **OBD-II Simulation**: Built-in simulator for testing without vehicle connection
- **WiFi Connectivity**: Connect via WiFi access point or station mode
- **HTTP Interface**: RESTful HTTP endpoint for MCP communication
- **OTA Updates**: Over-the-air firmware update capability
- **Logging**: Non-blocking UDP syslog logging for remote monitoring

## Hardware Background

### OBD-II Dongle Architecture

The inexpensive OBD-II dongles available online generally support Bluetooth or WiFi. These are dongles which you connect to your vehicle's OBD port. You generally use a mobile app connecting to the dongle (via Bluetooth or WiFi) to run diagnostics.

These devices typically have two MCUs:

1. **MCU to communicate with the OBD-II port** of the vehicle (ELM327)
2. **MCU to manage Wi-Fi or Bluetooth connection** with client applications

This project replaces the firmware of the second MCU to directly implement the MCP protocol, allowing AI agents to communicate directly with the dongle without any intermediary.

### Hardware Identification

The specific device used was a "OBD II Car Diagnostic Tool Auto Scanner Code Reader WiFi" from Amazon. The Wi-Fi MCU was identified as a **WinnerMicro W600-B800** processor (not the initially expected ESP8266).

> There is limited information about the [W600-B800](https://www.winnermicro.com/en/html/1/156/158/497.html), but there is a SDK available. The SDK uses FreeRTOS/lwIP and includes code examples. The WinnerMicro SDK just worked - the instructions to set up the toolchain were successful, and while documentation is limited, familiarity with FreeRTOS/lwIP made development straightforward.

### Firmware Upload

Firmware was uploaded by connecting to PCB test pads (identified from [this page](https://www.elektroda.com/rtvforum/topic4087544.html)):

- Programmer UART connected to W600 UART0, 115200 8N1 via needles on test pads
- With minicom, switch to firmware upload mode during SECBOOT
- In upload mode, upload the firmware with the xmodem protocol
- [WinnerMicro Instructions](https://www.winnermicro.com/en/upload/1/editor/1559640549261.pdf)

> **Disclaimer**: To be clear, this is just a fun project. Reprogramming your OBD-II dongle is not the best approach for production use. You will likely lose your warranty, and there is a high chance you could damage and/or brick your device, or worse, your car!

## Hardware Requirements

- W600 WiFi SoC development board (or compatible OBD-II dongle with W600)
- ELM327 OBD-II interface module (UART-based)
- Vehicle with OBD-II port (for actual diagnostics)
- USB-to-Serial adapter (for programming and debugging)

## Software Requirements

- W600 SDK (required)
- GNU ARM toolchain
- Serial terminal software (for debugging)

## Firmware Development Approach

### 1. Minimal Firmware to Support Over-the-Air (OTA) Updates

Placing probes on the test pads to upload firmware or access logs was not ideal. The first goal was to create a minimal firmware which would:

1. Connect the device to a Wi-Fi network (STA mode + DHCP)
2. Automatically check if a firmware was available at a specific URL, and if available, proceed to OTA (Over The Air update)
3. Send logs via UDP syslog

Items #1 and #2 were straightforward - there are demos available in the SDK. These are implemented at the beginning of `App/main.c`.

For #3, there is no support for network logging in the SDK. Therefore the existing logging library was modified to add support for non-blocking UDP syslog. The changes were made in: `Src/App/easylogger/port/elog_port.c` and `Include/wm_log.h`.

At this point, firmware updates became easy (OTA) and remote monitoring was possible.

### 2. ELM327 Driver

The next step was to create an ELM327 driver for the W600 to communicate with the ELM327 chip to send instructions (AT commands, OBD-II commands) and retrieve responses. A simulation mode was also implemented for when the device is powered but not connected to a vehicle. In this case, AT commands are sent to the hardware, but OBD-II commands are answered by the simulator.

> Before erasing the original firmware, the serial lines between the W600 and the ELM327 were probed and the communication was recorded. This was in line with the [ELM327 documentation](https://cdn.sparkfun.com/assets/learn_tutorials/8/3/ELM327DS.pdf). You don't want to be in a situation where you don't know how your MCUs or peripherals communicate and you don't have the original firmware.

**UART Connection:** UART1 from W600 connected to EUSART1 (First UART) on the ELM327, 38400 8N1.

**ELM327 driver location:** `Src/App/elm327/elm327.c`

#### ELM327 API created

| Function                                       | Purpose                       | Key Return Values                                                            |
| ---------------------------------------------- | ----------------------------- | ---------------------------------------------------------------------------- |
| `elm327_init()`                                | Initialize UART1 @ 38400 baud | `WM_SUCCESS` / `WM_FAILED`                                                   |
| `elm327_send_command(cmd, resp, len, timeout)` | Send OBD-II command           | `>0` bytes, `-1` not init, `-2` invalid params, `-3` UART fail, `-4` timeout |
| `elm327_deinit()`                              | Cleanup resources             | void                                                                         |

#### Simulation API (optional)

Available when compiled with `TLS_CONFIG_ELM327_SIMULATION`.

| Function                             | Purpose                        | Returns          |
| ------------------------------------ | ------------------------------ | ---------------- |
| `elm327_set_simulation_mode(enable)` | Enable/disable simulation mode | void             |
| `elm327_is_simulation_enabled()`     | Check if simulation is active  | `true` / `false` |
| `elm327_set_engine_state(running)`   | Set simulated engine state     | void             |

**Simulation Notes:**

- When enabled, OBD-II commands return simulated responses
- AT commands always go to real hardware
- Engine state affects simulated RPM, temperature, and other dynamic values

#### ELM327 Configuration

- **UART:** UART1, 38400 baud, 8N1, no flow control
- **Max response:** 512 bytes (`ELM327_MAX_RESPONSE_LEN`)
- **Default timeout:** 2000ms (`ELM327_DEFAULT_TIMEOUT`)

The SDK defines two UART operation modes (interrupt and polling) in its API, but the actual implementation only supports interrupt mode. The polling mode enum exists but the corresponding code path is commented out (see `Platform/Drivers/uart/wm_uart.c:376`). Interrupts are always enabled regardless of the mode parameter. For the retrieval of ELM327 responses, the interrupt-driven RX callback is used, and the end of the response is signaled via a FreeRTOS semaphore.

### 3. MCP Server Architecture

The MCP server is the main part of this project. It mostly complies with the MCP HTTP Streamable transport (version 2025-06-18):
https://modelcontextprotocol.io/specification/2025-06-18/basic/transports

```
┌──────────────────────────────────────────────────────────────────────────────────────┐
│                                        MCP Client                                    │
│                      (AI agent, Gradio, Claude Code, etc.)                           │
└────────────────────────────────────────┬─────────────────────────────────────────────┘
                                         │
                                         │ HTTP POST /mcp
                                         │ (JSON-RPC over HTTP)
                                         │
                                         ▼
┌──────────────────────────────────────────────────────────────────────────────────────┐
│                                     W600 WiFi SoC                                    │
│                                                                                      │
│ ┌─────────────────────────────────────────────────────────────────────────────────┐  │
│ │                            MCP Server Orchestrator                              │  │
│ │                                                                                 │  │
│ │  • TCP connection management (lwIP)                                             │  │
│ │  • Request buffering & reassembly                                               │  │
│ │  • Coordinate HTTP, JSON-RPC, and method layers                                 │  │
│ │  • Response lifecycle management                                                │  │
│ │                                                                                 │  │
│ │                            (mcp_server.c - Port 80)                             │  │
│ └─────────────┬────────────────────────────┬────────────────────────┬─────────────┘  │
│               │                            │                        │                │
│               │                            │                        │                │
│   ┌───────────▼──────────┐   ┌─────────────▼──────────┐   ┌─────────▼────────────┐   │
│   │                      │   │                        │   │                      │   │
│   │   HTTP Protocol      │   │    JSON-RPC Parser/    │   │   MCP Method Router  │   │
│   │      Handler         │   │        Builder         │   │                      │   │
│   │                      │   │                        │   │                      │   │
│   │  • Parse HTTP        │   │  • Parse JSON-RPC      │   │  • initialize        │   │
│   │    requests          │   │    messages            │   │  • tools/list        │   │
│   │  • Build HTTP        │   │  • Build success       │   │  • tools/call        │   │
│   │    responses         │   │    responses           │   │                      │   │
│   │  • Validate          │   │  • Build error         │   │  Dispatches to       │   │
│   │    headers           │   │    responses           │   │  tool handlers       │   │
│   │  • Status codes      │   │  • JSON-RPC 2.0        │   │                      │   │
│   │                      │   │    compliance          │   │  (mcp_methods.c)     │   │
│   │  (mcp_http.c)        │   │                        │   │                      │   │
│   │                      │   │  (mcp_jsonrpc.c)       │   │                      │   │
│   └──────────────────────┘   └────────────────────────┘   └─────────┬────────────┘   │
│                                                                     │                │
│                                                                     │                │
│   ┌─────────────────────────────────────────────────────────────────▼─────────────┐  │
│   │                              Tool Handlers                                    │  │
│   │                                                                               │  │
│   │    ┌───────────────────────────────┐     ┌────────────────────────────────┐   │  │
│   │    │                               │     │                                │   │  │
│   │    │         status                │     │      send_elm327_command       │   │  │
│   │    │                               │     │                                │   │  │
│   │    │  • IP address                 │     │  • Send AT commands            │   │  │
│   │    │  • Network info               │     │  • Send OBD-II PIDs            │   │  │
│   │    │  • System uptime              │     │  • Read responses              │   │  │
│   │    │  • Memory usage               │     │  • Format results              │   │  │
│   │    │                               │     │                                │   │  │
│   │    └───────────────────────────────┘     └─────────────┬──────────────────┘   │  │
│   │                                                        │                      │  │
│   │                           (mcp_tools.c)                │                      │  │
│   └────────────────────────────────────────────────────────┼──────────────────────┘  │
│                                                            │                         │
│                                                            │                         │
│   ┌────────────────────────────────────────────────────────▼──────────────────────┐  │
│   │                                ELM327 Driver                                  │  │
│   │                                                                               │  │
│   │  • UART1 communication @ 38400 baud                                           │  │
│   │  • AT command protocol                                                        │  │
│   │  • OBD-II PID queries                                                         │  │
│   │  • 2-second default timeout                                                   │  │
│   │  • Response parsing                                                           │  │
│   │                                                                               │  │
│   │                              (elm327.c)                                       │  │
│   └─────────────────────────────────────────┬─────────────────────────────────────┘  │
│                                             │                                        │
│                                             ▼                                        │
│                                   ┌──────────────────┐                               │
│                                   │   ELM327 Chip    │                               │
│                                   │   (UART1)        │                               │
│                                   └────────┬─────────┘                               │
└────────────────────────────────────────────┼─────────────────────────────────────────┘
                                             │
                                             │
                                             ▼
                                   ┌──────────────────┐
                                   │  Vehicle OBD-II  │
                                   │      Port        │
                                   └──────────────────┘
```

The firmware implements a complete MCP server stack directly on the W600 microcontroller, enabling AI agents to communicate with vehicle diagnostics hardware without any intermediary services or bridge software.

#### MCP Server Orchestrator

**Implementation:** `mcp_server.c`

The orchestrator is the foundation layer that manages all network operations using lwIP's socket API. (callback-based TCP API is also supported in mcp_server_rawip.c). It listens on port 80, handles incoming connections, buffers and reassembles HTTP requests that may arrive in multiple TCP packets, and coordinates the request-response lifecycle across the protocol stack. With the RAW API, The server operates through lwIP callbacks (accept, receive, error) invoked by the TCP/IP thread, allowing it to efficiently manage multiple concurrent client connections without requiring a dedicated task.

The orchestrator directly invokes three parallel layers to handle different aspects of the protocol:

- **HTTP Protocol Handler** (`mcp_http.c`) for HTTP parsing and response building
- **JSON-RPC Parser/Builder** (`mcp_jsonrpc.c`) for JSON-RPC message handling
- **MCP Method Router** (`mcp_methods.c`) for method dispatch

This design provides clear separation of concerns while keeping the orchestration logic centralized in `mcp_server.c`.

#### HTTP Protocol Handler

**Implementation:** `mcp_http.c`

This module implements HTTP protocol parsing and response generation. It extracts HTTP methods, paths, headers, and body content from raw TCP data, validates required headers (like Content-Type and Content-Length), and constructs properly formatted HTTP responses with appropriate status codes and headers. The handler is designed to work within the memory constraints of an embedded system and is called directly by the orchestrator.

#### JSON-RPC Parser/Builder

**Implementation:** `mcp_jsonrpc.c`

The MCP protocol uses JSON-RPC 2.0 as its message format. This component provides parsing and building functions for JSON-RPC messages. It parses incoming JSON-RPC requests, validates the structure (checking for required fields like "jsonrpc", "method", and "id"), and packages responses back into valid JSON-RPC format with proper error handling. Note that this module only handles message formatting - the actual method routing is performed by the MCP Method Router.

#### MCP Method Router

**Implementation:** `mcp_methods.c`

This module implements the core MCP protocol methods defined in the specification. It handles the "initialize" handshake that establishes the MCP session, responds to "tools/list" requests with available diagnostic tools, and processes "tools/call" invocations that execute specific diagnostic operations. The router is called directly by the orchestrator and maintains protocol compliance while adapting the MCP specification to the embedded environment.

#### Tool Handlers

**Implementation:** `mcp_tools.c`

The actual diagnostic capabilities are implemented as MCP tools. The "status" tool reports device health information including IP address, network connectivity, uptime, and available memory. The "send_elm327_command" tool is the primary diagnostic interface, allowing AI agents to send both AT commands (for ELM327 configuration) and OBD-II PIDs (for vehicle data) and receive responses. These tools translate high-level MCP tool calls into low-level hardware operations.

#### ELM327 Driver Layer

**Implementation:** `elm327.c`

This driver communicates with the ELM327 chip over UART1 at 38400 baud, implementing the ELM327 command-response protocol with proper timeout handling and response parsing. It includes an optional simulation mode (enabled at compile time) that generates realistic vehicle responses when the device is powered but not connected to a vehicle, facilitating development and testing without requiring an actual car.

#### Hardware Interface

At the bottom of the stack, the firmware interfaces with the physical ELM327 chip, which in turn communicates with the vehicle's OBD-II port using standard automotive protocols (CAN, J1850, ISO 9141, etc.). This hardware layer translates between the UART-based ELM327 protocol and the vehicle's native diagnostic bus.

## Installation

### 1. Install W600 SDK

Download and install the W600 SDK from the official WinnerMicro website or GitHub repository. Follow the SDK installation instructions for your operating system.

### 2. Copy Project Files

Copy the files from this repository into the corresponding folders in your W600 SDK installation:

- **`App/`** folder contents → Copy to `{W600_SDK}/App/`

  - `main.c` - Main application entry point
  - `wm_app_config.h` - Application configuration
  - `wifi_credentials.h.template` - WiFi credentials template

- **`Src/App/`** folder contents → Copy to `{W600_SDK}/Src/App/`
  - `easylogger/` - Logging library
  - `elm327/` - ELM327 driver and simulator
  - `mcp/` - MCP server implementation

### 3. Configure WiFi Credentials

1. Copy the template file:

   ```bash
   cp App/wifi_credentials.h.template App/wifi_credentials.h
   ```

2. Edit `App/wifi_credentials.h` and add your WiFi credentials:

   ```c
   #define WIFI_SSID "your_ssid"
   #define WIFI_PASSWORD "your_password"
   ```

   **Note**: `wifi_credentials.h` is gitignored to protect your credentials.

### 4. Configure Application Settings

Edit `App/wm_app_config.h` to configure:

- **Firmware Update Server**: Set `FIRMWARE_SERVER` URL for OTA updates
- **MCP Server Port**: Default is port 80
- **ELM327 Settings**: UART configuration for ELM327 communication

### 5. Build the Project

Navigate to the W600 SDK build directory and compile:

```bash
cd {W600_SDK}/Tools/GNU
make clean
make
```

This will generate the firmware image in the `Bin/` directory.

### 6. Flash the Firmware

Flash the compiled firmware to your W600 board using the W600 flash tool:

```bash
# Example using wm_tool (adjust COM port as needed)
wm_tool -c COM3 -ds 1M -dl {W600_SDK}/Bin/W600.fls
```

## Configuration

### ELM327 Simulation Mode

The project includes an OBD-II simulator for testing without a vehicle. To configure:

Edit `Include/wm_config.h` in the W600 SDK:

```c
/** ELM327 OBD-II **/
#define TLS_CONFIG_ELM327_SIMULATION    CFG_ON   // Enable simulator
// or
#define TLS_CONFIG_ELM327_SIMULATION    CFG_OFF  // Disable (use real ELM327)
```

See `Src/App/elm327/README_SIMULATION.md` for detailed simulation documentation.

### Network Configuration

The device can be configured for:

- **Station Mode**: Connect to existing WiFi network (default)
- **AP Mode**: Create its own access point

Configure in `App/main.c` by modifying the WiFi initialization code.

## Usage

### Starting the Server

1. Power on the W600 board
2. The device will connect to WiFi using configured credentials
3. Monitor serial output for the assigned IP address
4. MCP server starts automatically on port 80

### Accessing the MCP Server

The MCP server accepts JSON-RPC 2.0 requests at:

```
http://{device_ip}/mcp
```

### Example MCP Requests

#### Get System Status

```bash
curl -X POST http://192.168.1.100/mcp \
  -H "Content-Type: application/json" \
  -d '{
    "jsonrpc": "2.0",
    "method": "tools/call",
    "params": {
      "name": "status"
    },
    "id": 1
  }'
```

Response includes: IP address, uptime, free memory, WiFi RSSI, and ELM327 status.

#### Send ELM327 Command

```bash
curl -X POST http://192.168.1.100/mcp \
  -H "Content-Type: application/json" \
  -d '{
    "jsonrpc": "2.0",
    "method": "tools/call",
    "params": {
      "name": "send_elm327_command",
      "arguments": {
        "command": "01 0C"
      }
    },
    "id": 2
  }'
```

#### Get Vehicle Speed

```bash
curl -X POST http://192.168.1.100/mcp \
  -H "Content-Type: application/json" \
  -d '{
    "jsonrpc": "2.0",
    "method": "tools/call",
    "params": {
      "name": "send_elm327_command",
      "arguments": {
        "command": "01 0D"
      }
    },
    "id": 3
  }'
```

#### Read Diagnostic Trouble Codes

```bash
curl -X POST http://192.168.1.100/mcp \
  -H "Content-Type: application/json" \
  -d '{
    "jsonrpc": "2.0",
    "method": "tools/call",
    "params": {
      "name": "send_elm327_command",
      "arguments": {
        "command": "03"
      }
    },
    "id": 4
  }'
```

#### Get Historical OBD-II Data

```bash
curl -X POST http://192.168.1.100/mcp \
  -H "Content-Type: application/json" \
  -d '{
    "jsonrpc": "2.0",
    "method": "tools/call",
    "params": {
      "name": "get_elm327_history",
      "arguments": {
        "count": 50
      }
    },
    "id": 5
  }'
```

Returns historical log of RPM, speed, and coolant temperature. Omit `count` or set to 0 for all records.

## Project Structure

```
W600-embedded-OBD2/
├── App/
│   ├── main.c                          # Main application entry point
│   ├── wm_app_config.h                 # Application configuration
│   └── wifi_credentials.h.template     # WiFi credentials template
│
├── Src/App/
│   ├── easylogger/                     # Logging library
│   │   ├── inc/                        # Header files
│   │   ├── port/                       # W600 port implementation
│   │   └── src/                        # Logger source code
│   │
│   ├── elm327/                         # ELM327 OBD-II driver
│   │   ├── elm327.c                    # Main driver with simulation
│   │   ├── elm327_sim.c                # OBD-II simulator
│   │   ├── elm327_sim.h                # Simulator header
│   │   ├── elm327_history.c            # Command history
│   │   └── README_SIMULATION.md        # Simulation documentation
│   │
│   └── mcp/                            # MCP server implementation
│       ├── mcp_server.c                # Main server logic
│       ├── mcp_http.c                  # HTTP request handling
│       ├── mcp_jsonrpc.c               # JSON-RPC protocol
│       ├── mcp_methods.c               # MCP method handlers
│       ├── mcp_tools.c                 # MCP tool definitions
│       └── mcp_stream.c                # Stream utilities
│
├── LICENSE
└── README.md                           # This file
```

## Available MCP Tools

The server exposes the following MCP tools:

### 1. `status`

Get system status information including network, hardware, and ELM327 status.

- **Parameters**: None
- **Returns**: JSON object with:
  - `ip_address` - Device IP address
  - `uptime_seconds` - System uptime in seconds
  - `free_memory_bytes` - Available heap memory
  - `wifi_rssi_dbm` - WiFi signal strength (dBm)
  - `elm327_status` - ELM327 connection status

### 2. `send_elm327_command`

Send a command to the ELM327 OBD-II adapter and receive the response.

- **Parameters**:
  - `command` (string, required) - ELM327 command to send (e.g., "ATZ", "01 0C", "03")
- **Returns**: Text response from ELM327 adapter
- **Example commands**:
  - `"ATZ"` - Reset ELM327
  - `"01 0C"` - Get engine RPM
  - `"01 0D"` - Get vehicle speed
  - `"03"` - Read stored DTCs

### 3. `get_elm327_history`

Retrieve historical log of OBD-II data (RPM, speed, coolant temperature) with streaming support.

- **Parameters**:
  - `count` (number, optional) - Number of most recent records to retrieve
    - Default: 100
    - Set to 0 for all available records
- **Returns**: Array of historical data entries, each containing:
  - `seq` - Sequence number
  - `time` - Timestamp in seconds
  - `rpm` - Engine RPM
  - `speed` - Vehicle speed (km/h)
  - `coolant_temp` - Coolant temperature (°C)

**Note**: This tool uses streaming to efficiently handle large datasets.

### Adding Custom Tools

Additional tools can be added by:

1. Defining the tool handler in `Src/App/mcp/mcp_tools.c`
2. Adding the tool definition to the `tools[]` array
3. Rebuilding and flashing the firmware

## Development

### Adding New MCP Tools

1. Define tool schema in `Src/App/mcp/mcp_tools.c`
2. Implement handler in `Src/App/mcp/mcp_methods.c`
3. Register method in the method dispatch table
4. Rebuild and flash firmware

### Debugging

Serial debug output is available at 115200 baud. Use a serial terminal to view logs:

```bash
# Linux/Mac
screen /dev/ttyUSB0 115200

# Windows
putty -serial COM3 -sercfg 115200,8,n,1,N
```

### OTA Updates

To perform OTA firmware update:

1. Build new firmware
2. Host the `.fls` file on your firmware server
3. Configure `FIRMWARE_SERVER` and `FIRMWARE_FILENAME` in `wm_app_config.h`
4. The device will check for updates on boot
5. If available, firmware will be downloaded and applied automatically

## Supported OBD-II PIDs

When using the simulator or real ELM327, the following PIDs are supported:

### Mode 01 (Current Data)

- `01 0C` - Engine RPM
- `01 0D` - Vehicle Speed
- `01 05` - Engine Coolant Temperature
- `01 04` - Calculated Engine Load
- `01 0F` - Intake Air Temperature
- And many more (see simulation documentation)

### Mode 03

- `03` - Read stored diagnostic trouble codes

### Mode 04

- `04` - Clear diagnostic trouble codes

### Mode 07

- `07` - Read pending diagnostic trouble codes

### Mode 09 (Vehicle Information)

- `09 02` - Vehicle Identification Number (VIN)
- `09 04` - Calibration ID
- `09 0A` - ECU Name

For complete PID list, see `Src/App/elm327/README_SIMULATION.md`.

## Troubleshooting

### WiFi Connection Issues

- Verify WiFi credentials in `wifi_credentials.h`
- Check serial output for connection status
- Ensure WiFi network is 2.4GHz (W600 does not support 5GHz)

### ELM327 Communication Issues

- Check UART wiring (TX, RX, GND)
- Verify baud rate configuration (default 9600 or 38400)
- Enable simulation mode for testing without hardware

### MCP Server Not Responding

- Verify device IP address from serial output
- Check firewall settings
- Ensure HTTP port 80 is accessible

## License

This project is licensed under the MIT License - see the LICENSE file for details.

## Contributing

Contributions are welcome! Please feel free to submit issues or pull requests.

## References

- [Model Context Protocol (MCP) Specification](https://spec.modelcontextprotocol.io/)
- [ELM327 Command Reference](https://www.elmelectronics.com/wp-content/uploads/2016/07/ELM327DS.pdf)
- [OBD-II PIDs](https://en.wikipedia.org/wiki/OBD-II_PIDs)
- W600 SDK Documentation

