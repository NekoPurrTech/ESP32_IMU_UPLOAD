#ifndef __NETWORK_H
#define __NETWORK_H

#include "esp_err.h"
#include <stdbool.h>

#define WIFI_SSID       "MengBowen-iPhone"
#define WIFI_PASSWORD   "20030615"
#define WIFI_MAX_RETRY  5

esp_err_t wifi_init(void);
esp_err_t wifi_connect_blocking(void);
bool wifi_is_connected(void);

#endif