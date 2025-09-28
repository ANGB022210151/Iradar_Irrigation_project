#include <stdio.h>
#include <stdbool.h>
#include <unistd.h>
#include <inttypes.h>
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_chip_info.h"
#include "esp_flash.h"
#include "esp_system.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "wifi.h"
#include "mqtt.h"
#include "timefunction.h"
#include "lcd.h"
#include "isr_button.h"
#include "mbcontroller.h"
#include "driver/uart.h"
#include "esp_sntp.h"
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include "driver/uart.h"
#include <time.h>
#include "esp_log.h"
#include "cJSON.h"
#include "esp_log.h"
#include "isr_button.h"
#include "freertos/event_groups.h"

// UART and Modbus settings 
#define MODBUS_UART_PORT_NUM      (1)
#define MODBUS_UART_BAUD_RATE     (9600)
#define MODBUS_UART_PIN_RX        (35)
#define MODBUS_UART_PIN_TX        (32)
#define MODBUS_UART_PIN_RTS       (21)
#define MODBUS_MASTER_RESPOND_TOUT_MS (10000)
#define MODBUS_SEND_TOUT_US           (30000)

// Hardware button GPIO pin
#define BUTTON_GPIO GPIO_NUM_19


// Variable initialization

// Global variable for temperature and humidity
float temperature = 0.0f;
float humidity = 0.0f;

// Initialize the default state of the irrigation modes
volatile bool solenoid_flag = false;
volatile bool schedule_flag = false;
volatile bool moisture_flag = false;

// Initialize the default state of the LCD
volatile bool lcd_ready = false;

//Initialize the default humidity threshold
volatile float min_hum = 40.0f;   // default fallback
volatile float max_hum = 40.0f;   // default fallback
volatile float target_hum = -1.0f; // -1 means not used

// Declare task handle
TaskHandle_t ReadSensorHandle = NULL;
TaskHandle_t PublishSensorHandle = NULL;
TaskHandle_t scheduleTaskHandle = NULL;
TaskHandle_t ValveControlHandle = NULL;
TaskHandle_t moisture_taskHandle = NULL;

// Declare mutex/Semaphore
SemaphoreHandle_t sensorDataMutex = NULL;
SemaphoreHandle_t lcdmutex = NULL;
SemaphoreHandle_t modbusMutex = NULL;

// Declare variable to process JSON file
cJSON *global_schedule = NULL;
cJSON *global_mode = NULL;
cJSON *global_moisture_profile = NULL;

// Function declaration
// CRC16 calculation for Modbus RTU
uint16_t modbus_crc16(const uint8_t *buf, uint16_t len) {
    uint16_t crc = 0xFFFF;
    for (uint16_t pos = 0; pos < len; pos++) {
        crc ^= (uint16_t)buf[pos];
        for (int i = 8; i != 0; i--) {
            if ((crc & 0x0001) != 0) {
                crc >>= 1;
                crc ^= 0xA001;
            } else
                crc >>= 1;
        }
    }
    return crc;
}

// Function to toggle relay to control the solenoid valve (through rs485 translator)
void toggle_relay(uint8_t slave_addr, uart_port_t uart_num, bool on)
{
    uint8_t req[8] = {0};
    req[0] = slave_addr;   // e.g., 0x01
    req[1] = 0x05;         // Function code: Write Single Coil

    req[2] = 0x00;         // Coil address high byte
    req[3] = 0x21;         // Coil address low byte (0x0020)

    if (on) {
        req[4] = 0xFF;     // Value to write high byte (0xFF00 = ON)
        req[5] = 0x00;     // Value to write low byte
    } else {
        req[4] = 0x00;     // Value to write high byte (0x0000 = OFF)
        req[5] = 0x00;     // Value to write low byte
    }

    uint16_t crc = modbus_crc16(req, 6);
    req[6] = crc & 0xFF;        // CRC low byte
    req[7] = (crc >> 8) & 0xFF; // CRC high byte

    // Send request on UART
    uart_write_bytes(uart_num, (const char*)req, 8);
    
    // Wait and read response
    uint8_t resp[8] = {0};
    int len = uart_read_bytes(uart_num, resp, sizeof(resp), 500 / portTICK_PERIOD_MS);

    // Print raw response bytes
    printf("Write Single Coil response (%d bytes): ", len);
    for (int i = 0; i < len; i++) {
        printf("%02X ", resp[i]);
    }
    printf("\n");

    // Validate response
    if (len == 8) {
        // Check if response matches request (except CRC, which can be recalculated)
        bool match = (resp[0] == req[0]) &&
                     (resp[1] == req[1]) &&
                     (resp[2] == req[2]) &&
                     (resp[3] == req[3]) &&
                     (resp[4] == req[4]) &&
                     (resp[5] == req[5]);
                     
        // Check CRC 
        uint16_t resp_crc = (resp[7] << 8) | resp[6];
        uint16_t calc_crc = modbus_crc16(resp, 6);

        if (match && resp_crc == calc_crc) {
            printf("Relay write command acknowledged by device (echo).\n");
        } else {
            printf("Relay write response did NOT match request or CRC! Possible communication error.\n");
        }
    } else {
        printf("Relay write: incomplete or no response!\n");
    }

}

