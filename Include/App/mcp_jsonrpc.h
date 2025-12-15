/**
 * @file    mcp_jsonrpc.h
 *
 * @brief   JSON-RPC 2.0 Message Handling
 *
 * This module handles parsing, dispatching, and building JSON-RPC 2.0 messages
 * as used by the MCP protocol.
 */
#ifndef MCP_JSONRPC_H
#define MCP_JSONRPC_H

#include "wm_type_def.h"
#include "cJSON.h"

/**
 * JSON-RPC message types
 */
typedef enum {
    JSONRPC_REQUEST,       // Request expecting a response
    JSONRPC_NOTIFICATION,  // Request not expecting a response (no id)
    JSONRPC_RESPONSE       // Response to a request
} mcp_jsonrpc_type_t;

/**
 * JSON-RPC request/notification structure
 */
typedef struct {
    mcp_jsonrpc_type_t type;    // Message type
    char *method;                // Method name (owned by this struct)
    cJSON *params;               // Parameters object (owned by this struct)
    cJSON *id;                   // Request ID (owned, NULL for notifications)
} mcp_jsonrpc_request_t;

/**
 * @brief          Parse JSON-RPC message from string
 *
 * @param[in]      json_str    JSON string to parse
 * @param[out]     request     Parsed request structure (caller must free)
 * @return         WM_SUCCESS on success, WM_FAILED on parse error
 *
 * @note           Caller must call mcp_jsonrpc_free_request() when done
 */
int mcp_jsonrpc_parse(const char *json_str, mcp_jsonrpc_request_t *request);

/**
 * @brief          Free parsed request structure
 *
 * @param[in]      request     Request structure to free
 */
void mcp_jsonrpc_free_request(mcp_jsonrpc_request_t *request);

/**
 * @brief          Build JSON-RPC success response
 *
 * @param[in]      id          Request ID (cJSON object)
 * @param[in]      result      Result object (takes ownership)
 * @return         JSON string of response (caller must free)
 */
char* mcp_jsonrpc_build_response(cJSON *id, cJSON *result);

/**
 * @brief          Build JSON-RPC error response
 *
 * @param[in]      id          Request ID (cJSON object, can be NULL)
 * @param[in]      code        Error code
 * @param[in]      message     Error message
 * @param[in]      data        Optional error data (can be NULL)
 * @return         JSON string of error response (caller must free)
 */
char* mcp_jsonrpc_build_error(cJSON *id, int code, const char *message, cJSON *data);

// Standard JSON-RPC error codes
#define JSONRPC_PARSE_ERROR      -32700
#define JSONRPC_INVALID_REQUEST  -32600
#define JSONRPC_METHOD_NOT_FOUND -32601
#define JSONRPC_INVALID_PARAMS   -32602
#define JSONRPC_INTERNAL_ERROR   -32603

#endif // MCP_JSONRPC_H
