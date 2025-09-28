/*
 * mqtt.c
 *
 *  Created on: 21 Aug 2025
 *      Author: Ang Wei Ding
 */

#include "mqtt.h"
#include "esp_log.h"
#include "mqtt_client.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>
#include "nvs_flash.h"
#include "nvs.h"
#include "cJSON.h"




extern volatile bool solenoid_flag;
extern volatile bool schedule_flag;
extern volatile bool moisture_flag;



static const char *MQTT_TAG = "From MQTT client";
static const char *NVS_TAG = "ScheduleNVS";
esp_mqtt_client_handle_t mqttClient;



void parse_and_store_schedule(const char *json_str) {
    cJSON *root = cJSON_Parse(json_str);
    if (!root) {
        ESP_LOGE(NVS_TAG, "JSON parse error");
        return;
    }
    }
    

void save_schedule_to_nvs(const char *json) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open("storage", NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(NVS_TAG, "Error opening NVS: %s", esp_err_to_name(err));
        return;
    }

    err = nvs_set_str(handle, "schedule", json);
    if (err == ESP_OK) {
        ESP_LOGI(NVS_TAG, "Schedule saved successfully: %s", json);
    } else {
        ESP_LOGE(NVS_TAG, "Error saving schedule: %s", esp_err_to_name(err));
    }

    nvs_commit(handle);
    nvs_close(handle);
}


char *load_schedule_from_nvs(void) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open("storage", NVS_READONLY, &handle);
    if (err != ESP_OK) {
        ESP_LOGE(NVS_TAG, "Error opening NVS: %s", esp_err_to_name(err));
        return NULL;
    }

    size_t required_size;
    err = nvs_get_str(handle, "schedule", NULL, &required_size);
    if (err != ESP_OK) {
        ESP_LOGW(NVS_TAG, "No schedule found in NVS");
        nvs_close(handle);
        return NULL;
    }

    char *json = malloc(required_size);
    nvs_get_str(handle, "schedule", json, &required_size);

    nvs_close(handle);
    return json;
}

void save_mode_to_nvs(const char *json) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open("storage", NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        nvs_set_str(handle, "mode", json);   // <-- different key!
        nvs_commit(handle);
        nvs_close(handle);
    }
}

char *load_mode_from_nvs(void) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open("storage", NVS_READONLY, &handle);
    if (err != ESP_OK) {
        ESP_LOGE("MODE", "Error opening NVS: %s", esp_err_to_name(err));
        return NULL;
    }
    size_t required_size;
    err = nvs_get_str(handle, "mode", NULL, &required_size);
    if (err != ESP_OK) {
        nvs_close(handle);
        return NULL;
    }
    char *json = malloc(required_size);
    nvs_get_str(handle, "mode", json, &required_size);
    nvs_close(handle);
    return json;
}

void mqtt_publish_sensor_data(float humidity, float temperature)
{
	char message[64];
    // Format: Humidity: 57.3% Temperature: 28.6C
    snprintf(message, sizeof(message), "humidity: %.1f%% temperature: %.1f°C", humidity, temperature);
	int msg_id = esp_mqtt_client_publish(mqttClient,
                                             "Iradar_Irrigation/sensor",
                                             message,
                                             0,   // length 0 means auto-calculate strlen()
                                             0,   // QoS 0
                                             0);  // retain = 0
   	if (msg_id >= 0) {
            ESP_LOGI(MQTT_TAG, "Sent Data: %s", message);
	} else {
            ESP_LOGI(MQTT_TAG, "Error msg_id:%d while sending data", msg_id);
	}                                           
	
}

void mqtt_publish_solenoid_valve_state(uint8_t coil)
{
    char message[32];  // enough space for "ON/CLOSED" or "OFF/OPEN"
    
    if (coil == 1) {
        snprintf(message, sizeof(message), "ON/CLOSED");
    } else if (coil == 0) {
        snprintf(message, sizeof(message), "OFF/OPEN");
    } else {
		snprintf(message, sizeof(message), "DEFAULT");
	}

    int msg_id = esp_mqtt_client_publish(mqttClient,
                                         "Iradar_Irrigation/solenoid_valve",
                                         message,
                                         0,   // length 0 means auto-calc strlen()
                                         0,   // QoS 0
                                         0);  // retain = 0

    if (msg_id >= 0) {
        ESP_LOGI(MQTT_TAG, "Sent Data: %s", message);
    } else {
        ESP_LOGE(MQTT_TAG, "Error msg_id:%d while sending data", msg_id);
    }
}


void save_moisture_profile_to_nvs(const char *json) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open("storage", NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        nvs_set_str(handle, "moisture", json);
        nvs_commit(handle);
        nvs_close(handle);
    }
}

char *load_moisture_profile_from_nvs(void) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open("storage", NVS_READONLY, &handle);
    if (err != ESP_OK) return NULL;
    size_t required_size;
    err = nvs_get_str(handle, "moisture", NULL, &required_size);
    if (err != ESP_OK) {
        nvs_close(handle);
        return NULL;
    }
    char *json = malloc(required_size);
    nvs_get_str(handle, "moisture", json, &required_size);
    nvs_close(handle);
    return json;
}

