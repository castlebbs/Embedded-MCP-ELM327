/**
 * @file    mcp_stream.h
 *
 * @brief   MCP Streaming Response Support
 *
 * This module provides support for streaming large responses using
 * chunked sends. This allows sending data that doesn't fit in memory
 * all at once (e.g., ring buffers, logs, historical data).
 */
#ifndef MCP_STREAM_H
#define MCP_STREAM_H

#include "wm_type_def.h"
#include "cJSON.h"

/**
 * Streaming context for chunked response generation
 */
typedef struct {
    int socket;                    // Socket to send to
    int error;                     // Error flag
    int item_count;                // Number of items sent so far
    int total_items;               // Total items to send (-1 if unknown)
} mcp_stream_ctx_t;

/**
 * Streaming callback function type
 *
 * Called repeatedly to generate chunks of data.
 *
 * @param ctx      Streaming context
 * @param user_data User data passed to mcp_stream_response()
 * @return         WM_SUCCESS to continue, WM_FAILED to stop
 */
typedef int (*mcp_stream_callback_t)(mcp_stream_ctx_t *ctx, void *user_data);

/**
 * @brief          Initialize streaming context
 *
 * @param[out]     ctx          Streaming context to initialize
 * @param[in]      socket       Socket to stream to
 * @param[in]      total_items  Total items to stream (-1 if unknown)
 */
void mcp_stream_init(mcp_stream_ctx_t *ctx, int socket, int total_items);

/**
 * @brief          Send a chunk of text data
 *
 * @param[in]      ctx          Streaming context
 * @param[in]      text         Text to send
 * @param[in]      len          Length of text (-1 to use strlen)
 * @return         WM_SUCCESS on success, WM_FAILED on error
 *
 * @note           This is a low-level function. Prefer mcp_stream_json_item()
 *                 for structured data.
 */
int mcp_stream_send_chunk(mcp_stream_ctx_t *ctx, const char *text, int len);

/**
 * @brief          Send a JSON array item as a string
 *
 * Handles comma separation automatically.
 *
 * @param[in]      ctx          Streaming context
 * @param[in]      json_str     JSON string for this item
 * @return         WM_SUCCESS on success, WM_FAILED on error
 */
int mcp_stream_json_item(mcp_stream_ctx_t *ctx, const char *json_str);

/**
 * @brief          Send streaming JSON-RPC response
 *
 * Sends HTTP headers, opens JSON-RPC structure, calls callback repeatedly
 * to generate content, then closes JSON-RPC structure.
 *
 * @param[in]      socket       Socket to send to
 * @param[in]      request_id   JSON-RPC request ID (cJSON object)
 * @param[in]      callback     Callback to generate content chunks
 * @param[in]      user_data    User data passed to callback
 * @return         WM_SUCCESS on success, WM_FAILED on error
 *
 * Example callback that streams 100 items:
 *
 *   int my_callback(mcp_stream_ctx_t *ctx, void *user_data) {
 *       char buf[128];
 *       if (ctx->item_count >= 100) {
 *           return WM_FAILED;  // Done
 *       }
 *       snprintf(buf, sizeof(buf), "{\"id\":%d,\"value\":%d}",
 *                ctx->item_count, ctx->item_count * 2);
 *       return mcp_stream_json_item(ctx, buf);
 *   }
 */
int mcp_stream_response(int socket, cJSON *request_id,
                        mcp_stream_callback_t callback, void *user_data);

#endif // MCP_STREAM_H
