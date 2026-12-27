# Opening saved Frequency Response sweeps (0.9.0-0073)

1. Insert the microSD card and open **Files** on the Breeze home screen.
2. Select **BMP** to browse screenshots or **S2P** to browse Touchstone files.
3. Select a saved Frequency Response S2P file to open its graph.

The viewer reconstructs the saved S21 LogMag, S21 LogMag + S11 SWR, S21 LogMag + S11 LogMag, or S21 LogMag + S21 Phase graph. If the file contains Breeze graph metadata, it restores the graph type, filter analysis, and saved Y-axis bounds. For older files with no saved bounds, the indicated scale policy is applied, or the default axis is used. A file without Breeze metadata is displayed as S21 LogMag only.

The header shows **FILE** instead of a calibration status. No live sweep runs while a saved graph is displayed. The manual marker starts at the middle sample; move it using the touch screen or joystick. Automatic filter analysis is calculated from the recorded samples. The current Breeze color theme is used.

Select **Save** to capture the displayed graph as a numbered BMP screenshot on the microSD card. Zoom, scale editing, Memory Trace, and S2P re-export are unavailable in this read-only viewer. Select **Back** or press the joystick to return directly to the Breeze home screen, with **Files** focused. Opening a file does not change the active calibration, measurement range, sweep settings, or stored profiles.

This release accepts Touchstone 1.x files in `# Hz S RI R 50` format with 2–401 ascending, linearly spaced sample frequencies (up to 1 Hz rounding difference). Only S11 and S21 are displayed; S12 and S22 are not used. Files with explicitly identified unsupported measurement modes, including Antenna SWR, Antenna Analysis and Cable Loss, are rejected in this release. Their viewers are planned separately. Invalid or unsupported files show a format error and return to the file list.