// MQTT Publish Task
void test_mqtt_publish_task(void *pvParameters)
{
    const char *message = "hello";
    while (1) {
        int msg_id = esp_mqtt_client_publish(mqttClient,
                                             "Iradar_Irrigation/sensor",
                                             message,
                                             0,   // length 0 means auto-calculate strlen()
                                             0,   // QoS 0
                                             0);  // retain = 0
        if (msg_id >= 0) {
            ESP_LOGI(MQTT_TAG, "Sent Data: %s", message);
        } else {
            ESP_LOGI(MQTT_TAG, "Error msg_id:%d while sending data", msg_id);
        }
        vTaskDelay(pdMS_TO_TICKS(2000)); // send every 2 seconds
    }
}

// MQTT Event Handler
void mqtt_event_handler(void *handler_args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    ESP_LOGD(MQTT_TAG, "Event dispatched from event loop base=%s, event_id=%" PRIi32, base, event_id);
    esp_mqtt_event_handle_t event = event_data;
    esp_mqtt_client_handle_t client = event->client;
    int msg_id;
    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED: 
        ESP_LOGI(MQTT_TAG, "MQTT_EVENT_CONNECTED");
        msg_id = esp_mqtt_client_subscribe(client, "Iradar_Irrigation/schedule", 0);
        msg_id = esp_mqtt_client_subscribe(client, "Iradar_Irrigation/moisture_profile", 0);        
       	msg_id = esp_mqtt_client_subscribe(client, "Iradar_Irrigation/mode", 0);

        ESP_LOGI(MQTT_TAG, "sent subscribe successful, msg_id=%d", msg_id);
        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGI(MQTT_TAG, "MQTT_EVENT_DISCONNECTED");
        break;

    case MQTT_EVENT_SUBSCRIBED:
        ESP_LOGI(MQTT_TAG, "MQTT_EVENT_SUBSCRIBED, msg_id=%d, return code=0x%02x ", event->msg_id, (uint8_t)*event->data);
        break;

    case MQTT_EVENT_UNSUBSCRIBED:
        ESP_LOGI(MQTT_TAG, "MQTT_EVENT_UNSUBSCRIBED, msg_id=%d", event->msg_id);
        break;

    case MQTT_EVENT_PUBLISHED:
        ESP_LOGI(MQTT_TAG, "MQTT_EVENT_PUBLISHED, msg_id=%d", event->msg_id);
        break;

	case MQTT_EVENT_DATA:
	    ESP_LOGI(MQTT_TAG, "MQTT_EVENT_DATA");
	    printf("TOPIC=%.*s\r\n", event->topic_len, event->topic);
	    printf("DATA=%.*s\r\n", event->data_len, event->data);
	
	    // Copy topic into a buffer
	    char topic[64];
	    memset(topic, 0, sizeof(topic));
	    snprintf(topic, sizeof(topic), "%.*s", event->topic_len, event->topic);  
	
		char *payload = malloc(event->data_len + 1);
		if (payload == NULL) {
	    ESP_LOGE(MQTT_TAG, "Malloc failed for payload");
	    return;
		}
		memcpy(payload, event->data, event->data_len);
		payload[event->data_len] = '\0';
	    	
		if (strcmp(topic, "Iradar_Irrigation/mode") == 0) {
		    cJSON *root = cJSON_Parse(payload);
		    if (root == NULL) {
		        ESP_LOGW(MQTT_TAG, "Failed to parse JSON: %s", payload);
		    } else {
		        // Extract values safely
		        cJSON *manual = cJSON_GetObjectItemCaseSensitive(root, "Manual");
		        cJSON *time   = cJSON_GetObjectItemCaseSensitive(root, "Time");
		        cJSON *moist  = cJSON_GetObjectItemCaseSensitive(root, "Moist");
		
		        if (cJSON_IsString(manual) && manual->valuestring != NULL) {
		            if (strcmp(manual->valuestring, "1") == 0) {
		                solenoid_flag = 1;
		                ESP_LOGI(MQTT_TAG, "Solenoid ON (Manual=1)");
		            } else {
		                solenoid_flag = 0;
		                ESP_LOGI(MQTT_TAG, "Solenoid OFF (Manual=0)");
		            }
		        }
		
		        if (cJSON_IsString(time) && time->valuestring != NULL) {
		            ESP_LOGI(MQTT_TAG, "Time mode = %s", time->valuestring);
		            // handle scheduleTaskHandle enable/disable here
		            if (strcmp(time->valuestring, "1") == 0) {
		                schedule_flag = 1;
		                ESP_LOGI(MQTT_TAG, "Schedule mode = 1");
		            } else {
		                schedule_flag = 0;
		                ESP_LOGI(MQTT_TAG, "Schedule mode = 0");
		            }		          	  
		        }
		
		        if (cJSON_IsString(moist) && moist->valuestring != NULL) {
		            ESP_LOGI(MQTT_TAG, "Moist mode = %s", moist->valuestring);
		            // handle moisture logic here
		            if (strcmp(moist->valuestring, "1") == 0) {
		                moisture_flag = 1;
		                ESP_LOGI(MQTT_TAG, "Moisture mode = 1");
		            } else {
		                moisture_flag = 0;
		                ESP_LOGI(MQTT_TAG, "Moisture mode = 0");
		            }			            
		        }
		        
				save_mode_to_nvs(payload);
		        cJSON_Delete(root); // free memory
		    }
		}
	    
	    
	    else if (strcmp(topic, "Iradar_Irrigation/schedule") == 0) {
	        // Quick check: JSON should start with '{'
	        if (payload[0] == '{') {   // <-- here: changed to single quotes
	            ESP_LOGI(MQTT_TAG, "Received schedule JSON");
	
	            // Save JSON to flash
	            save_schedule_to_nvs(payload);
	
	            // Parse JSON into schedule structs
	            parse_and_store_schedule(payload);
	
	            ESP_LOGI(MQTT_TAG, "Schedule updated successfully");
	        } else {
	            ESP_LOGW(MQTT_TAG, "Invalid JSON payload on %s", topic);
	        }
	    }
	    

		else if (strcmp(topic, "Iradar_Irrigation/moisture_profile") == 0) {
		    // Save JSON to NVS
		    save_moisture_profile_to_nvs(payload);
		
		    // Parse JSON and update thresholds immediately
		    cJSON *root = cJSON_Parse(payload);
		    if (!root) {
		        ESP_LOGE(MQTT_TAG, "Failed to parse moisture profile JSON");
		        free(payload);
		        break;
		    }
		
		    float old_min = min_hum;
		    float old_max = max_hum;
		    float old_target = target_hum;
		
		    // Defaults
		    min_hum = 40.0f;
		    max_hum = 40.0f;
		    target_hum = -1.0f;
		
		    cJSON *profiles = cJSON_GetObjectItem(root, "profiles");
		    if (profiles && cJSON_IsArray(profiles)) {
		        int count = cJSON_GetArraySize(profiles);
		        for (int i = 0; i < count; i++) {
		            cJSON *profile = cJSON_GetArrayItem(profiles, i);
		            cJSON *is_default = cJSON_GetObjectItem(profile, "default");
		            if (cJSON_IsBool(is_default) && cJSON_IsTrue(is_default)) {
		                cJSON *min = cJSON_GetObjectItem(profile, "min");
		                cJSON *max = cJSON_GetObjectItem(profile, "max");
		                cJSON *target = cJSON_GetObjectItem(profile, "target");
		                if (cJSON_IsNumber(min) && cJSON_IsNumber(max)) {
		                    min_hum = (float)min->valuedouble;
		                    max_hum = (float)max->valuedouble;
		                }
		                if (target && !cJSON_IsNull(target) && cJSON_IsNumber(target)) {
		                    target_hum = (float)target->valuedouble;
		                } else {
		                    target_hum = -1.0f;
		                }
		                break; // found default, stop
		            }
		        }
		    }
		
		    // Log changes
		    if (min_hum != old_min || max_hum != old_max || target_hum != old_target) {
		        ESP_LOGI(MQTT_TAG, "Moisture profile updated: min=%.2f, max=%.2f, target=%.2f", min_hum, max_hum, target_hum);
		    } else {
		        ESP_LOGI(MQTT_TAG, "Moisture profile received but no change detected.");
		    }
		
		    cJSON_Delete(root);
		}	    
	    
	    
	    // Unknown topic
	    else {
	        ESP_LOGW(MQTT_TAG, "Message received on unhandled topic: %s", topic);
	    }
	    
	    
	    
	    free(payload);
	    break;


    case MQTT_EVENT_ERROR:
        ESP_LOGI(MQTT_TAG, "MQTT_EVENT_ERROR");
        if (event->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
            ESP_LOGI(MQTT_TAG, "Last error code reported from esp-tls: 0x%x", event->error_handle->esp_tls_last_esp_err);
            ESP_LOGI(MQTT_TAG, "Last tls stack error number: 0x%x", event->error_handle->esp_tls_stack_err);
            ESP_LOGI(MQTT_TAG, "Last captured errno : %d (%s)",  event->error_handle->esp_transport_sock_errno,
                     strerror(event->error_handle->esp_transport_sock_errno));
        } else if (event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
            ESP_LOGI(MQTT_TAG, "Connection refused error: 0x%x", event->error_handle->connect_return_code);
        } else {
            ESP_LOGW(MQTT_TAG, "Unknown error type: 0x%x", event->error_handle->error_type);
        }
        break;

    default:
        ESP_LOGI(MQTT_TAG, "Other event id:%d", event->event_id);
        break;
    }
}

// MQTT Start
void mqtt_start(void)
{
    const esp_mqtt_client_config_t mqtt_cfg = {
        .broker = {
            .address.uri = "mqtt://broker.hivemq.com",
            .address.port = 1883
        },
    };

    esp_mqtt_client_handle_t client = esp_mqtt_client_init(&mqtt_cfg);
    mqttClient = client;
    /* The last argument may be used to pass data to the event handler, in this example mqtt_event_handler */
    esp_mqtt_client_register_event(client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(client);
}


