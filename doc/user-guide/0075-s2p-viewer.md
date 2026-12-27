# S2P viewer • Breeze 0.9.0-0075

Select **Save → S2P** after the graph appears. Open **Files → S2P** and select a new Frequency Response recording. The viewer uses the default scales and recalculates filter results from the samples. **FILE** replaces the live calibration indicator. The marker starts at the middle sample. Move it by touch or joystick. **Save** captures a BMP. **Back** or a joystick press returns to the home screen with Files selected.

The viewer opens Breeze B1 Frequency Response files. It shows the full recorded frequency range at ×1. If you saved at ×4, only the narrower recorded span is available. Zoom, editing scales, Memory Trace and S2P re-export are unavailable during playback.

| Trace | Default vertical range |
|---|---|
| S21 or S11 LogMag | −60 to 0 dB |
| S11 SWR | 1 to 5 |
| S21 Phase | −180° to +180° |

Exports omit calibration status, zoom, scale settings and axis bounds. The measured samples are unchanged. Use **BMP** to preserve the exact appearance of the screen. Live measurement controls and calibration indicators remain unchanged.

## Reading the comments

The three numbers after B1 identify the mode, graph and analysis. For example, this recording shows S21 LogMag and S21 Phase with band-pass analysis.

```text
! B1 0 2 1
# Hz S RI R 50
```

| Mode | Graph IDs | Analysis IDs |
|---|---|---|
| 0 Frequency Response | 0 S21 LogMag + S11 SWR, 1 S21 LogMag + S11 LogMag, 2 S21 LogMag + S21 Phase, 3 S21 LogMag only | 0 off, 1 band pass, 2 low pass, 3 high pass, 4 band stop |
| 1 Antenna SWR | 0 VSWR | 0 off |
| 2 Antenna Analysis | 0 R + X, 1 SWR + X, 2 impedance magnitude + phase, 3 Smith S11 | 0 off, 1 resonance, 2 minimum SWR, 3 both |
| 3 Cable Loss | 1 S21 transmission | 0 off |

Antenna SWR exports retain the SWR limit. Cable Loss S21 exports retain velocity factor and cable length when available. The standard Touchstone option line and numeric data layout remain unchanged. The viewer expects 2–401 ascending, linearly spaced sample frequencies in Hz, with up to 1 Hz rounding difference.