// Function of read the relay status of the solenoid valve (through rs485 translator)
uint8_t coil = 0;
void read_relay_status(uint8_t slave_addr, uart_port_t uart_num)
{
    uint8_t req[8] = {0};
    req[0] = slave_addr;   // e.g., 0x01 (device address)
    req[1] = 0x01;         // Function code: Read Coil Status
    req[2] = 0x00;         // Start address high byte
    req[3] = 0x21;         // Start address low byte (0x0020)
    req[4] = 0x00;         // Quantity high byte
    req[5] = 0x01;         // Quantity low byte (read 1 coil)

    uint16_t crc = modbus_crc16(req, 6);
    req[6] = crc & 0xFF;        // CRC low byte
    req[7] = (crc >> 8) & 0xFF; // CRC high byte

    // Send request over UART
    uart_write_bytes(uart_num, (const char*)req, 8);

    // Wait and read response (typical response is 5 bytes for 1 coil)
    uint8_t resp[8] = {0};
    int len = uart_read_bytes(uart_num, resp, sizeof(resp), 500 / portTICK_PERIOD_MS);

    if (len == 6) {
        // Expected response:
        // resp[0]: slave_addr
        // resp[1]: function code (should be 0x01)
        // resp[2]: byte count (should be 0x01 for 1 coil)
        // resp[3]: coil status (bit 0: 1=ON/closed, 0=OFF/open)
        // resp[4-5]: CRC

        coil = resp[3] & 0x01;
        printf("Relay (coil 0x0020) status: %s\n", coil ? "ON/CLOSED" : "OFF/OPEN");
        mqtt_publish_solenoid_valve_state(coil);
        
    } else {
		mqtt_publish_solenoid_valve_state(2);
        printf("Failed to read relay status, bytes received: %d\n", len);
    }
}

// Function used to read the rs485 soil sensor values
void send_modbus_read(uint8_t slave_addr, uart_port_t uart_num) {
    uint8_t req[8] = {0};
    req[0] = slave_addr;   // 0x50
    req[1] = 0x03;         // function code: read holding registers
    req[2] = 0x00;         // start high
    req[3] = 0x00;         // start low
    req[4] = 0x00;         // num high
    req[5] = 0x07;         // num low

    uint16_t crc = modbus_crc16(req, 6);
    req[6] = crc & 0xFF;        // CRC low byte
    req[7] = (crc >> 8) & 0xFF; // CRC high byte

    // Send request on UART
    uart_write_bytes(uart_num, (const char*)req, 8);

    // Read response
    uint8_t data[128];
    int len = uart_read_bytes(uart_num, data, sizeof(data), 500 / portTICK_PERIOD_MS); // up to 500ms to wait

		//should receive 19 bytes of data (read datasheet)
    	if (len == 19) { 
        	// Humidity: bytes 3 and 4
        	// Semaphore for using rs485 translator
        	if (xSemaphoreTake(sensorDataMutex, portMAX_DELAY)) {
        	uint16_t raw_humidity = (data[3] << 8) | data[4];
        	humidity = raw_humidity * 0.1f;
        	
        	// Temperature: bytes 5 and 6
        	uint16_t raw_temperature = (data[5] << 8) | data[6];
        	temperature = raw_temperature * 0.1f;
        	
        	// For future expansion, if u want to read other parameters, you will need to read the datasheet, and process each bytes
        	
        	xSemaphoreGive(sensorDataMutex);

        	printf("Humidity: %.1f%%\n", humidity);
        	printf("Temperature: %.1f°C\n", temperature);
    	} 
    	
    	else {
		//if something wrong, omit the current data	
        printf("Received wrong bytes: %d\n", len);
		}				
	}
}

