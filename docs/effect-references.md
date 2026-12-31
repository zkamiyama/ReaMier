# エフェクトの入力と制約

[全項目の初期値と範囲](effect-parameters.md) · [操作方法](effects.md)

## エフェクトを選ぶ

| ID | 主な処理 | 設定上の注意 |
|---|---|---|
| 1–102 | 従来の色補正、空間変形、生成など | Displacement Map は水平と垂直の参照先に R、G、B、アルファ、輝度を選べます。初期値は R と G です。 |
| 103–116 | Curves、CDL、Gradient Map、色順応など | Curves の新規追加は単位カーブから始まり、入力と出力を 0〜1 の正方形で編集します。RGB マスターを先に適用し、R/G/B の独立したカーブで調整します。既存の固定点・可変点モードと、未指定のスクリプト入力は従来の設定を読み取ります。Alpha Convert は RGB にアルファを掛けるか、アルファで割ります。ゼロのときは入力を保持します。 |
| 117–132 | ブラー、輪郭、油彩、Kuwahara など | Matte Open Close は収縮と膨張の順を切り替えます。Pixel Sort は横方向のブロック内で輝度順に並べます。 |
| 133–139 | Crop、Mesh Warp、Vector Warp など | Mesh Warp は初期値 3×3 の格子で出力から入力への変位を指定します。Vector Warp は符号付き RG を使います。Edges の順は Clamp、Transparent、Wrap、Mirror です。 |
| 140–150 | パターン、図形、光線 | Blue Noise は乱数から近傍平均を引く近似です。Gradient Mesh は初期値 3×3 の色を補間します。Shape Fill と Shape Stroke では正多角形と編集可能な閉じたベジェパスを使えます。 |
| 151–158 | キー、マット、合成 | Black と White を入れ替えると階調が反転します。同値ならしきい値で二分します。Blend Modes は乗算、スクリーン、オーバーレイ、加算、差の絶対値、比較暗を選べます。 |
| 159–168 | ワイプ、スライド、ディップなど | Completion を 0 から 1 へ動かすと入力から切り替え先へ移ります。Push の Vertical で縦に移動します。 |
| 169–183 | 時間参照 | テイク、トラック、フォルダー、調整レイヤーで使えます。CPU と Vulkan は共通の Slang 処理を使います。 |
| 184 | [Cloner](motion.md) | 直線、円形、格子から配置を選びます。複製は元のアイテムと同じスタックで描画します。 |

Map Track は映像トラックを 1 から数えます。内部エフェクトでキーがない場合、名前で選んだトラックは GUID で記録し、描画時に番号を解決します。その時刻に有効な最初の映像または単色素材を、エフェクト適用前の状態で読みます。該当する素材がない場合はエラーになります。0 では現在の入力を使います。トランジションでは 0 の切り替え先は透明です。Gradient Wipe は Destination Track と Gradient Track を個別に指定できます。Gradient Track が 0 の場合は切り替え先の輝度を使い、両方が 0 の場合は元画像の輝度を使います。

## 時間を参照する処理

初期設定では素材から対象エフェクトの直前までを評価します。Time reference で同じスタック内の上流エフェクトや同一フォルダー内の下位トラック・テイクの処理段を選ぶと、参照時刻の評価はその段階で止まります。トラックでは参照時刻のクリップ、ディゾルブ、子フォルダーの合成結果を使います。調整レイヤーでは下のレイヤーを合成した画像を使います。対象自身と後続のエフェクトは含めません。

動き解析の結果は同じ描画要求内で、入力ノード、エフェクトの適用位置、両時刻、探索半径が同じ場合に再利用できます。直列のエフェクトで入力画像が変わる場合は再計算します。

時間系は全画面の作業領域を使います。Vulkan では中間画像をデバイス上で処理します。OpenFX や Feedback など CPU 処理を含む場合は読み戻しが発生します。

Step はコンポジションのフレーム単位です。対象エフェクトより前の処理を参照時刻で評価します。先頭より前の要求には同じサブフレーム位相の最初の画像を使います。末尾を超えた要求には現在のフレームを使います。Frame Hold の Frame はテイクや調整レイヤーの先頭からのフレーム番号です。トラックではコンポジションの時刻 0 を起点にします。範囲外では現在の画像に戻ります。

- Echo は過去画像の重みを Decay で減らし、Accumulation は等しい重みで平均します。Motion Trail は過去画像を現在の画像の背後に重ねるので、不透明な部分には現れません。
- Temporal Median と Temporal Denoise は前後と現在の3枚を使います。Frame Difference と Temporal Luma Key は過去画像との差を使います。
- Time Displacement は輝度、Rolling Shutter は走査行に応じて、過去の整数フレームを選びます。
- Flow Interpolation は現在と未来の画像を 8×8 画素のブロックごとに照合します。Amount は補間位置です。Adaptive Motion Blur、Motion Smear、Optical Distortion は過去画像との変位を使います。Stabilization は既定でブロックの変位の中央値から並進を補正します。Rotation and Scale を有効にすると、2 ブロック以上で変位に相似変換を最小二乗で当てはめ、回転と一様な拡大縮小も補正します。大きな前景の動きや探索範囲を超えた動きには弱く、隠れた領域の復元は行いません。

## 既存の名称との対応

Tritone は Three Tone、Drop Shadow は Shadow、Lens Distortion は Lens、Wave は Raster Wave、Grain は Noise、Cell Noise は Cell Pattern、Fractal Texture は Fractal で調整します。Flow と Smear は同一フレーム内の変形です。Strobe は指定した周期で色を重ねます。


## Evidence from the reference tools

- Adobe's [effect inventory](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/effects-and-animation-presets/effect-list.html)
  establishes categories and supported features, not parameter defaults.
  [Color correction](https://helpx.adobe.com/after-effects/desktop/adjust-colors/work-with-color-correction-effects/color-correction-effects.html)
  establishes Exposure/Offset/Gamma, input/output points for Levels, tonal
  controls, Hue/Saturation/Lightness and color mapping controls. The
  [channel effects](https://helpx.adobe.com/ca/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/channel-effects.html)
  document Invert channel/blend controls and channel routing. The
  [stylize effects](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/stylize-effects.html)
  document Posterize's 2–255 level interval.
- The [AviUtl author site](https://spring-fragrance.mints.ne.jp/aviutl/) links
  ExEdit2. Its author-written bundled text is browsable through a
  [nonofficial mirror](https://docs.aviutl2.jp/usage). It informed the separation
  of color-space/clipping controls, gradient color interpolation, blur extent,
  masks and grayscale-image wipes. Exact native slider bounds/defaults were not
  verified there, and none are attributed to AviUtl2 in this catalog.
- Adobe's [blur/sharpen](https://helpx.adobe.com/ca/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/blur-sharpen-effects.html),
  [generate](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/generate-effects.html),
  [distort](https://helpx.adobe.com/uk/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/distort-effects.html),
  [matte](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/matte-effects.html)
  and [transition](https://helpx.adobe.com/after-effects/desktop/apply-effects-and-animation-presets/list-of-effects/transition-effects.html)
  document candidate controls such as radius, repeated edge pixels, radial
  center, directional angle, gradient endpoint positions, corner pins, mask
  softness, transition completion, direction and feather.
