/*
 * lcd.c
 *
 *  Created on: 10 Sep 2025
 *      Author: Ang Wei Ding
 */

#include "lcd.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_rom_sys.h"

#define TAG "LCD"

//testing
#define RS_PIN   0 // P0
#define RW_PIN   1 // P1 (not used, grounded)
#define EN_PIN   2 // P2
#define BL_PIN   3 // P3
#define D4_PIN   4 // P4
#define D5_PIN   5 // P5
#define D6_PIN   6 // P6
#define D7_PIN   7 // P7

static uint8_t lcd_backlight_state = (1 << BL_PIN);

void blocking_delay_ms(uint32_t ms) {
    while(ms--) {
        esp_rom_delay_us(1000);
    }
}



void lcd_backlight_on(void) {
    lcd_backlight_state = 0x08;
    lcd_send_cmd(0x00); // Apply state
}

void lcd_backlight_off(void) {
    lcd_backlight_state = 0x00;
    lcd_send_cmd(0x00); // Apply state
}



void lcd_hard_reset(void) {
    // Send 0x30 three times with required delays (in 8-bit mode)
    for (int i = 0; i < 3; i++) {
        lcd_send_cmd(0x30); // Function set
        vTaskDelay((i==0) ? 50 / portTICK_PERIOD_MS : 5 / portTICK_PERIOD_MS); // First delay longer
    }
    // Force 4-bit mode
    lcd_send_cmd(0x20);
    vTaskDelay(5 / portTICK_PERIOD_MS);
}

void lcd_hard_reset_1(void) {
    // Send 0x30 (Function Set) three times (in 8-bit mode), as per HD44780 datasheet
    for (int i = 0; i < 3; i++) {
        lcd_send_cmd(0x30);
        blocking_delay_ms((i == 0) ? 50 : 5);
    }
    // Force 4-bit mode
    lcd_send_cmd(0x20);
    blocking_delay_ms(5);
}

static esp_err_t i2c_master_init(void) {
    i2c_config_t conf = {
        .mode = I2C_MODE_MASTER,
        .sda_io_num = I2C_MASTER_SDA_IO,
        .scl_io_num = I2C_MASTER_SCL_IO,
        .sda_pullup_en = GPIO_PULLUP_ENABLE,
        .scl_pullup_en = GPIO_PULLUP_ENABLE,
        .master.clk_speed = I2C_MASTER_FREQ_HZ,
    };
    esp_err_t err = i2c_param_config(I2C_MASTER_NUM, &conf);
    if (err != ESP_OK) return err;
    return i2c_driver_install(I2C_MASTER_NUM, conf.mode, 0, 0, 0);
}

void lcd_send_cmd(char cmd) {
    uint8_t data_u = cmd & 0xF0;
    uint8_t data_l = (cmd << 4) & 0xF0;
    uint8_t data_arr[4];

    data_arr[0] = data_u | 0x0C; // en=1, rs=0
    data_arr[1] = data_u | 0x08; // en=0, rs=0
    data_arr[2] = data_l | 0x0C; // en=1, rs=0
    data_arr[3] = data_l | 0x08; // en=0, rs=0

    for (int i = 0; i < 4; i++) {
        i2c_master_write_to_device(I2C_MASTER_NUM, SLAVE_ADDRESS_LCD, &data_arr[i], 1, 1000 / portTICK_PERIOD_MS);
        vTaskDelay(1 / portTICK_PERIOD_MS);
    }
}

void lcd_send_data(char data) {
    uint8_t data_u = data & 0xF0;
    uint8_t data_l = (data << 4) & 0xF0;
    uint8_t data_arr[4];

    data_arr[0] = data_u | 0x0D; // en=1, rs=1
    data_arr[1] = data_u | 0x09; // en=0, rs=1
    data_arr[2] = data_l | 0x0D; // en=1, rs=1
    data_arr[3] = data_l | 0x09; // en=0, rs=1

    for (int i = 0; i < 4; i++) {
        i2c_master_write_to_device(I2C_MASTER_NUM, SLAVE_ADDRESS_LCD, &data_arr[i], 1, 1000 / portTICK_PERIOD_MS);
        vTaskDelay(1 / portTICK_PERIOD_MS);
    }
}

