/**
 * @file    mcp_tools.c
 *
 * @brief   MCP Tools Implementation
 * 
 * @author  castlebbs
 */

#include <string.h>
#include <stdio.h>
#include "mcp_tools.h"
#include "mcp_stream.h"
#include "elm327.h"
#include "elm327_history.h"
#include "wm_netif2.0.3.h"
#include "wm_wifi.h"
#include "wm_mem.h"
#include "wm_osal.h"
#include "lwip/ip4_addr.h"

// Default timeout for ELM327 commands (2 seconds)
#define ELM327_DEFAULT_TIMEOUT  2000

/**
 * Sanitize string by replacing `non-ASCII` characters
 * with '?' character. Modifies string in-place.
 * If not, this may crash JSON parsers that expect valid UTF-8.
 *
 * @param str String to sanitize (null-terminated)
 */
static void sanitize_non_ascii(char *str)
{
    unsigned char *p = (unsigned char *)str;

    if (!str) return;

    while (*p) {
        // Replace any byte >= 0x80 (non-ASCII) with '?'
        // For full UTF-8 validation, we'd need to check multibyte sequences,
        // but for safety we'll just replace all non-ASCII bytes
        if (*p >= 0x80) {
            *p = '?';
        }
        // Also replace control characters (except tab, newline, carriage return)
        else if (*p < 0x20 && *p != '\t' && *p != '\n' && *p != '\r') {
            *p = '?';
        }
        p++;
    }
}

/**
 * Status tool - Returns system information
 */
static int tool_status(cJSON *args, cJSON **result, cJSON **error)
{
    struct tls_ethif *ethif;
    struct tls_curr_bss_t bss;
    char ip_str[16];
    char json_buf[512];
    u32 uptime_sec;
    u32 free_mem;
    s8 rssi;
    cJSON *content_array;
    cJSON *text_content;

    (void)args;  // Unused

    // Get network interface
    ethif = tls_netif_get_ethif();
    if (!ethif) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", -1);
        cJSON_AddStringToObject(*error, "message", "Failed to get network interface");
        return WM_FAILED;
    }

    // Convert IP address to string
    ip4addr_ntoa_r((const ip4_addr_t*)&ethif->ip_addr, ip_str, sizeof(ip_str));

    // Get uptime in seconds
    uptime_sec = tls_os_get_time() / HZ;

    // Get free memory
    free_mem = tls_mem_get_avail_heapsize();

    // Get current WiFi BSS info (for RSSI)
    memset(&bss, 0, sizeof(bss));
    tls_wifi_get_current_bss(&bss);

    // Convert RSSI (u8 to signed)
    rssi = (s8)bss.rssi;

    // Build JSON response (with escaped quotes for embedding in JSON string)
    snprintf(json_buf, sizeof(json_buf),
             "{\"ip_address\":\"%s\",\"uptime_seconds\":%u,\"free_memory_bytes\":%u,\"wifi_rssi_dbm\":%d,\"elm327_status\":\"Connected on UART1\"}",
             ip_str,
             uptime_sec,
             free_mem,
             rssi);

    // Create result object with MCP content format
    *result = cJSON_CreateObject();
    if (!*result) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", -1);
        cJSON_AddStringToObject(*error, "message", "Memory allocation failed");
        return WM_FAILED;
    }

    // Create content array
    content_array = cJSON_CreateArray();
    if (!content_array) {
        cJSON_Delete(*result);
        *result = NULL;
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", -1);
        cJSON_AddStringToObject(*error, "message", "Memory allocation failed");
        return WM_FAILED;
    }

    // Create text content object with JSON string
    text_content = cJSON_CreateObject();
    cJSON_AddStringToObject(text_content, "type", "text");
    cJSON_AddStringToObject(text_content, "text", json_buf);
    cJSON_AddItemToArray(content_array, text_content);

    // Add content array to result
    cJSON_AddItemToObject(*result, "content", content_array);

    return WM_SUCCESS;
}

/**
 * Send ELM327 command tool
 */
static int tool_send_elm327_command(cJSON *args, cJSON **result, cJSON **error)
{
    cJSON *command_obj;
    const char *command;
    char response[ELM327_MAX_RESPONSE_LEN] = {0};
    int ret;
    cJSON *content_array;
    cJSON *text_content;

    // Validate arguments
    if (!args) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", -32602);
        cJSON_AddStringToObject(*error, "message", "Missing arguments");
        return WM_FAILED;
    }

    // Get command parameter
    command_obj = cJSON_GetObjectItem(args, "command");
    if (!command_obj || command_obj->type != cJSON_String) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", -32602);
        cJSON_AddStringToObject(*error, "message", "Missing or invalid 'command' parameter");
        return WM_FAILED;
    }

    command = command_obj->valuestring;

    // Send command to ELM327
    ret = elm327_send_command(command, response, sizeof(response), ELM327_DEFAULT_TIMEOUT);

    if (ret < 0) {
        // Command failed - put error in response text
        const char *error_msg;
        switch (ret) {
            case -1: error_msg = "ELM327 not initialized"; break;
            case -2: error_msg = "Invalid parameters"; break;
            case -3: error_msg = "UART send failed"; break;
            case -4: error_msg = "Timeout waiting for response"; break;
            default: error_msg = "Unknown error"; break;
        }

        snprintf(response, sizeof(response), "ERROR: %s (code: %d)", error_msg, ret);
    } else {
        // Sanitize successful response
        sanitize_non_ascii(response);
    }

    // Success - build result
    *result = cJSON_CreateObject();
    if (!*result) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", -1);
        cJSON_AddStringToObject(*error, "message", "Memory allocation failed");
        return WM_FAILED;
    }

    // Create content array
    content_array = cJSON_CreateArray();
    if (!content_array) {
        cJSON_Delete(*result);
        *result = NULL;
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", -1);
        cJSON_AddStringToObject(*error, "message", "Memory allocation failed");
        return WM_FAILED;
    }

    // Create text content object
    text_content = cJSON_CreateObject();
    cJSON_AddStringToObject(text_content, "type", "text");
    cJSON_AddStringToObject(text_content, "text", response);
    cJSON_AddItemToArray(content_array, text_content);

    // Add content array to result
    cJSON_AddItemToObject(*result, "content", content_array);

    return WM_SUCCESS;
}

