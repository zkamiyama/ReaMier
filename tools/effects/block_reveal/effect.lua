-- SPDX-License-Identifier: GPL-3.0-or-later
return [=[
{
  "id": 55,
  "key": "block_reveal",
  "name": "Block Reveal",
  "neutral": false,
  "spatial": true,
  "parameters": [
    [
      "scale",
      "Scale",
      6,
      0.01,
      200,
      0.001
    ],
    [
      "completion",
      "Completion",
      0.5,
      0,
      1,
      0.001
    ],
    [
      "seed",
      "Seed",
      13,
      0,
      65535,
      1
    ]
  ],
  "kernel": "core"
}
]=]
