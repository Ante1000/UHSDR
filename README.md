<div align="center"><h1><b>Improvements by Alex F4VTS</b></h1></div>
# SPARROW TRX by SP3OSJ / OVI40 F7: noise reduction fixes, IQ noise blanker, UI/usability improvements

## 1. Noise reduction (spectral NR)
- Reduced "musical noise" artifacts of the spectral NR (smoothing of gain function, tuned parameters).
- NR strength range is now 1-20 (not 1-200); the NR smoothing settings (beta / asnr / smooth width / smooth threshold) are now stored in EEPROM; smooth width max raised to 10 (`NR_SMOOTH_WIDTH_MAX`).
- NR is only applied when the decimated sample rate is 12 kHz (`sampleRateDecim == 12000`), otherwise it is skipped.

## 2. Noise blanker (NB)
- New IQ-level noise blanker `AudioDriver_RxNoiseBlanker()` running right after the IQ correction (before filtering), so impulse noise is removed before it is smeared by the filters. Uses a short delay line, adaptive threshold from a running average, pre/post blanking and a run-length limit (no blanking of long, strong signals); verified with a host harness (ASan/UBSan).
- The old NB placement (after the filter) had practically no effect.
- The old post-filter noise blanker in `audio_nr.c` (`alt_noise_blanking`) is kept behind `USE_POST_FILTER_NOISE_BLANKER` (off by default, threshold factor changed 14 -> 4 for when it is enabled).

## 3. Spectrum / waterfall
- Fixed the Magnify freeze that sometimes occured: zoom filter was used with stale/NULL coefficients right after `sd.magnify` changed. Zoom processing now only runs when the filter matches the current magnify, filter state is reset on change.
- `ui_spectrum.c`: clamp of `FFT_AVGData` robust against NaN (`!(x >= 1)`).

## 4. Tuning / VFO
- Dynamic VFO acceleration is now cutomisable (new menu item "Dynamic Tune accel", 1-10, default 2, stored in EEPROM).
- New menu option **5kHz and 500Hz VFO steps** (ON/OFF, default ON, in the CONFIG menu): ON offers the 500 Hz and 5 kHz tuning steps (9 kHz only up to MW as before); OFF skips them (stored indexes are remapped on config load: 500 Hz -> 100 Hz, 5 kHz -> 1 kHz) and offers the CW-only 20 Hz step instead of 500 Hz.
- VFO encoder / PWR button: short press selects 100 Hz when the step is anything else, and 10 kHz when it already is 100 Hz (long press still power-off hold).
- The **20 Hz tuning step** (CW mode only, only while the option above is OFF) reuses the slot of the 500 Hz step and is not stored in the EEPROM.
- **Dyn.Tune Accel.** is split: *Dyn.Tune Accel.(CW)* (default x1) is used in CW mode, *Dyn.Tune Accel.(other)* (default x2) in all other modes. x1 only disables this extra factor; the dynamic tuning itself (blue step box, "Dynamic Tune" menu item) is independent of it.
- OVI40 6th button (reports as E4; the unused F6/L1 mappings were removed): outside the menu it sets the 100 Hz step and the default frequency of the band - **CW: start of the CW part (1.81, 3.5, 5.3515, 7.0, 10.1, 14.0, 18.068, 21.0, 24.89, 28.0, 50.0 MHz)**, other modes: band centre as before; in the menu it folds/unfolds the menu group and the supply voltage box shows the label "UN/FOLD" instead of the voltage. A "D" right of the F5 box (one character cell further right than before) reminds of this button; on menu entry the "D" and the voltage remnants are erased. In the "CW RX" display offset modes the CW start frequencies are corrected by the sidetone, so the displayed frequency is the table value.
- The red LED of the CW decoder is switched off when the decoder is not active any more (e.g. band change to a non-CW mode).
- The step size is shown as "100 Hz", "10 kHz" (and "100kHz" without space, because there is no room).
- Fixed the logical button label table in `uhsdr_keypad.c` so that it has the same order as the `BUTTON_*` enum (the input test screen displayed wrong names for F6/E1-E4).

## 5. DSP button (G2)
- Short press: toggle NR on/off.
- Long press (all modes except CW and FM): toggles the auto notch together with the current state: DSP off -> A-Notch, DSP on (NR) -> NR + A-Notch, and back again. In CW mode the long press only toggles PEAK.

