/*
 * freq_meas.c
 *
 * Experimental: measurement of the frequency of a steady carrier from the audio tone it produces in USB / LSB.
 *
 * Principle: the demodulated audio is mixed with a 1000 Hz oscillator, integrated in blocks of 25 ms
 * (complex baseband, bandwidth 40 Hz). The phase of the blocks is unwrapped and a straight line is fitted
 * over a window of 10 s. The slope of the line is the offset of the tone from 1000 Hz (resolution in the mHz range
 * for a good signal). The measured carrier frequency is dial frequency (including RIT) +/- tone.
 * The audio sample rate is derived from the audio codec clock, whose error (some 10 ppm) is negligible for a tone of 1 kHz.
 */

#include <stdio.h>
#include <string.h>
#include "uhsdr_board.h"
#include "radio_management.h"
#include "ui_driver.h"
#include "freq_meas.h"

#define FM_SAMPLERATE       12000
#define FM_TONE_HZ          1000
#define FM_BLOCK_SAMPLES    300                                 // 25 ms
#define FM_BLOCKS_PER_WINDOW 400                                // 10 s
#define FM_BLOCK_SECONDS    ((float)FM_BLOCK_SAMPLES / FM_SAMPLERATE)
#define FM_RMS_WEAK         0.8                                 // rad, residual of the phase fit: above this the result is marked as unsure
#define FM_RMS_NOTONE       1.3                                 // rad, above this there is no usable tone (noise gives ~1.8)
#define FM_PROMPT           "Set 4.995/9.995/14.995 USB. Measuring..."
#define FM_MSG_TIME         300                                 // 3 s in 10 ms ticks

typedef struct
{
    volatile bool run;              // measurement requested
    volatile bool reset;            // restart the window (set by the UI)
    volatile uint32_t result_seq;   // increased when a new result is available
    volatile double tone_hz;        // result: measured tone
    volatile double rms;            // result: residual of the phase fit in rad
    volatile bool valid;            // result: usable
} fm_shared_t;

static fm_shared_t fm;

// audio side state
static float osc_re = 1.0, osc_im = 0.0;      // mixer oscillator
static float osc_c, osc_s;                    // rotation per sample
static bool osc_init = false;
static float acc_i, acc_q;
static int32_t acc_count;
static int32_t blk_count;
static double prev_theta, phase_unwrapped;
static double sum_k, sum_p, sum_kp, sum_pp, sum_kk;

// UI side state
static bool ui_active = false;
static uint32_t ui_seq = 0;
static uint32_t dial_start;
static uint8_t mode_start;
static uint32_t msg_until = 0;
static bool msg_shown = false;

bool FreqMeas_IsActive()
{
    return fm.run;
}

static void FreqMeas_ResetWindow()
{
    acc_i = acc_q = 0.0;
    acc_count = 0;
    blk_count = 0;
    phase_unwrapped = 0.0;
    sum_k = sum_p = sum_kp = sum_pp = sum_kk = 0.0;
}

void FreqMeas_RxProcessor(const float32_t * src, int16_t blockSize)
{
    if (osc_init == false)
    {
        const float32_t d = 2.0 * PI * FM_TONE_HZ / FM_SAMPLERATE;
        osc_c = arm_cos_f32(d);
        osc_s = arm_sin_f32(d);
        osc_init = true;
        fm.reset = true;
    }

    if (fm.reset)
    {
        fm.reset = false;
        FreqMeas_ResetWindow();
        osc_re = 1.0;
        osc_im = 0.0;
        prev_theta = 0.0;
    }

    for (int i = 0; i < blockSize; i++)
    {
        // mix down: x * exp(-j*w*t)
        acc_i += src[i] * osc_re;
        acc_q -= src[i] * osc_im;

        // rotate the oscillator
        float32_t re = osc_re * osc_c - osc_im * osc_s;
        osc_im = osc_re * osc_s + osc_im * osc_c;
        osc_re = re;

        if (++acc_count >= FM_BLOCK_SAMPLES)
        {
            // keep the oscillator amplitude at 1
            float32_t norm = 1.5 - 0.5 * (osc_re * osc_re + osc_im * osc_im);
            osc_re *= norm;
            osc_im *= norm;

            double theta = atan2((double)acc_q, (double)acc_i);
            if (blk_count == 0)
            {
                phase_unwrapped = 0.0;
            }
            else
            {
                double diff = theta - prev_theta;
                while (diff > PI)
                {
                    diff -= 2.0 * PI;
                }
                while (diff < -PI)
                {
                    diff += 2.0 * PI;
                }
                phase_unwrapped += diff;
            }
            prev_theta = theta;

            const double k = blk_count;
            sum_k += k;
            sum_kk += k * k;
            sum_p += phase_unwrapped;
            sum_kp += k * phase_unwrapped;
            sum_pp += phase_unwrapped * phase_unwrapped;

            acc_i = acc_q = 0.0;
            acc_count = 0;
            blk_count++;

            if (blk_count >= FM_BLOCKS_PER_WINDOW)
            {
                const double n = blk_count;
                const double den = n * sum_kk - sum_k * sum_k;
                const double slope = (n * sum_kp - sum_k * sum_p) / den;               // rad per block
                const double icpt = (sum_p - slope * sum_k) / n;
                double ssr = sum_pp - icpt * sum_p - slope * sum_kp;                   // residual sum of squares
                if (ssr < 0.0)
                {
                    ssr = 0.0;
                }
                fm.rms = sqrt(ssr / n);
                fm.tone_hz = FM_TONE_HZ + slope / (2.0 * PI * FM_BLOCK_SECONDS);
                fm.valid = fm.rms < FM_RMS_NOTONE;
                fm.result_seq++;
                FreqMeas_ResetWindow();
            }
        }
    }
}

