/*
* step.c
*  Handles MPU6050 init, accel read, and step detection
*/

#include "stm32f405xx.h"
#include "step.h"
#include <stdlib.h>   // for abs()

/* MPU6050 registers */
#define MPU6050_ADDR    0x69
#define PWR_MGMT_1      0x6B
#define ACCEL_XOUT_H    0x3B

/* Thresholds */
#define STEP_THRESHOLD  1500   // tune experimentally

/* Globals */
volatile uint32_t step_count = 0;

/* Internal vars */
static int16_t accel_z_prev = 0;
static uint8_t step_detected = 0;

/* ========== delay ========== */
static void delay_ms(uint32_t ms) {
    for (uint32_t i = 0; i < ms * 16000; i++) {
        __NOP();
    }
}

/* ========== I2C helpers ========== */
static void I2C1_Init(void) {
    RCC->AHB1ENR |= RCC_AHB1ENR_GPIOBEN;
    RCC->APB1ENR |= RCC_APB1ENR_I2C1EN;

    // PB8=SCL, PB9=SDA AF4
    GPIOB->MODER &= ~((3 << (8*2)) | (3 << (9*2)));
    GPIOB->MODER |=  ((2 << (8*2)) | (2 << (9*2)));
    GPIOB->OTYPER |= (1 << 8) | (1 << 9);
    GPIOB->OSPEEDR |= (3 << (8*2)) | (3 << (9*2));
    GPIOB->PUPDR &= ~((3 << (8*2)) | (3 << (9*2)));
    GPIOB->PUPDR |=  ((1 << (8*2)) | (1 << (9*2)));
    GPIOB->AFR[1] |= (4 << ((8-8)*4)) | (4 << ((9-8)*4));

    I2C1->CR1 = I2C_CR1_SWRST;
    I2C1->CR1 = 0;
    I2C1->CR2 = 16;
    I2C1->CCR = 80;
    I2C1->TRISE = 17;
    I2C1->CR1 |= I2C_CR1_PE;
}

static uint8_t I2C1_Read(uint8_t devAddr, uint8_t regAddr) {
    uint8_t val;

    I2C1->CR1 |= I2C_CR1_START;
    while (!(I2C1->SR1 & I2C_SR1_SB));
    (void)I2C1->SR1;
    I2C1->DR = (devAddr << 1);
    while (!(I2C1->SR1 & I2C_SR1_ADDR));
    (void)I2C1->SR2;
    while (!(I2C1->SR1 & I2C_SR1_TXE));
    I2C1->DR = regAddr;
    while (!(I2C1->SR1 & I2C_SR1_BTF));

    I2C1->CR1 |= I2C_CR1_START;
    while (!(I2C1->SR1 & I2C_SR1_SB));
    (void)I2C1->SR1;
    I2C1->DR = (devAddr << 1) | 1;
    while (!(I2C1->SR1 & I2C_SR1_ADDR));
    I2C1->CR1 &= ~I2C_CR1_ACK;
    (void)I2C1->SR2;
    I2C1->CR1 |= I2C_CR1_STOP;
    while (!(I2C1->SR1 & I2C_SR1_RXNE));
    val = I2C1->DR;

    return val;
}

static int16_t I2C1_Read16(uint8_t devAddr, uint8_t regAddr) {
    uint8_t high = I2C1_Read(devAddr, regAddr);
    uint8_t low  = I2C1_Read(devAddr, regAddr + 1);
    return (int16_t)((high << 8) | low);
}

/* ========== MPU6050 init/read ========== */
static void MPU6050_Init(void) {
    // write PWR_MGMT_1 = 0x00 (wake up)
    I2C1->CR1 |= I2C_CR1_START;
    while (!(I2C1->SR1 & I2C_SR1_SB));
    (void)I2C1->SR1;
    I2C1->DR = (MPU6050_ADDR << 1);
    while (!(I2C1->SR1 & I2C_SR1_ADDR));
    (void)I2C1->SR2;
    while (!(I2C1->SR1 & I2C_SR1_TXE));
    I2C1->DR = PWR_MGMT_1;
    while (!(I2C1->SR1 & I2C_SR1_BTF));
    I2C1->DR = 0x00;
    while (!(I2C1->SR1 & I2C_SR1_BTF));
    I2C1->CR1 |= I2C_CR1_STOP;
    delay_ms(100);
}

static int16_t MPU6050_ReadAccelZ(void) {
    return I2C1_Read16(MPU6050_ADDR, ACCEL_XOUT_H + 4);
}

/* ========== Step logic ========== */
void Step_Init(void) {
    I2C1_Init();
    delay_ms(100);
    MPU6050_Init();

    step_count = 0;
    accel_z_prev = 0;
    step_detected = 0;
}

void Step_Task(void) {
    int16_t accel_z = MPU6050_ReadAccelZ();
    int16_t diff = accel_z - accel_z_prev;

    if (!step_detected && abs(diff) > STEP_THRESHOLD) {
        step_count++;
        step_detected = 1;
    }

    if (abs(diff) < (STEP_THRESHOLD / 2)) {
        step_detected = 0;
    }

    accel_z_prev = accel_z;
}








