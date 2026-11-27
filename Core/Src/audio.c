#include "audio.h"
#include "fft.h"
#include "effects.h"
#include "stm32f4xx.h"
#include <string.h>
#include "distortion.h"


volatile AudioParams audio_params = {
	.bypass             = 0,
	.fx_dist            = 0,        // po włączeniu czysty dźwięk (przester jest najgłośniejszy)
	.fx_chorus          = 0,
	.fx_echo            = 0,
	.fx_reverb          = 0,
	.volume             = 1.0f,
	.eq_low_db          = 0.0f,
	.eq_mid_db          = 0.0f,
	.eq_high_db         = 0.0f,
	.clean_gain         = 14.5f,    // ustawione ze słuchu (frontend + wzmacniacz)
	.drive              = 60.0f,
	.clip_level         = 1500.0f,
	.chorus_rate_hz     = 0.9f,     // jak EHX Small Clone
	.chorus_depth       = 0.5f,
	.echo_time_ms       = 380.0f,
	.echo_feedback      = 0.35f,
	.echo_mix           = 0.35f,
	.reverb_mix         = 0.3f,
	.reverb_decay       = 0.5f,     // ogon ~2.2 s
	.linvol             = 12,       // -16.5 dB
	.out_db             = -30,      // wejście wzmacniacza gitarowego (0 = poziom liniowy)
	.fft                = 0,
};

volatile uint32_t dbg_cycles_max = 0;   // max cykli CPU na jedno Audio_Process (podgląd w debuggerze)

#define MIX_HEADROOM 0.5f       // -6 dB zapasu za przesterem, inaczej DIST + echo/pogłos dobija do limitera

// Wygładzone parametry
static float vol_s, bypass_s;

// EQ: 3 biquady (low shelf, peak, high shelf)
typedef struct {
	float b0, b1, b2, a1, a2;
} Biquad;

static Biquad eq[3];
static float eq_x1[3], eq_x2[3], eq_y1[3], eq_y2[3];

// półki z S = 1 (najbardziej stroma półka bez przegięcia)
static Biquad EQ_LowShelf(float f0, float gain_db) // source: [BristowJohnson2021] Audio EQ Cookbook
{
	float A = powf(10.0f, gain_db / 40.0f);
	float w = 2.0f * PI * f0 / FS;
	float c = cosf(w);
	float sa = 2.0f * sqrtf(A) * sinf(w) * 0.70710678f;   // 2*sqrt(A)*alpha
	float a0 = (A + 1) + (A - 1) * c + sa;
	Biquad q;
	q.b0 = A * ((A + 1) - (A - 1) * c + sa) / a0;
	q.b1 = 2 * A * ((A - 1) - (A + 1) * c) / a0;
	q.b2 = A * ((A + 1) - (A - 1) * c - sa) / a0;
	q.a1 = -2 * ((A - 1) + (A + 1) * c) / a0;
	q.a2 = ((A + 1) + (A - 1) * c - sa) / a0;
	return q;
}

static Biquad EQ_HighShelf(float f0, float gain_db) // source: [BristowJohnson2021] Audio EQ Cookbook
{
	float A = powf(10.0f, gain_db / 40.0f);
	float w = 2.0f * PI * f0 / FS;
	float c = cosf(w);
	float sa = 2.0f * sqrtf(A) * sinf(w) * 0.70710678f;
	float a0 = (A + 1) - (A - 1) * c + sa;
	Biquad q;
	q.b0 = A * ((A + 1) + (A - 1) * c + sa) / a0;
	q.b1 = -2 * A * ((A - 1) + (A + 1) * c) / a0;
	q.b2 = A * ((A + 1) + (A - 1) * c - sa) / a0;
	q.a1 = 2 * ((A - 1) - (A + 1) * c) / a0;
	q.a2 = ((A + 1) - (A - 1) * c - sa) / a0;
	return q;
}

static Biquad EQ_Peak(float f0, float gain_db, float Q) // source: [BristowJohnson2021] Audio EQ Cookbook
{
	float A = powf(10.0f, gain_db / 40.0f);
	float w = 2.0f * PI * f0 / FS;
	float alpha = sinf(w) / (2.0f * Q);
	float a0 = 1 + alpha / A;
	Biquad q;
	q.b0 = (1 + alpha * A) / a0;
	q.b1 = -2 * cosf(w) / a0;
	q.b2 = (1 - alpha * A) / a0;
	q.a1 = q.b1;
	q.a2 = (1 - alpha / A) / a0;
	return q;
}

