/**
 * @file    mcp_jsonrpc.c
 *
 * @brief   JSON-RPC 2.0 Message Handling
 * 
 * @author  castlebbs
 */

#define LOG_TAG "MCP/JSON"

#include <string.h>
#include <stdlib.h>
#include "mcp_jsonrpc.h"
#include "wm_mem.h"
#include "wm_log.h"

int mcp_jsonrpc_parse(const char *json_str, mcp_jsonrpc_request_t *request)
{
    cJSON *root = NULL;
    cJSON *jsonrpc = NULL;
    cJSON *method = NULL;
    cJSON *params = NULL;
    cJSON *id = NULL;

    if (!json_str || !request) {
        return WM_FAILED;
    }

    memset(request, 0, sizeof(mcp_jsonrpc_request_t));

    // Parse JSON
    root = cJSON_Parse(json_str);
    if (!root) {
        wm_log_error("Failed to parse JSON string");
        // log the original string for debugging
        wm_log_error("Original JSON: %s", json_str);
        wm_log_error("Original request: %s", json_str);
        return WM_FAILED;
    }

    // Check jsonrpc version
    jsonrpc = cJSON_GetObjectItem(root, "jsonrpc");
    if (!jsonrpc || jsonrpc->type != cJSON_String ||
        strcmp(jsonrpc->valuestring, "2.0") != 0) {
        wm_log_error("Invalid or missing jsonrpc version");
        cJSON_Delete(root);
        return WM_FAILED;
    }

    // Get method (required)
    method = cJSON_GetObjectItem(root, "method");
    if (!method || method->type != cJSON_String) {
        wm_log_error("Missing or invalid method field");
        cJSON_Delete(root);
        return WM_FAILED;
    }

    // Copy method name
    size_t method_len = strlen(method->valuestring);
    request->method = tls_mem_alloc(method_len + 1);
    if (!request->method) {
        wm_log_error("Failed to allocate memory for method name");
        cJSON_Delete(root);
        return WM_FAILED;
    }
    memcpy(request->method, method->valuestring, method_len);
    request->method[method_len] = '\0';

    // Get params (optional)
    params = cJSON_GetObjectItem(root, "params");
    if (params) {
        request->params = cJSON_Duplicate(params, 1);
    }

    // Get id (optional - if missing, it's a notification)
    id = cJSON_GetObjectItem(root, "id");
    if (id) {
        request->id = cJSON_Duplicate(id, 1);
        request->type = JSONRPC_REQUEST;
    } else {
        request->id = NULL;
        request->type = JSONRPC_NOTIFICATION;
    }

    wm_log_debug("Parsed JSON-RPC %s: method=%s, has_params=%d",
                request->type == JSONRPC_NOTIFICATION ? "notification" : "request",
                request->method,
                request->params != NULL);

    cJSON_Delete(root);
    return WM_SUCCESS;
}

void mcp_jsonrpc_free_request(mcp_jsonrpc_request_t *request)
{
    if (!request) return;

    if (request->method) {
        tls_mem_free(request->method);
        request->method = NULL;
    }

    if (request->params) {
        cJSON_Delete(request->params);
        request->params = NULL;
    }

    if (request->id) {
        cJSON_Delete(request->id);
        request->id = NULL;
    }
}

char* mcp_jsonrpc_build_response(cJSON *id, cJSON *result)
{
    cJSON *response = cJSON_CreateObject();
    char *json_str;

    if (!response) {
        wm_log_error("Failed to create response object");
        return NULL;
    }

    cJSON_AddStringToObject(response, "jsonrpc", "2.0");

    if (id) {
        cJSON_AddItemToObject(response, "id", cJSON_Duplicate(id, 1));
    } else {
        cJSON_AddNullToObject(response, "id");
    }

    if (result) {
        cJSON_AddItemToObject(response, "result", result);
    } else {
        cJSON_AddNullToObject(response, "result");
    }

    json_str = cJSON_PrintUnformatted(response);
    cJSON_Delete(response);

    wm_log_debug("Built JSON-RPC success response");

    return json_str;
}

char* mcp_jsonrpc_build_error(cJSON *id, int code, const char *message, cJSON *data)
{
    cJSON *response = cJSON_CreateObject();
    cJSON *error = cJSON_CreateObject();
    char *json_str;

    if (!response || !error) {
        wm_log_error("Failed to create error response object");
        if (response) cJSON_Delete(response);
        if (error) cJSON_Delete(error);
        return NULL;
    }

    cJSON_AddStringToObject(response, "jsonrpc", "2.0");

    if (id) {
        cJSON_AddItemToObject(response, "id", cJSON_Duplicate(id, 1));
    } else {
        cJSON_AddNullToObject(response, "id");
    }

    cJSON_AddNumberToObject(error, "code", code);
    cJSON_AddStringToObject(error, "message", message ? message : "Error");

    if (data) {
        cJSON_AddItemToObject(error, "data", data);
    }

    cJSON_AddItemToObject(response, "error", error);

    json_str = cJSON_PrintUnformatted(response);
    cJSON_Delete(response);

    wm_log_error("Built JSON-RPC error response: code=%d, message=%s",
                 code, message ? message : "Error");

    return json_str;
}
