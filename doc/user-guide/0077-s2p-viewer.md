# Antenna SWR playback • Breeze 0.9.0-0077

Select **Save → S2P** on the Antenna SWR graph. To reopen the measurement, choose **Files → S2P** and select the recording. The **FILE** indicator confirms that live scanning is paused.

The viewer calculates SWR from saved S11 samples. It uses automatic vertical scaling and displays the full recorded span at ×1. If a zoomed sweep was saved, frequencies outside that sweep are unavailable.

- The manual marker starts at the middle sample. Tap the graph or move the joystick to change the target frequency.
- **Best SWR** and bandwidth are recalculated using the recorded samples and the saved SWR limit (1.5, 2.0, 2.5 or 3.0). An unresolved minimum displays as three dashes. A clipped bandwidth may be shown as a lower bound.
- **Band edges** displays three dashes because the selected band's nominal boundaries are absent from the file.
- **Save** captures a BMP screenshot. **Back** or a joystick press returns directly to the home screen with Files selected.

The viewer requires the Breeze B1 Antenna SWR record and a valid SWRLimit comment. It leaves the live marker, range, threshold, scale and calibration unchanged. Bands, zoom and S2P re-export are unavailable during playback.

See also [Frequency Response](0075-s2p-viewer.md) and [Antenna Analysis and Cable Loss S21](0076-s2p-viewer.md). Antenna SWR playback is available starting with this release.
