-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 9,
  "key": "channel_swizzle",
  "name": "Channel Swizzle",
  "neutral": true,
  "parameters": [
    [
      "red_source",
      "Red Source",
      0,
      0,
      6,
      1,
      [
        "Red",
        "Green",
        "Blue",
        "Alpha",
        "Luminance",
        "Black",
        "White"
      ]
    ],
    [
      "green_source",
      "Green Source",
      1,
      0,
      6,
      1,
      [
        "Red",
        "Green",
        "Blue",
        "Alpha",
        "Luminance",
        "Black",
        "White"
      ]
    ],
    [
      "blue_source",
      "Blue Source",
      2,
      0,
      6,
      1,
      [
        "Red",
        "Green",
        "Blue",
        "Alpha",
        "Luminance",
        "Black",
        "White"
      ]
    ]
  ],
  "kernel": "core"
}
]=]
