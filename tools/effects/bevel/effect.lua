-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 60,
  "key": "bevel",
  "name": "Bevel",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "radius_px",
      "Radius Px",
      2,
      1,
      8,
      1
    ],
    [
      "angle_deg",
      "Angle Deg",
      30,
      -360,
      360,
      0.001
    ],
    [
      "amount",
      "Amount",
      0.5,
      0,
      4,
      0.001
    ],
    [
      "source",
      "Source",
      0,
      0,
      1,
      1,
      [
        "Alpha",
        "Frame"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
