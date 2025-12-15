/**
 * @file    mcp_server_socket.c
 *
 * @brief   MCP HTTP Server Implementation (Socket-based)
 *
 * @author  castlebbs
 */

#define LOG_TAG "MCP/Server"

#include <string.h>
#include <stdio.h>
#include "mcp_server.h"
#include "mcp_http.h"
#include "mcp_jsonrpc.h"
#include "mcp_methods.h"
#include "mcp_tools.h"
#include "mcp_stream.h"
#include "wm_mem.h"
#include "wm_log.h"
#include "wm_osal.h"
#include "wm_sockets.h"

// Server configuration
#define MCP_SERVER_TASK_STACK_SIZE  2048
#define MCP_SERVER_TASK_PRIORITY    32
#define MCP_SERVER_RECV_TIMEOUT_MS  30000  // 30 seconds

// Server state
static struct {
    int listen_sock;
    u16 port;
    tls_os_task_t task_handle;
    volatile int running;
} server_ctx = {0};

// Server task stack
static u32 mcp_server_task_stk[MCP_SERVER_TASK_STACK_SIZE / sizeof(u32)];

/**
 * Helper: Send buffer via socket
 */
static int sock_send_buf(int sock, const char *buf, int len)
{
    int sent = 0;

    while (sent < len) {
        int ret = send(sock, buf + sent, len - sent, 0);
        if (ret <= 0) {
            wm_log_error("Socket send failed: %d", ret);
            return -1;
        }
        sent += ret;
    }

    return sent;
}

/**
 * Send simple HTTP response (for errors, etc.)
 */
static void send_simple_response(int sock, int status_code, const char *body)
{
    char response[512];
    int len;

    len = snprintf(response, sizeof(response),
                   "HTTP/1.1 %d %s\r\n"
                   "Content-Type: application/json\r\n"
                   "Content-Length: %d\r\n"
                   "Connection: close\r\n"
                   "\r\n"
                   "%s",
                   status_code,
                   mcp_http_get_status_text(status_code),
                   (int)strlen(body),
                   body);

    if (len > 0 && len < sizeof(response)) {
        sock_send_buf(sock, response, len);
    }
}

/**
 * Send HTTP response with pre-built body
 */
static void send_response(int sock, int status_code, const char *content_type,
                          const char *body, int body_len)
{
    char headers[256];
    int len;

    // Build and send headers
    len = snprintf(headers, sizeof(headers),
                   "HTTP/1.1 %d %s\r\n"
                   "Content-Type: %s\r\n"
                   "Content-Length: %d\r\n"
                   "Connection: close\r\n"
                   "\r\n",
                   status_code,
                   mcp_http_get_status_text(status_code),
                   content_type,
                   body_len);

    if (len > 0 && len < sizeof(headers)) {
        sock_send_buf(sock, headers, len);
    }

    // Send body
    if (body && body_len > 0) {
        sock_send_buf(sock, body, body_len);
    }
}

/**
 * Handle HTTP request
 */
