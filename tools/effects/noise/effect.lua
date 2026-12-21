-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 32,
  "key": "noise",
  "name": "Noise",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "amount",
      "Amount",
      0.1,
      0,
      1,
      0.001
    ],
    [
      "seed",
      "Seed",
      1,
      0,
      65535,
      1
    ],
    [
      "color_mix",
      "Color Mix",
      0,
      0,
      1,
      0.001
    ],
    [
      "rate",
      "Rate",
      0,
      0,
      120,
      0.001
    ],
    [
      "mode",
      "Mode",
      0,
      0,
      3,
      1,
      [
        "RGB",
        "Film",
        "Alpha",
        "HLS"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
