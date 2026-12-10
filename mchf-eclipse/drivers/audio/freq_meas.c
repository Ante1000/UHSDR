/*
 * freq_meas.c
 *
 * Experimental: measurement of the frequency of a steady carrier from the audio tone it produces in USB / LSB.
 *
 * Principle: the demodulated audio is mixed with a 1000 Hz oscillator, integrated in blocks of 1.5 ms
 * (complex baseband, bandwidth 667 Hz). The phase of the blocks is unwrapped and a straight line is fitted
 * over a window of 20 s. The slope of the line is the offset of the tone from 1000 Hz (resolution in the mHz range
 * for a good signal). The measured carrier frequency is dial frequency (including RIT) +/- tone.
 * The audio sample rate is derived from the audio codec clock, whose error (some 10 ppm) is negligible for a tone of 1 kHz.
 */

#include <stdio.h>
#include <string.h>
#include "uhsdr_board.h"
#include "radio_management.h"
#include "ui_driver.h"
#include "audio_driver.h"
#include "ui_lcd_layouts.h"
#include "freq_meas.h"

#define FM_SAMPLERATE       12000
#define FM_TONE_HZ          1000
#define FM_BLOCK_SAMPLES    18                                  // 1.5 ms: unambiguous phase for tones within 1000 +/- 300 Hz
#define FM_BLOCKS_PER_WINDOW 13334                              // 20 s
#define FM_LOCK_BLOCKS      333                                 // 0.5 s used for the coarse frequency estimate
#define FM_BLOCK_SECONDS    ((float)FM_BLOCK_SAMPLES / FM_SAMPLERATE)
#define FM_RMS_WEAK         1.0                                 // rad, residual of the phase fit: above this the result is marked as unsure
#define FM_RMS_NOTONE       1.6                                 // rad, above this there is no usable tone (noise gives ~1.8)
#define FM_PROMPT           "Set 4.995, 9.995 or 14.995 MHz"
#define FM_MEASURING        " Measuring..."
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
static double prev_theta, phase_unwrapped, slope_est;
static double prev_i, prev_q, c_re, c_im;
static double sum_k, sum_p, sum_kp, sum_pp, sum_kk;

