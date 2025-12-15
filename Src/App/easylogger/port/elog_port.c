/*
 * This file is part of the EasyLogger Library.
 *
 * Copyright (c) 2015, Armink, <armink.ztl@gmail.com>
 *
 * Permission is hereby granted, free of charge, to any person obtaining
 * a copy of this software and associated documentation files (the
 * 'Software'), to deal in the Software without restriction, including
 * without limitation the rights to use, copy, modify, merge, publish,
 * distribute, sublicense, and/or sell copies of the Software, and to
 * permit persons to whom the Software is furnished to do so, subject to
 * the following conditions:
 *
 * The above copyright notice and this permission notice shall be
 * included in all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED 'AS IS', WITHOUT WARRANTY OF ANY KIND,
 * EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
 * IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
 * CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
 * TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
 * SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
 *
 * Function: Portable interface for each platform.
 * Created on: 2015-04-28
 */

#include <elog.h>

#include <string.h>
#include "wm_include.h"
#include "task.h"

#if (TLS_CONFIG_UDP_SYSLOG == CFG_ON)
#include "wm_sockets.h"
#include <stdio.h>
#endif

#define ELOG_USE_TASK_OUTPUT       1

#if ELOG_USE_TASK_OUTPUT

#define ELOG_QUEUE_SIZE            32
#define ELOG_TASK_PRIO             30
#define ELOG_TASK_SIZE             256

static tls_os_queue_t *elog_queue = NULL;

static OS_STK elog_task_stk[ELOG_TASK_SIZE];

#else /* ELOG_USE_TASK_OUTPUT */

static tls_os_sem_t *elog_lock = NULL;

#endif /* ELOG_USE_TASK_OUTPUT */

#if (TLS_CONFIG_UDP_SYSLOG == CFG_ON)
static int syslog_socket = -1;
static struct sockaddr_in syslog_server;
static bool syslog_initialized = FALSE;

/* Syslog severity levels (RFC 3164) */
#define SYSLOG_SEVERITY_EMERG     0  /* Emergency - system is unusable */
#define SYSLOG_SEVERITY_ALERT     1  /* Alert - action must be taken immediately */
#define SYSLOG_SEVERITY_CRIT      2  /* Critical */
#define SYSLOG_SEVERITY_ERR       3  /* Error */
#define SYSLOG_SEVERITY_WARNING   4  /* Warning */
#define SYSLOG_SEVERITY_NOTICE    5  /* Notice - normal but significant */
#define SYSLOG_SEVERITY_INFO      6  /* Informational */
#define SYSLOG_SEVERITY_DEBUG     7  /* Debug */

/* Syslog facility - user-level messages */
#define SYSLOG_FACILITY_USER      1

/* Calculate priority value: (facility * 8) + severity */
#define SYSLOG_PRIORITY(facility, severity) ((facility << 3) | severity)

/**
 * Parse severity level from formatted log string
 *
 * @param log   Formatted log message
 * @param size  Message size
 * @return syslog severity (0-7)
 */
static int elog_parse_severity(const char *log, size_t size) {
    int severity = SYSLOG_SEVERITY_INFO;  /* Default severity */

    /* Try to extract severity from log prefix if available */
    if (size > 2 && log[0] == '[') {
        if (log[1] == 'A') severity = SYSLOG_SEVERITY_EMERG;   /* [A]ssert */
        else if (log[1] == 'E') severity = SYSLOG_SEVERITY_ERR;      /* [E]rror */
        else if (log[1] == 'W') severity = SYSLOG_SEVERITY_WARNING;  /* [W]arn */
        else if (log[1] == 'I') severity = SYSLOG_SEVERITY_INFO;     /* [I]nfo */
        else if (log[1] == 'D') severity = SYSLOG_SEVERITY_DEBUG;    /* [D]ebug */
        else if (log[1] == 'V') severity = SYSLOG_SEVERITY_DEBUG;    /* [V]erbose */
    }

    return severity;
}

/**
 * Send syslog message via UDP
 *
 * @param severity  Syslog severity level (0-7)
 * @param log       Log message
 * @param size      Message size
 */
static void elog_syslog_send(int severity, const char *log, size_t size) {
    if (!syslog_initialized || syslog_socket < 0) {
        return;
    }

    /* RFC 3164 syslog format: <PRI>TIMESTAMP HOSTNAME MESSAGE
     * We use a simplified version without timestamp for embedded systems
     * Format: <PRI>HOSTNAME: MESSAGE
     *
     * Use heap allocation to avoid stack overflow in task with limited stack
     */
    char *syslog_msg = tls_mem_alloc(512);
    if (!syslog_msg) {
        return;  /* Silently fail if out of memory */
    }

    int priority = SYSLOG_PRIORITY(SYSLOG_FACILITY_USER, severity);

    /* Build syslog message */
    int len = snprintf(syslog_msg, 512, "<%d>%s: %.*s",
                       priority, TLS_CONFIG_UDP_SYSLOG_HOSTNAME, (int)size, log);

    if (len > 0 && len < 512) {
        /* Send to syslog server - non-blocking, we don't care if it fails */
        sendto(syslog_socket, syslog_msg, len, 0,
               (struct sockaddr *)&syslog_server, sizeof(syslog_server));
    }

    tls_mem_free(syslog_msg);
}
#endif


