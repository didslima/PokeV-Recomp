// Experience and EVs from battles, x0.5 to x2 (sv_exp_mult.c)
#pragma once
#include <stdint.h>

uint32_t rt_sv_exp_mult(void);  // in percent, 50..200
uint32_t rt_sv_exp_scaled(uint32_t value, uint32_t percent);