static void handle_request(int sock, const char *request_buf, int request_len)
{
    mcp_http_request_t request;
    mcp_jsonrpc_request_t jsonrpc_request;
    char *jsonrpc_response = NULL;
    cJSON *result = NULL;
    cJSON *error = NULL;
    int ret;

    wm_log_debug("Received request (%d bytes)", request_len);

    // Parse HTTP request
    ret = mcp_http_parse_request(request_buf, request_len, &request);
    if (ret != WM_SUCCESS) {
        wm_log_error("Failed to parse HTTP request");
        send_simple_response(sock, 400, "{\"error\":\"Bad request\"}");
        return;
    }

    // Check path
    if (strcmp(request.path, "/mcp") != 0) {
        send_simple_response(sock, 404, "{\"error\":\"Not found\"}");
        return;
    }

    // Handle GET - return 405
    if (strcmp(request.method, "GET") == 0) {
        send_simple_response(sock, 405, "");
        return;
    }

    // Handle POST
    if (strcmp(request.method, "POST") != 0) {
        send_simple_response(sock, 405, "");
        return;
    }

    // Validate headers
    if (!mcp_http_validate_headers(&request)) {
        send_simple_response(sock, 400, "{\"error\":\"Missing required headers\"}");
        return;
    }

    wm_log_info("Request body: %s", request.body);

    // Parse JSON-RPC request
    ret = mcp_jsonrpc_parse(request.body, &jsonrpc_request);
    if (ret != WM_SUCCESS) {
        wm_log_error("Failed to parse JSON-RPC request");
        jsonrpc_response = mcp_jsonrpc_build_error(NULL, JSONRPC_PARSE_ERROR,
                                                   "Parse error", NULL);
        if (jsonrpc_response) {
            send_response(sock, 200, "application/json",
                         jsonrpc_response, strlen(jsonrpc_response));
            tls_mem_free(jsonrpc_response);
        }
        return;
    }

    wm_log_debug("JSON-RPC: %s", jsonrpc_request.method);

    // Check if it's a notification
    if (jsonrpc_request.type == JSONRPC_NOTIFICATION) {
        mcp_jsonrpc_free_request(&jsonrpc_request);
        send_simple_response(sock, 202, "");
        return;
    }

    // Dispatch to method handler
    ret = mcp_methods_dispatch(jsonrpc_request.method, jsonrpc_request.params,
                               &result, &error);

    if (error) {
        cJSON *code = cJSON_GetObjectItem(error, "code");
        cJSON *message = cJSON_GetObjectItem(error, "message");
        wm_log_error("Error %d: %s",
                     code ? code->valueint : -1,
                     (message && message->valuestring) ? message->valuestring : "unknown");
    }

    // Check if result indicates streaming response
    if (result) {
        cJSON *stream_type = cJSON_GetObjectItem(result, "_stream_type");
        cJSON *stream_handler = cJSON_GetObjectItem(result, "_stream_handler");
        cJSON *stream_user_data = cJSON_GetObjectItem(result, "_stream_user_data");

        if (stream_type && stream_type->valuestring &&
            stream_handler && stream_handler->valueint) {

            // This is a streaming response - use streaming API
            wm_log_info("Streaming response: %s", stream_type->valuestring);

            mcp_stream_callback_t callback = (mcp_stream_callback_t)stream_handler->valueint;
            void *user_data = stream_user_data ? (void *)stream_user_data->valueint : NULL;

            mcp_stream_response(sock, jsonrpc_request.id, callback, user_data);

            cJSON_Delete(result);
            mcp_jsonrpc_free_request(&jsonrpc_request);
            return;  // Done - streaming complete
        }
    }

    // Build JSON-RPC response (normal non-streaming path)
    if (ret == WM_SUCCESS && result) {
        jsonrpc_response = mcp_jsonrpc_build_response(jsonrpc_request.id, result);
    } else if (error) {
        cJSON *code = cJSON_GetObjectItem(error, "code");
        cJSON *message = cJSON_GetObjectItem(error, "message");
        cJSON *data = cJSON_GetObjectItem(error, "data");

        int error_code = code ? code->valueint : JSONRPC_INTERNAL_ERROR;
        const char *error_msg = (message && message->valuestring) ?
                                message->valuestring : "Internal error";

        jsonrpc_response = mcp_jsonrpc_build_error(jsonrpc_request.id, error_code,
                                                   error_msg,
                                                   data ? cJSON_Duplicate(data, 1) : NULL);
        cJSON_Delete(error);
    } else {
        jsonrpc_response = mcp_jsonrpc_build_error(jsonrpc_request.id,
                                                   JSONRPC_INTERNAL_ERROR,
                                                   "Internal error", NULL);
    }

    mcp_jsonrpc_free_request(&jsonrpc_request);

    // Send response
    if (jsonrpc_response) {
        send_response(sock, 200, "application/json",
                     jsonrpc_response, strlen(jsonrpc_response));
        tls_mem_free(jsonrpc_response);
    } else {
        send_simple_response(sock, 500, "{\"error\":\"Internal server error\"}");
    }
}

/**
 * Handle single client connection
 */
static void handle_client(int client_sock)
{
    char *recv_buffer = NULL;
    int buffer_size = MCP_HTTP_MAX_REQUEST_SIZE;
    int received = 0;
    int headers_complete = 0;
    u32 content_length = 0;
    u32 header_end_pos = 0;
    struct timeval timeout;

    // Set receive timeout
    timeout.tv_sec = MCP_SERVER_RECV_TIMEOUT_MS / 1000;
    timeout.tv_usec = (MCP_SERVER_RECV_TIMEOUT_MS % 1000) * 1000;
    setsockopt(client_sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));

    // Allocate receive buffer
    recv_buffer = (char *)tls_mem_alloc(buffer_size);
    if (!recv_buffer) {
        wm_log_error("Failed to allocate receive buffer");
        closesocket(client_sock);
        return;
    }

    // Receive request
    while (received < buffer_size) {
        int ret = recv(client_sock, recv_buffer + received, buffer_size - received, 0);

        if (ret < 0) {
            wm_log_error("Socket recv failed");
            goto cleanup;
        } else if (ret == 0) {
            wm_log_info("Client closed connection");
            goto cleanup;
        }

        received += ret;

        // Check if headers complete
        if (!headers_complete && received >= 4) {
            for (int i = 0; i <= received - 4; i++) {
                if (recv_buffer[i] == '\r' && recv_buffer[i+1] == '\n' &&
                    recv_buffer[i+2] == '\r' && recv_buffer[i+3] == '\n') {

                    headers_complete = 1;
                    header_end_pos = i + 4;

                    // Parse Content-Length
                    if (mcp_http_get_content_length(recv_buffer, header_end_pos,
                                                    &content_length) != WM_SUCCESS) {
                        content_length = 0;
                    }

                    // Check if request is too large
                    if (content_length > MCP_HTTP_MAX_REQUEST_SIZE) {
                        wm_log_error("Content-Length too large: %u", content_length);
                        send_simple_response(client_sock, 413,
                                           "{\"error\":\"Request payload too large\"}");
                        goto cleanup;
                    }

                    wm_log_debug("Headers complete, Content-Length: %u", content_length);
                    break;
                }
            }
        }

        // Check if complete request received
        if (headers_complete) {
            u32 expected_total = header_end_pos + content_length;

            if (received >= expected_total) {
                // Complete request received
                recv_buffer[received] = '\0';
                handle_request(client_sock, recv_buffer, received);
                goto cleanup;
            }
        }
    }

    // Buffer full but request not complete
    wm_log_error("Request too large or incomplete");
    send_simple_response(client_sock, 400, "{\"error\":\"Request too large\"}");