#if ELOG_USE_TASK_OUTPUT
static void elog_task_entry(void *data)
{
    int  ret;
    void *msg;

    for( ; ; )
	{
		ret = tls_os_queue_receive(elog_queue, (void **)&msg, 0, 0);
		if (TLS_OS_SUCCESS == ret)
		{
            char *log_msg = (char *)msg;
            size_t log_size = strlen(log_msg);

            /* Output to console */
            printf("%s", log_msg);

#if (TLS_CONFIG_UDP_SYSLOG == CFG_ON)
            /* Send to UDP syslog server (safe from task context) */
            if (syslog_initialized && syslog_socket >= 0) {
                int severity = elog_parse_severity(log_msg, log_size);
                elog_syslog_send(severity, log_msg, log_size);
            }
#endif

            tls_mem_free(msg);
		}
	}
}
#endif

#if (TLS_CONFIG_UDP_SYSLOG == CFG_ON)
/**
 * Initialize UDP syslog
 *
 * @return 0 on success, -1 on failure
 */
static int elog_syslog_init(void) {
    /* Create UDP socket */
    syslog_socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (syslog_socket < 0) {
        printf("Failed to create syslog socket\r\n");
        return -1;
    }

    /* Set socket to non-blocking mode to avoid blocking on send */
    int flags = 1;
    if (ioctlsocket(syslog_socket, FIONBIO, &flags) < 0) {
        printf("Failed to set syslog socket non-blocking\r\n");
        closesocket(syslog_socket);
        syslog_socket = -1;
        return -1;
    }

    /* Configure syslog server address */
    memset(&syslog_server, 0, sizeof(syslog_server));
    syslog_server.sin_family = AF_INET;
    syslog_server.sin_port = htons(TLS_CONFIG_UDP_SYSLOG_SERVER_PORT);
    syslog_server.sin_addr.s_addr = ipaddr_addr(TLS_CONFIG_UDP_SYSLOG_SERVER_IP);

    syslog_initialized = TRUE;
    printf("UDP Syslog initialized - Server: %s:%d\r\n",
           TLS_CONFIG_UDP_SYSLOG_SERVER_IP, TLS_CONFIG_UDP_SYSLOG_SERVER_PORT);

    return 0;
}

/**
 * Map EasyLogger level to syslog severity
 *
 * @param level  EasyLogger level
 * @return syslog severity (0-7)
 */
static int elog_level_to_syslog_severity(uint8_t level) {
    switch (level) {
        case ELOG_LVL_ASSERT:
            return SYSLOG_SEVERITY_EMERG;
        case ELOG_LVL_ERROR:
            return SYSLOG_SEVERITY_ERR;
        case ELOG_LVL_WARN:
            return SYSLOG_SEVERITY_WARNING;
        case ELOG_LVL_INFO:
            return SYSLOG_SEVERITY_INFO;
        case ELOG_LVL_DEBUG:
            return SYSLOG_SEVERITY_DEBUG;
        case ELOG_LVL_VERBOSE:
            return SYSLOG_SEVERITY_DEBUG;
        default:
            return SYSLOG_SEVERITY_NOTICE;
    }
}

/**
 * Cleanup UDP syslog
 */
static void elog_syslog_deinit(void) {
    if (syslog_socket >= 0) {
        closesocket(syslog_socket);
        syslog_socket = -1;
    }
    syslog_initialized = FALSE;
}
#endif

/**
 * EasyLogger port initialize
 *
 * @return result
 */
ElogErrCode elog_port_init(void) {
    ElogErrCode result = ELOG_NO_ERR;

    /* add your code here */
    int ret = TLS_OS_SUCCESS;

#if ELOG_USE_TASK_OUTPUT
    ret |= tls_os_queue_create(&elog_queue, ELOG_QUEUE_SIZE);

    ret |= tls_os_task_create(NULL, NULL, elog_task_entry,
                             (void *)0, (void *)elog_task_stk,
                             ELOG_TASK_SIZE * sizeof(u32),
                             ELOG_TASK_PRIO, 0);
#else
    ret |= tls_os_sem_create(&elog_lock, 1);
#endif

    if (TLS_OS_SUCCESS != ret)
    {
        result = ELOG_ERR;
        printf("elog init error\r\n");
    }

#if (TLS_CONFIG_UDP_SYSLOG == CFG_ON)
    /* Initialize UDP syslog - may fail if network not ready yet
     * User can call wm_log_syslog_init() manually after network is up
     */
    elog_syslog_init();
#endif

    return result;
}

