# S2P viewer • Breeze 0.9.0-0076

Open **Files → S2P** and select a Breeze B1 recording. The viewer selects the graph from the file. **FILE** replaces the calibration indicator and live scanning pauses. The full recorded span opens at ×1 with the marker at the middle sample. Move the marker by touch or joystick.

## Antenna Analysis

The viewer reconstructs R + X, SWR + X, impedance magnitude + phase, or the Smith chart from the recorded S11 samples at 50 Ω. The first three graphs use standard axes and recalculate RES and MIN according to the saved analysis selection. The separate Antenna Details screen is unavailable during playback.

On the Smith chart, tap near the bottom to reveal **Back** and **Save**. The buttons hide automatically. Tap a point on the curve to select the closest recorded sample. Save hides the controls before capturing the chart.

## Cable Loss S21

The graph shows transmission loss in dB. The vertical range adapts to the recorded samples. If the file contains a valid cable length, the viewer also displays that length and loss in dB/100 m. Without a recorded length, it omits the normalized scale and value. The viewer never substitutes the current cable settings or estimates length from the velocity factor.

## Controls and file format

**Save** captures a numbered BMP. **Back** or a joystick press returns directly to the Breeze home screen with Files selected. Zoom, scale editing, Memory Trace and S2P re-export are unavailable during playback. Measurement settings and calibration remain unchanged.

[Frequency Response and B1 format](0075-s2p-viewer.md) remain unchanged. The new viewer modes use B1 mode 2 for Antenna Analysis and mode 3, graph 1 for Cable Loss S21. Standalone Antenna SWR and Cable Loss S11 playback are unavailable.
