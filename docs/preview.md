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

## 再生とプレビューキャッシュ

通常再生では描画の完了を待ちません。指定時刻の画像がRAMにないときは、同じプロジェクトと設定で直前の0.5秒以内に描いた画像を返します。該当する画像がなければ、REAPERの背景映像か黒を表示します。連続してシークした場合は、待機中の要求を最新のものに置き換えます。オフライン書き出しではプレビューを使わず、指定時刻のフル解像度の画像が完成するまで待ちます。

アクション `ReaMier: Preview and memory settings` で設定を変更できます。

| 項目 | 初期値 | 動作 |
| --- | --- | --- |
| RAM MiB | 512 | 半分を直近の非圧縮RGBA8画像、半分を古い画像に割り当てます。0でも表示用の1枚は保持します。 |
| Disk MiB | 0 | 0で無効です。正の値を指定すると、半分をプレビューの一時退避に、半分をFeedbackのチェックポイントに使います。 |
| LZ4 | 1 | 古い画像を可逆圧縮します。容量が約12.5%以上減らない場合は非圧縮で保持します。0で圧縮を無効にします。 |
| Preview divisor | 1 | 幅と高さをそれぞれ1、2、3、4、8のいずれかで割ります。4なら4K UHDを960×540で描画します。親子付け、原寸配置、外部エフェクト、OCIOなどはフル解像度を維持します。 |
| GPU MiB | 1024 | Vulkanの作業用バッファを16〜1024 MiBに制限します。外部プラグインの確保分は含みません。 |

RAM上限は履歴の画素データに適用します。表示中の画像、圧縮作業領域、デコーダーなどは別にメモリを使います。空きRAMが少ない場合は履歴を縮小します。キャッシュは編集中のプロジェクトや設定を変更すると無効になります。

素材の準備時はH.264、HEVC、AV1、VP9、MPEG-2のデコードにFFmpegのハードウェア自動選択を使います。失敗した場合はCPUで再試行します。環境変数 `REAMIER_HWACCEL=none` で無効にできます。再生用のFFV1派生素材はCPUでデコードします。

## 診断と再試行

実際の処理経路は`ReaMier_GetRenderDiagnostics()`で確認できます。`gpu_shared_device` と `gpu_timeline` が両方とも `true` なら、MLT と共有する Vulkan デバイスで ReaMier 専用の Timeline Semaphore を使っています。機能の有効化を確認できない場合やセマフォを作成できない場合は、フェンスで同期します。

`gpu_fused` は直近のGPU描画で融合により省いたDispatchの数、`gpu_specialized` はエフェクトの並びに合わせた専用パイプラインを使ったDispatchの数です。専用版の準備中も汎用版で融合します。キャッシュの保存先はWindowsでは `%LOCALAPPDATA%/ReaMier/kernels`、Linuxでは `$XDG_CACHE_HOME/reamier/kernels`（既定は `~/.cache/reamier/kernels`）です。`REAMIER_KERNEL_CACHE` に絶対パスを指定すると保存先を変更でき、空文字にするとディスクへの保存を停止します。

GPUの障害を検出した後は同じRendererで再試行を繰り返しません。GPUを再試行するときは、いったん`cpu`に切り替えてから`auto`または`gpu`に戻します。

Vulkanの中間バッファはコンポジションの精度に合わせます。メモリが不足すると、利用可能なシステムメモリのヒープを試し、分割できる場合は横帯の高さを半分にして再試行します。元画像、最終出力、エフェクトの作業領域も必要になるため、すべてのプロジェクトが収まる保証はありません。

オフライン出力では条件を満たす場合に次の1フレームを先読みします。診断情報の `ahead_hits` は先読みの再利用回数です。`gpu_node_hits` は同じ時刻と範囲のプリコンポを再利用した回数、`gpu_retries` は分割の再試行回数を示します。

## Native Viewer coverage on the ReaMier Timeline

In the Video/Compositing workspace, the Timeline shows separately labelled **Viewer GPU** and **Viewer RAM** lanes for the visible Arrange range. Enable the existing experimental Viewer history flags to populate them. The lanes only represent complete current frames that can actually be reused. Decode progress, speculative work, uploaded scratch, pending or retiring transfers, CPU display frames and export are not covered. A completed GPU frame can be available before display; this is a residency bar, not a presentation or real-time performance meter. Narrow Timeline panels show compact status text instead of drawing clipped bars.

The cache owner's metadata is bounded to four GPU and eight RAM entries; the UI reads it without contacting the renderer, polling a GPU fence or reading files. A removal is visible before the allocation retires. New entries are published after the Viewer clears its existing source and request checks. Pending RAM is informational, not colored; the normal cache owner observes its fence on subsequent work, so a stopped Timeline may wait for a new request to acknowledge completion.

The lanes use exact frame cells and the public Arrange visible range. A different project, revision, render/display mode, target or incompatible pin mapping cannot reuse the old bars. Usual file and revision checks are process-local and do not make a filesystem or presentation snapshot atomic. When the distinct Bridge-only coverage API is installed, the Timeline shows **Bridge RAM** separately; neither subsystem is inferred from the other. No caching option, playback settings, workspace profile or disk behavior is changed by the read-only coverage query.
