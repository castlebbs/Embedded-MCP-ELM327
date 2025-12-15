/**
 * @file    mcp_http.h
 *
 * @brief   HTTP Protocol Handling for MCP Server
 *
 * This module provides HTTP request parsing and response building utilities
 * for the MCP server.
 */
#ifndef MCP_HTTP_H
#define MCP_HTTP_H

#include "wm_type_def.h"

// Configuration
#define MCP_HTTP_MAX_REQUEST_SIZE   2048
#define MCP_HTTP_MAX_HEADER_SIZE    512
#define MCP_HTTP_MAX_PATH_SIZE      64
#define MCP_HTTP_MAX_METHOD_SIZE    16

/**
 * HTTP request structure
 */
typedef struct {
    char method[MCP_HTTP_MAX_METHOD_SIZE];           // "GET", "POST"
    char path[MCP_HTTP_MAX_PATH_SIZE];               // "/mcp"
    char protocol_version[32];                       // MCP-Protocol-Version header
    char accept[128];                                // Accept header
    char *body;                                      // Request body (points into buffer)
    u32 body_len;                                    // Body length
} mcp_http_request_t;

/**
 * HTTP response structure
 */
typedef struct {
    int status_code;                                 // HTTP status code
    const char *status_text;                         // Status text
    const char *content_type;                        // Content-Type header
    const char *body;                                // Response body
    u32 body_len;                                    // Body length
} mcp_http_response_t;

/**
 * @brief          Parse HTTP request from buffer
 *
 * @param[in]      buffer      Buffer containing HTTP request
 * @param[in]      len         Length of buffer
 * @param[out]     request     Parsed request structure
 * @return         WM_SUCCESS on success, WM_FAILED on parse error
 *
 * @note           request->body will point into the buffer
 */
int mcp_http_parse_request(const char *buffer, u32 len, mcp_http_request_t *request);

/**
 * @brief          Build HTTP response string
 *
 * @param[in]      response    Response structure
 * @param[out]     buffer      Buffer to write response to
 * @param[in]      buffer_size Size of buffer
 * @return         Number of bytes written, or -1 on error
 */
int mcp_http_build_response(const mcp_http_response_t *response, char *buffer, u32 buffer_size);

/**
 * @brief          Get HTTP status text for status code
 *
 * @param[in]      status_code HTTP status code
 * @return         Status text string
 */
const char* mcp_http_get_status_text(int status_code);

/**
 * @brief          Check if request has required MCP headers
 *
 * @param[in]      request     HTTP request structure
 * @return         1 if valid, 0 if missing required headers
 */
int mcp_http_validate_headers(const mcp_http_request_t *request);

/**
 * @brief          Parse Content-Length header from HTTP request buffer
 *
 * @param[in]      buffer          Buffer containing HTTP request
 * @param[in]      len             Length of buffer
 * @param[out]     content_length  Parsed Content-Length value
 * @return         WM_SUCCESS if found and parsed, WM_FAILED if not found
 *
 * @note           If header is not found, content_length is set to 0
 */
int mcp_http_get_content_length(const char *buffer, u32 len, u32 *content_length);

#endif // MCP_HTTP_H
