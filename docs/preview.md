# 描画とプレビュー

## 合成処理の選択

`ReaMier: Set rendering backend (auto, cpu [Experimental], gpu)`で選択します。設定はREAPERの環境設定として保存されます。起動時の環境変数`REAMIER_RENDERER`でも指定でき、環境変数を優先します。

| 設定 | 動作 |
| --- | --- |
| `auto`（既定） | ハードウェアVulkan → ソフトウェアVulkan → Slang CPU（Experimental）の順に同じフレームを再試行します。失敗した経路はレンダラーを作り直すまで再試行しません。 |
| `cpu` | Slang CPU（Experimental）で合成します。 |
| `gpu` | Vulkan合成を試みます。GPUの初期化や描画に失敗した場合は、同じフレームをCPUで描き直して理由を記録します。 |

CPUとVulkanは、素材の配置、Opacity、Brightness、Transform、レイヤー合成、マスク、ディゾルブ、作業色空間の変換に共通のSlangコードを使います。MLT 7.43のplacebo.renderが公開するVulkanデバイスを優先し、共有できない場合はReaMierがデバイスを作成します。REAPERへの出力はCPU上のRGBA画像で渡します。

環境変数 `REAMIER_RENDERER=software` でCPU上のVulkan実装を選べます。Windows x64 版には Khronos Vulkan Loader と Lavapipe を同梱しています。Windows への Vulkan のインストールは不要です。同梱 DLL は ReaMier 専用の Vulkan インスタンスで読み込みます。Linux では Mesa の Vulkan ドライバーを別途インストールしてください。OCIOのGPU変換にはglslangが必要です。対応する1D・3D LUTの組み合わせや行列変換はGPUで処理し、未対応の変換はCPU経路を使います。

## ネイティブViewerで時間選択を繰り返す

1. VideoまたはCompositingでREAPERの再生を止め、Viewerのロックを解除します。
2. REAPERで時間範囲を選び、タイムラインの「RAM Preview」を押します。アクション名は `ReaMier: Toggle RAM preview of time selection` です。
3. Viewerに「RAM loop」と表示されると、準備できた区間をコンポのフレームレートで無音再生します。停止するにはもう一度ボタンを押すか、ViewerでEscを押します。

選択の開始時刻以降、終了時刻より前に始まるフレームが対象です。先頭から順に準備し、連続してRAMに収まった分だけを繰り返します。たとえば `RAM loop 16 / 60 [30, 46)` は、選択した60枚のうち30番から45番までの16枚を再生しているという意味です。処理が遅れたときは経過時間に合う位置まで進みます。編集、カーソルの移動、タブの切り替え、Viewerを閉じる操作、REAPERの再生開始で中断します。

ViewerはSDRの表示変換後の画像を保存します。Vulkanではコンポの解像度でRGBA8を、CPU表示では表示領域の大きさで各画素4バイトの画像を保持します。合成や書き出しには元の精度のデータを使います。4K UHDのRGBA8画像は1枚約31.6 MiBです。512 MiBをすべて使える場合でも16枚、30 fpsで約0.53秒分です。

プリコンポ、時間方向に別の画像を参照するエフェクト、外部のOCIO設定やプロキシなど、同じ表示結果を再利用できるか確認できない場合は通常描画に戻ります。素材の読み込み時に中間動画を新しく作ったり、指定済みのプロキシを書き換えたりすることはありません。

## 通常再生とプレビューキャッシュ

通常再生では描画の完了を待ちません。指定時刻の画像がRAMにないときは、同じプロジェクトと設定で直前の0.5秒以内に描いた画像を返します。該当する画像がなければ、REAPERの背景映像か黒を表示します。連続してシークした場合は、待機中の要求を最新のものに置き換えます。オフライン書き出しではプレビューを使わず、指定時刻のフル解像度の画像が完成するまで待ちます。

アクション `ReaMier: Preview and memory settings` で設定を変更できます。

| 項目 | 初期値 | 動作 |
| --- | --- | --- |
| RAM MiB | 512 | ViewerとBridgeが履歴の上限を共有します。0でも通常描画は使えます。 |
| Disk MiB | 0 | 0で一時退避を無効にします。Viewerは上限の1/4、Feedbackのチェックポイントは有効な場合に1/2を使い、残りをBridgeに割り当てます。 |
| LZ4 | 1 | 古い画像を可逆圧縮します。容量が約12.5%以上減らない場合は非圧縮で保持します。0で圧縮を無効にします。 |
| Preview divisor | 1 | 幅と高さをそれぞれ1、2、3、4、8のいずれかで割ります。4なら4K UHDを960×540で描画します。親子付け、原寸配置、外部エフェクト、OCIOなどはフル解像度を維持します。 |
| GPU MiB | 1024 | Vulkanの作業用バッファを16〜1024 MiBに制限します。外部プラグインの確保分は含みません。 |

