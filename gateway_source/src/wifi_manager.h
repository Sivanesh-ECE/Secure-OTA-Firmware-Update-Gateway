#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <stdbool.h>
#include <zephyr/net/net_if.h>

#define CONFIG_OTA_WIFI_SSID     "OPPO A59 5G"
#define CONFIG_OTA_WIFI_PASSWORD "12345678"

int wifi_manager_init(void);
int wifi_manager_connect(const char *ssid, const char *password);
bool wifi_manager_is_connected(void);
struct net_if *wifi_manager_get_iface(void);

#endif /* WIFI_MANAGER_H */