// UI side state
static bool ui_active = false;
static uint32_t ui_seq = 0;
static uint32_t dial_start;
static uint8_t mode_start, band_start, vfo_start;
static int16_t rit_start;
static uint32_t dsp_start;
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
    c_re = c_im = prev_i = prev_q = 0.0;
    slope_est = 0.0;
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

            const double zi = acc_i, zq = acc_q;
            const double theta = atan2(zq, zi);

            if (blk_count > 0)
            {
                // lag-1 autocorrelation of the block values: its angle is the phase advance per block, unambiguous within +/- 100 Hz
                c_re += zi * prev_i + zq * prev_q;
                c_im += zq * prev_i - zi * prev_q;
            }
            prev_i = zi;
            prev_q = zq;

            if (blk_count == FM_LOCK_BLOCKS)
            {
                // coarse estimate done, start the phase tracking
                slope_est = atan2(c_im, c_re);
                phase_unwrapped = 0.0;
            }
            else if (blk_count > FM_LOCK_BLOCKS)
            {
                // unwrap relative to the predicted phase advance; the prediction is refined with the data collected so far
                const int32_t tracked = blk_count - FM_LOCK_BLOCKS;
                if (tracked >= 150)
                {
                    slope_est = phase_unwrapped / (double)(tracked - 1);
                }
                double diff = theta - prev_theta - slope_est;
                while (diff > PI)
                {
                    diff -= 2.0 * PI;
                }
                while (diff < -PI)
                {
                    diff += 2.0 * PI;
                }
                phase_unwrapped += slope_est + diff;
            }
            prev_theta = theta;

            if (blk_count >= FM_LOCK_BLOCKS)
            {
                const double k = blk_count - FM_LOCK_BLOCKS;
                sum_k += k;
                sum_kk += k * k;
                sum_p += phase_unwrapped;
                sum_kp += k * phase_unwrapped;
                sum_pp += phase_unwrapped * phase_unwrapped;
            }

            acc_i = acc_q = 0.0;
            acc_count = 0;
            blk_count++;

            if (blk_count >= FM_BLOCKS_PER_WINDOW)
            {
                const double n = blk_count - FM_LOCK_BLOCKS;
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

#define FM_DSP_MASK (DSP_NR_ENABLE|DSP_NR_POSTAGC_ENABLE|DSP_NOTCH_ENABLE|DSP_MNOTCH_ENABLE|DSP_MPEAK_ENABLE|DSP_NB_ENABLE)

/**
 * @brief remember the radio settings which must not change during the measurement
 */
static void FreqMeas_TakeSnapshot()
{
    dial_start = RadioManagement_GetRXDialFrequency();
    mode_start = ts.dmod_mode;
    band_start = ts.band->band_mode;
    vfo_start = get_active_vfo();
    rit_start = ts.rit_value;
    dsp_start = ts.dsp.active & FM_DSP_MASK;
}

static bool FreqMeas_SettingsUnchanged()
{
    return ts.txrx_mode == TRX_MODE_RX
            && ts.menu_mode == false
            && ts.dmod_mode == DEMOD_USB
            && RadioManagement_GetRXDialFrequency() == dial_start
            && ts.dmod_mode == mode_start
            && ts.band->band_mode == band_start
            && get_active_vfo() == vfo_start
            && ts.rit_value == rit_start
            && (ts.dsp.active & FM_DSP_MASK) == dsp_start;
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
    // USB, DSP / NR / notch / NB off and RIT 0, so that dial + tone is the carrier frequency
    UiDriver_PrepareFreqMeasurement();
    FreqMeas_TakeSnapshot();
    ui_seq = fm.result_seq;
    fm.reset = true;
    fm.run = true;
    ui_active = true;
    msg_shown = false;
    FreqMeas_PutText(FM_PROMPT FM_MEASURING);
}

void FreqMeas_Toggle()
{
    if (ui_active)
    {
        FreqMeas_Stop(NULL);
    }
    else if (ts.txrx_mode == TRX_MODE_RX && ts.menu_mode == false && ts.tune == false)
    {
        FreqMeas_Start();
    }
    else
    {
        FreqMeas_Stop("Freq. measurement: only in RX");
    }
}

static const uint32_t fm_nominal[] = { 4996000, 9996000, 14996000 };

static void FreqMeas_ShowResult(const uint32_t dial_now)
{
    char txt[64];
    if (fm.valid == false)
    {
        snprintf(txt, sizeof(txt), "Out of range or bad signal");
    }
    else
    {
        // carrier = dial + tone (USB); all in 0.01 Hz units (integer arithmetic, no float printf)
        const int32_t tone_chz = (int32_t)(fm.tone_hz * 100.0 + (fm.tone_hz >= 0 ? 0.5 : -0.5));
        const int64_t carrier_chz = (int64_t)dial_now * 100 + tone_chz;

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
            snprintf(txt, sizeof(txt), "F=%lu.%04lu d=%c%ld.%ldHz %c%ld.%02ldppm%s",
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
    // the next window is already running
    if (strlen(txt) + strlen(FM_MEASURING) <= ts.Layout->TextMsg_buffer_max)
    {
        strncat(txt, FM_MEASURING, sizeof(txt) - strlen(txt) - 1);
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

        if (FreqMeas_SettingsUnchanged() == false)
        {
            // band, VFO, mode, DSP, RIT, frequency changed or TX / menu: leave the measurement
            FreqMeas_Stop(ts.menu_mode ? NULL : "Freq. measurement stopped");
        }
        else if (fm.result_seq != ui_seq)
        {
            ui_seq = fm.result_seq;
            FreqMeas_ShowResult(dial_now);
        }
    }
}
