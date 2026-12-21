# SlangによるCPUとVulkanの合成

ビルド時に `tools/compile_kernels.py` が `src/render/slang/composite.slang` からCPU用のC++とVulkan用のSPIR-Vを生成します。両者は同じエントリーポイントを使います。Reflectionの結果から128バイトの定数ブロックを生成し、フィールドの位置、バッファの割り当て、ワークグループのサイズを照合します。CPUでは1行分の配列を順に読み書きします。Vulkanでは8×8画素ずつ処理し、作業精度に応じて画素を32ビット単位で格納します。

`kernel_plan.hpp` は同じ時刻、領域、作業精度で要求された範囲だけを走査します。Transformや親座標変換から始め、その後に続くBrightnessとOpacityを順番に最大4段まで実行できます。トラックの末尾では背景との合成も同じカーネルで実行します。各段で保存時の丸めを再現し、明るさの上限処理も元の位置で適用します。Transformが連続する場合は補間を省略せず、別のパスに分けます。横帯の境界では変換による参照範囲を計算し、必要なら上下に読み込む行を増やします。

単色レイヤーでは、指定したsRGBの色を作業色空間に変換して塗りつぶします。CPUでの変換は1行につき1回です。最終出力では、OCIOの表示変換やlibplaceboの仕上げが不要な場合、色変換とRGBA8への書き込みを1回の処理にまとめます。

別の時刻や途中の画像を要求するFeedback、OpenFX、キャッシュ用の出力、OCIOの表示変換をまたいで融合しません。OCIOのGPU経路では生成されたGLSLを専用のシェーダーに組み込みます。CPU経路ではOCIOのプロセッサーを使います。

Vulkanは汎用パイプラインを最初に作ります。融合した処理の並びを特殊化定数に渡し、コンパイル用のスレッドで専用パイプラインを最大32個作ります。準備中や失敗時、上限到達後の新しい並びには汎用版を使います。係数は毎回更新でき、特殊化のキーに含めません。GPUの処理が完了してからコンパイル用スレッドを終了し、パイプラインを破棄します。

GPUのデバイス情報、ドライバー、キャッシュUUID、SPIR-Vのハッシュ、ポインターのサイズを使って保存先を区別します。終了時に最大16 MiBのドライバーキャッシュを保存し、次の起動時にはサイズ、チェックサム、ヘッダーを確認してから読み込みます。保存できる内容はドライバーに依存します。

既定の `auto` はハードウェア Vulkan、ソフトウェア Vulkan、Slang CPU の順で同じフレームを再試行します。素材やエフェクトのエラーはこの切り替えの対象外です。[描画設定と診断](preview.md)を参照してください。

| ReaScript API | 返す内容・操作 |
| --- | --- |
| `ReaMier_GetDecoderCapabilities()` | CLIの選択結果、各候補の失敗理由、MLTのFFmpeg runtimeの選択結果をJSONで取得 |
| `ReaMier_GetNativeMediaInfo(path)` | REAPERのnative source検査結果をJSONで取得 |
| `ReaMier_GetRenderDiagnostics()` | 実際の合成経路とfallback理由をJSONで取得 |
| `ReaMier_SetRenderingBackend(mode)` | `auto`／`cpu`／`gpu`を保存。無効な値ではfalseを返す |

## 画素とSound背景

合成のバッファはpremultiplied RGBAです。ディゾルブは`(1-u)A + uB`として計算し、二枚をそれぞれ半透明にして順にsource-overする方法にはしません。

REAPERのRGBAフレームのバイト順はBGRAとして扱い、Bridgeで対応を変換します。透明なVideoフレームと背景ONの組み合わせでは、native入力フレームをそのまま返し、不要な色変換を避けます。大きさが違うnative入力はアスペクト比を維持してキャンバス内へ配置します。

nativeの複数SoundトラックとVideo Processorを使う比較試験では、プロジェクトの幅と高さを明示して条件をそろえます。自動サイズのままでは、Bridgeがないnative-onlyのレンダー同士でも初回と次回に差が出たためです。
