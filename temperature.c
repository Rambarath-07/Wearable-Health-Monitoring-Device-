#include "temperature.h"

/* ---------------- GPIO CONFIG ---------------- */
void GPIO_Config(void) {
    // Enable GPIOA clock
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOAEN;

    // Default DS18B20 pin as output
    DS18B20_OutputMode();
}

/* ---------------- DELAY FUNCTIONS ---------------- */
void delay_us(uint32_t us) {
    uint32_t count = (SystemCoreClock / 1000000) * us / 5;
    while (count--) {
        __NOP();
    }
}

void delay_ms(uint32_t ms) {
    while (ms--) {
        delay_us(1000);
    }
}

/* ---------------- DS18B20 GPIO MODES ---------------- */
void DS18B20_OutputMode(void) {
    DS18B20_PORT->MODER &= ~(3U << (DS18B20_PIN * 2)); // clear mode
    DS18B20_PORT->MODER |= (1U << (DS18B20_PIN * 2));  // set as output
}

void DS18B20_InputMode(void) {
    DS18B20_PORT->MODER &= ~(3U << (DS18B20_PIN * 2)); // input mode
}

/* ---------------- 1-WIRE RESET ---------------- */
uint8_t DS18B20_Reset(void) {
    uint8_t response = 0;

    DS18B20_OutputMode();
    DS18B20_PORT->BSRR = (1U << (DS18B20_PIN + 16)); // pull low
    delay_us(480);                                    // reset pulse

    DS18B20_InputMode(); // release line
    delay_us(70);

    // Presence detect
    if (!(DS18B20_PORT->IDR & (1U << DS18B20_PIN)))
        response = 1;

    delay_us(410); // wait for end of timeslot
    return response;
}

/* ---------------- WRITE ONE BIT ---------------- */
void DS18B20_WriteBit(uint8_t bit) {
    DS18B20_OutputMode();
    DS18B20_PORT->BSRR = (1U << (DS18B20_PIN + 16)); // pull low

    if (bit) {
        delay_us(2);
        DS18B20_PORT->BSRR = (1U << DS18B20_PIN); // release
        delay_us(58);
    } else {
        delay_us(60);
        DS18B20_PORT->BSRR = (1U << DS18B20_PIN); // release
    }
}

/* ---------------- READ ONE BIT ---------------- */
uint8_t DS18B20_ReadBit(void) {
    uint8_t bit = 0;

    DS18B20_OutputMode();
    DS18B20_PORT->BSRR = (1U << (DS18B20_PIN + 16)); // pull low
    delay_us(2);

    DS18B20_InputMode(); // release
    delay_us(10);

    bit = (DS18B20_PORT->IDR & (1U << DS18B20_PIN)) ? 1 : 0;
    delay_us(50);

    return bit;
}

/* ---------------- WRITE BYTE ---------------- */
void DS18B20_WriteByte(uint8_t data) {
    for (uint8_t i = 0; i < 8; i++) {
        DS18B20_WriteBit(data & 0x01);
        data >>= 1;
    }
}

/* ---------------- READ BYTE ---------------- */
uint8_t DS18B20_ReadByte(void) {
    uint8_t value = 0;

    for (uint8_t i = 0; i < 8; i++) {
        value >>= 1;
        if (DS18B20_ReadBit()) {
            value |= 0x80;
        }
    }
    return value;
}

/* ---------------- SET RESOLUTION TO 9-BIT ---------------- */
void DS18B20_SetResolution_9bit(void) {
    if (DS18B20_Reset()) {
        DS18B20_WriteByte(0xCC); // Skip ROM
        DS18B20_WriteByte(0x4E); // Write Scratchpad
        DS18B20_WriteByte(0x00); // TH register
        DS18B20_WriteByte(0x00); // TL register
        DS18B20_WriteByte(0x1F); // Config register -> 9-bit resolution
    }
}

/* ---------------- READ TEMPERATURE ---------------- */
float DS18B20_ReadTemperature(void) {
    uint8_t temp_lsb, temp_msb;
    int16_t temp;

    if (DS18B20_Reset()) {
        DS18B20_WriteByte(0xCC); // Skip ROM
        DS18B20_WriteByte(0x44); // Start temperature conversion
        delay_ms(100);           // Wait for conversion (9-bit)

        DS18B20_Reset();
        DS18B20_WriteByte(0xCC); // Skip ROM
        DS18B20_WriteByte(0xBE); // Read scratchpad

        temp_lsb = DS18B20_ReadByte();
        temp_msb = DS18B20_ReadByte();

        temp = (temp_msb << 8) | temp_lsb;
        return (float)temp / 16.0; // Convert to Celsius
    }
    return -1000.0;
}
