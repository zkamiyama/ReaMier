# ReaMier v0.13.0

Effect Controlsに色・チャンネル調整11種と、ぼかし・輪郭抽出・マット処理など空間系8種を追加しました。エフェクトの一覧とパラメータは[Slangエフェクトカタログ](https://github.com/zkamiyama/ReaMier/blob/v0.13.0/docs/slang-effects.md)を参照してください。

- 色・チャンネル: Exposure、Contrast、Levels、Saturation、Hue Rotate、RGB Gain、Tint、Invert、Channel Swizzle、Threshold、Posterize。
- 空間系: Box Blur、Gaussian Blur、Directional Blur、Median Filter、Unsharp Mask、Sobel、Matte Morphology、Mosaic。
- Box BlurとGaussian Blurは水平・垂直の2パスに分け、中間結果をFP32で保持し、最後に一度だけ量子化します。

CPUとソフトウェアVulkanで画素、精度、分割描画を検証しました。物理GPUと実機REAPERでの再生性能は未検証です。大きな半径のCPUぼかしはリアルタイム再生を保証しません。
