// Host stub of the bits of Arduino.h the UI/motor code uses
#pragma once
#include <stdint.h>
#include <math.h>
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include <algorithm>
using std::min;
using std::max;
uint32_t millis();
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))
#ifndef PI
#define PI 3.1415926535897932384626433832795
#endif
bool ledcAttachChannel(uint8_t pin, uint32_t freq, uint8_t res, uint8_t ch);
bool ledcWrite(uint8_t pin, uint32_t duty);