// Pętla główna: współczynniki EQ liczone tylko po zmianie gałek (cos, sin, pow są za wolne
// na każdą próbkę)
void Audio_Update(void)
{
	static float low = 100.0f, mid = 100.0f, high = 100.0f;    // 100 = jeszcze nie policzone
	float l = audio_params.eq_low_db, m = audio_params.eq_mid_db, h = audio_params.eq_high_db;
	if (l == low && m == mid && h == high) return;
	low = l;
	mid = m;
	high = h;

	Biquad nowe[3];
	nowe[0] = EQ_LowShelf(100.0f, low);
	nowe[1] = EQ_Peak(800.0f, mid, 0.8f);
	nowe[2] = EQ_HighShelf(3500.0f, high);

	// podmiana całego zestawu naraz, żeby przerwanie nie wzięło połowy starych współczynników
	__disable_irq();
	memcpy(eq, nowe, sizeof(eq));
	__enable_irq();
}

void Audio_Init(void)
{
	Distortion_Init();
	Chorus_Init();
	Echo_Init();
	Reverb_Init();
	Audio_Update();

	vol_s    = audio_params.volume;
	bypass_s = audio_params.bypass != 0;

	// Licznik cykli DWT do pomiaru obciążenia CPU (source: [RM0090])
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

void Audio_NextEffect(void)
{
	// 0 CLEAN, 1 DIST, 2 CHORUS, 3 ECHO, 4 REVERB - skąd idziemy (efekt mógł ustawić ESP32)
	uint8_t effect = 0;
	if (audio_params.fx_dist)   effect = 1;
	if (audio_params.fx_chorus) effect = 2;
	if (audio_params.fx_echo)   effect = 3;
	if (audio_params.fx_reverb) effect = 4;

	effect = (effect + 1) % 5;
	audio_params.fx_dist   = (effect == 1);
	audio_params.fx_chorus = (effect == 2);
	audio_params.fx_echo   = (effect == 3);
	audio_params.fx_reverb = (effect == 4);
}

static inline void Smooth_Params(void) {
	
	vol_s    += SMOOTH * (audio_params.volume - vol_s);
	bypass_s += SMOOTH * ((audio_params.bypass != 0) - bypass_s);
}

static inline float EQ_Process(float y) {
	float out = 0.0f;
	for (int b = 0; b < 3; b++)
	{
		out = eq[b].b0 * y + eq[b].b1 * eq_x1[b] + eq[b].b2 * eq_x2[b]
					- eq[b].a1 * eq_y1[b] - eq[b].a2 * eq_y2[b];
		eq_x2[b] = eq_x1[b];
		eq_x1[b] = y;
		eq_y2[b] = eq_y1[b];
		eq_y1[b] = out;
		y = out;
	}
	return out;
}

// Wszystko liczy się zawsze, przełączniki to tylko płynne miksy. Przerwanie trwa wtedy
// zawsze tyle samo i zakłócenia od CPU w ADC kodeka są tylko na 24 kHz (poza pasmem).
void Audio_Process(volatile int16_t *pOut, volatile int16_t *pIn, uint16_t length)
{
	uint32_t t0 = DWT->CYCCNT;

	for (uint16_t i = 0; i < length; i += 2)
	{
		float in = (float)pIn[i];       // Lewy kanał tylko
		Smooth_Params();

		float y = Distortion_Apply(in, MIX_HEADROOM);
		
		// Korektor 3 pasmowy (3 filtry biquad)
		y = EQ_Process(y);

		// Przetwarzanie reszty efektów
		float ch = Chorus_Process(y);
		float echo = Echo_Process(ch);
		float rev = Reverb_Process(ch + echo);      // pogłos dostaje to, co słychać z chorusa i echa
		float out = ch + echo + rev;

		// głośność bypass i ogranicznik
		out *= vol_s;
		out += bypass_s * (in - out);
		out = fminf(fmaxf(out, -32000.0f), 32000.0f);      // twarde obcięcie tuż pod pełną skalą
		pOut[i]     = (int16_t)out;                         // mono: ten sam sygnał na L i R
		pOut[i + 1] = (int16_t)out;

		// --- KROK 9: PRÓBKA DO WIDMA (FFT dla ESP32) ---
		FFT_Push(out);
	}

	uint32_t dt = DWT->CYCCNT - t0;
	if (dt > dbg_cycles_max) dbg_cycles_max = dt;
}
