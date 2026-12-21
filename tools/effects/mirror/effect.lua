-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 42,
  "key": "mirror",
  "name": "Mirror",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "center_x",
      "Center X",
      0.5,
      -1,
      2,
      0.001
    ],
    [
      "side",
      "Side",
      0,
      0,
      1,
      1,
      [
        "Left",
        "Right"
      ]
    ],
    [
      "softness_px",
      "Softness Px",
      0,
      0,
      512,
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
      "center_y",
      "Center Y",
      0.5,
      -2,
      3,
      0.001
    ],
    [
      "angle_deg",
      "Angle Deg",
      0,
      -360,
      360,
      0.001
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
