# アーキテクチャ

## 二つのBridge

Parameter Bridgeは映像エフェクトのパラメータをREAPERのFXとEnvelopeとして編集するための部分です。エフェクト一つにつき固定スキーマのJSFXを一つ作ります。Video Bridgeは合成した映像をREAPERの標準映像処理へ渡すMaster上のCLAPです。

| 部品 | 役割 | 実装 |
| --- | --- | --- |
| REAPER拡張 | native編集状態を読み、Video素材と編集の対応を管理 | `src/host` |
| Parameter Bridge | 値、Envelope、FXの並び順をnative状態として保持 | `tools/jsfx` |
| 編集モデル | 有理数の時刻、素材対応、レイヤー、遷移 | `include/reamier/model.hpp`、`src/core` |
| Renderer | MLTでデコードし、CPUまたはOpenGLで合成 | `src/render` |
| Video Bridge | native Sound背景と合成し、REAPERの映像コールバックへ返却 | `src/bridge` |
| 素材準備 | FFmpegによるCFR化、検査、内容ハッシュ、完了後の公開 | `tools/normalize_media.py`、`media_preparation.cpp` |

現段階でMLTが担当するのは素材のデコードです。レイヤーとエフェクトにはCPU実装と、同じ画素の扱いに合わせたOpenGL実装を使います。MLT Tractorへの全面投影や任意のMLTフィルターの公開を実装済みとは扱いません。

## Parameter BridgeをJSFXにした理由

試作したCLAPのパラメータは、音声を処理していないTakeではイベントが処理されず、直後の保存に古い値が残る場合がありました。Video編集は音声の再生状態に依存させないため、値がnativeの状態へ即時反映されるJSFXを採用しました。

REAPER 7.86では、音声デバイスを停止し、音声ソースもないTakeで、パラメータ変更直後の読出しと保存・再読込を試験しています。CLAPは映像フレームを渡す部分と、内部の音声遮断FXに限定しています。

## FXとEnvelopeの対応

効果の識別には`Take GUID + FX GUID`、または`Track GUID + FX GUID`を使います。REAPERのnative SplitやDuplicateではTake FX GUIDが複製されるため、FX GUIDだけでは所有者を区別できません。パラメータは各効果内の固定キーで識別します。

| 効果 | 保存する識別子 | 固定パラメータ |
| --- | --- | --- |
| Opacity | `ReaMier/opacity_v1.jsfx` | `value` |
| Transform | `ReaMier/transform_v1.jsfx` | `translate_x`、`translate_y`、`scale_x`、`scale_y`、`rotation_degrees` |
| Brightness | `ReaMier/brightness_v1.jsfx` | `gain` |

並べ替えではFXの配列番号だけが変わり、効果とEnvelopeの所有関係は変わりません。削除したFXをUndoするとnativeのFXとEnvelopeが戻ります。追加した別の効果へ、削除済みのパラメータ枠を割り当てる処理はありません。

## Splitと編集の継承

nativeのアイテム範囲、素材の時刻対応、保存済みの所有者を照合し、元の範囲を分割したと確認できる場合だけSplitとして扱います。REAPERから読む時刻には1ns単位の丸め差を許容し、確認できたSplitでは保存済みの正確な対応へそろえます。通常の複製や移動、素材のSlipを同じものとして扱いません。

手動Fadeとディゾルブは元の遷移の区間と位相を保持します。分割地点を新たなFadeの開始点にしないため、Split前後で画を保てます。トラック全体の複製では新しい参加者IDを割り当て、複製後の編集が元の組へ作用しないようにします。

分割前のnative Envelope chunkと点の値を保存し、純粋なSplitでは左右の既存カーブの位相を保ちます。native SplitがBezierの後半の点を取り除くと、左側のカーブも変わる場合があるためです。欠落したFXを補完するのは、native設定が複製OFF、右側が新生アイテムでFXチェーンが空、元の所有者と効果が一致する場合です。既存の子アイテムや、あとでFXを削除したアイテムは補完しません。証拠が足りない場合は推測せずエラーにします。

