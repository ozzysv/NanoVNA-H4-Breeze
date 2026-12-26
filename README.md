# Breeze for NanoVNA-H4

**Firmware 0.9.0-0066** · NanoVNA-H4 only · STM32F303 · 480 × 320 display

Breeze puts six measurement modes on the home screen. Choose a task with the touchscreen or joystick, set the frequency range and open the plot.

**Classic NanoVNA mode and PC connectivity are preserved.** Select **Profi** on the home screen to open the original NanoVNA interface. You can also control the analyzer and transfer measurement data over USB, or access the microSD card without removing it.

**[▶ Launch Interactive Demo](https://ozzysv.github.io/NanoVNA-H4-Breeze/)** · [Screenshots](#measurement-screens) · [Measurement ranges](#measurement-ranges-and-limitations) · [Installation](#installation) · [Build from source](#build-from-source) · [Report an issue](https://github.com/ozzysv/NanoVNA-H4-Breeze/issues)

> [!IMPORTANT]
> **A microSD card is strongly recommended.** Keep it inserted to use the full set of advanced features, including dedicated cable and LC calibration, cable presets, custom themes, saved profiles and screenshots. [Set up the card before first use](#microsd-setup).

## Measurement screens

**Try it without an analyzer.** [Open Breeze in your browser](https://ozzysv.github.io/NanoVNA-H4-Breeze/). Select **Play demo** for a 60-second tour, or explore the menus and drag the markers on the SWR, Q and impedance plots. The demo works offline and covers selected controls.

The screenshots in this gallery come from the Breeze simulator. The band-pass filter plot uses measured data. The other readings are simulated examples.

[Antennas](#antenna-screens) · [Frequency response](#response-screens) · [Filters](#filter-screens) · [Cable tools](#cable-screens) · [LC Meter](#component-screens) · [Display themes](#band-pass-filter-themes)

| Measurements | Antenna Tune |
| :---: | :---: |
| ![Measurements](doc/breeze/measurements.png) | ![Antenna Tune in Breeze](doc/breeze/tune.png) |
| Choose one of six measurement modes. | Compare target SWR with the minimum and check the 2:1 bandwidth. |

### Antenna screens

| Multi Band SWR | Antenna details |
| :---: | :---: |
| ![Multi Band SWR](doc/breeze/multi.png) | ![Antenna details](doc/breeze/antenna-details.png) |
| Compare the best match on each band. | Read SWR, return loss and equivalent circuit values at the marker. |

| Resistance and reactance | SWR and reactance |
| :---: | :---: |
| ![Resistance and reactance](doc/breeze/rx.png) | ![SWR and reactance](doc/breeze/swr-x.png) |
| See where reactance crosses zero. | Compare the SWR minimum with the zero crossing. |

| Impedance magnitude and phase | Smith chart |
| :---: | :---: |
| ![Impedance magnitude and phase](doc/breeze/z-phase.png) | ![Smith chart](doc/breeze/smith.png) |
| Read the impedance in ohms and its phase in degrees. | Follow the impedance trace and inspect the load at the marker. |

### Response screens

| S21 magnitude | S21 magnitude and input SWR |
| :---: | :---: |
| ![S21 magnitude](doc/breeze/fr3.png) | ![S21 magnitude and input SWR](doc/breeze/fr0.png) |
| Inspect transmission on a single dB scale. | Compare transmission with the input match. |

| S21 and S11 magnitude | S21 magnitude and phase |
| :---: | :---: |
| ![S21 and S11 magnitude](doc/breeze/fr1.png) | ![S21 magnitude and phase](doc/breeze/fr2.png) |
| Compare transmitted and reflected signals. | Track phase shift alongside transmission. |

### Filter screens

| Band-pass filter (BPF) | Band-stop filter (BSF) |
| :---: | :---: |
| ![Band-pass filter (BPF)](doc/breeze/filter.png) | ![Band-stop filter (BSF)](doc/breeze/bsf.png) |
| Measured sweep from 2 to 5 MHz. [See the results](#measured-band-pass-filter). | Locate the notch and its two cutoff frequencies. |

| Low-pass filter (LPF) | High-pass filter (HPF) |
| :---: | :---: |
| ![Low-pass filter (LPF)](doc/breeze/lpf.png) | ![High-pass filter (HPF)](doc/breeze/hpf.png) |
| Find the upper cutoff of the passband. | Find the lower cutoff of the passband. |

### Cable screens

| Cable length | Velocity factor |
| :---: | :---: |
| ![Cable length](doc/breeze/cable-analysis.png) | ![Velocity factor](doc/breeze/cable-vf.png) |
| Measure length using a known velocity factor. | Use a known length to estimate propagation speed. |

| Cable details | Cable TDR |
| :---: | :---: |
| ![Cable details](doc/breeze/cable-details.png) | ![Cable TDR](doc/breeze/tdr.png) |
| Review delay, electrical length and estimated impedance. | Locate a reflection by its delay and distance. |

| Cable loss · S11 reflection | Cable loss · S21 transmission |
| :---: | :---: |
| ![Cable loss · S11 reflection](doc/breeze/cable-loss-s11.png) | ![Cable loss · S21 transmission](doc/breeze/cable-loss-s21.png) |
| Estimate attenuation from the reflected signal. | Measure attenuation between the two ports. |

### Component screens

| LC Meter · Inductance | LC Meter · Capacitance |
| :---: | :---: |
| ![LC Meter · Inductance](doc/breeze/coil.png) | ![LC Meter · Capacitance](doc/breeze/cap.png) |
| The meter reads 9.52 µH with a self-resonant frequency of 31.855 MHz. | The meter reads 68.96 nF with a self-resonant frequency of 11.989 MHz. |

| Inductor quality factor Q | Capacitor impedance magnitude ∣Z∣ |
| :---: | :---: |
| ![Inductor quality factor Q](doc/breeze/plot-q.png) | ![Capacitor impedance magnitude ∣Z∣](doc/breeze/plot-z.png) |
| Compare Q at the marker with its peak value. | Find the impedance minimum near series resonance. |

## Antennas

Start with **Multi Band SWR** to compare bands, then open a band in **Antenna SWR** for a closer look. In Antenna Tune, the yellow marker tracks your target frequency and the white marker shows the lowest SWR. The display also reports the 2:1 bandwidth.

Use **Antenna analysis** to see how resistance and reactance change with frequency or to inspect the match on a Smith chart.

## Frequency response and filters

Plot S21 magnitude alone or alongside S11 magnitude, SWR or S21 phase. Use a memory trace to compare sweeps. Filter analysis supports band-pass, low-pass, high-pass and band-stop responses.

### Measured band-pass filter

In the [band-pass plot](#filter-screens), the yellow trace shows transmission and the cyan trace shows input SWR. The white **L** and **H** markers identify the two points 3 dB below peak transmission.

| Measurement | Result |
| --- | ---: |
| Sweep | 2–5 MHz, 201 points |
| Peak S21 | −2.81 dB at 3.545 MHz |
| Lower cutoff | 2.657 MHz |
| Upper cutoff | 4.242 MHz |
| 3 dB bandwidth | 1.585 MHz |

## Cable tools

- **Cable Analysis** measures length from a known velocity factor or estimates velocity factor from a known length. The details screen shows delay, electrical length and estimated characteristic impedance.
- **Cable TDR** plots reflections along the cable. Set the velocity factor for your cable before reading the distance to a reflection.
- **Cable Loss** measures attenuation using S11 reflection or S21 transmission.

## LC Meter

Connect the fixture to **CH0**. Run the dedicated open, short and load calibration, then use the open and short fixture corrections to account for the contacts. Keep the connections short and repeat the correction when the fixture changes.

Breeze selects a measurement frequency between **50 kHz and 100 MHz**. Once it identifies a component, it can extend the search for the first self-resonant frequency (SRF) up to **900 MHz**. That extension applies only to the resonance search. A missing SRF means the search did not identify a usable resonance.

Use **Auto** to focus on the peak or dip, or **Full** to inspect the entire 50 kHz–100 MHz span. **Redraw** repeats the measurement while retaining the manual marker where the trace is valid.

## Calibration and display

| Guided calibration | Cable calibration example |
| --- | :---: |
| In the default Breeze theme, green marks completed steps and yellow marks the next standard. In this example, Open and Short are complete. Connect the load next. Check calibration status after changing the frequency range or test setup. | ![Cable calibration with Open and Short complete and Load highlighted](doc/breeze/cable-calibration-mid.png) |

Use **Files** on the instrument to review screenshots.

### Band-pass filter themes

The [band-pass plot in the filter gallery](#filter-screens) uses the default **Breeze** theme. Compare the same measured 2–5 MHz sweep below. The cutoff markers and the 3.545 MHz peak stay fixed across all five themes.

Choose **Settings → Theme** on the instrument or try the palettes in the [interactive demo](https://ozzysv.github.io/NanoVNA-H4-Breeze/).

| Band-pass filter · Night | Band-pass filter · Day |
| :---: | :---: |
| ![Band-pass filter in Night](doc/breeze/filter-night.png) | ![Band-pass filter in Day](doc/breeze/filter-day.png) |
| **Band-pass filter · Phosphor** | **Band-pass filter · Amber** |
| ![Band-pass filter in Phosphor](doc/breeze/filter-phosphor.png) | ![Band-pass filter in Amber](doc/breeze/filter-amber.png) |

## USB connection

Connect the analyzer to a computer with a USB data cable. On the **USB connected** screen, choose one of two modes.

- **Serial / CDC** lets compatible NanoVNA software control the analyzer and read measurement data.
- **Mass Storage** makes the microSD card available as a USB drive. You can copy screenshots to your computer and update files in `/Settings/` without removing the card.

Mass Storage pauses measurements and serial communication. Eject the drive on your computer before switching modes or unplugging the cable.

## microSD setup

For a new card, create a folder named `Settings` at the root of the card. Copy these two files from the repository into that folder. If you download them from GitHub, use **Download raw file** and keep the original filenames.

| Repository file | Destination on microSD | Purpose |
| --- | --- | --- |
| [cables.ini](doc/cables.ini) | `/Settings/cables.ini` | Cable names and velocity factors for Cable Tools |
| [themes.ini](doc/themes.ini) | `/Settings/themes.ini` | All five display themes and their calibration colors |

Insert the card before powering on the analyzer. Breeze creates the calibration folders and a default `/Settings/bands.ini` if missing. It can also generate a basic theme file. Copy the supplied `themes.ini` to get all five palettes.

### Card layout

| Location | Contents |
| --- | --- |
| `/Calibration/` | General calibration files |
| `/CalibrationAdv/` | Dedicated cable and LC calibration data |
| `/Settings/` | Band definitions, cable presets, themes and measurement profiles |
| Card root | Screenshots and firmware dumps |

Back up an existing card before updating. Keep a copy of custom settings and plan to recalibrate if the stored calibration format changes.

## Measurement ranges and limitations

These ranges are guidelines. Accuracy across the full ranges has not been verified.

### Cable Analysis

| Parameter | Design range |
| --- | ---: |
| Cable length | 0.4–120 m |
| Velocity factor | 50–95% |

These ranges apply to automatic Cable Analysis. High attenuation, impedance discontinuities or an imperfect open or short can bias the result or prevent detection. Check the velocity factor before measuring length.

### LC Meter operating ranges

| Parameter | Suggested range or limit |
| --- | ---: |
| Inductance | 10 nH–500 µH |
| Capacitance | 5 pF–200 nF |
| L/C measurement sweep | 50 kHz–100 MHz |
| Self-resonant frequency (SRF) search | Up to 900 MHz |

The component values are suggested working ranges. Breeze may display a value outside them, but the reading can be unreliable. The 900 MHz limit applies only to the SRF search.

- Discharge capacitors before connecting them to CH0.
- Use short, rigid contacts and repeat OPEN/SHORT compensation after changing the fixture. Even small fixture parasitics can affect readings near the lower limits.
- High component losses can cause unstable readings or make resonance difficult to detect.


## ⚠️ Warning  Use at your own risk
Experimental firmware is provided as-is, without warranty, to the extent permitted by applicable law. Installing or using it may result in device malfunction, loss of settings or calibration, inaccurate readings or an unusable device. Verify the exact hardware, keep original firmware and recovery instructions, and independently validate measurements before relying on them. Refer to sections 15–17 of the GNU GPLv3 license for the warranty and liability terms.

## Installation

**Check the model first.** This build targets the NanoVNA-H4 with an STM32F303. Do not flash it to a NanoVNA-H or another variant.

1. Back up the current firmware and microSD card. If Breeze is already installed, **Settings → Firmware → Dump Firmware** saves a firmware image to the card.
2. Obtain an H4 firmware binary or build it using the instructions below. The commands assume the file is named `build/H4.bin`.
3. Connect the analyzer via a USB data cable. In Breeze, choose **Settings → Firmware → Reset and enter DFU**. For a first installation, follow the DFU procedure for your current firmware.
4. Run `dfu-util -l`. Verify that the intended device appears as `0483:df11` with internal flash at `0x08000000` on alternate setting 0. Disconnect any other DFU devices before writing.
5. Flash the image and wait for the transfer to finish before disconnecting USB.

```sh
dfu-util -d 0483:df11 -a 0 -s 0x08000000:leave -D build/H4.bin
```

After restart, check **Settings → Version** and calibrate the measurement modes you intend to use.

## Build from source

Use GNU Make and the Arm GNU embedded toolchain (`arm-none-eabi-gcc`). The Makefile expects the ChibiOS sources in `ChibiOS/`. In a Linux or WSL shell, run the following from the repository root.

```sh
make TARGET=F303 -j"$(nproc)"
arm-none-eabi-size build/H4.elf
```

The flashable image is `build/H4.bin`. The development branch can advance beyond the version shown in the screenshots. Check [breeze_version.h](breeze_version.h) for the version in your checkout.

## Feedback

[Open an issue](https://github.com/ozzysv/NanoVNA-H4-Breeze/issues) with your H4 hardware revision, Breeze build, measurement mode, sweep range and calibration status. Include the steps to reproduce the problem, what you expected and what the display showed. A screenshot from the microSD card is especially useful for plot and marker issues.

## Credits and license

Breeze builds on [hugen79/NanoVNA-H](https://github.com/hugen79/NanoVNA-H) version 1.2.50 and the original [NanoVNA](https://github.com/ttrftech/NanoVNA) by Tomohiro Takahashi (edy555). Thanks to DiSlord and the NanoVNA contributors.

The firmware is distributed under the [GNU General Public License, version 3 or later](https://www.gnu.org/licenses/gpl-3.0.html). Bundled third-party components retain their respective licenses and copyright notices.
