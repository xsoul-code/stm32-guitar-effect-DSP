#include "distortion.h"
#include "audio.h"
#include <math.h>
#include <stdint.h>

#define DC_ALPHA 0.004f
#define HPF_ALPHA 0.05f
#define TONE_ALPHA 0.51f
#define MAKEUP 24000.f

static float hpf_dc = 0.0f;
static float tone = 0.0f;
static float tight_prev = 0.0f;
static float os_prev = 0.0f;
static float dc = 0.0f;

static float drive_s, clean_s, clip_s, dist_s; // wygładzone parametry

void Distortion_Init(void) {	dist_s   = audio_params.fx_dist != 0;
	drive_s  = audio_params.drive;
	clean_s  = audio_params.clean_gain;
	clip_s   = audio_params.clip_level;
}

static inline float LPF(float *y, float x, float a) {
	*y += a * (x - *y);
	return *y;
}

static inline float Clip(float x, float y) {
	return fminf(fmaxf(x, -y), y);
}

static inline float Distortion(float in) {
	// PRE-HPF
	float tight = (in - LPF(&hpf_dc, in, HPF_ALPHA)) * drive_s;

	// Płynne przejście crossfade
	float t = 0.5f * (tight + tight_prev);
	tight_prev = tight;

	// Przesterowanie hard-clipping + oversampling x4
	float sum = 0.0f;
	for (int j = 1; j <= 4; j++) {
		sum += Clip(os_prev + (t - os_prev) * (j / 4.0f), clip_s);
	}
	os_prev = t;

	// Wyrównanie głośności
	float x = (sum / 4.0f) * (MAKEUP / clip_s);

	// POST-LPF + usunięcie składowej DC
	LPF(&tone, x, TONE_ALPHA);
	return tone - LPF(&dc, tone, DC_ALPHA);
}

float Distortion_Apply(float in, float mix_headroom) {
    drive_s  += SMOOTH * (audio_params.drive - drive_s);
	clean_s  += SMOOTH * (audio_params.clean_gain - clean_s);
	clip_s   += SMOOTH * (fmaxf(audio_params.clip_level, 100.0f) - clip_s);
	dist_s   += SMOOTH * ((audio_params.fx_dist != 0) - dist_s);
    // Distortion 
    float dist = Distortion(in);
    // Clean
    float clean = in * clean_s;
    // Miksowanie torów
    float y = mix_headroom * (clean + dist_s * (dist - clean));
    return y;
}
