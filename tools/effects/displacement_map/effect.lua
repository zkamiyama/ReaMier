-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 73,
  "key": "displacement_map",
  "name": "Displacement Map",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "x_px",
      "X Px",
      15,
      -512,
      512,
      0.001
    ],
    [
      "y_px",
      "Y Px",
      10,
      -512,
      512,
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
    ],
    [
      "channel_x",
      "Channel X",
      0,
      0,
      4,
      1,
      [
        "Red",
        "Green",
        "Blue",
        "Alpha",
        "Luma"
      ]
    ],
    [
      "channel_y",
      "Channel Y",
      1,
      0,
      4,
      1,
      [
        "Red",
        "Green",
        "Blue",
        "Alpha",
        "Luma"
      ]
    ]
  ],
  "halo": 4096,
  "input": 2
}
]=]
