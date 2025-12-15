/**
 * @file    mcp_http.c
 *
 * @brief   HTTP Protocol Handling for MCP Server
 * 
 * @author  castlebbs
 */

#define LOG_TAG "MCP/HTTP"

#include <string.h>
#include <stdio.h>
#include "mcp_http.h"
#include "wm_log.h"

/**
 * Find line ending in buffer
 */
static const char* find_line_end(const char *start, const char *end)
{
    while (start < end - 1) {
        if (start[0] == '\r' && start[1] == '\n') {
            return start;
        }
        start++;
    }
    return NULL;
}

/**
 * Find header value in buffer
 */
static int find_header_value(const char *buffer, u32 len, const char *header_name,
                              char *value, u32 value_size)
{
    const char *end = buffer + len;
    const char *line_start = buffer;
    const char *line_end;
    u32 header_name_len = strlen(header_name);

    // Skip request line
    line_end = find_line_end(line_start, end);
    if (!line_end) return WM_FAILED;
    line_start = line_end + 2;

    // Search through headers
    while (line_start < end) {
        line_end = find_line_end(line_start, end);
        if (!line_end) break;

        // Empty line marks end of headers
        if (line_end == line_start) break;

        // Check if this line starts with our header name
        if (line_end - line_start > header_name_len) {
            if (strncasecmp(line_start, header_name, header_name_len) == 0) {
                const char *colon = line_start + header_name_len;
                if (*colon == ':') {
                    // Skip colon and whitespace
                    colon++;
                    while (colon < line_end && (*colon == ' ' || *colon == '\t')) {
                        colon++;
                    }

                    // Copy value
                    u32 value_len = line_end - colon;
                    if (value_size == 0) {
                        return WM_FAILED;
                    }
                    if (value_len >= value_size) {
                        value_len = value_size - 1;
                    }
                    memcpy(value, colon, value_len);
                    value[value_len] = '\0';
                    return WM_SUCCESS;
                }
            }
        }

        line_start = line_end + 2;
    }

    value[0] = '\0';
    return WM_FAILED;
}

/**
 * Parse Content-Length header from buffer
 */
int mcp_http_get_content_length(const char *buffer, u32 len, u32 *content_length)
{
    char value[32];
    int ret;

    if (!buffer || !content_length) {
        return WM_FAILED;
    }

    ret = find_header_value(buffer, len, "Content-Length", value, sizeof(value));
    if (ret != WM_SUCCESS) {
        *content_length = 0;
        return WM_FAILED;
    }

    // Parse the numeric value with overflow protection
    *content_length = 0;
    const char *p = value;
    while (*p >= '0' && *p <= '9') {
        u32 digit = *p - '0';

        // Check for overflow before multiplying
        if (*content_length > (0xFFFFFFFF / 10)) {
            // Would overflow
            *content_length = 0xFFFFFFFF;
            return WM_FAILED;
        }

        u32 temp = *content_length * 10;

        // Check for overflow before adding
        if (temp > (0xFFFFFFFF - digit)) {
            // Would overflow
            *content_length = 0xFFFFFFFF;
            return WM_FAILED;
        }

        *content_length = temp + digit;
        p++;
    }

    return WM_SUCCESS;
}

