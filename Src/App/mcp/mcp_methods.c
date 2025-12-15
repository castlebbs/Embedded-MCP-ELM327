/**
 * @file    mcp_methods.c
 *
 * @brief   MCP Protocol Methods Implementation
 * 
 * @author  castlebbs
 */

#include <string.h>
#include "mcp_methods.h"
#include "mcp_tools.h"
#include "mcp_jsonrpc.h"

int mcp_method_initialize(cJSON *params, cJSON **result, cJSON **error)
{
    cJSON *server_info;
    cJSON *capabilities;
    cJSON *tools_cap;

    (void)params;  // Unused - we don't require any specific params

    // Create result object
    *result = cJSON_CreateObject();
    if (!*result) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", JSONRPC_INTERNAL_ERROR);
        cJSON_AddStringToObject(*error, "message", "Memory allocation failed");
        return WM_FAILED;
    }

    // Add protocol version
    cJSON_AddStringToObject(*result, "protocolVersion", "2025-06-18");

    // Add server info
    server_info = cJSON_CreateObject();
    cJSON_AddStringToObject(server_info, "name", "W600-MCP-Server");
    cJSON_AddStringToObject(server_info, "version", "1.0.0");
    cJSON_AddItemToObject(*result, "serverInfo", server_info);

    // Add capabilities
    capabilities = cJSON_CreateObject();
    tools_cap = cJSON_CreateObject();
    cJSON_AddItemToObject(capabilities, "tools", tools_cap);
    cJSON_AddItemToObject(*result, "capabilities", capabilities);

    return WM_SUCCESS;
}

int mcp_method_tools_list(cJSON *params, cJSON **result, cJSON **error)
{
    const mcp_tool_t *tools;
    int tool_count;
    int i;
    cJSON *tools_array;
    cJSON *tool_obj;
    cJSON *input_schema;

    (void)params;  // Unused

    // Get tools list
    tools = mcp_tools_get_list(&tool_count);

    // Create result object
    *result = cJSON_CreateObject();
    if (!*result) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", JSONRPC_INTERNAL_ERROR);
        cJSON_AddStringToObject(*error, "message", "Memory allocation failed");
        return WM_FAILED;
    }

    // Create tools array
    tools_array = cJSON_CreateArray();
    if (!tools_array) {
        cJSON_Delete(*result);
        *result = NULL;
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", JSONRPC_INTERNAL_ERROR);
        cJSON_AddStringToObject(*error, "message", "Memory allocation failed");
        return WM_FAILED;
    }

    // Add each tool to array
    for (i = 0; i < tool_count; i++) {
        tool_obj = cJSON_CreateObject();
        cJSON_AddStringToObject(tool_obj, "name", tools[i].name);
        cJSON_AddStringToObject(tool_obj, "description", tools[i].description);

        // Parse input schema from JSON string
        input_schema = cJSON_Parse(tools[i].input_schema_json);
        if (input_schema) {
            cJSON_AddItemToObject(tool_obj, "inputSchema", input_schema);
        }

        cJSON_AddItemToArray(tools_array, tool_obj);
    }

    // Add tools array to result
    cJSON_AddItemToObject(*result, "tools", tools_array);

    return WM_SUCCESS;
}

int mcp_method_tools_call(cJSON *params, cJSON **result, cJSON **error)
{
    cJSON *name_obj;
    cJSON *arguments_obj;
    const char *tool_name;
    const mcp_tool_t *tool;

    // Validate params
    if (!params) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", JSONRPC_INVALID_PARAMS);
        cJSON_AddStringToObject(*error, "message", "Missing parameters");
        return WM_FAILED;
    }

    // Get tool name
    name_obj = cJSON_GetObjectItem(params, "name");
    if (!name_obj || name_obj->type != cJSON_String) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", JSONRPC_INVALID_PARAMS);
        cJSON_AddStringToObject(*error, "message", "Missing or invalid 'name' parameter");
        return WM_FAILED;
    }

    tool_name = name_obj->valuestring;

    // Get arguments (optional)
    arguments_obj = cJSON_GetObjectItem(params, "arguments");

    // Find tool
    tool = mcp_tools_find(tool_name);
    if (!tool) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", -32601);
        cJSON_AddStringToObject(*error, "message", "Tool not found");
        return WM_FAILED;
    }

    // Call tool handler
    return tool->handler(arguments_obj, result, error);
}

int mcp_methods_dispatch(const char *method, cJSON *params, cJSON **result, cJSON **error)
{
    if (!method) {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", JSONRPC_INVALID_REQUEST);
        cJSON_AddStringToObject(*error, "message", "Missing method");
        return WM_FAILED;
    }

    if (strcmp(method, "initialize") == 0) {
        return mcp_method_initialize(params, result, error);
    } else if (strcmp(method, "tools/list") == 0) {
        return mcp_method_tools_list(params, result, error);
    } else if (strcmp(method, "tools/call") == 0) {
        return mcp_method_tools_call(params, result, error);
    } else {
        *error = cJSON_CreateObject();
        cJSON_AddNumberToObject(*error, "code", JSONRPC_METHOD_NOT_FOUND);
        cJSON_AddStringToObject(*error, "message", "Method not found");
        return WM_FAILED;
    }
}