// Function to read the schedule from Non-volatile storage (NVS) of ESP32 
void read_and_parse_schedule(void) {
    char *json_str = load_schedule_from_nvs();
    if (json_str == NULL) {
        ESP_LOGW("SCHEDULER", "No schedule found in NVS");
        return;
    }

    cJSON *root = cJSON_Parse(json_str);
    if (!root) {
        ESP_LOGE("SCHEDULER", "Failed to parse schedule JSON");
        free(json_str);
        return;
    }

    global_schedule = root;  	// Update the schedule read from NVS globally

    free(json_str);  			// Free raw string, keep parsed JSON
}

// Function to read the Modes of operation from Non-volatile storage (NVS) of ESP32 
void read_and_parse_mode(void) {
    char *json_str = load_mode_from_nvs();
    if (json_str == NULL) {
        ESP_LOGW("MODE", "No mode config found in NVS");
        return;
    }

    cJSON *root = cJSON_Parse(json_str);
    if (!root) {
        ESP_LOGE("MODE", "Failed to parse mode JSON");
        free(json_str);
        return;
    }

    global_mode = root; 		// Store globally

    free(json_str);  			// Free the raw string, keep parsed JSON
    
    // --- Process and toggle flags here ---
    cJSON *manual = cJSON_GetObjectItemCaseSensitive(global_mode, "Manual");
    cJSON *time   = cJSON_GetObjectItemCaseSensitive(global_mode, "Time");
    cJSON *moist  = cJSON_GetObjectItemCaseSensitive(global_mode, "Moist");

    if (cJSON_IsString(manual) && manual->valuestring != NULL) {
        solenoid_flag = (strcmp(manual->valuestring, "1") == 0);
    }
    if (cJSON_IsString(time) && time->valuestring != NULL) {
        schedule_flag = (strcmp(time->valuestring, "1") == 0);
    }
    if (cJSON_IsString(moist) && moist->valuestring != NULL) {
        moisture_flag = (strcmp(moist->valuestring, "1") == 0);
    }
}

// Function to read the Moisture Threshold from Non-volatile storage (NVS) of ESP32
void read_and_parse_moisture_profile(void) {
    char *json_str = load_moisture_profile_from_nvs();
    if (json_str == NULL) {
        ESP_LOGW("MOISTURE", "No moisture profile found, using defaults.");
        min_hum = 40.0f;
        max_hum = 40.0f;
        target_hum = -1.0f;
        return;
    }

    cJSON *root = cJSON_Parse(json_str);
    if (!root) {
        ESP_LOGE("MOISTURE", "Failed to parse moisture profile JSON");
        free(json_str);
        min_hum = 40.0f;
        max_hum = 40.0f;
        target_hum = -1.0f;
        return;
    }
    global_moisture_profile = root;
    free(json_str);

    // Find the default profile
    cJSON *profiles = cJSON_GetObjectItem(root, "profiles");
    if (!profiles || !cJSON_IsArray(profiles)) {
        ESP_LOGW("MOISTURE", "No profiles array in JSON");
        min_hum = 40.0f;
        max_hum = 40.0f;
        target_hum = -1.0f;
        return;
    }
	
	// Process the JSON and update the threshold (similiar to the logic in MQTT)
    int count = cJSON_GetArraySize(profiles);
    bool found = false;
    for (int i = 0; i < count; i++) {
        cJSON *profile = cJSON_GetArrayItem(profiles, i);
        cJSON *is_default = cJSON_GetObjectItem(profile, "default");
        if (cJSON_IsBool(is_default) && cJSON_IsTrue(is_default)) {
            // Found the default profile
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
                target_hum = -1.0f; // not used
            }
            found = true;
            break;
        }
    }
    if (!found) {
		//in case smtg wrong with the JSON file, use default values
        ESP_LOGW("MOISTURE", "No default profile found in JSON");
        min_hum = 40.0f;
        max_hum = 40.0f;
        target_hum = -1.0f;
    }
}

