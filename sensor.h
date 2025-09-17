#ifndef SENSOR_H
#define SENSOR_H

#include "stm32f405xx.h"

/* =======================
Constants
======================= */
#define MAX30102_I2C_ADDR7          0x57
#define FINGER_PRESENCE_THRESHOLD   10000
#define BUFFER_SIZE                 32
#define SAMPLING_RATE               100
#define MIN_HEART_RATE              50
#define MAX_HEART_RATE              200
#define PEAK_THRESHOLD_PERCENT      70
#define MIN_PEAK_DISTANCE           15
#define DC_FILTER_SHIFT             6

/* =======================
Registers
======================= */
#define REG_INTR_STATUS_1   0x00
#define REG_INTR_STATUS_2   0x01
#define REG_INTR_ENABLE_1   0x02
#define REG_INTR_ENABLE_2   0x03
#define REG_FIFO_WR_PTR     0x04
#define REG_FIFO_RD_PTR     0x06
#define REG_FIFO_DATA       0x07
#define REG_FIFO_CONFIG     0x08
#define REG_MODE_CONFIG     0x09
#define REG_SPO2_CONFIG     0x0A
#define REG_LED1_PA         0x0C
#define REG_LED2_PA         0x0D

/* =======================
Global Variables (extern declarations)
======================= */
extern volatile uint32_t g_max30102_red;
extern volatile uint32_t g_max30102_ir;
extern volatile uint32_t g_samples_read;
extern volatile uint32_t g_i2c_err;
extern volatile uint32_t g_heart_rate_bpm;
extern volatile uint32_t g_spo2_percent;
extern volatile uint8_t finger_on_sensor;

// External variables from main.c that sensor needs to access
extern volatile uint8_t showHeartSpO2;

/* =======================
Function Prototypes
======================= */
void sensor_init(void);

// Add these function declarations that are needed by main.c
int max30102_read_sample_pair(uint32_t *red, uint32_t *ir);
void process_max30102_calculations(uint32_t ir_raw, uint32_t red_raw);

#endif // SENSOR_H
