/*
 * freq_meas.c
 *
 * Experimental: measurement of the frequency of a steady carrier from the audio tone it produces in USB.
 *
 * Principle, two stages per window of 10 s:
 *  1. coarse (2 s): the audio is mixed with a 1000 Hz oscillator and integrated in blocks of 2 ms (bandwidth 500 Hz).
 *     The angle of the lag-1 autocorrelation of the block values is the frequency offset of the tone, unambiguous within
 *     +/- 250 Hz. Only offsets within +/- 200 Hz (tone 800 ... 1200 Hz) are accepted.
 *  2. fine (8 s): the oscillator is retuned to the coarse result, the blocks are 50 ms long (bandwidth 20 Hz).
 *     The phase of the blocks is unwrapped and a straight line is fitted. Its slope is the remaining offset
 *     (resolution in the mHz range for a good signal).
 * The measured carrier frequency is the dial frequency plus the tone.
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
#define FM_RANGE_HZ         200                                 // accepted tone: 1000 +/- 200 Hz
#define FM_COARSE_SAMPLES   24                                  // 2 ms: unambiguous phase for offsets within +/- 250 Hz
#define FM_COARSE_BLOCKS    1000                                // 2 s
#define FM_FINE_SAMPLES     600                                 // 50 ms
#define FM_FINE_BLOCKS      160                                 // 8 s
#define FM_RMS_WEAK         1.0                                 // rad, residual of the phase fit: above this the result is marked as unsure
#define FM_RMS_NOTONE       1.6                                 // rad, above this there is no usable tone (noise gives ~1.8)
#define FM_PROMPT           "Set 4.995, 9.995 or 14.995 MHz"
#define FM_RESTART_PAUSE    20                                  // 200 ms in 10 ms ticks: pause with empty text line before a new measurement
#define FM_MSG_TIME         300                                 // 3 s in 10 ms ticks
#define FM_RESULT_HOLD_TIME 6000                                // the last result stays on the screen for 60 s after the end

typedef struct
{
    volatile bool run;              // measurement requested
    volatile bool reset;            // restart the window (set by the UI)
    volatile bool hold;             // ignore the audio (set by the UI during the pause before a new measurement)
    volatile uint32_t result_seq;   // increased when a new result is available
    volatile double tone_hz;        // result: measured tone
    volatile double rms;            // result: residual of the phase fit in rad
    volatile bool valid;            // result: usable
    volatile uint8_t progress;      // progress of the running window in percent
} fm_shared_t;

static fm_shared_t fm;

// audio side state
static float osc_re = 1.0, osc_im = 0.0;      // mixer oscillator
static float osc_c, osc_s;                    // rotation per sample
static double osc_freq = FM_TONE_HZ;          // frequency of the oscillator in Hz
static bool fine_stage = false;
static float acc_i, acc_q;
static int32_t acc_count;
static int32_t blk_count;
static double prev_theta, phase_unwrapped, slope_est;
static double prev_i, prev_q, c_re, c_im;
static double sum_k, sum_p, sum_kp, sum_pp, sum_kk;

// UI side state
static bool ui_active = false;
static bool result_shown = false;
static char base_text[64];            // text of the line without the progress indication
static int16_t progress_shown = -1;
static bool restart_pending = false;
static uint32_t restart_time = 0;
static uint32_t ui_seq = 0;
static uint32_t dial_start;
static uint8_t mode_start, band_start, vfo_start, filter_start;
static int16_t rit_start;
static uint32_t dsp_start;
static uint32_t msg_until = 0;
static bool msg_shown = false;

bool FreqMeas_IsActive()
{
    return fm.run;
}

static void FreqMeas_SetOscillator(const double freq)
{
    const double d = 2.0 * PI * freq / FM_SAMPLERATE;
    osc_freq = freq;
    osc_c = cos(d);
    osc_s = sin(d);
    osc_re = 1.0;
    osc_im = 0.0;
}

static void FreqMeas_ResetStage()
{
    acc_i = acc_q = 0.0;
    acc_count = 0;
    blk_count = 0;
    phase_unwrapped = 0.0;
    c_re = c_im = prev_i = prev_q = 0.0;
    slope_est = 0.0;
    sum_k = sum_p = sum_kp = sum_pp = sum_kk = 0.0;
}

static void FreqMeas_RestartWindow()
{
    fm.progress = 0;
    fine_stage = false;
    FreqMeas_SetOscillator(FM_TONE_HZ);
    FreqMeas_ResetStage();
    prev_theta = 0.0;
}

static void FreqMeas_PublishResult(const bool valid, const double tone, const double rms)
{
    fm.valid = valid;
    fm.tone_hz = tone;
    fm.rms = rms;
    fm.result_seq++;
}

/**
 * @brief processes one finished block of the integrator
 */