// Task to use the rs485 modbus/translator
void ReadSensor(void *parameter) {

    while (1) {
		
	// Read the sensor value through rs485 translator, Mutex is needed to ensure synchronization between task sharing the same resources
	// In this case, the resource that is shared was the rs485 translator
	if (xSemaphoreTake(modbusMutex, portMAX_DELAY)) {	
	
	// 80 is the slave address of the current soil sensor used, update it in case there's any changes in the hardware
	send_modbus_read(80, MODBUS_UART_PORT_NUM); 

	// delay is neccessary for rs485 translator to function properly
	vTaskDelay(pdMS_TO_TICKS(250));
	
	// Read the relay status through rs485 translator
	read_relay_status(1, MODBUS_UART_PORT_NUM);

	vTaskDelay(pdMS_TO_TICKS(250));
	
	// Toggle the relay based on the newest solenoid_flag value
	toggle_relay(1, MODBUS_UART_PORT_NUM, solenoid_flag);
	// Log is needed for debugging purposes
	ESP_LOGI("Solenoid flag check: ", "Solenoid: %s", solenoid_flag ? "TRUE" : "FALSE"); 

	//Release the Mutex so other task can use it
	xSemaphoreGive(modbusMutex);	
	}
	
	//Delay the task for 1s to give cpu to other task
    vTaskDelay(pdMS_TO_TICKS(1000));

    }
}

// Task to publish sensor value to mqtt and the i2c LCD
static int lcd_refresh_count = 0;
void PublishSensorValue(void *parameter){
	
	// init variables
    float publish_temperature = 0.0f;
    float publish_humidity = 0.0f;
    
    // init lines to be printed on LCD
    char line1[17];
    char line2[17];
    char sole_state[4];
	
    while (1) {
	
	// Mutex is used to make sure temperature & humidity is not changed when updating the variables	
	if (xSemaphoreTake(sensorDataMutex, portMAX_DELAY)) {
            publish_temperature = temperature;
            publish_humidity = humidity;
            xSemaphoreGive(sensorDataMutex);
	}
	
	// Publish the sensor data to the mqtt broker	
	mqtt_publish_sensor_data(publish_humidity, publish_temperature);
	
    // Format the display lines
	snprintf(line1, sizeof(line1), "Temp: %.1f ", publish_temperature);
    snprintf(line2, sizeof(line2), "Humi: %.1f %%", publish_humidity);
    snprintf(sole_state, sizeof(sole_state),"%s", coil ? "ON" : "OFF");

	// Another Mutex is used here to ensure lcd is initialized properly
	if (xSemaphoreTake(lcdmutex, portMAX_DELAY)){
		
		if (lcd_ready == false){
			xSemaphoreGive(lcdmutex);
			vTaskDelay(pdMS_TO_TICKS(5000));
		}

		lcd_refresh_count++;
    	if (lcd_refresh_count >= 5) {
			
			//Reinitialize the LCD every 1 minutes due to unstable LCD
        	lcd_init_nibble_reset(); 
        	lcd_refresh_count = 0;
        	lcd_put_cur(0, 0);
        	lcd_send_string("LCD");
     		lcd_put_cur(1, 0);
     		lcd_send_string("reinitialized");
        	vTaskDelay(pdMS_TO_TICKS(1000));
        }
        	
        lcd_clear();
		lcd_put_cur(0, 0);
		lcd_send_string(line1);
		lcd_send_data_nibble(223); // degree symbol
		lcd_send_string("C");     
		
		lcd_put_cur(1, 0);
		lcd_send_string(line2);   	
	    xSemaphoreGive(lcdmutex);
	    
	    lcd_put_cur(1,13);
	    lcd_send_string(sole_state);
	    
	}
		
	//Delay the task for 5s to give cpu to other task
	vTaskDelay(pdMS_TO_TICKS(5000));

    }		
}