/**
 * Context for streaming history
 */
typedef struct {
    int max_count;      // Maximum number of records to return
} stream_history_ctx_t;

/**
 * Streaming callback for ELM327 history
 * This gets called repeatedly to generate chunks of the response
 */
static int stream_elm327_history_callback(mcp_stream_ctx_t *ctx, void *user_data)
{
    char json_buf[256];
    const elm327_history_entry_t *entry;
    stream_history_ctx_t *hist_ctx = (stream_history_ctx_t *)user_data;
    int total = elm327_history_get_count();
    int start_index;

    // Determine how many records to return
    int records_to_return = (hist_ctx->max_count > 0 && hist_ctx->max_count < total)
                            ? hist_ctx->max_count
                            : total;

    // Check if done
    if (ctx->item_count >= records_to_return) {
        return WM_FAILED;  // Done
    }

    // Calculate starting index (for last N records)
    start_index = total - records_to_return;

    // Get entry from ring buffer
    entry = elm327_history_get_entry(start_index + ctx->item_count);
    if (!entry || !entry->valid) {
        return WM_FAILED;
    }

    // Convert timestamp to seconds for readability
    u32 timestamp_sec = entry->timestamp / HZ;

    // Format as JSON (with escaped quotes for embedding in JSON string)
    snprintf(json_buf, sizeof(json_buf),
             "{\\\"seq\\\":%d,\\\"time\\\":%u,\\\"rpm\\\":%u,\\\"speed\\\":%u,\\\"coolant_temp\\\":%d}",
             ctx->item_count,
             timestamp_sec,
             entry->rpm,
             entry->speed,
             entry->coolant_temp);

    // Send this item (mcp_stream handles comma separation)
    return mcp_stream_json_item(ctx, json_buf);
}

/**
 * Tool: Get ELM327 command history (streaming)
 */
static int tool_get_elm327_history(cJSON *args, cJSON **result, cJSON **error)
{
    cJSON *count_obj;
    int count = 100;  // Default to 100 records

    // Get optional count parameter
    if (args) {
        count_obj = cJSON_GetObjectItem(args, "count");
        if (count_obj && count_obj->type == cJSON_Number) {
            count = count_obj->valueint;

            // Validate count (must be positive, or 0 for all)
            if (count < 0) {
                count = 0;  // 0 means all records
            }
        }
    }

    // Create result with streaming markers
    *result = cJSON_CreateObject();
    if (!*result) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", -1);
        cJSON_AddStringToObject(*error, "message", "Memory allocation failed");
        return WM_FAILED;
    }

    // Here we use a static context for simplicity
    // This works because the MCP server processes only one client at a time
    // If simultaneous clients have to be supported, this should be dynamically allocated
    static stream_history_ctx_t hist_ctx;
    hist_ctx.max_count = count;

    // Mark this as a streaming response
    cJSON_AddStringToObject(*result, "_stream_type", "elm327_history");
    cJSON_AddNumberToObject(*result, "_stream_handler",
                            (int)stream_elm327_history_callback);
    cJSON_AddNumberToObject(*result, "_stream_user_data", (int)&hist_ctx);

    return WM_SUCCESS;
}

// Tool definitions
static const mcp_tool_t tools[] = {
    {
        .name = "status",
        .description = "Get system status including IP address, network status, uptime, and memory",
        .input_schema_json = "{\"type\":\"object\",\"properties\":{},\"required\":[]}",
        .handler = tool_status
    },
    {
        .name = "send_elm327_command",
        .description = "Send a command to the ELM327 OBD-II adapter and get the response.",
        .input_schema_json = "{\"type\":\"object\",\"properties\":{\"command\":{\"type\":\"string\",\"description\":\"ELM327 command to send (e.g., 'ATZ', '01 0D')\"}},\"required\":[\"command\"]}",
        .handler = tool_send_elm327_command
    },
    {
        .name = "get_elm327_history",
        .description = "Get historical log of OBD-II data (RPM, speed, coolant temp) with streaming support. Returns the last N records.",
        .input_schema_json = "{\"type\":\"object\",\"properties\":{\"count\":{\"type\":\"number\",\"description\":\"Number of most recent records to retrieve (default: 100, 0 for all)\"}},\"required\":[]}",
        .handler = tool_get_elm327_history
    }
};

const mcp_tool_t* mcp_tools_get_list(int *count)
{
    if (count) {
        *count = sizeof(tools) / sizeof(tools[0]);
    }
    return tools;
}

const mcp_tool_t* mcp_tools_find(const char *name)
{
    int i;
    int count = sizeof(tools) / sizeof(tools[0]);

    if (!name) return NULL;

    for (i = 0; i < count; i++) {
        if (strcmp(tools[i].name, name) == 0) {
            return &tools[i];
        }
    }

    return NULL;
}

int mcp_tools_init(void)
{
    int ret;

    // Initialize ELM327
    ret = elm327_init();
    if (ret != WM_SUCCESS) {
        return ret;
    }

    // Initialize ELM327 history module
    ret = elm327_history_init();
    if (ret != WM_SUCCESS) {
        return ret;
    }

    return WM_SUCCESS;
}