void lcd_init_1(void) {
    i2c_master_init();
    //blocking_delay_ms(50); // >40ms after power-on
    blocking_delay_ms(500);

    // Function set: 4-bit, 2-line, 5x8 dot
    lcd_send_cmd(0x28);
    blocking_delay_ms(1);

    // Display off again (redundant, but safe)
    lcd_send_cmd(0x08);
    blocking_delay_ms(1);

    // Clear display
    lcd_send_cmd(0x01);
    blocking_delay_ms(2);
    lcd_send_cmd(0x01);
    blocking_delay_ms(2);
    
    // Entry mode set
    lcd_send_cmd(0x06);
    blocking_delay_ms(1);

    // Display ON, Cursor OFF, Blink OFF (send multiple times for reliability)
    lcd_send_cmd(0x0C);
    blocking_delay_ms(1);
    lcd_send_cmd(0x0C);
    blocking_delay_ms(1);

    // Home cursor
    lcd_send_cmd(0x02);
    blocking_delay_ms(2);

    // Optionally clear again and set display on/cursor off again
    lcd_send_cmd(0x01);
    blocking_delay_ms(2);
	lcd_send_cmd(0x01);
    blocking_delay_ms(2);
	lcd_send_cmd(0x01);
    blocking_delay_ms(2);    
    lcd_send_cmd(0x0C);
    blocking_delay_ms(1);

    // --- Turn backlight ON at the end ---
    //lcd_backlight_on();
}

void lcd_init(void) {
    i2c_master_init();
    vTaskDelay(50 / portTICK_PERIOD_MS);

    lcd_hard_reset();

    // Function set: 4-bit, 2-line, 5x8 dot
    lcd_send_cmd(0x28);
    vTaskDelay(1 / portTICK_PERIOD_MS);

    // Display off
    lcd_send_cmd(0x08);
    vTaskDelay(1 / portTICK_PERIOD_MS);

    // Clear display
    lcd_send_cmd(0x01);
    vTaskDelay(2 / portTICK_PERIOD_MS);

    // Entry mode set
    lcd_send_cmd(0x06);
    vTaskDelay(1 / portTICK_PERIOD_MS);

    // Display ON, Cursor OFF, Blink OFF
    // Send this multiple times to ensure LCD obeys
    lcd_send_cmd(0x0C);
    vTaskDelay(1 / portTICK_PERIOD_MS);
    lcd_send_cmd(0x0C);
    vTaskDelay(1 / portTICK_PERIOD_MS);

    // Home cursor
    lcd_send_cmd(0x02);
    vTaskDelay(2 / portTICK_PERIOD_MS);

    // Optionally clear again and set display on/cursor off again
    lcd_send_cmd(0x01);
    vTaskDelay(2 / portTICK_PERIOD_MS);
    lcd_send_cmd(0x0C);
    vTaskDelay(1 / portTICK_PERIOD_MS);
}

void lcd_clear_1(void) {
    lcd_send_cmd(0x01);
    blocking_delay_ms(2);
}

void lcd_clear(void) {
    lcd_send_cmd(0x01);
    vTaskDelay(2 / portTICK_PERIOD_MS);
}

void lcd_put_cur(int row, int col) {
    int addr = (row == 0) ? (0x80 + col) : (0xC0 + col);
    lcd_send_cmd(addr);
}

void lcd_send_string(char *str) {
    while (*str) {
        lcd_send_data(*str++);
    }
}


//Working code


// Write a single byte to PCF8574 via I2C
void i2c_write_pcf8574(uint8_t data) {
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (SLAVE_ADDRESS_LCD << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, data, true);
    i2c_master_stop(cmd);
    i2c_master_cmd_begin(I2C_MASTER_NUM, cmd, 1000 / portTICK_PERIOD_MS);
    i2c_cmd_link_delete(cmd);
}

