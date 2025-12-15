/**
 * @file    mcp_server.c
 *
 * @brief   MCP HTTP Server Implementation (Raw IP-based)
 * 
 * @author  castlebbs
 * 
 *  This is not used, this was an experiment to use raw IP sockets. This works
 *  but since ELM327 driver is blocking with a semaphore, this approach is not
 *  the right one without major changes to the ELM327 driver to make it non-blocking.
 */

#define LOG_TAG "MCP/Server"

#include <string.h>
#include <stdio.h>
#include "mcp_server.h"
#include "mcp_http.h"
#include "mcp_jsonrpc.h"
#include "mcp_methods.h"
#include "mcp_tools.h"
#include "wm_mem.h"
#include "wm_log.h"
#include "lwip/tcp.h"
#include "lwip/ip_addr.h"

// Server state
static struct tcp_pcb *mcp_server_pcb = NULL;
static int server_running = 0;

// Connection state
struct mcp_conn_state {
    char request_buffer[MCP_HTTP_MAX_REQUEST_SIZE];
    u32 received_bytes;
    struct tcp_pcb *pcb;
    u8 headers_complete;       // Flag: headers fully received
    u32 content_length;        // Parsed Content-Length value (0 if none)
    u32 header_end_pos;        // Position where headers end (after \r\n\r\n)
};

/**
 * Close connection and free state
 */
static void mcp_close_conn(struct tcp_pcb *pcb, struct mcp_conn_state *state)
{
    if (state) {
        tls_mem_free(state);
    }

    if (pcb) {
        tcp_arg(pcb, NULL);
        tcp_recv(pcb, NULL);
        tcp_err(pcb, NULL);
        tcp_close(pcb);
    }
}

/**
 * Send HTTP response and close connection
 */
static void mcp_send_response(struct tcp_pcb *pcb, struct mcp_conn_state *state,
                               const mcp_http_response_t *response)
{
    char *response_buffer;
    int response_len;
    err_t err;

    // Allocate response buffer on heap to avoid stack overflow in TCP callback
    response_buffer = (char *)tls_mem_alloc(4096);
    if (!response_buffer) {
        wm_log_error("Failed to allocate response buffer");
        mcp_close_conn(pcb, state);
        return;
    }

    // Build response
    response_len = mcp_http_build_response(response, response_buffer, 4096);
    if (response_len < 0) {
        wm_log_error("Failed to build HTTP response");
        tls_mem_free(response_buffer);
        // Failed to build response
        mcp_close_conn(pcb, state);
        return;
    }

    // Send response
    err = tcp_write(pcb, response_buffer, response_len, TCP_WRITE_FLAG_COPY);
    if (err == ERR_OK) {
        tcp_output(pcb);
    } else {
        wm_log_error("Failed to send response: lwIP error %d", err);
    }

    tls_mem_free(response_buffer);

    // Close connection
    mcp_close_conn(pcb, state);
}

/**
 * Handle HTTP request
 */