/**
 * output log port interface
 *
 * @param log output of log
 * @param size log size
 */
void elog_port_output(const char *log, size_t size) {

    /* add your code here */
#if ELOG_USE_TASK_OUTPUT
    char *msg = tls_mem_alloc(size + 1);
    if (NULL == msg)
    {
        printf("elog malloc error: %.*s", (int)size, log);
        return;
    }
    memcpy(msg, log, size);
    msg[size] = '\0';
    int ret = tls_os_queue_send(elog_queue, (void *)msg, 0);
    if (TLS_OS_SUCCESS != ret)
    {
        tls_mem_free(msg);
        printf("elog send error: %.*s", (int)size, log);
    }
#else
    printf("%.*s", (int)size, log);

#if (TLS_CONFIG_UDP_SYSLOG == CFG_ON)
    /* WARNING: When ELOG_USE_TASK_OUTPUT is disabled, UDP syslog is sent
     * directly in caller's context. This may cause deadlock if called from
     * LwIP TCP/IP callbacks. Enable ELOG_USE_TASK_OUTPUT to avoid this issue.
     */
    int severity = elog_parse_severity(log, size);
    elog_syslog_send(severity, log, size);
#endif
#endif
}

/**
 * output lock
 */
void elog_port_output_lock(void) {

    /* add your code here */
#if ELOG_USE_TASK_OUTPUT
    /* don't use lock */
#else
    tls_os_sem_acquire(elog_lock, 0);
#endif
}

/**
 * output unlock
 */
void elog_port_output_unlock(void) {

    /* add your code here */
#if ELOG_USE_TASK_OUTPUT
    /* don't use lock */
#else
    tls_os_sem_release(elog_lock);
#endif
}

/**
 * get current time interface
 *
 * @return current time
 */
const char *elog_port_get_time(void) {

    /* add your code here */
    static char elog_timestr[16];
    u32 ticks = tls_os_get_time();
    sprintf(elog_timestr, "%u.%02u", ticks / HZ, ticks % HZ);
    return elog_timestr;
}

/**
 * get current process name interface
 *
 * @return current process name
 */
const char *elog_port_get_p_info(void) {

    /* add your code here */
    return "";
}

/**
 * get current thread name interface
 *
 * @return current thread name
 */
const char *elog_port_get_t_info(void) {

    /* add your code here */
    const char * pcTaskName;
    const char * pcNoTask = "Task";
#if INCLUDE_pcTaskGetTaskName
    if( xTaskGetSchedulerState() != taskSCHEDULER_NOT_STARTED )
    {
        pcTaskName = (const char *)pcTaskGetTaskName( NULL );
    }
    else
#endif
    {
        pcTaskName = pcNoTask;
    }
    return pcTaskName;
}

void wm_log_init(void)
{
    /* initialize EasyLogger */
    elog_init();

    /* set EasyLogger log format */
    elog_set_fmt(ELOG_LVL_ASSERT, ELOG_FMT_ALL);
    elog_set_fmt(ELOG_LVL_ERROR, ELOG_FMT_LVL | ELOG_FMT_TAG | ELOG_FMT_TIME);
    elog_set_fmt(ELOG_LVL_WARN, ELOG_FMT_LVL | ELOG_FMT_TAG | ELOG_FMT_TIME);
    elog_set_fmt(ELOG_LVL_INFO, ELOG_FMT_LVL | ELOG_FMT_TAG | ELOG_FMT_TIME);
    elog_set_fmt(ELOG_LVL_DEBUG, ELOG_FMT_ALL & ~ELOG_FMT_FUNC);
    elog_set_fmt(ELOG_LVL_VERBOSE, ELOG_FMT_ALL & ~ELOG_FMT_FUNC);
#ifdef ELOG_COLOR_ENABLE
    elog_set_text_color_enabled(TRUE);
#endif
    /* start EasyLogger */
    elog_start();
}

#if (TLS_CONFIG_UDP_SYSLOG == CFG_ON)
/**
 * Initialize UDP syslog manually
 * Call this after network is up if automatic initialization failed
 *
 * @return 0 on success, -1 on failure
 */
int wm_log_syslog_init(void)
{
    return elog_syslog_init();
}

/**
 * Deinitialize UDP syslog
 */
void wm_log_syslog_deinit(void)
{
    elog_syslog_deinit();
}

/**
 * Check if UDP syslog is initialized and ready
 *
 * @return true if initialized, false otherwise
 */
bool wm_log_syslog_is_ready(void)
{
    return syslog_initialized;
}
#endif
