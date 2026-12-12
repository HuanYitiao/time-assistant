#ifndef TA_WIFI_H
#define TA_WIFI_H

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

/**
 * Start the station without waiting for an IP address. Requires NVS to be initialised beforehand.
 */
esp_err_t wifi_start(void);

/** Wait for the station to obtain an IP address or exhaust its configured retries. */
esp_err_t wifi_wait_for_ip(uint32_t timeout_ms);

/** Start another configured retry cycle after wifi_wait_for_ip reports failure. */
esp_err_t wifi_retry_connect(void);

/** Return whether the station currently has an IP address. */
bool wifi_is_connected(void);

/**
 * Join the configured network and block until an IP address is obtained or retries are exhausted.
 * Pass UINT32_MAX as timeout to wait indefinitely.
 */
esp_err_t wifi_connect_blocking(void);

#endif
