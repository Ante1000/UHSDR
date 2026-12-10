/*
 * freq_meas.h
 *
 * Experimental: measurement of the frequency of a steady carrier (e.g. RWM time station on 4996, 9996 or 14996 kHz)
 * from the audio tone it produces in USB / LSB. Used to check the frequency accuracy (TCXO / XO) of the transceiver.
 */

#ifndef AUDIO_FREQ_MEAS_H_
#define AUDIO_FREQ_MEAS_H_

#include "uhsdr_types.h"
#include "arm_math.h"

/** @brief true while the measurement is running, used by the audio driver to decide whether to feed samples */
bool FreqMeas_IsActive(void);

/** @brief audio side: feed demodulated audio (12 ksps) */
void FreqMeas_RxProcessor(const float32_t * src, int16_t blockSize);

/** @brief frequency range of the measurement (audio tone) in Hz, used for the display of the range in the spectrum */
#define FREQ_MEAS_TONE_MIN_HZ 800
#define FREQ_MEAS_TONE_MAX_HZ 1200

/** @brief UI side: start / stop the measurement (long press of the 6th button) */
void FreqMeas_Toggle(void);

/** @brief UI side: to be called regularly, shows the state and the results in the text line */
void FreqMeas_UiHandler(void);

#endif /* AUDIO_FREQ_MEAS_H_ */
