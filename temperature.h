#ifndef TEMPERATURE_H
#define TEMPERATURE_H

#include "stm32f405xx.h"
#include <stdint.h>
/* -------- DS18B20 connected to PA6 -------- */
#define DS18B20_PORT GPIOA
#define DS18B20_PIN  6

/* -------- Function Prototypes -------- */
void GPIO_Config(void);
void delay_us(uint32_t us);
void delay_ms(uint32_t ms);
void DS18B20_OutputMode(void);
void DS18B20_InputMode(void);
uint8_t DS18B20_Reset(void);
void DS18B20_WriteBit(uint8_t bit);
uint8_t DS18B20_ReadBit(void);
void DS18B20_WriteByte(uint8_t data);
uint8_t DS18B20_ReadByte(void);
void DS18B20_SetResolution_9bit(void);
float DS18B20_ReadTemperature(void);

#endif // TEMPERATURE_H
