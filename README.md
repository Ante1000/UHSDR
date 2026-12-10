<div align="center"><h1><b>Improvements by Alex F4VTS</b></h1></div>
# SPARROW TRX by SP3OSJ / OVI40 F7: noise reduction fixes, IQ noise blanker, UI/usability improvements

## 1. Noise reduction (spectral NR)
- Reduced "musical noise" artifacts of the spectral NR (smoothing of gain function, tuned parameters).
- NR strength range is now 1-20 (not 1-200); the NR smoothing settings in the Menu are now stored in EEPROM; smooth width max raised to 10.
- NR is only applied when the decimated sample rate is 12 kHz, otherwise it is skipped.

## 2. Noise blanker (NB)
- New IQ-level noise blanker running right after the IQ correction (before filtering), so impulse noise is removed before it is smeared by the filters. Uses a short delay line, adaptive threshold from a running average, pre/post blanking and a run-length limit (no blanking of long, strong signals).
- The old NB placement (after the filter) had practically no effect.
- Encoder button 2: long press on the **NB** box (or any box except AGC) switches the noise blanker on/off, while the BAS/TRB boxes are shown it jumps to the NB box and switches the NB on; the NB box is orange while the noise blanker is on and grey while it is off.

## 3. Spectrum / waterfall
- Fixed the Magnify freeze that sometimes occured: zoom filter was used with stale/NULL coefficients right after `sd.magnify` changed. Zoom processing now only runs when the filter matches the current magnify, filter state is reset on change.
- `ui_spectrum.c`: clamp of `FFT_AVGData` robust against NaN (`!(x >= 1)`).

## 4. Tuning / VFO
- **Dyn.Tune Accel.** Dynamic VFO acceleration multiplier is now cutomisable both for CW mode or other modes(new menu item "Dynamic Tune accel", 1-10, default 2).
- New menu option **5kHz and 500Hz VFO steps** (ON/OFF, default ON, in the CONFIG menu): now the 5kHz and 500Hz VFO steps can be disabled. 
- The **20 Hz tuning step** (CW mode only, only while the option above is OFF) reuses the slot of the 500 Hz step and is not stored in the EEPROM.
- VFO encoder / PWR button: short press toggles 100 Hz / 10kHz step (long press still power-off hold).
- OVI40 6th button (F6) was unused. Now it sets the default frequencies on bands and a default 100 Hz step. In Menu mode: it folds/unfolds the menu group. Long press starts frequency calibration (see later).

## 5. DSP button (G2)
- Short press: toggle NR on/off.
- Long press (all modes except CW and FM): toggles the auto notch together with the current state of DSP. In CW mode the long press only toggles PEAK filter.

## 6. AGC threshold 
- New menu item *AGC WDSP Thresh Auto* (default OFF). When ON, in SSB and CW the threshold is set automatically from a very slow (10 s) estimate of the noise level before the AGC (10 % quantile), placed 2.3 dB above the noise peak level and moved by at most 2 dB per 0.5 s. The box shows "A" and the value in use (e.g. "A27"), the AGC box is then display only: the encoder-2 button does not select it, the encoder cannot change it and the DSP button selects the NB/AGC-mode box instead (FM keeps SQL). 

## 7. CW decoder
- *Signal threshold* in the CW menu can be set to **Auto**. The threshold then follows the averaged noise level and the signal peak level instead of using a fixed number. The decoding algorithm has been improved too. 
- CW tune indicator (yellow bar in the green frame below the MODE box): 6 Hz per pixel (about +-168 Hz), averaged so that it no longer jumps around for a steady signal, only follows peaks that clearly stand out of the noise in the filter passband (it no longer depends on the narrow CW decoder filter, so the full +-168 Hz range is reachable), and is removed 5 seconds after the signal has gone.

## 8. Menu
- Menu groups are collapsed when leaving the menu, cursor starts at the top again.
- LCD backlight brightness is now a menu item (levels 1-6) and stored in EEPROM. Brightness is no longer changed by pressing the encoder.

## 9. Display
- Supply voltage in colours: green 11-14 V, yellow below 11 V, red above 14 V.
- Memory/band label: "Bnd 20m" style in orange.
- S-meter bar and ALC/power bars are now 2 pixels wider (taller).
- The "settings saved" message is shown for 1.5 s instead of 3 s.

## Notes
- No changes to the TX path.
- Flashing does not touch the existing EEPROM settings/calibration.
<br>
Latest version of the firmware can be downloaded here: 
<br>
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
