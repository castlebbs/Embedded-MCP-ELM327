/**
 * @file    mcp_server.h
 *
 * @brief   MCP (Model Context Protocol) HTTP Server
 *
 * This module implements a Streamable HTTP MCP Server that provides
 * JSON-RPC endpoints for MCP clients to interact with the W600 device.
 *
 * The server exposes the /mcp endpoint:
 * - POST /mcp: Handle JSON-RPC requests (initialize, tools/list, tools/call)
 * - GET /mcp: Return 405 Method Not Allowed (SSE not supported)
 */
#ifndef MCP_SERVER_H
#define MCP_SERVER_H

#include "wm_type_def.h"

/**
 * @brief          Initialize and start MCP server
 *
 * @param[in]      port        Port to listen on (default: 80)
 * @return         WM_SUCCESS on success, WM_FAILED on error
 *
 * @note           Server runs in LwIP context, no separate thread created
 */
int mcp_server_init(u16 port);

/**
 * @brief          Stop MCP server and cleanup resources
 *
 * @return         WM_SUCCESS on success, WM_FAILED on error
 */
int mcp_server_deinit(void);

/**
 * @brief          Check if MCP server is running
 *
 * @return         1 if running, 0 if not running
 */
int mcp_server_is_running(void);

// Default port
#define MCP_SERVER_DEFAULT_PORT  80

#endif // MCP_SERVER_H
