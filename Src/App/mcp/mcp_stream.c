/**
 * @file    mcp_stream.c
 *
 * @brief   MCP Streaming Response Implementation
 * 
 * @author  castlebbs
 */

#define LOG_TAG "MCP/Stream"

#include <string.h>
#include <stdio.h>
#include "mcp_stream.h"
#include "wm_sockets.h"
#include "wm_log.h"

/**
 * Helper: Send string via socket
 */
static int sock_send_str(int sock, const char *str)
{
    int len = strlen(str);
    int sent = 0;

    while (sent < len) {
        int ret = send(sock, str + sent, len - sent, 0);
        if (ret <= 0) {
            wm_log_error("Socket send failed: %d", ret);
            return -1;
        }
        sent += ret;
    }

    return sent;
}

void mcp_stream_init(mcp_stream_ctx_t *ctx, int socket, int total_items)
{
    ctx->socket = socket;
    ctx->error = 0;
    ctx->item_count = 0;
    ctx->total_items = total_items;
}

int mcp_stream_send_chunk(mcp_stream_ctx_t *ctx, const char *text, int len)
{
    if (ctx->error) {
        return WM_FAILED;
    }

    if (len < 0) {
        len = strlen(text);
    }

    int sent = 0;
    while (sent < len) {
        int ret = send(ctx->socket, text + sent, len - sent, 0);
        if (ret <= 0) {
            wm_log_error("Stream send failed");
            ctx->error = 1;
            return WM_FAILED;
        }
        sent += ret;
    }

    return WM_SUCCESS;
}

int mcp_stream_json_item(mcp_stream_ctx_t *ctx, const char *json_str)
{
    if (ctx->error) {
        return WM_FAILED;
    }

    // Add comma separator if not first item
    if (ctx->item_count > 0) {
        if (mcp_stream_send_chunk(ctx, ",", 1) != WM_SUCCESS) {
            return WM_FAILED;
        }
    }

    // Send the JSON item
    if (mcp_stream_send_chunk(ctx, json_str, -1) != WM_SUCCESS) {
        return WM_FAILED;
    }

    ctx->item_count++;
    return WM_SUCCESS;
}

int mcp_stream_response(int socket, cJSON *request_id,
                        mcp_stream_callback_t callback, void *user_data)
{
    mcp_stream_ctx_t ctx;
    char header_buf[512];
    char id_buf[64];
    int ret;

    // Initialize streaming context
    mcp_stream_init(&ctx, socket, -1);

    // Build request ID string
    if (request_id) {
        if (request_id->type == cJSON_Number) {
            snprintf(id_buf, sizeof(id_buf), "%d", request_id->valueint);
        } else if (request_id->type == cJSON_String) {
            snprintf(id_buf, sizeof(id_buf), "\"%s\"", request_id->valuestring);
        } else {
            strcpy(id_buf, "null");
        }
    } else {
        strcpy(id_buf, "null");
    }

    // Note: We can't include Content-Length in streaming mode
    // We'll use Connection: close and send until complete
    snprintf(header_buf, sizeof(header_buf),
             "HTTP/1.1 200 OK\r\n"
             "Content-Type: application/json\r\n"
             "Connection: close\r\n"
             "\r\n"
             "{\"jsonrpc\":\"2.0\",\"id\":%s,\"result\":{\"content\":[{\"type\":\"text\",\"text\":\"[",
             id_buf);

    if (sock_send_str(socket, header_buf) < 0) {
        wm_log_error("Failed to send headers");
        return WM_FAILED;
    }

    // Call callback repeatedly to generate content
    while (1) {
        ret = callback(&ctx, user_data);
        if (ret != WM_SUCCESS || ctx.error) {
            break;
        }
    }

    // Send closing JSON
    const char *footer = "]\"}]}}";
    if (sock_send_str(socket, footer) < 0) {
        wm_log_error("Failed to send footer");
        return WM_FAILED;
    }

    wm_log_info("Streamed %d items", ctx.item_count);

    return ctx.error ? WM_FAILED : WM_SUCCESS;
}
