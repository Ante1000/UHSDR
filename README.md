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
- 500 Hz and 5 kHz (and 9 kHz above MW) steps removed from the step selection; stored indexes of removed steps are remapped on config load (500 Hz -> 100 Hz, 5 kHz -> 1 kHz).
- VFO encoder / PWR button: short press toggles the tuning step 10 kHz <-> 100 Hz (long press still power-off hold).
- button F6 (that was inactive before) set the step to 100 Hz and jump to the band centre frequency (table of default frequencies for 160 m ... 6 m, not active in transverter mode). Button F6 in the menu folds/unfolds the settings group under the cursor.
- Fixed the logical button label table in `uhsdr_keypad.c` so that it has the same order as the `BUTTON_*` enum (the input test screen displayed wrong names for F6/E1-E4).

## 5. DSP button (G2)
- Short press: toggle NR on/off.
- Long press: cycle through the full DSP mode list (NR / notch / auto-notch / ...) without PEAK; in CW mode the long press only toggles PEAK.

## 6. Menu
- Menu groups are collapsed when leaving the menu (`UiMenu_CollapseAllGroups`), cursor starts at the top again.
- LCD backlight brightness is now a menu item (levels 1-6) and stored in EEPROM (new EEPROM ids 435 dynamic tune accel, 436 LCD brightness; existing ids unchanged, `EEPROM_FIRST_UNUSED` = 437). Brightness is no longer changed by pressing the encoder.

## 7. Display
- Supply voltage: green 11-14 V, yellow below 11 V, red above 14 V.
- Memory/band label: "Bnd 20m" style in orange.
- S-meter bar 2 px taller downwards, the lower (ALC/power) bar 1 px taller.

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

## About this fork (Ante1000/UHSDR)

This fork of [df8oe/UHSDR](https://github.com/df8oe/UHSDR) (branch `active-devel`) is based on firmware 2.12.2 and
is used and tested on an **OVI40 (STM32F7)** transceiver. It adds the following changes on top of the upstream code.
Nothing in the TX path was changed, and flashing it does not erase the settings and calibration stored in the EEPROM
(new settings use new, previously unused EEPROM ids 432-436).

**Receive / DSP**
- Spectral noise reduction: far less "musical noise", NR strength 1-20, NR smoothing settings (beta, asnr, smooth width/threshold) are stored in the EEPROM, smooth width up to 10.
- New noise blanker working on the IQ signal before filtering (the old post-filter blanker is kept behind `USE_POST_FILTER_NOISE_BLANKER`).
- DSP button (G2): short press toggles NR, long press steps through the DSP modes (without PEAK; in CW the long press toggles PEAK only).
- CW decoder: *Signal threshold* in the CW menu can be set to **Auto**. The threshold then follows the averaged noise level and the signal peak level of the received signal.

**Tuning and buttons**
- Dynamic VFO acceleration (menu item *Dynamic Tune accel*, 1-10).
- The 500 Hz and 5 kHz steps are removed; a **20 Hz step** is offered in CW mode only.
- VFO encoder button: any step other than 100 Hz switches to 100 Hz, a second press selects 10 kHz.
- OVI40 buttons F6 / L1 / E4 (the physical 6th button): step 100 Hz and jump to the band centre frequency; in the menu they fold/unfold the menu group under the cursor. The names in the button test screen were corrected.
- The step size is shown as "100 Hz", "10 kHz" (but "100kHz").

**Display and menu**
- Menu groups collapse when the menu is left.
- LCD brightness (levels 1-6) is a menu item and is stored in the EEPROM.
- Supply voltage colours: green 11-14 V, yellow below 11 V, red above 14 V; band label "Bnd 20m" in orange.
- Taller S-meter and lower (ALC/SWR/...) bar, spectrum Magnify freeze fixed.
- The "settings saved" message is shown for 1.5 s instead of 3 s.

**Building the OVI40 F7 firmware** (GNU Arm Embedded toolchain 10.x, GNU make), in an empty directory below `mchf-eclipse/build`:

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
