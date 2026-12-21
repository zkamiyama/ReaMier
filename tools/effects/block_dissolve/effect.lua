-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 163,
  "key": "block_dissolve",
  "name": "Block Dissolve",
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
      "scale",
      "Scale",
      8,
      1,
      256,
      0.001
    ],
    [
      "seed",
      "Seed",
      17,
      0,
      65535,
      1
    ]
  ],
  "halo": 0,
  "input": 2
}
]=]
