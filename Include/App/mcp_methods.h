/**
 * @file    mcp_methods.h
 *
 * @brief   MCP Protocol Methods
 *
 * This module implements the core MCP protocol methods:
 * - initialize
 * - tools/list
 * - tools/call
 */
#ifndef MCP_METHODS_H
#define MCP_METHODS_H

#include "wm_type_def.h"
#include "cJSON.h"

/**
 * @brief          Handle 'initialize' method
 *
 * @param[in]      params   Method parameters
 * @param[out]     result   Method result (caller takes ownership, will be freed
 *                          when passed to mcp_jsonrpc_build_response)
 * @param[out]     error    Error object if method fails (caller takes ownership,
 *                          will be freed when passed to mcp_jsonrpc_build_error)
 * @return         WM_SUCCESS on success, WM_FAILED on error
 */
int mcp_method_initialize(cJSON *params, cJSON **result, cJSON **error);

/**
 * @brief          Handle 'tools/list' method
 *
 * @param[in]      params   Method parameters (unused)
 * @param[out]     result   Method result (caller takes ownership, will be freed
 *                          when passed to mcp_jsonrpc_build_response)
 * @param[out]     error    Error object if method fails (caller takes ownership,
 *                          will be freed when passed to mcp_jsonrpc_build_error)
 * @return         WM_SUCCESS on success, WM_FAILED on error
 */
int mcp_method_tools_list(cJSON *params, cJSON **result, cJSON **error);

/**
 * @brief          Handle 'tools/call' method
 *
 * @param[in]      params   Method parameters (must contain 'name' and 'arguments')
 * @param[out]     result   Method result (caller takes ownership, will be freed
 *                          when passed to mcp_jsonrpc_build_response)
 * @param[out]     error    Error object if method fails (caller takes ownership,
 *                          will be freed when passed to mcp_jsonrpc_build_error)
 * @return         WM_SUCCESS on success, WM_FAILED on error
 */
int mcp_method_tools_call(cJSON *params, cJSON **result, cJSON **error);

/**
 * @brief          Dispatch method by name
 *
 * @param[in]      method   Method name
 * @param[in]      params   Method parameters
 * @param[out]     result   Method result (caller takes ownership, will be freed
 *                          when passed to mcp_jsonrpc_build_response)
 * @param[out]     error    Error object if method fails (caller takes ownership,
 *                          will be freed when passed to mcp_jsonrpc_build_error)
 * @return         WM_SUCCESS on success, WM_FAILED on error
 */
int mcp_methods_dispatch(const char *method, cJSON *params, cJSON **result, cJSON **error);

#endif // MCP_METHODS_H
