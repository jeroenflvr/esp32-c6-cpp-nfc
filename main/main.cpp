#include "driver/gpio.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace {
#if CONFIG_IDF_TARGET_ESP32C5
constexpr gpio_num_t led = GPIO_NUM_27;
#elif CONFIG_IDF_TARGET_ESP32C6
constexpr gpio_num_t led = GPIO_NUM_15;
#else
#error "This project supports ESP32-C5 and ESP32-C6 only"
#endif

constexpr TickType_t half_period = pdMS_TO_TICKS(500);
}

extern "C" void app_main()
{
    ESP_ERROR_CHECK(gpio_reset_pin(led));
    ESP_ERROR_CHECK(gpio_set_direction(led, GPIO_MODE_OUTPUT));

    while (true) {
        ESP_ERROR_CHECK(gpio_set_level(led, 0));
        vTaskDelay(half_period);
        ESP_ERROR_CHECK(gpio_set_level(led, 1));
        vTaskDelay(half_period);
    }
}
