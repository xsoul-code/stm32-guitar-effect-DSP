#pragma once
#include <math.h>
#include <stdint.h>
#include "audio.h"

#define DC_ALPHA 0.004f
#define HPF_ALPHA 0.05f
#define TONE_ALPHA 0.51f
#define MAKEUP 24000.f
#define OUT_LIMIT 32000.0f

void Distortion_Init(void);
float Distortion_Apply(float in, float mix);