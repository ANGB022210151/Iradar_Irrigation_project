/*
 * wifi.h
 *
 *  Created on: 21 Aug 2025
 *      Author: Ang Wei Ding
 */

#ifndef WIFI_H
#define WIFI_H

#include "esp_event.h"
#include "freertos/event_groups.h"


// WiFi credentials
#define WIFI_SSID "iRadar-2.4Ghz"
#define WIFI_PASS "iradar3%@M6;<"

//#define WIFI_SSID "angwei"
//#define WIFI_PASS "abcd1234"

//#define WIFI_SSID "TheCrackHouse-2.4G"
//#define WIFI_PASS "Try2H@ck!"
#define WIFI_CONNECTED_BIT BIT0
extern EventGroupHandle_t wifi_event_group;

// WiFi event handler declaration
void event_handler(void* arg, esp_event_base_t event_base, int32_t event_id, void* event_data);
void wifi_init_sta(void);

#endif // WIFI_H
