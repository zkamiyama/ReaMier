-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 105,
  "key": "lift_gamma_gain",
  "name": "Lift Gamma Gain",
  "neutral": false,
  "spatial": true,
  "group": "Color",
  "parameters": [
    [
      "lift_r",
      "Lift R",
      0.03,
      -1,
      1,
      0.001
    ],
    [
      "lift_g",
      "Lift G",
      0.03,
      -1,
      1,
      0.001
    ],
    [
      "lift_b",
      "Lift B",
      0.03,
      -1,
      1,
      0.001
    ],
    [
      "gamma_r",
      "Gamma R",
      1,
      0.1,
      5,
      0.001
    ],
    [
      "gamma_g",
      "Gamma G",
      1,
      0.1,
      5,
      0.001
    ],
    [
      "gamma_b",
      "Gamma B",
      1,
      0.1,
      5,
      0.001
    ],
    [
      "gain_r",
      "Gain R",
      1,
      0,
      5,
      0.001
    ],
    [
      "gain_g",
      "Gain G",
      1,
      0,
      5,
      0.001
    ],
    [
      "gain_b",
      "Gain B",
      1,
      0,
      5,
      0.001
    ]
  ],
  "kernel": "core"
}
]=]
