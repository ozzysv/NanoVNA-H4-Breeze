# Saving Cable Loss S21 measurements

NanoVNA-H4 Breeze 0.9.0-0070

1. Insert a writable microSD card and connect the cable between CH0 and CH1.
2. Open **Cable Loss** in **S21 Transmission** mode. Check the sweep range and calibration.
3. On the graph, tap **Save**. Choose **BMP** for a screenshot or **S2P** for the measured data. You can also move the joystick and press to confirm. **Back** cancels the selection.
4. Keep both ends connected until the save indicator appears. Breeze waits for a complete sweep before writing S2P.

Files appear in the card root as `img01.bmp`, `vna01.s2p` and so on. The two formats have independent numbering. **Cable Loss S11** still saves a screenshot directly.

## Reading the file

Breeze graph exports include Touchstone comments identifying the firmware, measurement screen, graph and sweep calibration. An active analysis adds an `Analysis` line where applicable. A Cable Loss export can begin with the following lines.

```text
! NanoVNA-H4 Breeze 0.9.0-0070
! Mode=Cable Loss
! Graph=S21 Transmission
! Calibration=OK
! CableLength_m=12.480
! VelocityFactor=0.660
# Hz S RI R 50
```

The calibration field describes the sweep. It can show `OK`, `INT` (interpolated), `PWR` (power mismatch) or `OFF`.

## Cable metadata from build 0070

- `CableLength_m` gives the length in metres to three decimal places. Breeze uses the manual length or the automatic estimate shown on the graph. The line is omitted when length is disabled or no valid estimate is available.
- `VelocityFactor` gives the configured velocity factor as a ratio. For example, 66.0% appears as `0.660`. This field is present even when length is disabled.

Use the complex S21 values to calculate total cable loss in dB as −20 log₁₀(|S21|). For dB per 100 m, multiply that loss by 100 and divide by the cable length in metres. If the length line is absent, use a separately measured length. The file omits marker position. Count the measurement rows to obtain the point count.

The file also contains measured S11. S12 and S22 are zero placeholders.