表示中の履歴画像は最後の参照を解放するまでRAM使用量に含めます。圧縮用の作業領域やデコーダーは別にメモリを使います。空きRAMが少なくなり、区間を保持できなくなると、Viewerはループを中断します。古い画像は空き容量に応じて圧縮し、一時ディスクに退避できます。

素材の準備時はH.264、HEVC、AV1、VP9、MPEG-2のデコードにFFmpegのハードウェア自動選択を使います。失敗した場合はCPUで再試行します。環境変数 `REAMIER_HWACCEL=none` で無効にできます。再生用のFFV1派生素材はCPUでデコードします。

## 診断と再試行

実際の処理経路は`ReaMier_GetRenderDiagnostics()`で確認できます。`gpu_shared_device` と `gpu_timeline` が両方とも `true` なら、MLT と共有する Vulkan デバイスで ReaMier 専用の Timeline Semaphore を使っています。機能の有効化を確認できない場合やセマフォを作成できない場合は、フェンスで同期します。

`gpu_fused` は直近のGPU描画で融合により省いたDispatchの数、`gpu_specialized` はエフェクトの並びに合わせた専用パイプラインを使ったDispatchの数です。専用版の準備中も汎用版で融合します。キャッシュの保存先はWindowsでは `%LOCALAPPDATA%/ReaMier/kernels`、Linuxでは `$XDG_CACHE_HOME/reamier/kernels`（既定は `~/.cache/reamier/kernels`）です。`REAMIER_KERNEL_CACHE` に絶対パスを指定すると保存先を変更でき、空文字にするとディスクへの保存を停止します。

GPUの障害を検出した後は同じRendererで再試行を繰り返しません。GPUを再試行するときは、いったん`cpu`に切り替えてから`auto`または`gpu`に戻します。

Vulkanの中間バッファはコンポジションの精度に合わせます。メモリが不足すると、利用可能なシステムメモリのヒープを試し、分割できる場合は横帯の高さを半分にして再試行します。元画像、最終出力、エフェクトの作業領域も必要になるため、すべてのプロジェクトが収まる保証はありません。

オフライン出力では条件を満たす場合に次の1フレームを先読みします。診断情報の `ahead_hits` は先読みの再利用回数です。`gpu_node_hits` は同じ時刻と範囲のプリコンポを再利用した回数、`gpu_retries` は分割の再試行回数を示します。

## タイムラインで履歴を確認する

「Viewer GPU」はVRAMに残っている画像、「Viewer RAM」はRAMからすぐに再表示できる画像を示します。同じフレームが両方にある場合は両方に色が付きます。空白部分には、その階層で再利用できる画像がありません。素材の先読み、転送中の画像、圧縮やディスクへの退避で復元が必要な画像は含みません。幅や高さが足りない場合は文字で状態を示します。「Bridge RAM」はREAPER側の別の履歴です。

RAMプレビューの開始に環境変数の設定は不要です。`REAMIER_VIEWER_GPU_HISTORY=1` と `REAMIER_VIEWER_RAM_HISTORY=1` は従来の実験機能を有効にします。

## 通常再生とRAMプレビューを測り分ける

通常再生は単素材で[Viewerのパフォーマンス記録](viewer-performance.md)を取り、RAMプレビューは複数層で別に測ります。素材とコンポの解像度、Viewerの表示領域、フレームレート、描画に使ったGPUまたはCPUを記録してください。

RAMプレビューの2周目が終わると、アクション `ReaMier: Show Command Log` で次の2件を確認できます。時間の単位はナノ秒です。

| ログ | 読み方 |
| --- | --- |
| `RAM preview preparation` | 開始操作から準備完了までが `fill_ns`、最初の画像の受け渡しまでが `first_handoff_ns` です。CPUで再試行した場合、時間にはGPUの試行を含み、回数は最後の準備処理だけを数えます。 |
| `Vulkan RAM preview submission` または `CPU RAM preview handoff` | 2周目の処理時間のp50・p95・p99、VRAMとRAMのヒット数、時間切れで飛ばした枚数、デコード回数と合成回数を示します。 |

Vulkanでは表示キューへの提出まで、CPUではViewerのタイマーに画像を渡すまでを測ります。CPUでタイマーが描き損ねた枚数はViewerの `dropped` に加算します。モニターに映るまでの時間は測れません。30 fpsでは1枚あたり約33.3 msが目安です。