標準のSplitアクションでは分割前の取得、native Split、映像状態の更新を一つのUndoにまとめます。ReaScriptから直接`SplitMediaItem`を呼ぶ場合も、一つのUndoブロックの中で`ReaMier_PrepareProject`、Split、`ReaMier_PrepareProject`の順に実行してください。分割前の取得で最新のカーブを保存し、分割後の取得で引き継ぎを完了します。

## 時刻と素材

時刻とFPSは有理数、アイテム区間は終点を含まない区間として扱います。`30000/1001`などのFPSを小数へ丸めて累積しません。素材への対応はタイムライン原点、素材原点、再生速度、必要に応じたループ範囲で表現します。

VFR素材には原本のPTSから既に提示を開始した最新フレームを保持するCFR版を作ります。元映像の提示開始時刻とコンテナーの共通原点との差を保存するため、CFRファイルの先頭を0秒へ移すことで元の開始差を失うことはありません。

映像が音声より遅く始まる素材では、素材の0秒から映像開始まで先頭フレームを保持します。音声が映像より長い場合は、映像の終端から素材の終端まで最後のフレームを保持します。動画の提示区間と、この二つの保持区間は別に記録します。通常の動画で素材の終端を越えた部分は透明です。

素材の終端は選択した映像の終端と各音声streamの最終packetのPTS＋durationの最大値から、共通原点を一度だけ引いて求めます。開始PTSをずらしたMatroskaでは`format.duration`が実際の長さと異なる値になったため、この値は計算に使用しません。音声packetの終端が確定できない場合は推測せず準備を失敗させます。先頭と末尾のnative互換はPCM音声を含むMatroskaで実機確認しており、codec固有のprimingやdiscard paddingまで一般に保証するものではありません。

既にCFRで、要求FPSと一致する素材は別に検証します。Matroskaのミリ秒タイムスタンプでNTSCのフレーム時刻が量子化されていても、元のフレームを不要に重複・欠落させないためです。CFRと認める許容差はコンテナーの時刻精度とフレーム間隔の両方で制限します。

画像用のdemuxerが1枚だけをデコードした場合は静止画として記録し、Itemの範囲全体にそのフレームを保持します。画像の仮のフレームレートから表示時間を決めません。1フレームだけのMOVやMKVは動画のまま扱い、素材の終端を越えて延長しません。

素材の準備は一時ファイルで行い、フレーム数、画素形式、時刻、内容ハッシュを検査した後に使用可能へ切り替えます。元ファイルのサイズ・更新時刻はバックグラウンドで監視します。同じサイズ・更新時刻の変更も検出するため、明示的なRefreshと書き出し前の準備では内容を再検査します。

## native状態とスレッド

RPPに保存されるnativeのTrack、Item、Take、FX、Envelopeと`P_EXT:ReaMier.*`が編集状態です。MLTのオブジェクト、デコーダー、準備済みスナップショットを別の編集履歴として保存しません。

REAPER APIの読出し・変更はmainスレッドに限定します。Envelopeはプロジェクトの各フレーム時刻で事前評価し、フレーム間の要求には線形補間を使います。変更していない通常Envelopeの評価表は再利用します。Automation ItemがあるEnvelopeは、外部のプール変更を見落とさないよう再評価します。

映像Workerは取得済みの同じスナップショットから画素、背景設定、編集世代を返します。公開中のスナップショットが更新されても、処理中のフレームへ別世代の情報を混ぜません。MLTのseekと遅延デコード、画像のコピー、破棄は直列化します。ホストから返却されたフレームのメモリは明示的な解放まで所有します。

## デコーダーとFFmpegの選択

素材準備の`ffmpeg`／`ffprobe`は別プロセス、MLTのFFmpegライブラリはREAPER内で動くライブラリです。二つの選択を別に記録します。REAPERの近くでCLIを見つけた事実だけで、REAPERと同じデコーダーを使用しているとは扱いません。

CLIは明示指定、REAPERの関連フォルダー、同梱runtime、`PATH`の順に探索します。バージョンの文字列と実行時のlibavutil・libavcodec・libavformatのバージョンを照合し、libavformat major 60以上を要求します。無効な明示指定はそのエラーを維持します。自動候補が不適合の場合は次の候補を調べます。

