
/*

 * step.h

 *  Created on: Sep 08, 2025

 *  Author: WCK2KOR

 */

#ifndef INC_STEP_H_

#define INC_STEP_H_

#include "stm32f405xx.h"

#include <stdint.h>

/* global step counter */

extern volatile uint32_t step_count;

/* init MPU6050 + step counter */

void Step_Init(void);

/* read MPU6050 accel + update steps */

void Step_Task(void);

#endif /* INC_STEP_H_ */