// Task to schedule irrigation, works by checking current time every minute, will only be activate if schedule_flag == 1
time_t global_stop_time = 0;
static char *last_json = NULL;
void schedule_task(void *pvParameters) {
	
    while (1) {
		
		// Check whether schedule_flag is activated, then irrigates based on schedule mode
		if (schedule_flag){
			ESP_LOGI("SCHEDULER", "schedular started");

			if (global_schedule == NULL){
	        	vTaskDelay(1000 / portTICK_PERIOD_MS);
	        	ESP_LOGI("SCHEDULER", "no schedule found");
	        continue;
	        }
	        
			char *new_json = load_schedule_from_nvs();
			if (new_json) {
	    	if (!last_json || strcmp(new_json, last_json) != 0) {
	        	// Update schedule only if truly changed
	        	read_and_parse_schedule();
	        	ESP_LOGI("SCHEDULER", "schedule updated");
	
	        // Update last_json
	        if (last_json) free(last_json);
	        	last_json = strdup(new_json);  // store copy
	    	}
	    		free(new_json);
			}
	        	
	        // Get current time
	        time_t now;
	        struct tm timeinfo;
	        time(&now);
	        localtime_r(&now, &timeinfo);
	
	        // Get weekday name (to compare with JSON "days")
	        static const char *WEEKDAY[] = {
	            "Sunday", "Monday", "Tuesday", "Wednesday",
	            "Thursday", "Friday", "Saturday"
	        };
	        const char *today = WEEKDAY[timeinfo.tm_wday];
	
	        // Traverse all profiles
	        cJSON *profiles = cJSON_GetObjectItem(global_schedule, "time_profiles");
	        if (!profiles) {
	            ESP_LOGW("SCHEDULER", "No time_profiles found");
	            vTaskDelay(60000 / portTICK_PERIOD_MS); // 1 min
	            continue;
	        }
	
	        int profile_count = cJSON_GetArraySize(profiles);
	        for (int i = 0; i < profile_count; i++) {
	            cJSON *profile = cJSON_GetArrayItem(profiles, i);
	
	            // Check if today matches
	            cJSON *days = cJSON_GetObjectItem(profile, "days");
	            bool match_day = false;
	            cJSON *day;
	            cJSON_ArrayForEach(day, days) {
	                if (strcmp(today, day->valuestring) == 0) {
	                    match_day = true;
	                    break;
	                }
	            }
	            if (!match_day) continue;
	
	            // Check time
	            cJSON *time_obj = cJSON_GetObjectItem(profile, "time");
	            int hour = atoi(cJSON_GetObjectItem(time_obj, "hour")->valuestring);
	            int minute = atoi(cJSON_GetObjectItem(time_obj, "minute")->valuestring);
	
	            if (timeinfo.tm_hour == hour && timeinfo.tm_min == minute) {
	                // Activate solenoid
	                solenoid_flag = 1;
	                show_time();
	                ESP_LOGI("SCHEDULER", "Solenoid ON (matched profile %d)", i);
	
	                // Compute stop time
	                cJSON *duration = cJSON_GetObjectItem(profile, "duration");
	                int dh = atoi(cJSON_GetObjectItem(duration, "h")->valuestring);
	                int dm = atoi(cJSON_GetObjectItem(duration, "m")->valuestring);
	
	                time_t stop_time = now + dh * 3600 + dm * 60;
	                
	                // Store somewhere global if you want
	                global_stop_time = stop_time;
	            }
	        }
	
	        // Check stop time
	        if (global_stop_time > 0 && now >= global_stop_time) {
	            solenoid_flag = 0;
	            global_stop_time = 0;
	            show_time();
	        }
			ESP_LOGI("SCHEDULER", "completed minute check");
	        vTaskDelay(60000 / portTICK_PERIOD_MS); // check every 1 min
	    }
	    
	    else {
			//Immediately give CPU time to other task in case "schedule_flag" is not enabled
			vTaskDelay(250 / portTICK_PERIOD_MS);
		}
    }
}

