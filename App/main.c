#define LOG_TAG "Main"

#include "wm_include.h"
#include "wm_http_fwup.h"
#include "wm_watchdog.h"
#include "wm_log.h"
// The file wifi_credentials.h should define WIFI_SSID and WIFI_PASSWORD
// and is NOT checked into source control
#include "wifi_credentials.h"
#include "wm_app_config.h"
#include "elm327.h"
#include "mcp_server.h"

// Flag to track when IP is obtained
static volatile u8 ip_obtained = 0;

// OTA task function
static void ota_update()
{
	int ret;
	char firmware_url[sizeof(FIRMWARE_SERVER "/" FIRMWARE_FILENAME)];
	snprintf(firmware_url, sizeof(firmware_url), "%s/%s", FIRMWARE_SERVER, FIRMWARE_FILENAME);

	wm_log_info("Checking for OTA Firmware Update, Firmware URL: %s", firmware_url);
	ret = t_http_fwup(firmware_url);

	if (ret == 0)
	{
		wm_log_info("OTA Update Successful! Rebooting to apply new firmware...");
		tls_os_time_delay(HZ * 2);  // Wait 2 seconds before reboot
		tls_sys_reset();  // Reboot to apply the new firmware
	}
	else
	{
		wm_log_info("OTA Update not available, Error code: %d", ret);
	}
}

// Network status callback
static void con_net_status_changed_event(u8 status)
{
    switch(status)
    {
    case NETIF_WIFI_JOIN_SUCCESS:
        wm_log_info("NETIF_WIFI_JOIN_SUCCESS");
        break;
    case NETIF_WIFI_JOIN_FAILED:
        wm_log_error("NETIF_WIFI_JOIN_FAILED");
        break;
    case NETIF_WIFI_DISCONNECTED:
        wm_log_warn("NETIF_WIFI_DISCONNECTED");
        break;
    case NETIF_IP_NET_UP:
    {
        struct tls_ethif *tmpethif = tls_netif_get_ethif();
        print_ipaddr(&tmpethif->ip_addr);
#if TLS_CONFIG_IPV6
        print_ipaddr(&tmpethif->ip6_addr[0]);
        print_ipaddr(&tmpethif->ip6_addr[1]);
        print_ipaddr(&tmpethif->ip6_addr[2]);
#endif
        ip_obtained = 1;  // Signal that IP has been obtained
    }
    break;
    default:
        wm_log_warn("UNKNOWN STATE:%d", status);
        break;
    }
}

// Main entry point: this is where the code of your application starts
void UserMain(void)
{
	int ret;
	struct tls_param_ip *ip_param = NULL;
	u8 wireless_protocol = 0;

	// Initialize logging system first
	wm_log_init();

	wm_log_info("Diagnostic ELM237 MCP Server Firmware Starting...");

	// Disconnect any existing WiFi connection
	tls_wifi_disconnect();

	// Set wireless protocol to infrastructure (station) mode
	tls_param_get(TLS_PARAM_ID_WPROTOCOL, (void *)&wireless_protocol, TRUE);
	if (TLS_PARAM_IEEE80211_INFRA != wireless_protocol)
	{
		tls_wifi_softap_destroy();  // Destroy any AP mode
		wireless_protocol = TLS_PARAM_IEEE80211_INFRA;
		tls_param_set(TLS_PARAM_ID_WPROTOCOL, (void *)&wireless_protocol, FALSE);
		wm_log_info("Set to infrastructure (station) mode");
	}

	// Disable oneshot configuration mode
	tls_wifi_set_oneshot_flag(0);

	// Enable DHCP
	ip_param = tls_mem_alloc(sizeof(struct tls_param_ip));
	if (ip_param)
	{
		tls_param_get(TLS_PARAM_ID_IP, ip_param, FALSE);
		ip_param->dhcp_enable = TRUE;
		tls_param_set(TLS_PARAM_ID_IP, ip_param, FALSE);
		tls_mem_free(ip_param);
		wm_log_info("DHCP enabled");
	}

	// Register network interface status callback
	tls_netif_add_status_event(con_net_status_changed_event);

	// Disable WiFi power save mode
	tls_wifi_set_psflag(0, 0);

	// Connect to WiFi access point
	wm_log_info("Connecting to WiFi: %s", WIFI_SSID);
	ret = tls_wifi_connect((u8 *)WIFI_SSID, strlen(WIFI_SSID),
	                       (u8 *)WIFI_PASSWORD, strlen(WIFI_PASSWORD));

	if (ret == WM_SUCCESS)
	{
		wm_log_info("WiFi connection initiated, please wait...");
	}
	else
	{
		wm_log_error("Failed to start WiFi connection (error %d)", ret);
		return;  // Exit if WiFi connection failed
	}

	// Wait for IP address to be obtained via DHCP
	wm_log_info("Waiting for IP address...");
	while (!ip_obtained)
	{
		tls_os_time_delay(HZ / 10);  // Wait 100ms
	}

	wm_log_info("IP address obtained");

#if (TLS_CONFIG_UDP_SYSLOG == CFG_ON)
	if (wm_log_syslog_init() == 0) {
		wm_log_info("UDP syslog initialized - remote logging active");
	} else {
		wm_log_error("Failed to initialize UDP syslog");
	}
	tls_os_time_delay(HZ * 2);
#endif

#if ENABLE_OTA
	ota_update();
#endif

	// Initialize ELM327
	if (elm327_init() != WM_SUCCESS) {
		wm_log_error("Failed to initialize ELM327");
		return;
	}

	// Start MCP server on port 80
	if (mcp_server_init(80) != WM_SUCCESS) {
		wm_log_error("Failed to start MCP server");
	}

	wm_log_info("Setup complete. Entering main loop...");

	while (1) {
		tls_os_time_delay(HZ * 10);  // Sleep for 10 seconds
	}
}

