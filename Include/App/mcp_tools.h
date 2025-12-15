/**
 * @file    mcp_tools.h
 *
 * @brief   MCP Tools Implementation
 *
 * This module defines and implements the tools exposed by the MCP server.
 * Currently supports: status and send_elm327_command tools.
 */
#ifndef MCP_TOOLS_H
#define MCP_TOOLS_H

#include "wm_type_def.h"
#include "cJSON.h"

/**
 * Tool handler function type
 *
 * @param[in]  args     Tool arguments as cJSON object
 * @param[out] result   Tool result to be returned (caller must free)
 * @param[out] error    Error object if tool fails (caller must free)
 * @return              WM_SUCCESS on success, WM_FAILED on error
 */
typedef int (*mcp_tool_handler_t)(cJSON *args, cJSON **result, cJSON **error);

/**
 * Tool definition structure
 */
typedef struct {
    const char *name;                  // Tool name
    const char *description;           // Tool description
    const char *input_schema_json;     // JSON Schema as string
    mcp_tool_handler_t handler;        // Handler function
} mcp_tool_t;

/**
 * @brief          Get list of available tools
 *
 * @param[out]     count    Number of tools returned
 * @return         Pointer to array of tool definitions
 */
const mcp_tool_t* mcp_tools_get_list(int *count);

/**
 * @brief          Find tool by name
 *
 * @param[in]      name     Tool name to find
 * @return         Pointer to tool definition, or NULL if not found
 */
const mcp_tool_t* mcp_tools_find(const char *name);

/**
 * @brief          Initialize tools subsystem
 *
 * @return         WM_SUCCESS on success, WM_FAILED on error
 */
int mcp_tools_init(void);

#endif // MCP_TOOLS_H
