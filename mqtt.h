/*
 * mqtt.h
 *
 *  Created on: 21 Aug 2025
 *      Author: Ang Wei Ding
 */

#ifndef MQTT_H
#define MQTT_H

#include "mqtt_client.h"
#include "esp_event.h"

extern esp_mqtt_client_handle_t mqttClient;
extern volatile bool solenoid_flag;
extern volatile bool schedule_flag;
extern volatile bool moisture_flag;
extern volatile float min_hum;
extern volatile float max_hum;
extern volatile float target_hum;


void test_mqtt_publish_task(void *pvParameters);
void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data);
void mqtt_start(void);
void mqtt_publish_sensor_data(float humidity, float temperature);
void mqtt_publish_solenoid_valve_state(uint8_t coil);
void save_schedule_to_nvs(const char *json);
char *load_schedule_from_nvs(void);
void save_mode_to_nvs(const char *json);
char *load_mode_from_nvs(void);
void save_moisture_profile_to_nvs(const char *json);
char *load_moisture_profile_from_nvs(void);

#endif // MQTT_H