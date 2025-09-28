#include "timefunction.h"
#include "esp_log.h"
#include "esp_sntp.h"
#include "esp_wifi.h"    // <-- Add this include
#include <time.h>

static const char *TIME_TAG = "TIME";

void show_time(void) {
    time_t now;
    struct tm timeinfo = {0};
    time(&now);
    localtime_r(&now, &timeinfo);
    static const char *WEEKDAY[] = {
        "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"
    };
    ESP_LOGI(TIME_TAG,
             "Current date/time: %04d-%02d-%02d %02d:%02d:%02d (%s)",
             timeinfo.tm_year + 1900,
             timeinfo.tm_mon + 1,
             timeinfo.tm_mday,
             timeinfo.tm_hour,
             timeinfo.tm_min,
             timeinfo.tm_sec,
             WEEKDAY[timeinfo.tm_wday]);
}

void try_sntp_and_wait(int max_retries, bool *success) {
    time_t now = 0;
    struct tm timeinfo = {0};
    int retry = 0;
    *success = false;
    while (timeinfo.tm_year < (2016 - 1900) && ++retry <= max_retries) {
        ESP_LOGI(TIME_TAG, "Waiting for system time to be set... (%d/%d)", retry, max_retries);
        vTaskDelay(2000 / portTICK_PERIOD_MS);
        time(&now);
        localtime_r(&now, &timeinfo);
    }
    if (timeinfo.tm_year >= (2016 - 1900)) {
        *success = true;
    }
}

void init_time(void) {
    bool time_set = false;
    int wifi_retries = 0;
    const int max_wifi_retries = 5; // Only allow one WiFi reconnect attempt

    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "time.google.com");
    esp_sntp_init();

    do {
        try_sntp_and_wait(10, &time_set);

        if (!time_set) {
            ESP_LOGW(TIME_TAG, "System time was NOT set after SNTP attempt!");
            if (wifi_retries < max_wifi_retries) {
                // Disconnect and reconnect WiFi
                ESP_LOGW(TIME_TAG, "Attempting to re-establish WiFi connection...");
                esp_wifi_disconnect();
                vTaskDelay(2000 / portTICK_PERIOD_MS); // Wait for disconnect
                esp_wifi_connect();
                vTaskDelay(5000 / portTICK_PERIOD_MS); // Give time to reconnect
                wifi_retries++;
                // Re-init SNTP (optional, but safe)
                esp_sntp_stop();
                esp_sntp_init();
            }
        }
    } while (!time_set && wifi_retries <= max_wifi_retries);

    if (time_set) {
        ESP_LOGI(TIME_TAG, "System time is set.");
    } else {
        ESP_LOGE(TIME_TAG, "Failed to set system time after reconnecting WiFi!");
    }
    setenv("TZ", "CST-8", 1);
    tzset();
}