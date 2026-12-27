# Saving a screenshot or a sweep

NanoVNA-H4 Breeze 0.9.0-0067

Use **BMP** to keep a picture of the graph and its markers. Choose **S2P** to analyze the measured data on a computer.

## Save from a graph

1. Insert a writable microSD card. Open Antenna SWR, Antenna Analysis or Frequency Response. The same controls work on the Smith chart and the filter analysis graph.
2. Check the frequency range and calibration status. For S2P, keep the device under test connected until the save finishes.
3. Tap **Save**. If the controls are hidden, tap the lower part of the chart to reveal them first.
4. Tap **BMP** or **S2P**. You can also move the joystick to highlight a choice and press to confirm. **BMP** is highlighted initially. Choose **Back** to cancel.
5. Watch for a brief indicator near the top center. In the default theme, green means success and red means failure. If saving fails, check the card and available space.

The format selector closes before a screenshot is taken. On full-screen antenna plots, the temporary controls also disappear. Cable tools and LC Meter save a screenshot directly in 0067. From 0069, [Cable Loss S21](0069-cable-loss-s21.md) also supports S2P.

## Find the files

Breeze creates files in the root of the microSD card.

| Format | First two filenames | Contents |
| --- | --- | --- |
| BMP | `img01.bmp`, `img02.bmp` | Screen image |
| S2P | `vna01.s2p`, `vna02.s2p` | Complex S11 and S21 over the active sweep range |

Each format uses its own first available number from 1 through 99999. A deleted number can be reused. Existing files are preserved. Matching numbers do not imply that the files belong to the same measurement.

## Interpret the S2P data

Breeze waits for a complete sweep, so a changing signal can differ from the graph visible when you tapped **Save**. The file contains the live sweep, including both measured channels even when only one trace is visible. It excludes stored reference traces, markers and display settings.

The Touchstone header `# Hz S RI R 50` specifies frequency in hertz, real and imaginary values, and a 50 Ω reference. Each row contains frequency followed by S11, S21, S12 and S22 pairs. **S12 and S22 are zero placeholders.** The instrument does not measure these reverse parameters in this sweep. Use only S11 and S21 for analysis.
