# エフェクトの設定値

[操作と制約](effect-references.md) · [計算方法](slang-effects.md)

各行に初期値と範囲を示します。選択肢の番号は左から 0、1、2 の順です。

| ID | エフェクト | 初期値と範囲 |
|---:|---|---|
| 1 | Exposure | Exposure (EV) 0 (-10 … 10)<br>Offset 0 (-2 … 2)<br>Gamma 1 (0.25 … 4) |
| 2 | Contrast | Amount 1 (0 … 4)<br>Pivot 0.18 (0 … 1) |
| 3 | Levels | Input Black 0 (-1 … 2)<br>Input White 1 (-1 … 2)<br>Output Black 0 (-2 … 2)<br>Output White 1 (-2 … 4)<br>Gamma 1 (0.25 … 4) |
| 4 | Saturation | Amount 1 (0 … 4) |
| 5 | Hue Rotate | Angle (deg) 0 (-180 … 180) |
| 6 | RGB Gain | Red Gain 1 (0 … 8)<br>Green Gain 1 (0 … 8)<br>Blue Gain 1 (0 … 8) |
| 7 | Tint | Black Red 0 (0 … 1)<br>Black Green 0 (0 … 1)<br>Black Blue 0 (0 … 1)<br>White Red 1 (0 … 1)<br>White Green 1 (0 … 1)<br>White Blue 1 (0 … 1)<br>Mix 1 (0 … 1) |
| 8 | Invert | Channel 0 (RGB / Red / Green / Blue)<br>Mix 1 (0 … 1) |
| 9 | Channel Swizzle | Red Source 0 (Red / Green / Blue / Alpha / Luminance / Black / White)<br>Green Source 1 (Red / Green / Blue / Alpha / Luminance / Black / White)<br>Blue Source 2 (Red / Green / Blue / Alpha / Luminance / Black / White) |
| 10 | Threshold | Level 0.5 (0 … 1)<br>Softness 0 (0 … 1) |
| 11 | Posterize | Levels 8 (2 … 255) |
| 12 | Box Blur | Horizontal Radius (px) 2 (0 … 256)<br>Vertical Radius (px) 2 (0 … 256)<br>Edges 0 (Repeat / Transparent) |
| 13 | Gaussian Blur | Radius (px) 3 (0 … 256)<br>Sigma (px) 1.2 (0.25 … 128)<br>Edges 0 (Repeat / Transparent) |
| 14 | Directional Blur | Half Length (px) 3 (0 … 256)<br>Direction (deg) 0 (-180 … 180)<br>Edges 0 (Repeat / Transparent) |
| 15 | Median Filter | Mix 1 (0 … 1)<br>Edges 0 (Repeat / Transparent) |
| 16 | Unsharp Mask | Radius (px) 2 (0 … 8)<br>Amount 0.8 (0 … 4)<br>Threshold 0.02 (0 … 1)<br>Edges 0 (Repeat / Transparent) |
| 17 | Sobel Edges | Strength 1 (0 … 4)<br>Mix 1 (0 … 1)<br>Edges 0 (Repeat / Transparent) |
| 18 | Matte Morphology | Radius (px) 1 (0 … 8)<br>Mode 0 (Expand / Contract)<br>Edges 1 (Repeat / Transparent) |
| 19 | Mosaic | Block Width (px) 8 (1 … 16)<br>Block Height (px) 8 (1 … 16) |
| 20 | Fill | Red 1 (-65504 … 65504)<br>Green 0 (-65504 … 65504)<br>Blue 0 (-65504 … 65504)<br>Mix 1 (0 … 1) |
| 21 | Monochrome | Red 1 (0 … 1)<br>Green 0.8 (0 … 1)<br>Blue 0.5 (0 … 1)<br>Mix 1 (0 … 1) |
| 22 | Color Replace | Source Red 0 (0 … 1)<br>Source Green 1 (0 … 1)<br>Source Blue 0 (0 … 1)<br>Target Red 1 (0 … 1)<br>Target Green 0 (0 … 1)<br>Target Blue 0 (0 … 1)<br>Tolerance 0.15 (0 … 1)<br>Feather 0.1 (0.001 … 1) |
| 23 | Leave Color | Source Red 0 (0 … 1)<br>Source Green 1 (0 … 1)<br>Source Blue 0 (0 … 1)<br>Tolerance 0.15 (0 … 1)<br>Feather 0.1 (0.001 … 1) |
| 24 | Color Offset | Red 0.1 (-2 … 2)<br>Green 0 (-2 … 2)<br>Blue -0.1 (-2 … 2) |
| 25 | Vibrance | Amount 0.5 (-1 … 2) |
| 26 | Photo Filter | Red 1 (0 … 1)<br>Green 0.65 (0 … 1)<br>Blue 0.3 (0 … 1)<br>Density 0.4 (0 … 1) |
| 27 | Color Balance | Shadows -0.1 (-1 … 1)<br>Midtones 0 (-1 … 1)<br>Highlights 0.1 (-1 … 1)<br>Mix 1 (0 … 1) |
| 28 | Three Tone | Middle Red 0.7 (0 … 1)<br>Middle Green 0.35 (0 … 1)<br>Middle Blue 0.12 (0 … 1)<br>White Red 1 (0 … 1)<br>White Green 0.95 (0 … 1)<br>White Blue 0.8 (0 … 1)<br>Mix 1 (0 … 1) |
| 29 | Solarize | Threshold 0.5 (0 … 1)<br>Mix 1 (0 … 1) |
| 30 | Channel Gamma | Red 1.2 (0.05 … 8)<br>Green 1 (0.05 … 8)<br>Blue 0.8 (0.05 … 8) |
| 31 | Black and White | Red 0.3 (-2 … 2)<br>Green 0.59 (-2 … 2)<br>Blue 0.11 (-2 … 2) |
| 32 | Noise | Amount 0.1 (0 … 1)<br>Seed 1 (0 … 65535)<br>Color Mix 0 (0 … 1)<br>Rate 0 (0 … 120)<br>Mode 0 (RGB / Film / Alpha / HLS) |
| 33 | Scanlines | Period Px 4 (2 … 512)<br>Strength 0.5 (0 … 1)<br>Phase Deg 0 (-3600 … 3600) |
| 34 | Vignette | Center X 0.5 (-1 … 2)<br>Center Y 0.5 (-1 … 2)<br>Radius 0.5 (0.001 … 3)<br>Strength 0.8 (0 … 1) |
| 35 | Checkerboard | Size Px 32 (2 … 2048)<br>Offset X 0 (-4096 … 4096)<br>Offset Y 0 (-4096 … 4096)<br>Mix 1 (0 … 1)<br>Height Px 32 (1 … 2048)<br>Dark R 0 (0 … 1)<br>Dark G 0 (0 … 1)<br>Dark B 0 (0 … 1)<br>Light R 1 (0 … 1)<br>Light G 1 (0 … 1)<br>Light B 1 (0 … 1)<br>Coverage 0 (Input / Canvas) |
| 36 | Grid | Size Px 32 (2 … 2048)<br>Width Px 2 (1 … 128)<br>Brightness 1 (0 … 4)<br>Mix 1 (0 … 1)<br>Height Px 32 (1 … 2048)<br>Offset X 0 (-2 … 3)<br>Offset Y 0 (-2 … 3)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1)<br>Coverage 0 (Input / Canvas) |
| 37 | Gradient Ramp | Angle Deg 0 (-360 … 360)<br>Offset 0 (-2 … 2)<br>Scale 1 (0.01 … 10)<br>Mix 1 (0 … 1)<br>Start R 0 (0 … 1)<br>Start G 0 (0 … 1)<br>Start B 0 (0 … 1)<br>End R 1 (0 … 1)<br>End G 1 (0 … 1)<br>End B 1 (0 … 1)<br>Coverage 0 (Input / Canvas)<br>Edges 0 (Extend / Repeat / Mirror) |
| 38 | Radial Ramp | Center X 0.5 (-1 … 2)<br>Center Y 0.5 (-1 … 2)<br>Radius 0.5 (0.001 … 3)<br>Mix 1 (0 … 1)<br>Start R 0 (0 … 1)<br>Start G 0 (0 … 1)<br>Start B 0 (0 … 1)<br>End R 1 (0 … 1)<br>End G 1 (0 … 1)<br>End B 1 (0 … 1)<br>Coverage 0 (Input / Canvas) |
| 39 | Venetian Blinds | Size Px 32 (2 … 2048)<br>Completion 0.5 (0 … 1)<br>Angle Deg 0 (-360 … 360)<br>Phase Deg 0 (-3600 … 3600) |
| 40 | Raster Wave | Shift Px 8 (-2048 … 2048)<br>Wavelength Px 64 (1 … 4096)<br>Phase Deg 0 (-3600 … 3600)<br>Mix 1 (0 … 1)<br>Speed 0 (-20 … 20)<br>Direction Deg 0 (-360 … 360)<br>Wave 0 (Sine / Triangle / Square / Saw)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 41 | Color Shift | Shift Px 8 (-2048 … 2048)<br>Green Px 0 (-2048 … 2048)<br>Blue Px -8 (-2048 … 2048)<br>Mix 1 (0 … 1) |
| 42 | Mirror | Center X 0.5 (-1 … 2)<br>Side 0 (Left / Right)<br>Softness Px 0 (0 … 512)<br>Mix 1 (0 … 1)<br>Center Y 0.5 (-2 … 3)<br>Angle Deg 0 (-360 … 360)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 43 | Slant | Slope 0.2 (-4 … 4)<br>Center Y 0.5 (-1 … 2)<br>Repeat Edge 0 (0 … 1)<br>Mix 1 (0 … 1) |
| 44 | Cross Blur | Radius Px 2 (1 … 8)<br>Vertical Share 0.5 (0 … 1)<br>Mix 1 (0 … 1) |
| 45 | Emboss | Radius Px 2 (1 … 8)<br>Amount 1 (0 … 4)<br>Bias 0.5 (0 … 1)<br>Color Mix 0 (0 … 1) |
| 46 | Sharpen | Radius Px 2 (1 … 8)<br>Amount 1 (0 … 4)<br>Mix 1 (0 … 1) |
| 47 | Glow | Radius Px 2 (1 … 8)<br>Amount 1 (0 … 4)<br>Threshold 0.2 (0 … 8) |
| 48 | Fractal Noise | Scale 6 (0.01 … 200)<br>Octaves 5 (1 … 9)<br>Evolution 0 (-1000 … 1000)<br>Speed 1 (-20 … 20)<br>Seed 13 (0 … 65535)<br>Type 0 (Cloud / Turbulence / Ridge)<br>Persistence 0.5 (0.01 … 0.99)<br>Mix 1 (0 … 1) |
| 49 | Dust Removal | Radius Px 2 (1 … 8)<br>Threshold 0.2 (0 … 1)<br>Mix 1 (0 … 1) |
| 50 | Rough Edges | Radius Px 2 (1 … 8)<br>Scale 6 (0.01 … 200)<br>Evolution 0 (-1000 … 1000)<br>Speed 1 (-20 … 20)<br>Seed 13 (0 … 65535)<br>Mix 1 (0 … 1) |
| 51 | Scatter | Distance Px 10 (-256 … 256)<br>Seed 13 (0 … 65535)<br>Speed 1 (-20 … 20)<br>Mix 1 (0 … 1)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 52 | Surface Lighting | Radius Px 2 (1 … 8)<br>Amount 0.5 (0 … 4)<br>Angle Deg 30 (-360 … 360)<br>Material 0 (Glass / Plastic / Liquid)<br>Distance Px 10 (-256 … 256)<br>Mix 1 (0 … 1)<br>Map Track 0 (0 … 512) |
| 53 | Color Smooth | Radius Px 2 (1 … 8)<br>Levels 6 (2 … 32)<br>Mix 1 (0 … 1) |
| 54 | Film Burn | Progress 0.5 (0 … 1)<br>Scale 6 (0.01 … 200)<br>Seed 13 (0 … 65535)<br>Feather 0.1 (0.001 … 1) |
| 55 | Block Reveal | Scale 6 (0.01 … 200)<br>Completion 0.5 (0 … 1)<br>Seed 13 (0 … 65535) |
| 56 | RGB Threshold | Threshold R 0.5 (0 … 1)<br>Threshold G 0.5 (0 … 1)<br>Threshold B 0.5 (0 … 1)<br>Mix 1 (0 … 1) |
| 57 | Cartoon | Radius Px 2 (1 … 8)<br>Levels 5 (2 … 32)<br>Amount 0.5 (0 … 4)<br>Mix 1 (0 … 1) |
| 58 | Brush Strokes | Radius Px 2 (1 … 8)<br>Angle Deg 30 (-360 … 360)<br>Seed 13 (0 … 65535)<br>Mix 1 (0 … 1) |
| 59 | Texturize | Radius Px 2 (1 … 8)<br>Amount 0.5 (0 … 4)<br>Angle Deg 30 (-360 … 360)<br>Mix 1 (0 … 1)<br>Map Track 0 (0 … 512) |
| 60 | Bevel | Radius Px 2 (1 … 8)<br>Angle Deg 30 (-360 … 360)<br>Amount 0.5 (0 … 4)<br>Source 0 (Alpha / Frame) |
| 61 | Shadow | Distance Px 10 (-256 … 256)<br>Angle Deg 30 (-360 … 360)<br>Radius Px 2 (1 … 8)<br>Opacity 0.7 (0 … 1)<br>Shadow R 0 (0 … 1)<br>Shadow G 0 (0 … 1)<br>Shadow B 0 (0 … 1)<br>Mode 0 (Parallel / Radial)<br>Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3) |
| 62 | Strobe | Frequency 8 (0.01 … 60)<br>Duty 0.5 (0 … 1)<br>Phase 0 (-100 … 100)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1)<br>Mix 1 (0 … 1) |
| 63 | Corner Pin | Top Left X 0.05 (-2 … 3)<br>Top Left Y 0.05 (-2 … 3)<br>Top Right X 0.95 (-2 … 3)<br>Top Right Y 0.05 (-2 … 3)<br>Bottom Right X 1 (-2 … 3)<br>Bottom Right Y 1 (-2 … 3)<br>Bottom Left X 0 (-2 … 3)<br>Bottom Left Y 1 (-2 … 3)<br>Direction 0 (Forward / Inverse)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 64 | Polar Coordinates | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Radius 0.35 (0.001 … 2)<br>Angle Deg 30 (-360 … 360)<br>Direction 0 (ToPolar / FromPolar)<br>Mix 1 (0 … 1)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 65 | Offset | Offset X 0.2 (-2 … 3)<br>Offset Y 0.1 (-2 … 3) |
| 66 | Lens | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Radius 0.35 (0.001 … 2)<br>Power 0.6 (-2 … 2)<br>Mode 0 (Bulge / Sphere / Magnify / Optics)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 67 | Twirl | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Radius 0.35 (0.001 … 2)<br>Angle Deg 30 (-360 … 360)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 68 | Warp | Amount 0.5 (0 … 4)<br>Shape 0 (Arch / Flag / Fish)<br>Phase 0 (-100 … 100)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 69 | Bend | Start X 0.5 (-2 … 3)<br>Start Y 1 (-2 … 3)<br>End X 0.5 (-2 … 3)<br>End Y 0 (-2 … 3)<br>Angle Deg 30 (-360 … 360)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 70 | Split | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Angle Deg 30 (-360 … 360)<br>Distance Px 10 (-256 … 256)<br>Gap Px 5 (0 … 512)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 71 | Ripple | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Radius 0.35 (0.001 … 2)<br>Distance Px 10 (-256 … 256)<br>Speed 1 (-20 … 20)<br>Phase 0 (-100 … 100)<br>Count 8 (1 … 64)<br>Decay 0.4 (0 … 1)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 72 | Turbulent Displace | Scale 6 (0.01 … 200)<br>Octaves 5 (1 … 9)<br>Evolution 0 (-1000 … 1000)<br>Speed 1 (-20 … 20)<br>Seed 13 (0 … 65535)<br>Distance Px 10 (-256 … 256)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 73 | Displacement Map | X Px 15 (-512 … 512)<br>Y Px 10 (-512 … 512)<br>Map Track 0 (0 … 512)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror)<br>Channel X 0 (Red / Green / Blue / Alpha / Luma)<br>Channel Y 1 (Red / Green / Blue / Alpha / Luma) |
| 74 | Flow | First X 0.25 (-2 … 3)<br>First Y 0.5 (-2 … 3)<br>Second X 0.75 (-2 … 3)<br>Second Y 0.5 (-2 … 3)<br>Radius 0.35 (0.001 … 2)<br>Height 0.5 (-2 … 2)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 75 | Smear | Start X 0.25 (-2 … 3)<br>Start Y 0.5 (-2 … 3)<br>End X 0.75 (-2 … 3)<br>End Y 0.5 (-2 … 3)<br>Radius 0.35 (0.001 … 2)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 76 | Tile | Columns 3 (0.1 … 100)<br>Rows 3 (0.1 … 100)<br>Offset X 0 (-2 … 3)<br>Offset Y 0 (-2 … 3)<br>Pattern 0 (Repeat / Mirror / Hex)<br>Angle Deg 30 (-360 … 360) |
| 77 | Kaleidoscope | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Count 8 (1 … 64)<br>Angle Deg 30 (-360 … 360)<br>Scale 6 (0.01 … 200) |
| 78 | Grid Displace | Scale 6 (0.01 … 200)<br>Distance Px 10 (-256 … 256)<br>Phase 0 (-100 … 100)<br>Speed 1 (-20 … 20)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 79 | Bezier Warp | Top A 0.1 (-2 … 2)<br>Top B 0 (-2 … 2)<br>Bottom A 0 (-2 … 2)<br>Bottom B 0 (-2 … 2)<br>Left A 0 (-2 … 2)<br>Left B 0 (-2 … 2)<br>Right A 0 (-2 … 2)<br>Right B 0 (-2 … 2)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 80 | Page Curl | Progress 0.45 (0 … 1)<br>Radius 0.35 (0.001 … 2)<br>Angle Deg 30 (-360 … 360) |
| 81 | Surface Projection | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Radius 0.35 (0.001 … 2)<br>Shape 0 (Sphere / Cylinder / Cube / Plane)<br>Yaw 25 (-360 … 360)<br>Pitch 10 (-360 … 360)<br>Perspective 0.3 (0 … 0.8)<br>Shading 0.4 (0 … 1) |
| 82 | Four Color Gradient | Tl R 1 (0 … 1)<br>Tl G 0 (0 … 1)<br>Tl B 0 (0 … 1)<br>Tr R 1 (0 … 1)<br>Tr G 1 (0 … 1)<br>Tr B 0 (0 … 1)<br>Bl R 0 (0 … 1)<br>Bl G 0 (0 … 1)<br>Bl B 1 (0 … 1)<br>Br R 0 (0 … 1)<br>Br G 1 (0 … 1)<br>Br B 1 (0 … 1)<br>Mix 1 (0 … 1)<br>Horizontal Bias 1 (0.1 … 10)<br>Vertical Bias 1 (0.1 … 10) |
| 83 | Cell Pattern | Scale 6 (0.01 … 200)<br>Seed 13 (0 … 65535)<br>Speed 1 (-20 … 20)<br>Evolution 0 (-1000 … 1000)<br>Mode 0 (Cells / Edges / Distance) |
| 84 | Fractal | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Zoom 1 (0.1 … 1000)<br>Type 0 (Mandelbrot / Julia)<br>Constant X -0.8 (-2 … 3)<br>Constant Y 0.156 (-2 … 3)<br>Iterations 64 (4 … 256) |
| 85 | Ellipse | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Radius X 0.35 (0.001 … 2)<br>Radius Y 0.35 (0.001 … 2)<br>Width Px 3 (0.1 … 256)<br>Style 0 (Outline / Solid)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 86 | Beam | Start X 0.15 (-2 … 3)<br>Start Y 0.5 (-2 … 3)<br>End X 0.85 (-2 … 3)<br>End Y 0.5 (-2 … 3)<br>Width Px 3 (0.1 … 256)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1)<br>Amount 0.5 (0 … 4) |
| 87 | Radio Waves | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Radius 0.35 (0.001 … 2)<br>Count 8 (1 … 64)<br>Width Px 3 (0.1 … 256)<br>Speed 1 (-20 … 20)<br>Phase 0 (-100 … 100)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 88 | Threads | Scale 6 (0.01 … 200)<br>Seed 13 (0 … 65535)<br>Speed 1 (-20 … 20)<br>Width Px 3 (0.1 … 256)<br>Angle Deg 30 (-360 … 360)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 89 | Edge Light | Radius Px 2 (1 … 8)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1)<br>Amount 0.5 (0 … 4)<br>Phase 0 (-100 … 100)<br>Speed 1 (-20 … 20) |
| 90 | Lens Flare | Light X 0.3 (-2 … 3)<br>Light Y 0.3 (-2 … 3)<br>Amount 0.5 (0 … 4)<br>Radius 0.35 (0.001 … 2)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 91 | Light Sweep | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Angle Deg 30 (-360 … 360)<br>Width Px 3 (0.1 … 256)<br>Amount 0.5 (0 … 4)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 92 | Light Rays | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Amount 0.5 (0 … 4)<br>Radius 0.35 (0.001 … 2)<br>Samples 16 (2 … 64)<br>Mode 0 (Luma / Color) |
| 93 | Spotlight | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Radius 0.35 (0.001 … 2)<br>Feather 0.1 (0.001 … 1)<br>Amount 0.5 (0 … 4)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 94 | Lightning | Start X 0.1 (-2 … 3)<br>Start Y 0.2 (-2 … 3)<br>End X 0.9 (-2 … 3)<br>End Y 0.8 (-2 … 3)<br>Width Px 3 (0.1 … 256)<br>Seed 13 (0 … 65535)<br>Speed 1 (-20 … 20)<br>Amount 0.5 (0 … 4)<br>Branches 3 (0 … 8)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 95 | Caustics | Scale 6 (0.01 … 200)<br>Speed 1 (-20 … 20)<br>Evolution 0 (-1000 … 1000)<br>Seed 13 (0 … 65535)<br>Amount 0.5 (0 … 4)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 96 | Raindrops | Scale 6 (0.01 … 200)<br>Speed 1 (-20 … 20)<br>Seed 13 (0 … 65535)<br>Distance Px 10 (-256 … 256) |
| 97 | Particles | Center X 0.5 (-2 … 3)<br>Center Y 0.5 (-2 … 3)<br>Count 32 (1 … 256)<br>Seed 13 (0 … 65535)<br>Speed 1 (-20 … 20)<br>Gravity 0.3 (-2 … 2)<br>Spread 0.6 (0 … 2)<br>Width Px 3 (0.1 … 256)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1)<br>Lifetime 2 (0.1 … 20)<br>Mode 0 (Dots / Mercury / Bubbles / Stars) |
| 98 | Weather | Scale 6 (0.01 … 200)<br>Speed 1 (-20 … 20)<br>Seed 13 (0 … 65535)<br>Width Px 3 (0.1 … 256)<br>Angle Deg 30 (-360 … 360)<br>Mode 0 (Rain / Snow / Stars)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 99 | Image Tiles | Scale 6 (0.01 … 200)<br>Progress 0.3 (0 … 1)<br>Seed 13 (0 … 65535)<br>Mode 0 (Balls / Shatter / Cards)<br>Angle Deg 30 (-360 … 360) |
| 100 | Hair | Scale 6 (0.01 … 200)<br>Seed 13 (0 … 65535)<br>Distance Px 10 (-256 … 256)<br>Angle Deg 30 (-360 … 360)<br>Speed 1 (-20 … 20) |
| 101 | Audio Display | Mode 0 (Waveform / Spectrum)<br>Amount 0.5 (0 … 4)<br>Width Px 3 (0.1 … 256)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1)<br>Band 0 0 (-1 … 1)<br>Band 1 0 (-1 … 1)<br>Band 2 0 (-1 … 1)<br>Band 3 0 (-1 … 1)<br>Band 4 0 (-1 … 1)<br>Band 5 0 (-1 … 1)<br>Band 6 0 (-1 … 1)<br>Band 7 0 (-1 … 1) |
| 102 | Readout | Mode 0 (Timecode / Number)<br>Value 123 (-999999 … 999999)<br>Origin X 0.05 (-2 … 3)<br>Origin Y 0.1 (-2 … 3)<br>Height Px 48 (4 … 1024)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1) |
| 103 | Curves | Shadows 0.15 (0 … 1)<br>Midtones 0.5 (0 … 1)<br>Highlights 0.85 (0 … 1)<br>Mix 1 (0 … 1) |
| 104 | Gradient Map | Low R 0 (-65504 … 65504)<br>Low G 0 (-65504 … 65504)<br>Low B 0.2 (-65504 … 65504)<br>Middle R 0.9 (-65504 … 65504)<br>Middle G 0.2 (-65504 … 65504)<br>Middle B 0 (-65504 … 65504)<br>High R 1 (-65504 … 65504)<br>High G 1 (-65504 … 65504)<br>High B 0.6 (-65504 … 65504)<br>Pivot 0.5 (0.01 … 0.99)<br>Mix 1 (0 … 1) |
| 105 | Lift Gamma Gain | Lift R 0.03 (-1 … 1)<br>Lift G 0.03 (-1 … 1)<br>Lift B 0.03 (-1 … 1)<br>Gamma R 1 (0.1 … 5)<br>Gamma G 1 (0.1 … 5)<br>Gamma B 1 (0.1 … 5)<br>Gain R 1 (0 … 5)<br>Gain G 1 (0 … 5)<br>Gain B 1 (0 … 5) |
| 106 | White Balance | Temperature 0.2 (-1 … 1)<br>Tint 0 (-1 … 1) |
| 107 | CDL | Slope R 1 (0 … 4)<br>Slope G 1 (0 … 4)<br>Slope B 1 (0 … 4)<br>Offset R 0 (-1 … 1)<br>Offset G 0 (-1 … 1)<br>Offset B 0 (-1 … 1)<br>Power R 1 (0.1 … 4)<br>Power G 1 (0.1 … 4)<br>Power B 1 (0.1 … 4)<br>Saturation 0.8 (0 … 4) |
| 108 | Channel Mixer | Red R 0.8 (-2 … 2)<br>Red G 0.2 (-2 … 2)<br>Red B 0 (-2 … 2)<br>Green R 0 (-2 … 2)<br>Green G 1 (-2 … 2)<br>Green B 0 (-2 … 2)<br>Blue R 0 (-2 … 2)<br>Blue G 0 (-2 … 2)<br>Blue B 1 (-2 … 2) |
| 109 | False Color | Black 0 (-2 … 2)<br>Span 1 (0.01 … 8)<br>Mix 1 (0 … 1) |
| 110 | Luma Roll Off | Knee 0.4 (0 … 4)<br>Shoulder 0.4 (0.01 … 4) |
| 111 | Gamut Compression | Threshold 0.2 (0 … 1)<br>Limit 0.5 (0.01 … 4) |
| 112 | Selective Color | Target R 1 (0 … 1)<br>Target G 0 (0 … 1)<br>Target B 0 (0 … 1)<br>Range 0.8 (0.01 … 2)<br>Shift R 0 (-1 … 1)<br>Shift G 0.15 (-1 … 1)<br>Shift B 0 (-1 … 1) |
| 113 | Color Adaptation | Source R 0.95047 (0.1 … 2)<br>Source G 1 (0.1 … 2)<br>Source B 1.08883 (0.1 … 2)<br>Destination R 0.96422 (0.1 … 2)<br>Destination G 1 (0.1 … 2)<br>Destination B 0.82521 (0.1 … 2) |
| 114 | Split Toning | Shadows R 0 (-1 … 1)<br>Shadows G 0 (-1 … 1)<br>Shadows B 0.2 (-1 … 1)<br>Highlights R 0.2 (-1 … 1)<br>Highlights G 0.1 (-1 … 1)<br>Highlights B 0 (-1 … 1)<br>Balance 0.5 (0 … 1) |
| 115 | Luma To Alpha | Black 0 (0 … 1)<br>White 1 (0 … 1)<br>Invert 0 (0 … 1) |
| 116 | Alpha Convert | Premultiply 1 (0 … 1) |
| 117 | Radial Blur | Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1)<br>Angle 15 (-180 … 180)<br>Samples 9 (2 … 32)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 118 | Zoom Blur | Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1)<br>Amount 0.3 (-1 … 1)<br>Samples 9 (2 … 32)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 119 | Bilateral Blur | Radius 3 (1 … 8)<br>Sigma 0.2 (0.01 … 2)<br>Spatial Sigma 2 (0.1 … 8) |
| 120 | Bokeh Blur | Radius 3 (1 … 8)<br>Highlight 2 (0 … 8) |
| 121 | Chroma Smoothing | Radius 3 (1 … 8)<br>Mix 1 (0 … 1) |
| 122 | Laplacian | Strength 1 (0 … 5) |
| 123 | Matte Open Close | Radius 3 (1 … 8)<br>Close 0 (0 … 1) |
| 124 | Outline | Radius 3 (1 … 8)<br>Color R 1 (0 … 1)<br>Color G 0 (0 … 1)<br>Color B 0 (0 … 1)<br>Mix 1 (0 … 1) |
| 125 | Gradient Edge | Radius 3 (1 … 8)<br>Mix 1 (0 … 1) |
| 126 | High Pass | Radius 3 (1 … 8)<br>Strength 1 (0 … 4) |
| 127 | Local Contrast | Radius 3 (1 … 8)<br>Strength 1 (0 … 4) |
| 128 | Pixel Sort | Block 8 (2 … 32)<br>Descending 1 (0 … 1) |
| 129 | Halftone | Size 6 (2 … 64)<br>Angle 30 (-180 … 180) |
| 130 | Dither | Levels 8 (2 … 255)<br>Seed 17 (0 … 65535) |
| 131 | Oil Paint | Radius 3 (1 … 8)<br>Levels 6 (2 … 12) |
| 132 | Kuwahara | Radius 3 (1 … 8)<br>Mix 1 (0 … 1) |
| 133 | Crop | Left 0.1 (0 … 1)<br>Top 0.1 (0 … 1)<br>Right 0.1 (0 … 1)<br>Bottom 0.1 (0 … 1) |
| 134 | Pinch | Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1)<br>Radius 0.4 (0.01 … 2)<br>Amount 0.5 (-1 … 1)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 135 | Mesh Warp | P0 X 0 (-1 … 1)<br>P0 Y 0 (-1 … 1)<br>P1 X 0 (-1 … 1)<br>P1 Y 0 (-1 … 1)<br>P2 X 0 (-1 … 1)<br>P2 Y 0 (-1 … 1)<br>P3 X 0 (-1 … 1)<br>P3 Y 0 (-1 … 1)<br>P4 X 0.1 (-1 … 1)<br>P4 Y 0 (-1 … 1)<br>P5 X 0 (-1 … 1)<br>P5 Y 0 (-1 … 1)<br>P6 X 0 (-1 … 1)<br>P6 Y 0 (-1 … 1)<br>P7 X 0 (-1 … 1)<br>P7 Y 0 (-1 … 1)<br>P8 X 0 (-1 … 1)<br>P8 Y 0 (-1 … 1)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 136 | Vector Warp | Map Track 0 (0 … 512)<br>Scale 8 (-128 … 128)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 137 | Chromatic Aberration | Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1)<br>Amount 0.05 (-0.5 … 0.5)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 138 | Fisheye | Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1)<br>Strength 1 (0.01 … 4)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 139 | Film Gate Weave | Seed 17 (0 … 65535)<br>Amplitude 3 (0 … 32)<br>Rate 12 (0.1 … 60)<br>Edges 0 (Clamp / Transparent / Wrap / Mirror) |
| 140 | Color Bars | Mix 1 (0 … 1) |
| 141 | Blue Noise | Seed 17 (0 … 65535)<br>Mix 1 (0 … 1) |
| 142 | Voronoi | Scale 8 (1 … 256)<br>Seed 17 (0 … 65535)<br>Mix 1 (0 … 1) |
| 143 | Turbulence | Scale 8 (1 … 256)<br>Seed 17 (0 … 65535)<br>Octaves 4 (1 … 8)<br>Speed 1 (-10 … 10)<br>Mix 1 (0 … 1) |
| 144 | Stripes | Scale 8 (1 … 256)<br>Angle 45 (-180 … 180)<br>Duty 0.5 (0 … 1)<br>Mix 1 (0 … 1) |
| 145 | Dot Matrix | Scale 8 (1 … 256)<br>Radius 0.3 (0 … 0.7)<br>Mix 1 (0 … 1) |
| 146 | Gradient Mesh | Node0 R 0.0 (0 … 1)<br>Node0 G 0.0 (0 … 1)<br>Node0 B 0 (0 … 1)<br>Node1 R 0.5 (0 … 1)<br>Node1 G 0.0 (0 … 1)<br>Node1 B 1 (0 … 1)<br>Node2 R 1.0 (0 … 1)<br>Node2 G 0.0 (0 … 1)<br>Node2 B 0 (0 … 1)<br>Node3 R 0.0 (0 … 1)<br>Node3 G 0.5 (0 … 1)<br>Node3 B 1 (0 … 1)<br>Node4 R 0.5 (0 … 1)<br>Node4 G 0.5 (0 … 1)<br>Node4 B 0 (0 … 1)<br>Node5 R 1.0 (0 … 1)<br>Node5 G 0.5 (0 … 1)<br>Node5 B 1 (0 … 1)<br>Node6 R 0.0 (0 … 1)<br>Node6 G 1.0 (0 … 1)<br>Node6 B 0 (0 … 1)<br>Node7 R 0.5 (0 … 1)<br>Node7 G 1.0 (0 … 1)<br>Node7 B 1 (0 … 1)<br>Node8 R 1.0 (0 … 1)<br>Node8 G 1.0 (0 … 1)<br>Node8 B 0 (0 … 1)<br>Mix 1 (0 … 1) |
| 147 | Starfield | Scale 8 (1 … 256)<br>Seed 17 (0 … 65535)<br>Density 0.4 (0 … 1)<br>Speed 0.1 (-1 … 1) |
| 148 | Shape Fill | Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1)<br>Width 0.5 (0.01 … 2)<br>Height 0.5 (0.01 … 2)<br>Sides 5 (3 … 16)<br>Color R 1 (0 … 1)<br>Color G 0 (0 … 1)<br>Color B 0 (0 … 1) |
| 149 | Shape Stroke | Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1)<br>Width 0.5 (0.01 … 2)<br>Height 0.5 (0.01 … 2)<br>Sides 5 (3 … 16)<br>Color R 1 (0 … 1)<br>Color G 1 (0 … 1)<br>Color B 1 (0 … 1)<br>Stroke 2 (0.1 … 64) |
| 150 | Radial Rays | Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1)<br>Rays 16 (1 … 128)<br>Phase 0 (-360 … 360)<br>Mix 1 (0 … 1) |
| 151 | Chroma Key | Target R 0 (0 … 1)<br>Target G 1 (0 … 1)<br>Target B 0 (0 … 1)<br>Threshold 0.5 (0 … 2)<br>Feather 0.7 (0.001 … 2) |
| 152 | Luma Key | Threshold 0.3 (0 … 1)<br>Feather 0.2 (0.001 … 1)<br>Invert 0 (0 … 1) |
| 153 | Difference Matte | Map Track 0 (0 … 512)<br>Threshold 0.1 (0 … 2)<br>Feather 0.2 (0.001 … 2) |
| 154 | Despill | Spill R 0 (0 … 1)<br>Spill G 1 (0 … 1)<br>Spill B 0 (0 … 1)<br>Mix 1 (0 … 1) |
| 155 | Matte Cleanup | Black 0.2 (0 … 1)<br>White 0.9 (0 … 1) |
| 156 | Edge Color Extend | Radius 3 (1 … 8)<br>Threshold 0.6 (0 … 1) |
| 157 | Feather Matte | Radius 3 (1 … 8)<br>Mix 1 (0 … 1) |
| 158 | Blend Modes | Map Track 0 (0 … 512)<br>Mode 0 (Multiply / Screen / Overlay / Add / Difference / Darken)<br>Mix 1 (0 … 1) |
| 159 | Gradient Wipe | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Destination Track 0 (0 … 512)<br>Black 0 (0 … 1)<br>White 1 (0 … 1)<br>Invert 0 (0 … 1)<br>Gradient Track 0 (0 … 512) |
| 160 | Linear Wipe | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Map Track 0 (0 … 512)<br>Angle 30 (-180 … 180) |
| 161 | Radial Wipe | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Map Track 0 (0 … 512)<br>Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1)<br>Angle 0 (-180 … 180) |
| 162 | Iris | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Map Track 0 (0 … 512)<br>Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1) |
| 163 | Block Dissolve | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Map Track 0 (0 … 512)<br>Scale 8 (1 … 256)<br>Seed 17 (0 … 65535) |
| 164 | Directional Slide | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Map Track 0 (0 … 512)<br>Angle 0 (-180 … 180) |
| 165 | Push | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Map Track 0 (0 … 512)<br>Vertical 0 (0 … 1) |
| 166 | Luma Fade | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Map Track 0 (0 … 512) |
| 167 | Color Dip | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Map Track 0 (0 … 512)<br>Color R 0 (0 … 1)<br>Color G 0 (0 … 1)<br>Color B 0 (0 … 1) |
| 168 | Lens Reveal | Completion 0.5 (0 … 1)<br>Feather 0.05 (0 … 1)<br>Map Track 0 (0 … 512)<br>Center X 0.5 (0 … 1)<br>Center Y 0.5 (0 … 1) |
| 169 | Echo | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Decay 0.6 (0 … 1)<br>Samples 3 (1 … 16) |
| 170 | Temporal Median | Step 1 (1 … 16)<br>Mix 1 (0 … 1) |
| 171 | Motion Trail | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Samples 4 (1 … 16) |
| 172 | Accumulation | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Samples 4 (1 … 16) |
| 173 | Frame Hold | Frame 0 (0 … 1000000)<br>Mix 1 (0 … 1) |
| 174 | Temporal Denoise | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Sigma 0.1 (0.001 … 1) |
| 175 | Time Displacement | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Span 4 (1 … 16) |
| 176 | Adaptive Motion Blur | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Search 3 (1 … 8)<br>Amount 0.5 (0 … 1) |
| 177 | Flow Interpolation | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Search 3 (1 … 8)<br>Amount 0.5 (0 … 1) |
| 178 | Frame Difference | Step 1 (1 … 16)<br>Mix 1 (0 … 1) |
| 179 | Temporal Luma Key | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Threshold 0.1 (0 … 1) |
| 180 | Stabilization | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Search 3 (1 … 8)<br>Amount 0.5 (0 … 1)<br>Rotation and Scale 0 (0 … 1) |
| 181 | Motion Smear | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Search 3 (1 … 8)<br>Amount 0.5 (0 … 1) |
| 182 | Optical Distortion | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Search 3 (1 … 8)<br>Amount 0.5 (0 … 1) |
| 183 | Rolling Shutter | Step 1 (1 … 16)<br>Mix 1 (0 … 1)<br>Duration 2 (1 … 16) |
| 184 | Cloner | Mode 2 (Linear / Radial / Grid)<br>Count 6 (1 … 2147483647)<br>Spacing X 0.3 (-2 … 2)<br>Spacing Y 0.36 (-2 … 2)<br>Columns 3 (1 … 2147483647)<br>Radius 0.32 (0 … 2)<br>Start Angle 0 (-3600 … 3600)<br>Rotation Per Copy 0 (-360 … 360)<br>Scale 0.25 (0.01 … 8)<br>Opacity 1 (0 … 1)<br>Sweep Angle 360 (-360 … 360) |
