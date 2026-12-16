#include "application.h"
#include "departures_test.h"
#include "display_test.h"
#include "esp_log.h"
#include "inmp441_test.h"
#include "rgb_led_test.h"
#include "sr602_test.h"
#include "voice_test.h"

void app_main(void)
{
#if defined(CONFIG_TA_RUN_DEPARTURES_TEST)
    departures_test_start();
#elif defined(CONFIG_TA_RUN_SR602_TEST)
    sr602_test_run();
#elif defined(CONFIG_TA_RUN_DISPLAY_TEST)
    display_test_run();
#elif defined(CONFIG_TA_RUN_INMP441_TEST)
    inmp441_test_run();
#elif defined(CONFIG_TA_RUN_RGB_LED_TEST)
    rgb_led_test_run();
#elif defined(CONFIG_TA_RUN_VOICE_TEST)  // add these two lines
    voice_test_run();
#else
    ESP_ERROR_CHECK(application_start());
#endif
}
