-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 33,
  "key": "scanlines",
  "name": "Scanlines",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "period_px",
      "Period Px",
      4,
      2,
      512,
      1
    ],
    [
      "strength",
      "Strength",
      0.5,
      0,
      1,
      0.001
    ],
    [
      "phase_deg",
      "Phase Deg",
      0,
      -3600,
      3600,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