cleanup:
    if (recv_buffer) {
        tls_mem_free(recv_buffer);
    }
    closesocket(client_sock);
}

/**
 * Server task - accepts connections and handles requests
 */
static void mcp_server_task(void *arg)
{
    struct sockaddr_in client_addr;
    socklen_t addr_len;
    int client_sock;

    wm_log_info("MCP Server task started on port %d", server_ctx.port);

    while (server_ctx.running) {
        addr_len = sizeof(client_addr);

        // Accept connection (blocking)
        client_sock = accept(server_ctx.listen_sock,
                            (struct sockaddr *)&client_addr,
                            &addr_len);

        if (client_sock < 0) {
            if (server_ctx.running) {
                wm_log_error("Accept failed: %d", client_sock);
                tls_os_time_delay(100); // Brief delay before retry
            }
            continue;
        }

        wm_log_info("Client connected");

        // Handle client request (blocking - can take seconds for ELM327)
        handle_client(client_sock);

        wm_log_info("Client disconnected");
    }

    wm_log_info("MCP Server task exiting");
    tls_os_task_del(MCP_SERVER_TASK_PRIORITY, NULL);
}

int mcp_server_init(u16 port)
{
    struct sockaddr_in server_addr;
    int opt = 1;
    int ret;

    // Check if already running
    if (server_ctx.running) {
        wm_log_warn("Server already running");
        return WM_SUCCESS;
    }

    // Initialize tools (includes ELM327 init)
    if (mcp_tools_init() != WM_SUCCESS) {
        wm_log_error("Failed to initialize tools");
        return WM_FAILED;
    }

    // Create socket
    server_ctx.listen_sock = socket(AF_INET, SOCK_STREAM, 0);
    if (server_ctx.listen_sock < 0) {
        wm_log_error("Failed to create socket");
        return WM_FAILED;
    }

    // Set socket options
    setsockopt(server_ctx.listen_sock, SOL_SOCKET, SO_REUSEADDR,
               &opt, sizeof(opt));

    // Bind to port
    memset(&server_addr, 0, sizeof(server_addr));
    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(port);

    ret = bind(server_ctx.listen_sock, (struct sockaddr *)&server_addr,
               sizeof(server_addr));
    if (ret < 0) {
        wm_log_error("Failed to bind to port %d", port);
        closesocket(server_ctx.listen_sock);
        return WM_FAILED;
    }

    // Listen
    ret = listen(server_ctx.listen_sock, 2);
    if (ret < 0) {
        wm_log_error("Failed to listen");
        closesocket(server_ctx.listen_sock);
        return WM_FAILED;
    }

    server_ctx.port = port;
    server_ctx.running = 1;

    // Create server task
    ret = tls_os_task_create(&server_ctx.task_handle,
                            "mcp_server",
                            mcp_server_task,
                            NULL,
                            (u8 *)mcp_server_task_stk,
                            MCP_SERVER_TASK_STACK_SIZE,
                            MCP_SERVER_TASK_PRIORITY,
                            0);

    if (ret != TLS_OS_SUCCESS) {
        wm_log_error("Failed to create server task");
        server_ctx.running = 0;
        closesocket(server_ctx.listen_sock);
        return WM_FAILED;
    }

    wm_log_info("MCP Server initialized on port %d", port);

    return WM_SUCCESS;
}

int mcp_server_deinit(void)
{
    if (!server_ctx.running) {
        return WM_FAILED;
    }

    // Stop server
    server_ctx.running = 0;

    // Close listen socket (will unblock accept())
    if (server_ctx.listen_sock >= 0) {
        closesocket(server_ctx.listen_sock);
        server_ctx.listen_sock = -1;
    }

    // Note: Task will exit on its own when accept() fails
    // We could wait for it here if needed

    wm_log_info("MCP Server stopped");

    return WM_SUCCESS;
}

int mcp_server_is_running(void)
{
    return server_ctx.running;
}