static void FreqMeas_PutText(const char* txt)
{
    UiDriver_TextMsgClear();
    while (*txt != '\0')
    {
        UiDriver_TextMsgPutChar(*txt);
        txt++;
    }
}

static bool FreqMeas_ModeOk()
{
    return ts.dmod_mode == DEMOD_USB || ts.dmod_mode == DEMOD_LSB;
}

static void FreqMeas_Stop(const char* msg)
{
    fm.run = false;
    ui_active = false;
    if (msg != NULL)
    {
        FreqMeas_PutText(msg);
        msg_until = ts.sysclock + FM_MSG_TIME;
        msg_shown = true;
    }
    else
    {
        UiDriver_TextMsgClear();
        msg_shown = false;
    }
}

static void FreqMeas_Start()
{
    dial_start = RadioManagement_GetRXDialFrequency();
    mode_start = ts.dmod_mode;
    ui_seq = fm.result_seq;
    fm.reset = true;
    fm.run = true;
    ui_active = true;
    msg_shown = false;
    FreqMeas_PutText(FM_PROMPT);
}

void FreqMeas_Toggle()
{
    if (ui_active)
    {
        FreqMeas_Stop(NULL);
    }
    else if (ts.txrx_mode == TRX_MODE_RX && FreqMeas_ModeOk() && ts.menu_mode == false)
    {
        FreqMeas_Start();
    }
    else
    {
        FreqMeas_Stop("Freq. measurement: select USB or LSB first");
    }
}

static const uint32_t fm_nominal[] = { 4996000, 9996000, 14996000 };

static void FreqMeas_ShowResult(const uint32_t dial_now)
{
    char txt[64];
    if (fm.valid == false)
    {
        snprintf(txt, sizeof(txt), "No steady 1 kHz tone (set dial 1 kHz lower)");
    }
    else
    {
        // carrier = dial + tone in USB, dial - tone in LSB; all in 0.01 Hz units (integer arithmetic, no float printf)
        const int32_t tone_chz = (int32_t)(fm.tone_hz * 100.0 + (fm.tone_hz >= 0 ? 0.5 : -0.5));
        const int64_t carrier_chz = (int64_t)dial_now * 100 + (ts.dmod_mode == DEMOD_USB ? tone_chz : -tone_chz);

        const int64_t carrier_dhz = (carrier_chz + 5) / 10;                 // rounded to 0.1 Hz
        const uint32_t khz = (uint32_t)(carrier_dhz / 10000);
        const uint32_t frac = (uint32_t)(carrier_dhz % 10000);              // 4 decimals = 0.1 Hz

        // difference to the nearest RWM frequency
        int32_t best_diff_dhz = 0;
        int32_t best_nom = 0;
        bool found = false;
        for (uint32_t i = 0; i < sizeof(fm_nominal)/sizeof(fm_nominal[0]); i++)
        {
            const int64_t diff_dhz = carrier_dhz - (int64_t)fm_nominal[i] * 10;
            if (diff_dhz > -10000 && diff_dhz < 10000)          // within 1 kHz
            {
                best_diff_dhz = (int32_t)diff_dhz;               // 0.1 Hz units
                best_nom = fm_nominal[i];
                found = true;
            }
        }

        if (found)
        {
            const int32_t ad = best_diff_dhz < 0 ? -best_diff_dhz : best_diff_dhz;
            // ppm with two decimals: diff_Hz / nominal_MHz
            const int32_t ppm_c = (int32_t)(((int64_t)best_diff_dhz * 10000000) / best_nom);   // 0.01 ppm units
            const int32_t ap = ppm_c < 0 ? -ppm_c : ppm_c;
            snprintf(txt, sizeof(txt), "F=%lu.%04lu kHz d=%c%ld.%ldHz %c%ld.%02ldppm%s",
                    (unsigned long)khz, (unsigned long)frac,
                    best_diff_dhz < 0 ? '-' : '+', (long)(ad / 10), (long)(ad % 10),
                    ppm_c < 0 ? '-' : '+', (long)(ap / 100), (long)(ap % 100),
                    fm.rms > FM_RMS_WEAK ? " ?" : "");
        }
        else
        {
            snprintf(txt, sizeof(txt), "F=%lu.%04lu kHz (not near 4996/9996/14996)%s",
                    (unsigned long)khz, (unsigned long)frac, fm.rms > FM_RMS_WEAK ? " ?" : "");
        }
    }
    FreqMeas_PutText(txt);
}

void FreqMeas_UiHandler()
{
    if (msg_shown && ui_active == false && (int32_t)(ts.sysclock - msg_until) > 0)
    {
        UiDriver_TextMsgClear();
        msg_shown = false;
    }

    if (ui_active)
    {
        const uint32_t dial_now = RadioManagement_GetRXDialFrequency();

        if (ts.txrx_mode != TRX_MODE_RX || FreqMeas_ModeOk() == false || ts.menu_mode == true)
        {
            // conditions changed: abort
            FreqMeas_Stop(ts.menu_mode ? NULL : "Freq. measurement stopped");
        }
        else if (dial_now != dial_start || ts.dmod_mode != mode_start)
        {
            // dial, mode or RIT changed: the window is not valid any more
            dial_start = dial_now;
            mode_start = ts.dmod_mode;
            fm.reset = true;
            ui_seq = fm.result_seq;
            FreqMeas_PutText(FM_PROMPT);
        }
        else if (fm.result_seq != ui_seq)
        {
            ui_seq = fm.result_seq;
            FreqMeas_ShowResult(dial_now);
        }
    }
}