Windowsでは、MLTをビルドしたFFmpegヘッダーから、必要なavutil・swresample・swscale・avcodec・avformat・avfilterのDLL名と最低バージョンを決めます。既に読み込まれた同名DLLがある場合は、その一式を優先します。各ライブラリのABI majorが一致し、実行時のバージョンが最低バージョン以上で、同じフォルダーの同じビルド構成の六つがそろうことを検査します。REAPERの関連フォルダーから未読込の候補を選ぶ場合も同じ検査を行います。候補を使えなければ同梱版を使いますが、既に読み込まれた同名DLLが非互換の場合は、別のDLLへ置換せず起動を失敗させます。

各DLLはReaMierが所有する参照だけを解放します。MLTの本体とmoduleは専用runtimeから読み込みます。他の同名support DLLを別パスから共有する場合は同梱版との内容一致を要求します。LinuxではOSの共有ライブラリローダーを使い、Windowsと同じ選択機構を提供しているとは扱いません。

ネイティブの素材検査はmainスレッド上で独立した`PCM_source`を作り、型、長さ、音声の有無、デコーダー情報を読みます。projectのsourceは変更しません。現行SDKの`renderInputVideoFrame`は処理中のnative入力グラフを読むもので、素材パスと独立した素材時刻を指定するAPIではありません。`PCM_SOURCE_EXT_GETIMAGE`にも時刻引数がありません。このため、独立Videoの任意時刻デコードをREAPERへ切り替えるfallbackは提供していません。Soundは従来どおりREAPERのnativeグラフを使用します。

## OpenGL合成

MLTのMovitは今回の合成経路には使いません。Movitの色・座標の扱いをそのまま導入すると、既存のSDR RGB合成やTransformの結果を変えるためです。MLTのデコード結果をReaMierのOpenGL実装へ渡し、Opacity、Brightness、Transform、source-over、ディゾルブを実行します。CPU版は比較の基準とfallbackの実装として維持します。

GPU専用スレッドがEGLまたはWGLのcontextを作成し、使用と破棄も同じスレッドで行います。GPUスレッドからREAPER APIは呼びません。MLTのデコードと画素コピーには既存の直列化を使います。OpenGL関数は実行時に取得するため、GPUが使えなくてもCPU描画を利用できます。

作業用のRGBA32Fテクスチャ五つと入力用のRGBA8テクスチャを再利用し、GPU作業領域の予算を1GiB未満に制限します。GPUとCPUは同じ素材時刻・レイヤー順・エフェクト順を使用します。RGBA8へ戻すときの丸めもそろえます。画素のuploadとreadbackは残っており、zero-copyやハードウェアデコードは実装していません。

GPUの初期化や描画で障害を検出した場合は、GPUの資源を解放してから同じスナップショットと時刻をCPUで描き直します。障害後はそのRendererのGPUを無効にし、毎フレームの再初期化を避けます。素材やエフェクトのエラーをGPU障害として隠しません。backendを変更した場合は、変更後に投入されたjobから新しい設定を使います。

既定の`auto`はソフトウェアOpenGLを選択しません。試験では`gpu`と`REAMIER_GPU_ALLOW_SOFTWARE=1`の組み合わせで明示的に許可します。診断には要求されたbackend、実際のbackend、GL vendor／renderer／version、hardware判定、CPU／GPUの描画数、fallback理由を残します。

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

## 公開APIの一次資料

- [REAPER ReaScript API](https://www.reaper.fm/sdk/reascript/reascripthelp.html)
- [REAPER拡張SDK](https://github.com/justinfrankel/reaper-sdk)
- [JSFXの説明](https://www.reaper.fm/sdk/js/js.php)
- [CLAP API](https://github.com/free-audio/clap)
- [MLT](https://github.com/mltframework/mlt)
- [MLT Movit module](https://github.com/mltframework/mlt/tree/master/src/modules/movit)
- [FFmpeg APIとABIの互換性](https://ffmpeg.org/doxygen/8.1/index.html)
- [Windows DLLの検索順序](https://learn.microsoft.com/en-us/windows/win32/dlls/dynamic-link-library-search-order)

依存するソースのコミットは`cmake/Dependencies.cmake`とWindowsのビルドレシピに固定しています。公開APIの記述だけで動作を保証せず、[実機試験](testing.md)と区別します。