static void mcp_handle_request(struct tcp_pcb *pcb, struct mcp_conn_state *state)
{
    mcp_http_request_t request;
    mcp_http_response_t response;
    mcp_jsonrpc_request_t jsonrpc_request;
    char *jsonrpc_response = NULL;
    int ret;


    int len = state->received_bytes;
    if (len >= sizeof(state->request_buffer))
        len = sizeof(state->request_buffer) - 1;

    state->request_buffer[len] = '\0';   // ensure null-termination

    wm_log_debug("Received request:\n%s", state->request_buffer);

    // Parse HTTP request
    ret = mcp_http_parse_request(state->request_buffer, state->received_bytes, &request);
    if (ret != WM_SUCCESS) {
        wm_log_error("Failed to parse HTTP request");
        // Bad request
        response.status_code = 400;
        response.status_text = NULL;
        response.content_type = "application/json";
        response.body = "{\"error\":\"Bad request\"}";
        response.body_len = strlen(response.body);
        mcp_send_response(pcb, state, &response);
        return;
    }

    // Check if path is /mcp
    if (strcmp(request.path, "/mcp") != 0) {
        // Not found
        response.status_code = 404;
        response.status_text = NULL;
        response.content_type = "application/json";
        response.body = "{\"error\":\"Not found\"}";
        response.body_len = strlen(response.body);
        mcp_send_response(pcb, state, &response);
        return;
    }

    // Handle GET - return 405
    if (strcmp(request.method, "GET") == 0) {
        response.status_code = 405;
        response.status_text = NULL;
        response.content_type = NULL;
        response.body = "";
        response.body_len = 0;
        mcp_send_response(pcb, state, &response);
        return;
    }

    // Handle POST
    if (strcmp(request.method, "POST") == 0) {
        // Validate headers
        if (!mcp_http_validate_headers(&request)) {
            response.status_code = 400;
            response.status_text = NULL;
            response.content_type = "application/json";
            response.body = "{\"error\":\"Missing required headers\"}";
            response.body_len = strlen(response.body);
            mcp_send_response(pcb, state, &response);
            return;
        }

        // log request.body for debugging
        wm_log_info("Request body: %s", request.body);

        // Parse JSON-RPC request
        ret = mcp_jsonrpc_parse(request.body, &jsonrpc_request);
        if (ret != WM_SUCCESS) {
            wm_log_error("Failed to parse JSON-RPC request");
            // Parse error
            jsonrpc_response = mcp_jsonrpc_build_error(NULL, JSONRPC_PARSE_ERROR,
                                                       "Parse error", NULL);
            response.status_code = 200;
            response.status_text = NULL;
            response.content_type = "application/json";
            response.body = jsonrpc_response;
            response.body_len = strlen(jsonrpc_response);
            mcp_send_response(pcb, state, &response);
            tls_mem_free(jsonrpc_response);
            return;
        }

        // Log JSON-RPC request
        wm_log_debug("%s %s -> %s",
                    request.method, request.path, jsonrpc_request.method);

        // Check if it's a notification
        if (jsonrpc_request.type == JSONRPC_NOTIFICATION) {
            // Return 202 Accepted with no body
            mcp_jsonrpc_free_request(&jsonrpc_request);
            response.status_code = 202;
            response.status_text = NULL;
            response.content_type = NULL;
            response.body = "";
            response.body_len = 0;
            mcp_send_response(pcb, state, &response);
            return;
        }

        // Dispatch to method handler
        cJSON *result = NULL;
        cJSON *error = NULL;
        ret = mcp_methods_dispatch(jsonrpc_request.method, jsonrpc_request.params,
                                   &result, &error);

        if (error) {
            cJSON *code = cJSON_GetObjectItem(error, "code");
            cJSON *message = cJSON_GetObjectItem(error, "message");
            wm_log_error("Error %d: %s",
                         code ? code->valueint : -1,
                         (message && message->valuestring) ? message->valuestring : "unknown");
        }

        // Build JSON-RPC response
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
            response.status_code = 200;
            response.status_text = NULL;
            response.content_type = "application/json";
            response.body = jsonrpc_response;
            response.body_len = strlen(jsonrpc_response);
            mcp_send_response(pcb, state, &response);
            tls_mem_free(jsonrpc_response);
        } else {
            response.status_code = 500;
            response.status_text = NULL;
            response.content_type = "application/json";
            response.body = "{\"error\":\"Internal server error\"}";
            response.body_len = strlen(response.body);
            mcp_send_response(pcb, state, &response);
        }
        return;
    }

    // Method not allowed
    response.status_code = 405;
    response.status_text = NULL;
    response.content_type = NULL;
    response.body = "";
    response.body_len = 0;
    mcp_send_response(pcb, state, &response);
}

/**
 * TCP receive callback
 */
static err_t mcp_recv_callback(void *arg, struct tcp_pcb *pcb, struct pbuf *p, err_t err)
{
    struct mcp_conn_state *state = (struct mcp_conn_state *)arg;
    struct pbuf *q;
    u32 copy_len;

    if (err != ERR_OK || p == NULL) {
        // Connection closed or error
        if (p) {
            tcp_recved(pcb, p->tot_len);
            pbuf_free(p);
        }
        mcp_close_conn(pcb, state);
        return ERR_OK;
    }

    // Copy data from pbuf chain
    for (q = p; q != NULL; q = q->next) {
        copy_len = q->len;
        if (state->received_bytes + copy_len > sizeof(state->request_buffer)) {
            copy_len = sizeof(state->request_buffer) - state->received_bytes;
        }

        if (copy_len > 0) {
            memcpy(state->request_buffer + state->received_bytes, q->payload, copy_len);
            state->received_bytes += copy_len;
        }
    }

    // Acknowledge received data
    tcp_recved(pcb, p->tot_len);
    pbuf_free(p);

    // If headers not yet complete, search for double CRLF
    if (!state->headers_complete && state->received_bytes >= 4) {
        char *search_start = state->request_buffer;
        char *search_end = state->request_buffer + state->received_bytes - 3;

        for (char *pos = search_start; pos <= search_end; pos++) {
            if (pos[0] == '\r' && pos[1] == '\n' &&
                pos[2] == '\r' && pos[3] == '\n') {

                // Found end of headers
                state->headers_complete = 1;
                state->header_end_pos = (pos - state->request_buffer) + 4;

                // Parse Content-Length header
                if (mcp_http_get_content_length(state->request_buffer,
                                                state->header_end_pos,
                                                &state->content_length) != WM_SUCCESS) {
                    // No Content-Length header or parse error - assume no body
                    state->content_length = 0;
                }

                // Reject Content-Length that exceeds maximum request size
                if (state->content_length > MCP_HTTP_MAX_REQUEST_SIZE) {
                    wm_log_error("Content-Length too large: %u (max: %u)",
                                state->content_length, MCP_HTTP_MAX_REQUEST_SIZE);
                    mcp_http_response_t response;
                    response.status_code = 413;
                    response.status_text = "Payload Too Large";
                    response.content_type = "application/json";
                    response.body = "{\"error\":\"Request payload too large\"}";
                    response.body_len = strlen(response.body);
                    mcp_send_response(pcb, state, &response);
                    return ERR_OK;
                }

                wm_log_debug("Headers complete at pos %u, Content-Length: %u",
                           state->header_end_pos, state->content_length);
                break;
            }
        }
    }

    // If headers complete, check if we have received the complete body
    if (state->headers_complete) {
        u32 expected_total = state->header_end_pos + state->content_length;

        if (state->received_bytes >= expected_total) {
            // Complete request received - handle it
            wm_log_debug("Complete request received (%u bytes)", state->received_bytes);
            mcp_handle_request(pcb, state);
            return ERR_OK;
        }

        // Check if expected total would exceed buffer
        if (expected_total > sizeof(state->request_buffer)) {
            // Request too large
            wm_log_error("Request too large: expected %u bytes, buffer size %u",
                        expected_total, sizeof(state->request_buffer));
            mcp_http_response_t response;
            response.status_code = 400;
            response.status_text = NULL;
            response.content_type = "application/json";
            response.body = "{\"error\":\"Request too large\"}";
            response.body_len = strlen(response.body);
            mcp_send_response(pcb, state, &response);
            return ERR_OK;
        }
    }

    // Check if buffer is full but headers not complete
    if (!state->headers_complete &&
        state->received_bytes >= sizeof(state->request_buffer)) {
        // Headers too large
        wm_log_error("Headers too large: received %u bytes", state->received_bytes);
        mcp_http_response_t response;
        response.status_code = 400;
        response.status_text = NULL;
        response.content_type = "application/json";
        response.body = "{\"error\":\"Request headers too large\"}";
        response.body_len = strlen(response.body);
        mcp_send_response(pcb, state, &response);
        return ERR_OK;
    }

    // Wait for more data
    return ERR_OK;
}

