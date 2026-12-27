# S2P viewer • Breeze 0.9.0-0074

Select **Save → S2P** after the graph appears. Open **Files → S2P** and select a new Frequency Response recording. The viewer restores the saved axes and recalculates filter results from the samples. **FILE** replaces the live calibration indicator. The marker starts at the middle sample. Move it by touch or joystick. **Save** captures a BMP. **Back** or a joystick press returns to the home screen with Files selected.

**Compatibility change.** The Breeze viewer accepts only the new B1 Frequency Response recordings. Earlier exports, generic Touchstone files and recordings from other modes show a format error. Existing files are left untouched. The Profi loader remains separate. Zoom, editing scales, Memory Trace and S2P re-export are unavailable during playback.

## Reading the comments

The three numbers after B1 identify the mode, graph and analysis. For example, this recording shows S21 LogMag and S21 Phase with band-pass analysis.

```text
! B1 0 2 1
! Axis1=-60,0
! Axis2=-180,180
# Hz S RI R 50
```

| Mode | Graph IDs | Analysis IDs |
|---|---|---|
| 0 Frequency Response | 0 S21 LogMag + S11 SWR, 1 S21 LogMag + S11 LogMag, 2 S21 LogMag + S21 Phase, 3 S21 LogMag only | 0 off, 1 band pass, 2 low pass, 3 high pass, 4 band stop |
| 1 Antenna SWR | 0 VSWR | 0 off |
| 2 Antenna Analysis | 0 R + X, 1 SWR + X, 2 impedance magnitude + phase, 3 Smith S11 | 0 off, 1 resonance, 2 minimum SWR, 3 both |
| 3 Cable Loss | 1 S21 transmission | 0 off |

The viewer requires Axis1 and, for two traces, Axis2. Each pair is the displayed minimum and maximum. Scale comments describe the original settings. Playback uses the recorded bounds directly. The standard Touchstone option line and numeric data layout remain unchanged. The viewer expects 2–401 ascending, linearly spaced sample frequencies in Hz, with up to 1 Hz rounding difference.
