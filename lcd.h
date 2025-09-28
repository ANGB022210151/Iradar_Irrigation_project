/*
 * lcd.h
 *
 *  Created on: 10 Sep 2025
 *      Author: Ang Wei Ding
 */

#ifndef MAIN_LCD_H_
#define MAIN_LCD_H_

#include "driver/i2c.h"
#include "esp_err.h"

// I2C settings
#define I2C_MASTER_NUM       I2C_NUM_1
#define I2C_MASTER_SDA_IO    GPIO_NUM_21
#define I2C_MASTER_SCL_IO    GPIO_NUM_22
#define I2C_MASTER_FREQ_HZ   100000

#define SLAVE_ADDRESS_LCD    0x27  // PCF8574 default (adjust via A0/A1/A2) :contentReference[oaicite:5]{index=5}

void lcd_send_cmd(char cmd);
void lcd_send_data(char data);
void lcd_init(void);
void lcd_clear(void);
void lcd_put_cur(int row, int col);
void lcd_send_string(char *str);
void lcd_init_1(void);
void blocking_delay_ms(uint32_t ms);
void lcd_clear_1(void);
void lcd_init_nibble(void);
void lcd_print_progress_bar(uint8_t filled);
void lcd_create_char_nibble(uint8_t location, uint8_t charmap[]);
void lcd_send_data_nibble(uint8_t data);
void lcd_init_nibble_reset(void);



#endif /* MAIN_LCD_H_ */
