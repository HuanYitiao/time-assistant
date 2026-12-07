#include "departures_test.h"
#include "esp_log.h"

/* A plain constant rather than #ifdef blocks, so the test is always compiled. */
#ifdef CONFIG_TA_RUN_DEPARTURES_TEST
#define RUN_DEPARTURES_TEST true
#else
#define RUN_DEPARTURES_TEST false
#endif

static const char *TAG = "main";

void app_main(void)
{
    if (RUN_DEPARTURES_TEST)
    {
        departures_test_start();
        return;
    }

    ESP_LOGI(TAG, "Time Assistant started");
}
