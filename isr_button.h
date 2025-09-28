/*
 * isr_button.h
 *
 *  Created on: 11 Sep 2025
 *      Author: Ang Wei Ding
 */

#ifndef MAIN_ISR_BUTTON_H_
#define MAIN_ISR_BUTTON_H_

#include <stdbool.h>
#include "driver/gpio.h"
#include "esp_rom_uart.h"

void isr_button_init(gpio_num_t button_gpio);
void button_init(gpio_num_t button_gpio);



#endif /* MAIN_ISR_BUTTON_H_ */