/**
 * TCP error callback
 */
static void mcp_err_callback(void *arg, err_t err)
{
    struct mcp_conn_state *state = (struct mcp_conn_state *)arg;

    wm_log_error("TCP error callback: err=%d", err);

    // Free state (pcb is already freed by lwIP)
    if (state) {
        tls_mem_free(state);
    }
}

/**
 * TCP accept callback
 */
static err_t mcp_accept_callback(void *arg, struct tcp_pcb *newpcb, err_t err)
{
    struct mcp_conn_state *state;

    (void)arg;  // Unused

    if (err != ERR_OK || newpcb == NULL) {
        wm_log_error("Accept failed: err=%d", err);
        return ERR_VAL;
    }

    // Allocate connection state
    state = (struct mcp_conn_state *)tls_mem_alloc(sizeof(struct mcp_conn_state));
    if (!state) {
        wm_log_error("Failed to allocate connection state");
        tcp_close(newpcb);
        return ERR_MEM;
    }

    memset(state, 0, sizeof(struct mcp_conn_state));
    state->pcb = newpcb;

    // Set callbacks
    tcp_arg(newpcb, state);
    tcp_recv(newpcb, mcp_recv_callback);
    tcp_err(newpcb, mcp_err_callback);

    return ERR_OK;
}

int mcp_server_init(u16 port)
{
    err_t err;

    // Check if already running
    if (server_running) {
        return WM_SUCCESS;
    }

    // Initialize tools (includes ELM327 init)
    if (mcp_tools_init() != WM_SUCCESS) {
        return WM_FAILED;
    }

    // Create TCP PCB
    mcp_server_pcb = tcp_new();
    if (!mcp_server_pcb) {
        return WM_FAILED;
    }

    // Allow address reuse
    ip_set_option(mcp_server_pcb, SOF_REUSEADDR);

    // Bind to port
    err = tcp_bind(mcp_server_pcb, IP_ADDR_ANY, port);
    if (err != ERR_OK) {
        tcp_close(mcp_server_pcb);
        mcp_server_pcb = NULL;
        return WM_FAILED;
    }

    // Listen
    mcp_server_pcb = tcp_listen(mcp_server_pcb);
    if (!mcp_server_pcb) {
        return WM_FAILED;
    }

    // Set accept callback
    tcp_arg(mcp_server_pcb, mcp_server_pcb);
    tcp_accept(mcp_server_pcb, mcp_accept_callback);

    server_running = 1;

    wm_log_info("MCP Server started on port %d", port);

    return WM_SUCCESS;
}

int mcp_server_deinit(void)
{
    if (!server_running || !mcp_server_pcb) {
        return WM_FAILED;
    }

    tcp_arg(mcp_server_pcb, NULL);
    tcp_accept(mcp_server_pcb, NULL);
    tcp_close(mcp_server_pcb);
    mcp_server_pcb = NULL;
    server_running = 0;

    return WM_SUCCESS;
}

int mcp_server_is_running(void)
{
    return server_running;
}
