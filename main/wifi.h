#ifndef TA_WIFI_H
#define TA_WIFI_H

#include "esp_err.h"

/**
 * Join the Wi-Fi network set in wifi_credentials.h and block until an IP
 * address is obtained or the retry limit is reached.
 *
 * Requires NVS to be initialised beforehand.
 */
esp_err_t wifi_connect_blocking(void);

#endif
