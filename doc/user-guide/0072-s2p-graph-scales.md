# S2P graph scales

NanoVNA-H4 Breeze 0.9.0-0072

When you select **Save → S2P**, Breeze adds the displayed graph scale to the Touchstone comments. The file still contains the original S11 and S21 sweep data.

For example, a frequency response graph may include:

```text
! Scale1=Auto Min Max
! Axis1=-60.000000000,0.000000000
! Scale2=Default
! Axis2=-180.000000000,180.000000000
```

- **Scale1 / Scale2** record the selected scale policy for the first and second trace.
- **Axis1 / Axis2** contain the actual lower and upper values of the visible vertical axes, in their graph units. Auto scaling records the displayed bounds, including any delayed adjustment of the scale.
- **Antenna SWR** records Auto or Fixed, the SWR axis bounds and **SWRLimit**, which defines the target line and bandwidth threshold.
- **Cable Loss S21** records the loss axis in dB. The optional right-hand dB/100 m scale is derived from the recorded cable length.
- **Smith Chart** uses a fixed normalized grid. It needs no scale fields.
- A disabled or unavailable axis is omitted. The frequency span is defined by the frequency rows.

These optional comment fields are intended for a viewer that can restore the displayed scales. The current firmware exports them but does not yet reopen the original Breeze graph. The existing Profi importer and ordinary Touchstone software can ignore the comments. The saved sweep can differ from the last displayed sweep if the measured signal changes. Marker position, stored reference traces and color theme are not exported. For an exact screenshot, use BMP.
