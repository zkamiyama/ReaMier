-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 1,
  "key": "exposure",
  "name": "Exposure",
  "neutral": true,
  "parameters": [
    [
      "ev",
      "Exposure (EV)",
      0,
      -10,
      10,
      0.01
    ],
    [
      "offset",
      "Offset",
      0,
      -2,
      2,
      0.001
    ],
    [
      "gamma",
      "Gamma",
      1,
      0.25,
      4,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
