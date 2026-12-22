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
| RAM MiB | Auto | 空きRAMから2 GiBを残してその1/3、搭載RAMの1/8、8 GiBのうち最も小さい値が目安です。未知環境では保守的な上限にします。半分は直近、半分は古い画像に使います。履歴0でも表示用の1枚は保持します。 |
| Disk MiB | 0 | 0で無効です。正の値を指定すると、半分をプレビューの一時退避に、半分をFeedbackのチェックポイントに使います。 |
| LZ4 | 1 | 古い画像を可逆圧縮します。容量が約12.5%以上減らない場合は非圧縮で保持します。0で圧縮を無効にします。 |
| Preview divisor | 1 | 幅と高さをそれぞれ1、2、3、4、8のいずれかで割ります。4なら4K UHDを960×540で描画します。親子付け、原寸配置、外部エフェクト、OCIOなどはフル解像度を維持します。 |
| GPU MiB | Auto | 実際に選ばれたVulkanアダプターの種類、ローカルヒープ容量、ドライバーが報告する同一プロセスの使用量と予算を使います。専用GPUは最大8 GiB、共有メモリは最大1 GiB、ソフトウェアVulkanは最大512 MiBです。手動では16〜8192 MiBを入力します。 |

RAM上限は履歴の画素データに適用します。表示中の画像、圧縮作業領域、デコーダーなどは別にメモリを使います。空きRAMが少ない場合は履歴を縮小します。キャッシュは編集中のプロジェクトや設定を変更すると無効になります。

以前に保存した数値は手動設定のまま保持します。自動に戻す欄だけ `Auto` と入力します。値、検出容量、アダプターの分類は **ReaMier → Status → Environment** で確認できます。GPUの値は未描画時には未確定です。これはReaMierの作業用バッファの上限で、OSやMLT、スワップチェーン、他のアプリが使うVRAMの総量ではありません。

### レンダー済みディスクキャッシュの場所

既定ではプレビューの一時退避がOSの一時フォルダー、FeedbackのチェックポイントがREAPERのリソースフォルダーの `ReaMier/Feedback` です。Windowsの典型例はそれぞれ `%LOCALAPPDATA%\Temp` と `%APPDATA%\REAPER\ReaMier\Feedback` ですが、ポータブル環境やOS設定では異なります。現在の実パスは **Status → Environment** に表示します。

**ReaMier → Settings → Rendered Video Cache Folder...** で、書き込み可能な既存フォルダーの絶対パスを指定します。その下の `Preview` と `Feedback` を**次回REAPER起動後**に使用します。`Default` で既定に戻せます。作業中のジョブを別のフォルダーへ変更したり、旧キャッシュを自動で移動・削除したりしません。指定先が起動時に利用できない場合は黙って別の場所に書かず、ディスクキャッシュを無効にして理由を表示します。

旧版の準備済み素材フォルダー `ReaMier/media`、手動作成のコンポジションプロキシ `ReaMier/CompositionProxies`、カーネルキャッシュは、この設定とDisk MiB予算の対象外です。

## 診断と再試行

実際の処理経路は`ReaMier_GetRenderDiagnostics()`で確認できます。`gpu_shared_device` と `gpu_timeline` が両方とも `true` なら、MLT と共有する Vulkan デバイスで ReaMier 専用の Timeline Semaphore を使っています。機能の有効化を確認できない場合やセマフォを作成できない場合は、フェンスで同期します。

`gpu_fused` は直近のGPU描画で融合により省いたDispatchの数、`gpu_specialized` はエフェクトの並びに合わせた専用パイプラインを使ったDispatchの数です。専用版の準備中も汎用版で融合します。キャッシュの保存先はWindowsでは `%LOCALAPPDATA%/ReaMier/kernels`、Linuxでは `$XDG_CACHE_HOME/reamier/kernels`（既定は `~/.cache/reamier/kernels`）です。`REAMIER_KERNEL_CACHE` に絶対パスを指定すると保存先を変更でき、空文字にするとディスクへの保存を停止します。

GPUの障害を検出した後は同じRendererで再試行を繰り返しません。GPUを再試行するときは、いったん`cpu`に切り替えてから`auto`または`gpu`に戻します。

Vulkanの中間バッファはコンポジションの精度に合わせます。メモリが不足すると、利用可能なシステムメモリのヒープを試し、分割できる場合は横帯の高さを半分にして再試行します。元画像、最終出力、エフェクトの作業領域も必要になるため、すべてのプロジェクトが収まる保証はありません。

オフライン出力では条件を満たす場合に次の1フレームを先読みします。診断情報の `ahead_hits` は先読みの再利用回数です。`gpu_node_hits` は同じ時刻と範囲のプリコンポを再利用した回数、`gpu_retries` は分割の再試行回数を示します。