## 6. AGC threshold (the "AGC" box next to the NB/DSP box)
- The value in this box is the AGC threshold (knee) in dB: signals weaker than the level it corresponds to are not amplified further. It should sit just above the band noise, which differs between bands and antennas.
- Encoder 2 button: long press on the **NB** box (or any box except AGC) switches the noise blanker on/off, while the BAS/TRB boxes are shown it jumps to the NB box and switches the NB on; the NB box is orange while the noise blanker is on and grey while it is off; the encoder changes its strength (1...15, there is no strength 0 any more - an enabled NB always works) while the box is selected. Long press while the **AGC** box is selected cycles the AGC time constant (vLO, LON, SLO, MED, FAS; AGC OFF only in the menu), which is shown as the label of the AGC box. With the automatic AGC threshold the AGC box cannot be selected, the time constant is then changed in the menu.
- New menu item *AGC WDSP Thresh Auto* (default OFF). When ON, in SSB and CW the threshold is set automatically from a very slow (10 s) estimate of the noise level before the AGC (10 % quantile, speech pauses do not disturb it), placed 2.3 dB above the noise peak level and moved by at most 2 dB per 0.5 s. The box shows "A" and the value in use (e.g. "A27"), the AGC box is then display only: the encoder-2 button does not select it, the encoder cannot change it and the DSP button selects the NB/AGC-mode box instead (FM keeps SQL). The NR strength box is selected by the encoder-2 button only while NR is on. In AM, FM, digital modes and with AGC off the manual threshold is used; the first 10 s after switching on the manual value is used while the estimate settles. Two new EEPROM ids 437/438 (on/off, correction).

## 7. CW decoder
- *Signal threshold* in the CW menu can be set to **Auto** (the value below the fixed range, turn the menu value down from 1000). The threshold then follows the averaged noise level (slow 30 % quantile tracker) and the signal peak level instead of using a fixed number: it is at least 5 times the noise level and at least 35 % of the peak level (attack 50 ms, decay time constant 1 s, so a weaker new station is followed within 1-2 s), with hysteresis; the noise estimate is frozen (cannot rise) while a mark is being received, so long dashes or dense keying do not pull the threshold up to the signal. Checked with a simulation of a keyed tone in white noise: stable decoding from about 8-10 dB SNR (also with 1-3 s long marks), about 1 % false keying on noise only. The fixed values 1000-50000 work as before. The menu item that was wrongly called "AGC for decoder" (it switched an old experimental 3-Goertzel detector that ignores the threshold) is hidden and the detector is permanently off. Recommended: Noise cancel ON, Spike cancel OFF.

## 8. Menu
- Menu groups are collapsed when leaving the menu (`UiMenu_CollapseAllGroups`), cursor starts at the top again.
- LCD backlight brightness is now a menu item (levels 1-6) and stored in EEPROM (new EEPROM ids 435 dynamic tune accel, 436 LCD brightness; existing ids unchanged, `EEPROM_FIRST_UNUSED` = 437). Brightness is no longer changed by pressing the encoder.

## 9. Display
- CW tune indicator (yellow bar in the green frame below the MODE box): 6 Hz per pixel (about +-168 Hz), averaged so that it no longer jumps around for a steady signal, only follows peaks that clearly stand out of the noise in the filter passband (it no longer depends on the narrow CW decoder filter, so the full +-168 Hz range is reachable), and is removed 5 seconds after the signal has gone.
- Supply voltage: green 11-14 V, yellow below 11 V, red above 14 V.
- Memory/band label: "Bnd 20m" style in orange.
- S-meter bar 2 px taller downwards, the lower (ALC/power) bar 2 px taller (1 px down, 1 px up).
- The "settings saved" message is shown for 1.5 s instead of 3 s.

## Notes
- No changes to the TX path.
- Flashing does not touch the existing EEPROM settings/calibration.


<div align="center"><h1><b>The UHSDR Project</b></h1></div>

UHSDR stands for **U**niversal**H**am**S**oftware**D**efined**R**adio.
The project provides the firmware to run standalone HAM transceivers.
It currently supports STM32F4 and STM32F7 MCU based QSD designs. The
current firmware provides receive and transmit for various analog modes
(SSB, AM, FM) including modes like Synchronous AM, plus digital modes
like FreeDV, RTTY  and of course CW (including Iambic/Ultimatic keyer).
An USB CAT and audio interface is part of the firmware as well. The
bootloader, which is another part of the project, permits to update the
firmware and bootloader using various means like USB disk or USB cable.