int mcp_http_parse_request(const char *buffer, u32 len, mcp_http_request_t *request)
{
    const char *end = buffer + len;
    const char *line_end;
    const char *space1, *space2;

    if (!buffer || !request || len < 10) {
        return WM_FAILED;
    }

    memset(request, 0, sizeof(mcp_http_request_t));

    // Parse request line: METHOD PATH HTTP/1.x
    line_end = find_line_end(buffer, end);
    if (!line_end) {
        return WM_FAILED;
    }

    // Find first space (after method)
    space1 = buffer;
    while (space1 < line_end && *space1 != ' ') space1++;
    if (space1 >= line_end) return WM_FAILED;

    // Copy method
    u32 method_len = space1 - buffer;
    if (method_len >= sizeof(request->method)) {
        method_len = sizeof(request->method) - 1;
    }
    memcpy(request->method, buffer, method_len);
    request->method[method_len] = '\0';

    // Find second space (after path)
    space2 = space1 + 1;
    while (space2 < line_end && *space2 != ' ') space2++;
    if (space2 >= line_end) return WM_FAILED;

    // Copy path
    u32 path_len = space2 - (space1 + 1);
    if (path_len >= sizeof(request->path)) {
        path_len = sizeof(request->path) - 1;
    }
    memcpy(request->path, space1 + 1, path_len);
    request->path[path_len] = '\0';

    // Parse headers
    find_header_value(buffer, len, "Accept", request->accept, sizeof(request->accept));
    find_header_value(buffer, len, "MCP-Protocol-Version", request->protocol_version,
                     sizeof(request->protocol_version));

    // Find body (after double CRLF)
    const char *body_start = buffer;
    while (body_start < end - 3) {
        if (body_start[0] == '\r' && body_start[1] == '\n' &&
            body_start[2] == '\r' && body_start[3] == '\n') {
            body_start += 4;
            request->body = (char*)body_start;
            request->body_len = end - body_start;
            break;
        }
        body_start++;
    }

    return WM_SUCCESS;
}

const char* mcp_http_get_status_text(int status_code)
{
    switch (status_code) {
        case 200: return "OK";
        case 202: return "Accepted";
        case 400: return "Bad Request";
        case 404: return "Not Found";
        case 405: return "Method Not Allowed";
        case 413: return "Payload Too Large";
        case 500: return "Internal Server Error";
        default: return "Unknown";
    }
}

int mcp_http_build_response(const mcp_http_response_t *response, char *buffer, u32 buffer_size)
{
    int written = 0;
    int ret;

    if (!response || !buffer || buffer_size < 128) {
        return -1;
    }

    // Status line
    ret = snprintf(buffer + written, buffer_size - written,
                   "HTTP/1.1 %d %s\r\n",
                   response->status_code,
                   response->status_text ? response->status_text :
                       mcp_http_get_status_text(response->status_code));
    if (ret < 0 || ret >= buffer_size - written) return -1;
    written += ret;

    // Content-Type header (if provided)
    if (response->content_type && response->content_type[0]) {
        ret = snprintf(buffer + written, buffer_size - written,
                       "Content-Type: %s\r\n", response->content_type);
        if (ret < 0 || ret >= buffer_size - written) return -1;
        written += ret;
    }

    // Content-Length header
    ret = snprintf(buffer + written, buffer_size - written,
                   "Content-Length: %u\r\n", response->body_len);
    if (ret < 0 || ret >= buffer_size - written) return -1;
    written += ret;

    // Connection: close
    ret = snprintf(buffer + written, buffer_size - written,
                   "Connection: close\r\n");
    if (ret < 0 || ret >= buffer_size - written) return -1;
    written += ret;

    // For 405, add Allow header
    if (response->status_code == 405) {
        ret = snprintf(buffer + written, buffer_size - written,
                       "Allow: POST\r\n");
        if (ret < 0 || ret >= buffer_size - written) return -1;
        written += ret;
    }

    // End of headers
    ret = snprintf(buffer + written, buffer_size - written, "\r\n");
    if (ret < 0 || ret >= buffer_size - written) return -1;
    written += ret;

    // Body
    if (response->body && response->body_len > 0) {
        if (written + response->body_len >= buffer_size) {
            return -1;
        }
        memcpy(buffer + written, response->body, response->body_len);
        written += response->body_len;
    }

    return written;
}

int mcp_http_validate_headers(const mcp_http_request_t *request)
{
    // Check for Accept header containing application/json
    if (!request->accept[0]) {
        wm_log_warn("Validation failed: missing Accept header");
        return 0;
    }
    if (strstr(request->accept, "application/json") == NULL) {
        wm_log_warn("Validation failed: Accept header does not contain application/json");
        return 0;
    }

    // Check for MCP-Protocol-Version header
    
    return 1;
}