// Task to irrigate based on current humidity, works by checking global variable "humidity" every minute.
bool irrigating = false;
void moisture_task(void *parameter){
	
	while (1){
		
		// Enters when moisture flag is enabled
		if (moisture_flag){
			
			ESP_LOGI("HUMIDIFIER", "moisture based irrigation enabled");
			// Log the current thresholds
			// ESP_LOGI("HUMIDIFIER", "Current thresholds: min=%.2f max=%.2f target=%.2f", min_hum, max_hum, target_hum);
			
			if (target_hum > 0) {
			        // Maintain at target
			        if (humidity < target_hum) {
			            solenoid_flag = 1; // irrigate
			        } else {
			            solenoid_flag = 0; // stop
			        }
			    } else {
			        // min/max logic
			        if (!irrigating && humidity < min_hum) {
			            solenoid_flag = 1;  // start irrigating
			            irrigating = true;
			        }
			        if (irrigating && humidity >= max_hum) {
			            solenoid_flag = 0;  // stop irrigating
			            irrigating = false;
			        }
			        	//you're irrigating, and humidity is < threshold, but you're actually not irrigating at all
			        if (irrigating && humidity < min_hum && coil == 0){
						//fix the interrupt button problem
						irrigating = false;
					}
			        
			    }			

	        vTaskDelay(10000 / portTICK_PERIOD_MS); // check every 10 seconds for presentation purposes
		}

	    else {
			
			// skips if moisture_flag is not enabled
			vTaskDelay(250 / portTICK_PERIOD_MS);
		}		
		
	}
}

// Task for button logic, works by detecting changes in button state
bool prev_button_state = false;  // false/0 because the button is pull_down
bool curr_button_state;
void ValveControl(void *parameter){
	
	while (1){

        // Read the current state of the button GPIO
        curr_button_state = gpio_get_level(BUTTON_GPIO); // Replace with your button pin           
		// ESP_LOGI("BUTTON", "Current button state: %s", curr_button_state ? "HIGH" : "LOW");      
        
        // Detect edge: button state changed
        if (curr_button_state != prev_button_state) {
			
            solenoid_flag = curr_button_state; // set flag to match button
            prev_button_state = curr_button_state;
    		if (xSemaphoreTake(modbusMutex, portMAX_DELAY)) {		
			toggle_relay(1, MODBUS_UART_PORT_NUM, solenoid_flag);
			ESP_LOGI("Solenoid flag check: ", "Solenoid: %s", solenoid_flag ? "TRUE" : "FALSE");  		
			xSemaphoreGive(modbusMutex);
		
			}
        }
		vTaskDelay(pdMS_TO_TICKS(50));		
	}
}