The base of the firmware was started by Chris, M0NKA, and Clint, KA7OEI
as part of the [mcHF](http://www.m0nka.co.uk/) project. In February 2017
both agreed to change firmware license to GPLv3. Because of this the mcHF
firmware has been extended in this project with new functionality
and also with support for use on different transceiver hardware. For
clarifying different license models on mcHF hardware and mcHF firmware the
name of the firmware changed to UHSDR.

The intent of this project is to give full support for mcHF [(and all
other known and listed hardware platforms)](https://github.com/df8oe/UHSDR/wiki/Supported-Hardware) as long as there are
contributors willing to support the given hardware.

So this is the best place to start with up-2-date developed firmware and
bootloader for mcHF.

Binaries of actual development are available as "bleeding edge builds".
Since 08-19-2017 all binaries which are populated are archived and can be
accessed at GitHub startup page (see link a few lines down).

If you want to see the recent progress of the project, have a look [at
the commits here](https://github.com/df8oe/mchf-github/commits/active-devel).

You can find descriptions of menus and operating hints at [our WIKI](https://github.com/df8oe/UHSDR/wiki/)
All this is bundled in [startup page](https://df8oe.github.io/UHSDR/).

## Building the OVI40 F7 firmware

With the GNU Arm Embedded toolchain 10.x and GNU make, run in an empty directory below `mchf-eclipse/build`:

    make -f ../../Makefile ROOTLOC=../.. BUILDFOR="F7" TRX_ID="ovi40" TRX_NAME="OVI40" \
         CONFIGFLAGS="-DUI_BRD_OVI40 -DRF_BRD_MCHF -DRF_BRD_OVI40" all

The result is `fw-ovi40.bin` (and `.dfu`) in that directory.

Have fun - Open-Source opens possibilities!

M0NKA, Chris<br/>
KA7OEI, Clint<br/>
DF8OE, Andreas<br/>
DB4PLE, Danilo<br/>
DD4WH, Frank<br/>
DL2FW, Michael<br/>
SP9BSL, Slawek<br/>
and the complete UHSDR community

- CW decoder: Auto threshold follows a weaker new signal faster (peak decay 0.6 s, floor of 5x noise kept); decoded text line is refreshed every 10 ms instead of waiting for the slow display cycle.
- CW decoder: re-initialization of the timing needs only 24 signal states (was 98, which delayed whole lines by 5-10 s); an unrecognized character no longer discards the timing: it is skipped and the timing is initialized again only after 2 unrecognized characters in a row.
- EXPERIMENTAL carrier frequency measurement (OVI40 6th button, long press, outside the menu, in RX): the radio is set automatically to USB, DSP / NR / notch / NB off, RIT 0, the spectrum magnification is set to x8 and the 4th filter of the SSB filter list is set to 500Hz/950Hz and selected; the filter settings and the magnification are restored at the end (tuning does not end the measurement, it only restarts the 10 s window). The grey shade in the spectrum shows the range of the measurement (audio tone 800 ... 1200 Hz) instead of the filter bandwidth. The text line (where the CW decoder text appears) shows "Set 4.995, 9.995 or 14.995 MHz Measuring (nn%)" - tune the dial to that frequency (1 kHz below a steady carrier, e.g. RWM 4996 / 9996 / 14996 kHz, so that the tone is 1 kHz). Every 10 s (2 s coarse search of the tone, 8 s fine measurement; the progress of the window is shown as "Measuring (nn%)") the carrier frequency (dial + audio tone) is shown, followed by its difference to 4996/9996/14996 kHz in Hz and ppm ("?" = weak/unsure signal); "Out of range or bad signal!" if no steady tone within 800 ... 1200 Hz is found. The last result stays on the screen for 60 s after the end of the measurement. Long press again stops it. At the start and whenever the dial frequency is changed the measurement is initialized again: the text line is cleared, after a pause of 200 ms the text is written again and a new measurement starts. Any change of band, VFO, mode, filter, DSP or RIT, TX or entering the menu ends the measurement.
