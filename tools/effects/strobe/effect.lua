-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 62,
  "key": "strobe",
  "name": "Strobe",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "frequency",
      "Frequency",
      8,
      0.01,
      60,
      0.001
    ],
    [
      "duty",
      "Duty",
      0.5,
      0,
      1,
      0.001
    ],
    [
      "phase",
      "Phase",
      0,
      -100,
      100,
      0.001
    ],
    [
      "color_r",
      "Color R",
      1,
      0,
      1,
      0.001
    ],
    [
      "color_g",
      "Color G",
      1,
      0,
      1,
      0.001
    ],
    [
      "color_b",
      "Color B",
      1,
      0,
      1,
      0.001
    ],
    [
      "mix",
      "Mix",
      1,
      0,
      1,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