// Send a nibble (4 bits) to the LCD via PCF8574
void lcd_send_nibble(uint8_t nibble, uint8_t rs) {
    uint8_t data = 0;
    if (nibble & 0x01) data |= (1 << D4_PIN);
    if (nibble & 0x02) data |= (1 << D5_PIN);
    if (nibble & 0x04) data |= (1 << D6_PIN);
    if (nibble & 0x08) data |= (1 << D7_PIN);

    if (rs) data |= (1 << RS_PIN); // RS: 0=cmd, 1=data
    data |= lcd_backlight_state;   // Keep backlight ON

    // Pulse EN
    i2c_write_pcf8574(data | (1 << EN_PIN));   // EN=1
    esp_rom_delay_us(1); // Short pulse
    i2c_write_pcf8574(data & ~(1 << EN_PIN));  // EN=0
    esp_rom_delay_us(50); // Let LCD latch data
}

// Send a command (8 bits, high nibble first)
void lcd_send_cmd_nibble(uint8_t cmd) {
    lcd_send_nibble((cmd >> 4) & 0x0F, 0);
    lcd_send_nibble(cmd & 0x0F, 0);
}

// Send data (8 bits, high nibble first)
void lcd_send_data_nibble(uint8_t data) {
    lcd_send_nibble((data >> 4) & 0x0F, 1);
    lcd_send_nibble(data & 0x0F, 1);
}

// Robust HD44780 initialization using nibbles
void lcd_init_nibble(void) {

    i2c_master_init();
    blocking_delay_ms(50);  // >40ms after power-up

    // Step 1: Force 8-bit mode (send 0x3 three times)
    for (int i = 0; i < 3; i++) {
        lcd_send_nibble(0x03, 0);
        blocking_delay_ms((i == 0) ? 5 : 1); // First delay longer
    }

    // Step 2: Switch to 4-bit mode (send 0x2)
    lcd_send_nibble(0x02, 0);
    blocking_delay_ms(1);

    // Step 3: Now configure as usual
    lcd_send_cmd_nibble(0x28); // Function set: 4-bit, 2-line, 5x8 dots
    blocking_delay_ms(1);
    lcd_send_cmd_nibble(0x08); // Display OFF
    blocking_delay_ms(1);
    lcd_send_cmd_nibble(0x01); // Clear display
    blocking_delay_ms(2);
    lcd_send_cmd_nibble(0x06); // Entry mode set
    blocking_delay_ms(1);
    lcd_send_cmd_nibble(0x0C); // Display ON, cursor OFF, blink OFF
    blocking_delay_ms(1);
}

void lcd_init_nibble_reset(void) {


    // Step 1: Force 8-bit mode (send 0x3 three times)
    for (int i = 0; i < 3; i++) {
        lcd_send_nibble(0x03, 0);
        vTaskDelay((i == 0) ? 5 : 1 /portTICK_PERIOD_MS); // First delay longer
    }

    // Step 2: Switch to 4-bit mode (send 0x2)
    lcd_send_nibble(0x02, 0);
    vTaskDelay(1);

    // Step 3: Now configure as usual
    lcd_send_cmd_nibble(0x28); // Function set: 4-bit, 2-line, 5x8 dots
    vTaskDelay(1 / portTICK_PERIOD_MS);
    lcd_send_cmd_nibble(0x08); // Display OFF
    vTaskDelay(1 / portTICK_PERIOD_MS);
    lcd_send_cmd_nibble(0x01); // Clear display
    vTaskDelay(2 / portTICK_PERIOD_MS);
    lcd_send_cmd_nibble(0x06); // Entry mode set
    vTaskDelay(1 / portTICK_PERIOD_MS);
    lcd_send_cmd_nibble(0x0C); // Display ON, cursor OFF, blink OFF
    vTaskDelay(1 / portTICK_PERIOD_MS);
}

//progress bar
void lcd_print_progress_bar(uint8_t filled) {
    lcd_put_cur(1, 0);
    for (uint8_t i = 0; i < 16; i++) {
        if (i < filled)
            lcd_send_data_nibble(0);  // Custom solid bar
        else
            lcd_send_data_nibble(' '); // Empty space
    }
}

void lcd_create_char_nibble(uint8_t location, uint8_t charmap[]) {
    location &= 0x07; // 0-7 only
    lcd_send_cmd_nibble(0x40 | (location << 3));
    for (int i = 0; i < 8; i++) {
        lcd_send_data_nibble(charmap[i]);
    }
}