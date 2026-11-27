#ifndef DISTORTION_H
#define DISTORTION_H

#include "audio.h"

void Distortion_Init(void);
float Distortion_Apply(float in, float mix_headroom);

#endif
