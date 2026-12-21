-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 160,
  "key": "linear_wipe",
  "name": "Linear Wipe",
  "neutral": false,
  "spatial": true,
  "group": "Matte and transition",
  "parameters": [
    [
      "completion",
      "Completion",
      0.5,
      0,
      1,
      0.001
    ],
    [
      "feather",
      "Feather",
      0.05,
      0,
      1,
      0.001
    ],
    [
      "map_track",
      "Map Track",
      0,
      0,
      512,
      1
    ],
    [
      "angle",
      "Angle",
      30,
      -180,
      180,
      0.001
    ]
  ],
  "halo": 0,
  "input": 2
}
]=]