void app_main(void) {
	
	// Immediately initialize lcd
	lcdmutex = xSemaphoreCreateMutex();
    if (lcdmutex == NULL) {
        ESP_LOGE("Mutex", "Failed to create lcd mutex");
        return;
    }

	if (xSemaphoreTake(lcdmutex, portMAX_DELAY)){
	blocking_delay_ms(1000);
    lcd_init_nibble();
    ESP_LOGI("LCD", "I2C initialized successfully");
    blocking_delay_ms(1000);
    lcd_clear_1();
    lcd_ready = true;   
    xSemaphoreGive(lcdmutex);
	}
	
	// Literally just Bar
	uint8_t bar_char[8] = {
    0b11111,
    0b11111,
    0b11111,
    0b11111,
    0b11111,
    0b11111,
    0b11111,
    0b11111
	};

	// Print Progress Bar
	lcd_create_char_nibble(0, bar_char);		
	lcd_clear_1();
	lcd_put_cur(0, 0);
	lcd_send_string("Initializing...");	
	lcd_print_progress_bar(0); // empty bar
	int prog = 0;

	
    // Initialize WiFi
    // Create the event group before WiFi init
    lcd_put_cur(0, 0);
 	lcd_send_string("Connecting WiFi ");
    wifi_event_group = xEventGroupCreate();
    wifi_init_sta();

    //Wait for WiFi connection before proceeding
    ESP_LOGI("MAIN", "Waiting for WiFi connection...");
    xEventGroupWaitBits(wifi_event_group, WIFI_CONNECTED_BIT,
                        pdFALSE, pdTRUE, portMAX_DELAY);
    ESP_LOGI("MAIN", "WiFi connected!");
    
    // Update initialization progress
    prog += 2; lcd_print_progress_bar(prog);
     
    // sync with google time and print current time
    lcd_put_cur(0, 0);
 	lcd_send_string("Sync Time       ");     
    //init_time();      
	//show_time();       
	
	// Update initialization progress
    prog += 2; lcd_print_progress_bar(prog);
    
    // Start MQTT
    // Maybe might need to add mqtt_start(publisher, subscriber)
	lcd_put_cur(0, 0);
 	lcd_send_string("Connecting Server");  
    mqtt_start();
    
    // Update initialization progres again
    prog += 2; lcd_print_progress_bar(prog);
    
    
	lcd_put_cur(0, 0);
 	lcd_send_string("Initializing... "); 
    // Load saved JSON at boot
    read_and_parse_schedule();  
    read_and_parse_mode();
    read_and_parse_moisture_profile();
    
    // Yes
    prog += 2; lcd_print_progress_bar(prog);
    
    // Configure Uart (for the rs485 translator)
    const uart_config_t uart_config = {
        .baud_rate = 9600,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,  
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
    };

    uart_param_config(MODBUS_UART_PORT_NUM, &uart_config);
    uart_set_pin(MODBUS_UART_PORT_NUM, MODBUS_UART_PIN_TX, MODBUS_UART_PIN_RX,
                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    uart_driver_install(MODBUS_UART_PORT_NUM, 256, 0, 0, NULL, 0);

    // YES
    prog += 2; lcd_print_progress_bar(prog);
        
    // Initialize button GPIO    
    button_init(BUTTON_GPIO);
    
    // Y@S
    prog += 2; lcd_print_progress_bar(prog);

	// Creation of mutex
	sensorDataMutex = xSemaphoreCreateMutex();
    if (sensorDataMutex == NULL) {
        ESP_LOGE("Mutex", "Failed to create sensor data mutex");
        return;
    }
    
	modbusMutex = xSemaphoreCreateMutex();
    if (modbusMutex == NULL) {
        ESP_LOGE("Mutex", "Failed to create modbus mutex");
        return;
    }
    
    // Full progress bar, initialization complete
    prog = 16; lcd_print_progress_bar(prog);
    blocking_delay_ms(1000); 
    lcd_clear_1();	
    lcd_put_cur(0, 0);
    lcd_send_string("Initialized!");
    blocking_delay_ms(3000);    
    lcd_clear_1();
    
    // Create FreeRTOS task (ESP-IDF version does not use setup()/loop())
    xTaskCreatePinnedToCore(
        ReadSensor,         		// Task function
        "ReadSensor",       		// Task name
        4096,             			// Stack size (words, not bytes!)
        NULL,             			// Parameters
        1,                			// Priority, higher number, higher priority
        &ReadSensorHandle,      	// Task handle
        1                 			// Core 1
    );
        xTaskCreatePinnedToCore(
        PublishSensorValue,         // Task function
        "PublishSensorValue",       // Task name
        4096,             			// Stack size (words, not bytes!)
        NULL,             			// Parameters
        1,                			// Priority
        &PublishSensorHandle,      	// Task handle
        1                 			// Core 1
    );
    
        xTaskCreatePinnedToCore(
        schedule_task,         		// Task function
        "schedule_task",       		// Task name
        2048,             			// Stack size (words, not bytes!)
        NULL,             			// Parameters
        1,                			// Priority
        &scheduleTaskHandle,      	// Task handle
        1                 			// Core 1
    );    
    
        xTaskCreatePinnedToCore(
        ValveControl,         		// Task function
        "ValveControl",       		// Task name
        2048,             			// Stack size (words, not bytes!)
        NULL,             			// Parameters
        1,                			// Priority
        &ValveControlHandle,      	// Task handle
        1                 			// Core 1
    );
    
        xTaskCreatePinnedToCore(
        moisture_task,         		// Task function
        "moisture_task",       		// Task name
        2048,             			// Stack size (words, not bytes!)
        NULL,             			// Parameters
        1,                			// Priority
        &moisture_taskHandle,      	// Task handle
        1                 			// Core 1
    );    
    
    
}