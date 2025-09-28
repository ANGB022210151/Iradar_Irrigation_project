#include "isr_button.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"

extern volatile bool solenoid_flag; // Flag for solenoid state

static volatile int64_t last_isr_time = 0; // Time of last valid ISR, in us
#define DEBOUNCE_TIME_US 100000 // 100 ms debounce time

static void IRAM_ATTR button_isr_handler(void* arg) {
    int64_t now = esp_timer_get_time(); // Current time in us
    if (now - last_isr_time > DEBOUNCE_TIME_US) {
	    //int level = gpio_get_level((gpio_num_t)arg);
	    //solenoid_flag = (level == 1); // true if HIGH, false if LOW		
        solenoid_flag = !solenoid_flag;
        last_isr_time = now;
    }
}

void isr_button_init(gpio_num_t button_gpio) {
    esp_rom_gpio_pad_select_gpio(button_gpio);
    gpio_set_direction(button_gpio, GPIO_MODE_INPUT);
    gpio_pullup_dis(button_gpio);
    gpio_pulldown_en(button_gpio);
    gpio_set_intr_type(button_gpio, GPIO_INTR_ANYEDGE);    
    //gpio_set_intr_type(button_gpio, GPIO_INTR_POSEDGE);
    gpio_install_isr_service(0);
    gpio_isr_handler_add(button_gpio, button_isr_handler, NULL);
    gpio_intr_enable(button_gpio);
}

void button_init(gpio_num_t button_gpio) {
    esp_rom_gpio_pad_select_gpio(button_gpio);
    gpio_set_direction(button_gpio, GPIO_MODE_INPUT);
    gpio_pullup_dis(button_gpio);   // enable pull-up
    gpio_pulldown_en(button_gpio); // disable pull-down
}

bool solenoid_valve_get(void) {
    return solenoid_flag;
}