#include "wifi_manager.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/net/dhcpv4.h>
#include <zephyr/sys/printk.h>

#define WIFI_CONNECT_ATTEMPTS     4
#define WIFI_ATTEMPT_TIMEOUT_MS   15000
#define WIFI_RETRY_DELAY_MS       2000

static struct net_mgmt_event_callback wifi_cb;
static struct net_mgmt_event_callback ipv4_cb;

static volatile bool s_wifi_connected = false;
static volatile bool s_ip_obtained = false;
static volatile bool s_wifi_failed = false;

static void wifi_mgmt_event_handler(struct net_mgmt_event_callback *cb,
                                    uint64_t mgmt_event,
                                    struct net_if *iface)
{
    if (mgmt_event == NET_EVENT_WIFI_CONNECT_RESULT) {
        const struct wifi_status *status = (const struct wifi_status *)cb->info;
        if (status && status->status == 0) {
            printk("[Wi-Fi] Connected to Access Point successfully!\n");
            s_wifi_connected = true;
            net_dhcpv4_start(iface);
        } else {
            printk("[Wi-Fi] Connection failed\n");
            s_wifi_connected = false;
            s_wifi_failed = true;
        }
    } else if (mgmt_event == NET_EVENT_WIFI_DISCONNECT_RESULT) {
        printk("[Wi-Fi] Disconnected from Access Point\n");
        s_wifi_connected = false;
        s_ip_obtained = false;
        s_wifi_failed = true;
    }
}

static void ipv4_mgmt_event_handler(struct net_mgmt_event_callback *cb,
                                    uint64_t mgmt_event,
                                    struct net_if *iface)
{
    if (mgmt_event == NET_EVENT_IPV4_ADDR_ADD) {
        char buf[16] = {0};
        const struct net_in_addr *addr = net_if_ipv4_get_global_addr(iface, NET_ADDR_PREFERRED);
        if (addr) {
            net_addr_ntop(AF_INET, addr, buf, sizeof(buf));
            printk("[Wi-Fi] DHCP IP Address Obtained: %s\n", buf);
            s_ip_obtained = true;
        } else {
            printk("[Wi-Fi] IPv4 Address added\n");
            s_ip_obtained = true;
        }
    }
}

int wifi_manager_init(void)
{
    net_mgmt_init_event_callback(&wifi_cb, wifi_mgmt_event_handler,
                                 NET_EVENT_WIFI_CONNECT_RESULT | NET_EVENT_WIFI_DISCONNECT_RESULT);
    net_mgmt_add_event_callback(&wifi_cb);

    net_mgmt_init_event_callback(&ipv4_cb, ipv4_mgmt_event_handler, NET_EVENT_IPV4_ADDR_ADD);
    net_mgmt_add_event_callback(&ipv4_cb);

    printk("[Wi-Fi] Manager initialized.\n");
    return 0;
}

struct net_if *wifi_manager_get_iface(void)
{
    return net_if_get_default();
}

int wifi_manager_connect(const char *ssid, const char *password)
{
    struct net_if *iface = wifi_manager_get_iface();
    if (!iface) {
        printk("[Wi-Fi] Default network interface not found!\n");
        return -1;
    }

    struct wifi_connect_req_params params = {0};
    params.ssid = (const uint8_t *)ssid;
    params.ssid_length = strlen(ssid);
    params.psk = (const uint8_t *)password;
    params.psk_length = strlen(password);
    params.channel = WIFI_CHANNEL_ANY;
    params.security = (password && strlen(password) > 0) ? WIFI_SECURITY_TYPE_PSK : WIFI_SECURITY_TYPE_NONE;

    for (int attempt = 1; attempt <= WIFI_CONNECT_ATTEMPTS; attempt++) {
        printk("[Wi-Fi] Initiating connection to SSID: %s (attempt %d/%d)...\n",
               ssid, attempt, WIFI_CONNECT_ATTEMPTS);
        s_wifi_connected = false;
        s_ip_obtained = false;
        s_wifi_failed = false;

        int ret = net_mgmt(NET_REQUEST_WIFI_CONNECT, iface, &params, sizeof(params));
        if (ret) {
            printk("[Wi-Fi] Connection request failed: %d\n", ret);
        } else {
            /* Wait for association + DHCP, or an early failure. */
            int waited = 0;
            while (waited < WIFI_ATTEMPT_TIMEOUT_MS &&
                   !s_wifi_failed &&
                   (!s_wifi_connected || !s_ip_obtained)) {
                k_sleep(K_MSEC(100));
                waited += 100;
            }

            if (s_wifi_connected && s_ip_obtained) {
                return 0;
            }

            if (!s_wifi_failed) {
                printk("[Wi-Fi] Attempt timed out waiting for connection/DHCP\n");
            }
        }

        if (attempt < WIFI_CONNECT_ATTEMPTS) {
            printk("[Wi-Fi] Retrying in %d ms...\n", WIFI_RETRY_DELAY_MS);
            net_dhcpv4_stop(iface);
            (void)net_mgmt(NET_REQUEST_WIFI_DISCONNECT, iface, NULL, 0);
            k_sleep(K_MSEC(WIFI_RETRY_DELAY_MS));
        }
    }

    printk("[Wi-Fi] Connection failed after %d attempts\n", WIFI_CONNECT_ATTEMPTS);
    return -1;
}

bool wifi_manager_is_connected(void)
{
    return s_wifi_connected && s_ip_obtained;
}