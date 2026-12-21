-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 40,
  "key": "raster_wave",
  "name": "Raster Wave",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "shift_px",
      "Shift Px",
      8,
      -2048,
      2048,
      0.001
    ],
    [
      "wavelength_px",
      "Wavelength Px",
      64,
      1,
      4096,
      0.001
    ],
    [
      "phase_deg",
      "Phase Deg",
      0,
      -3600,
      3600,
      0.001
    ],
    [
      "mix",
      "Mix",
      1,
      0,
      1,
      0.001
    ],
    [
      "speed",
      "Speed",
      0,
      -20,
      20,
      0.001
    ],
    [
      "direction_deg",
      "Direction Deg",
      0,
      -360,
      360,
      0.001
    ],
    [
      "wave",
      "Wave",
      0,
      0,
      3,
      1,
      [
        "Sine",
        "Triangle",
        "Square",
        "Saw"
      ]
    ],
    [
      "edges",
      "Edges",
      0,
      0,
      3,
      1,
      [
        "Clamp",
        "Transparent",
        "Wrap",
        "Mirror"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