static void FreqMeas_BlockDone(const double zi, const double zq)
{
    // progress of the window in percent (the coarse stage takes FM_COARSE_BLOCKS * FM_COARSE_SAMPLES samples, the fine stage the rest)
    const uint32_t total = FM_COARSE_BLOCKS * FM_COARSE_SAMPLES + FM_FINE_BLOCKS * FM_FINE_SAMPLES;
    const uint32_t done = fine_stage ? (FM_COARSE_BLOCKS * FM_COARSE_SAMPLES + blk_count * FM_FINE_SAMPLES) : (blk_count * FM_COARSE_SAMPLES);
    fm.progress = (uint8_t)((100 * done) / total);

    if (fine_stage == false)
    {
        // coarse stage: lag-1 autocorrelation of the block values
        if (blk_count > 0)
        {
            c_re += zi * prev_i + zq * prev_q;
            c_im += zq * prev_i - zi * prev_q;
        }
        prev_i = zi;
        prev_q = zq;
        blk_count++;

        if (blk_count >= FM_COARSE_BLOCKS)
        {
            const double block_seconds = (double)FM_COARSE_SAMPLES / FM_SAMPLERATE;
            const double offset = atan2(c_im, c_re) / (2.0 * PI * block_seconds);
            if (offset > -FM_RANGE_HZ && offset < FM_RANGE_HZ)
            {
                // retune the oscillator to the tone and start the fine stage
                FreqMeas_SetOscillator(FM_TONE_HZ + offset);
                FreqMeas_ResetStage();
                fine_stage = true;
            }
            else
            {
                FreqMeas_PublishResult(false, 0.0, 0.0);
                FreqMeas_RestartWindow();
            }
        }
    }
    else
    {
        const double theta = atan2(zq, zi);
        if (blk_count > 0)
        {
            // unwrap relative to the predicted phase advance (the offset to the oscillator is small), which is refined with the data collected so far
            if (blk_count >= 20)
            {
                slope_est = phase_unwrapped / (double)(blk_count - 1);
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

        const double k = blk_count;
        sum_k += k;
        sum_kk += k * k;
        sum_p += phase_unwrapped;
        sum_kp += k * phase_unwrapped;
        sum_pp += phase_unwrapped * phase_unwrapped;
        blk_count++;

        if (blk_count >= FM_FINE_BLOCKS)
        {
            const double block_seconds = (double)FM_FINE_SAMPLES / FM_SAMPLERATE;
            const double n = blk_count;
            const double den = n * sum_kk - sum_k * sum_k;
            const double slope = (n * sum_kp - sum_k * sum_p) / den;               // rad per block
            const double icpt = (sum_p - slope * sum_k) / n;
            double ssr = sum_pp - icpt * sum_p - slope * sum_kp;                   // residual sum of squares
            if (ssr < 0.0)
            {
                ssr = 0.0;
            }
            const double rms = sqrt(ssr / n);
            const double tone = osc_freq + slope / (2.0 * PI * block_seconds);
            FreqMeas_PublishResult(rms < FM_RMS_NOTONE && tone > (FM_TONE_HZ - FM_RANGE_HZ) && tone < (FM_TONE_HZ + FM_RANGE_HZ), tone, rms);
            FreqMeas_RestartWindow();
        }
    }
}

void FreqMeas_RxProcessor(const float32_t * src, int16_t blockSize)
{
    if (fm.reset)
    {
        fm.reset = false;
        FreqMeas_RestartWindow();
    }

    for (int i = 0; fm.hold == false && i < blockSize; i++)
    {
        // mix down: x * exp(-j*w*t)
        acc_i += src[i] * osc_re;
        acc_q -= src[i] * osc_im;

        // rotate the oscillator
        float32_t re = osc_re * osc_c - osc_im * osc_s;
        osc_im = osc_re * osc_s + osc_im * osc_c;
        osc_re = re;

        if (++acc_count >= (fine_stage ? FM_FINE_SAMPLES : FM_COARSE_SAMPLES))
        {
            // keep the oscillator amplitude at 1
            float32_t norm = 1.5 - 0.5 * (osc_re * osc_re + osc_im * osc_im);
            osc_re *= norm;
            osc_im *= norm;

            const double zi = acc_i, zq = acc_q;
            acc_i = acc_q = 0.0;
            acc_count = 0;
            FreqMeas_BlockDone(zi, zq);
        }
    }
}

static void FreqMeas_PutText(const char* txt)
{
    UiDriver_TextMsgSet(txt);
}

/**
 * @brief shows the text of the line followed by the progress of the running window, if it fits into the line
 */
static void FreqMeas_ShowProgress()
{
    char txt[80];
    const int len = snprintf(txt, sizeof(txt), "%s Measuring (%u%%)", base_text, (unsigned int)fm.progress);
    if (len > (int)ts.Layout->TextMsg_buffer_max)
    {
        snprintf(txt, sizeof(txt), "%s (%u%%)", base_text, (unsigned int)fm.progress);
    }
    progress_shown = fm.progress;
    FreqMeas_PutText(txt);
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
    filter_start = ts.filter_path;
}

static bool FreqMeas_SettingsUnchanged()
{
    return ts.txrx_mode == TRX_MODE_RX
            && ts.menu_mode == false
            && ts.dmod_mode == DEMOD_USB
            && ts.dmod_mode == mode_start
            && ts.band->band_mode == band_start
            && get_active_vfo() == vfo_start
            && ts.rit_value == rit_start
            && ts.filter_path == filter_start
            && (ts.dsp.active & FM_DSP_MASK) == dsp_start;
}

static void FreqMeas_Stop(const char* msg)
{
    if (fm.run)
    {
        // restore the settings changed at the start; the filter selection only if the user has not just selected another one
        UiDriver_EndFreqMeasurement(ts.dmod_mode != DEMOD_USB || ts.filter_path == filter_start);
    }
    fm.run = false;
    fm.hold = false;
    restart_pending = false;
    ui_active = false;
    if (result_shown)
    {
        // keep the last result on the screen, without the progress indication
        FreqMeas_PutText(base_text);
        msg_until = ts.sysclock + FM_RESULT_HOLD_TIME;
        msg_shown = true;
    }
    else if (msg != NULL)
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
    result_shown = false;
}

/**
 * @brief (re)initialization of the measurement: clear the text line, pause for 200 ms, then the text is written and a new measurement is started
 */
static void FreqMeas_BeginRestart()
{
    UiDriver_TextMsgClear();
    fm.hold = true;
    fm.reset = true;
    restart_pending = true;
    restart_time = ts.sysclock + FM_RESTART_PAUSE;
    result_shown = false;
    progress_shown = -1;
    snprintf(base_text, sizeof(base_text), "%s", FM_PROMPT);
    fm.progress = 0;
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
    result_shown = false;
    FreqMeas_BeginRestart();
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
        snprintf(txt, sizeof(txt), "Out of range or bad signal!");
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
            snprintf(txt, sizeof(txt), "F=%lu.%04lu %c%ld.%ldHz %c%ld.%02ldppm%s",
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
    snprintf(base_text, sizeof(base_text), "%s", txt);
    result_shown = true;
    FreqMeas_ShowProgress();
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
        else if (dial_now != dial_start)
        {
            // tuning does not end the measurement, but it is initialized again
            dial_start = dial_now;
            FreqMeas_BeginRestart();
        }
        else if (restart_pending)
        {
            if ((int32_t)(ts.sysclock - restart_time) >= 0)
            {
                restart_pending = false;
                ui_seq = fm.result_seq;
                fm.reset = true;
                fm.hold = false;
                FreqMeas_ShowProgress();
            }
        }
        else if (fm.result_seq != ui_seq)
        {
            ui_seq = fm.result_seq;
            FreqMeas_ShowResult(dial_now);
        }
        else if (fm.progress != progress_shown)
        {
            FreqMeas_ShowProgress();
        }
    }
}
