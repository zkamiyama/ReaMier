# ReaMier

ReaMierはREAPERのArrangeとEnvelopeを使って映像を編集する拡張です。映像を独立して編集するVideoトラックと、REAPER標準の音声・映像を扱うSoundトラックを組み合わせます。Sound側の映像はVideo側の透明な部分を通して最背面に表示できます。

独自のタイムラインやグラフエディターは持たず、アイテムの移動・トリム・分割、FXの並べ替え、Envelopeの編集にはREAPERの操作を使います。ReaMier全体を[GNU GPL バージョン3以降](LICENSE)（GPL-3.0-or-later）で提供します。従来の[Unlicense](LICENSE.Unlicense)で公開された部分には引き続きその許諾も適用されます。依存ライブラリにはそれぞれのライセンスが適用されます。

The [Slang effect catalog](docs/slang-effects.md) lists the available color, channel and spatial effects, their controls and the separately tracked expansion backlog.

## できること

| 操作 | ReaMierの扱い |
| --- | --- |
| アイテムをVideoトラックへ移動 | 映像を独立して評価します。元の音声用Mute・Gain・Fadeとnative FXを退避します。 |
| アイテムをSoundへ戻す | 元のソースと退避した音声状態を復元します。 |
| FXを追加・並べ替え・削除 | エフェクトごとに独立したJSFXを使い、native EnvelopeとFXの対応を保ちます。 |
| 不透明度・位置・拡大縮小・回転・明るさ | ReaMierのTake／Track FXのパラメータとEnvelopeで編集します。 |
| 同じトラックで2つのアイテムを重ねる | 同じコンポ内の通常の重なりには線形クロスディゾルブを作ります。Rootで `Toggle automatic dissolves` を使うと切り替えられます。3つ以上の重なりでは既存の遷移を保ち、新たな遷移を推測しません。 |
| Videoトラックを重ねる | Arrange上で上にあるVideoトラックを前面に合成します。隙間は透明です。 |
| VFR素材を使用 | Video用のCFR素材を生成します。Soundが参照する原本は変更しません。 |
| PNG・JPEGの静止画を配置 | 1枚の画像をItem全体に保持します。PNGのアルファも保持します。 |
| 抽出した音声を映像編集に利用 | 元映像と音声ソースの開始時刻の対応を指定し、同じアイテムから映像を参照できます。 |
| GPUで合成 | 利用できるVulkan GPUを自動で選びます。初期化や描画に失敗したフレームはCPUで描き直します。 |
| 書き出し | 素材とEnvelopeの準備後、REAPER標準のMasterレンダーへ映像を渡します。 |

映像と音声を同期したまま編集する場合は、Soundトラック上でREAPER標準の動画アイテムを使います。Videoへの移動時に、Sound用の相方を自動で作る処理はありません。

## 必要な環境

| 項目 | 条件 |
| --- | --- |
| REAPER | 64bit。実機試験に使用しているバージョンは7.86です。 |
| Windows | x64、MSVC ABIでビルド。MLT・FFmpegの専用ランタイムを同梱する構成です。Visual C++のx64ランタイムが必要です。 |
| Linux | x64。MLT 7の開発・実行環境、FFmpeg、ffprobeを使用します。CIはUbuntu 24.04です。 |
| 素材準備用FFmpeg | `ffmpeg`と`ffprobe`の同じ構成の組。FFmpeg 6以降を対象とします。REAPERが使うデコード用ライブラリとは別に検出します。 |
| GPU（任意） | Vulkan Computeを使用します。Windows x64版には専用Vulkanローダーを同梱します。GPUを使えない環境ではCPU合成を使用します。 |
| Python | Python 3.10以降。素材の準備処理が使用します。REAPER本体のReaScript Python設定は不要です。 |
| ビルド | C++17、CMake 3.24以降、Ninja、Git。WindowsではPowerShell 7とVisual Studio 2022のC++開発環境を使用します。 |

macOS向けの配布と実機試験はまだ用意していません。Windowsのビルド試験と、Windows上のREAPER実機試験は別に扱っています。最新の実行結果は[Actions](https://github.com/zkamiyama/ReaMier/actions)と[試験の説明](docs/testing.md)を参照してください。

Sound側の映像と最終的な書き出しにはREAPER標準の動画機能を使います。REAPER側でも、使用する素材のデコードと出力形式が利用できる環境が必要です。

## インストール

REAPERの「Options → Show REAPER resource path in explorer/finder」でリソースフォルダーを開き、REAPERを終了してからパッケージ内の次のフォルダーをコピーします。

| コピーする場所 | 内容 |
| --- | --- |
| `UserPlugins/reaper_reamier.dll` または `.so` | REAPER拡張 |
| `UserPlugins/FX/ReaMier.clap` | Master用Video Bridgeと音声遮断用の内部FX |
| `Effects/ReaMier/` | Envelopeを提供するJSFX |
| `UserPlugins/ReaMier/normalize_media.py` | 素材準備ツール |
| `UserPlugins/ReaMier/runtime/` | Windows用のMLT・FFmpegランタイム |

`CLAP_PATH`の設定は不要です。再起動後、Actionsで`ReaMier:`を検索します。Windowsのパッケージに含まれる`DependencySources`とライセンス文書も保管してください。

WindowsのMLT module loaderにはパス文字列の制約が残っています。ASCIIの短縮パスを取得できない非ASCIIのインストール先では、読込時に明示的なエラーになります。その場合はASCIIのパスへ配置したportable REAPERを使用してください。

Pythonを通常の検索パスから起動できない場合は、REAPER起動時の環境変数`REAMIER_PYTHON`に実行ファイルを指定します。FFmpegとffprobeを明示する場合は`REAMIER_FFMPEG`と`REAMIER_FFPROBE`を使います。

素材準備用の実行ファイルは、明示指定、REAPERのインストール先・リソースフォルダーの`UserPlugins`、同梱ランタイム、`PATH`の順で探します。二つの実行ファイルと主要ライブラリのバージョンを検査します。明示指定が壊れている場合は、その誤りを報告します。

WindowsのMLTデコードでは、REAPER内に既に読み込まれたFFmpegのDLL群を、ABI major・最低バージョン・配置・ビルド構成が合う場合に再利用します。まだ読み込まれていない場合も、REAPERの関連フォルダーに互換なDLL群があれば優先します。必要な六つのライブラリがそろわない場合や互換性がない場合まで、共有を保証するものではありません。同名の非互換DLLが既に読み込まれている場合は起動エラーにします。使用元と各ライブラリのバージョンは診断APIで確認できます。

`ffmpeg`／`ffprobe`が見つからない場合も拡張は起動します。Video用の素材準備は利用できませんが、Sound側はREAPER標準のデコードを使えます。独立したVideo描画をREAPERのデコーダへ切り替える機能はありません。公開SDKの確認範囲では、任意の動画ファイルと時刻を指定してフレームを取り出すAPIを確認できていません。

## 合成処理の選択

`ReaMier: Set rendering backend (auto, cpu, gpu)`で選択します。設定はREAPERの環境設定として保存されます。起動時の環境変数`REAMIER_RENDERER`でも指定でき、環境変数を優先します。

| 設定 | 動作 |
| --- | --- |
| `auto`（既定） | ハードウェアVulkan → ソフトウェアVulkan → Slang CPU（Experimental）の順に同じフレームを再試行します。失敗した経路はレンダラーを作り直すまで再試行しません。 |
| `cpu` | Slang CPU（Experimental）で合成します。 |
| `gpu` | Vulkan合成を試みます。GPUの初期化や描画に失敗した場合は、同じフレームをCPUで描き直して理由を記録します。 |

CPUとVulkanは、素材の配置、Opacity、Brightness、Transform、レイヤー合成、マスク、ディゾルブ、作業色空間の変換に共通のSlangコードを使います。MLT 7.43のplacebo.renderが公開するVulkanデバイスを優先し、共有できない場合はReaMierがデバイスを作成します。REAPERへの出力はCPU上のRGBA画像で渡します。

環境変数 `REAMIER_RENDERER=software` でCPU上のVulkan実装を選べます。Windows x64 版には Khronos Vulkan Loader と Lavapipe を同梱しています。Windows への Vulkan のインストールは不要です。同梱 DLL は ReaMier 専用の Vulkan インスタンスで読み込みます。Linux では Mesa の Vulkan ドライバーを別途インストールしてください。OCIOのGPU変換にはglslangが必要です。対応する1D・3D LUTの組み合わせや行列変換はGPUで処理し、未対応の変換はCPU経路を使います。

### 再生とプレビューキャッシュ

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

### REAPERでの一括書き出し（実験的）

プロジェクトに単一ファイルのレンダー設定を保存し、未作成の出力先を指定します。

```sh
python tools/render_project.py shot.rpp /tmp/shot.mp4 --backend software
```

このコマンドはREAPERを別インスタンスで起動します。第2引数は保存済みの出力先と一致する必要があります。実行ファイルを指定する場合は `--reaper` を使います。プラグインのダイアログなどで操作が必要になる場合があります。

実際の処理経路は`ReaMier_GetRenderDiagnostics()`で確認できます。`gpu_shared_device` と `gpu_timeline` が両方とも `true` なら、MLT と共有する Vulkan デバイスで ReaMier 専用の Timeline Semaphore を使っています。機能の有効化を確認できない場合やセマフォを作成できない場合は、フェンスで同期します。

`gpu_fused` は直近のGPU描画で融合により省いたDispatchの数、`gpu_specialized` はエフェクトの並びに合わせた専用パイプラインを使ったDispatchの数です。専用版の準備中も汎用版で融合します。キャッシュの保存先はWindowsでは `%LOCALAPPDATA%/ReaMier/kernels`、Linuxでは `$XDG_CACHE_HOME/reamier/kernels`（既定は `~/.cache/reamier/kernels`）です。`REAMIER_KERNEL_CACHE` に絶対パスを指定すると保存先を変更でき、空文字にするとディスクへの保存を停止します。

GPUの障害を検出した後は同じRendererで再試行を繰り返しません。GPUを再試行するときは、いったん`cpu`に切り替えてから`auto`または`gpu`に戻します。ソフトウェアVulkanは通常の自動選択から除外しており、試験で使うときだけ`gpu`と`REAMIER_GPU_ALLOW_SOFTWARE=1`を指定します。

## 基本操作

1. REAPERのProject Settingsでフレームレートを設定します。解像度は`ReaMier: Set project video dimensions`でも指定できます。Native Video Processorを併用するときも、プロジェクトの幅と高さを明示してください。
2. `ReaMier: Create Video track`でVideoトラックを作るか、選択したトラックに`ReaMier: Set selected tracks to Video`を実行します。
3. 動画アイテムをVideoトラックへ移動します。初回はVideo用素材の準備が始まります。状態は`ReaMier: Show video preparation status`で確認できます。
4. VideoアイテムまたはVideoトラックを選択し、`Show Effect Controls` を開きます。TransformとOpacityの初期値を変更するとFXが追加されます。従来の画面は `Show native FX Chain` で開けます。
5. 書き出しには`ReaMier: Prepare video and open Render`を使います。通常のRenderを開く操作でも準備処理が入ります。準備中は編集を続けられ、`Cancel pending render preparation`でダイアログを開く予約を取り消せます。

VideoのSoloは`Toggle independent Video solo on selected tracks`で切り替えます。Videoトラックでnative Soloを押した場合も映像側のSoloへ反映し、音声グラフのSoloは解除します。そのためnativeのSoloボタンは点灯を保持しません。全トラックの映像Soloを解除するには`Clear all Video solos`を使います。

抽出した音声ファイルには元映像への参照が残っていない場合があります。その場合は`Associate original video with selected items`で元映像を選び、「音声ソースの0秒が元映像の何秒に対応するか」を入力します。全体を抽出した場合の既定値は0秒です。部分抽出した素材では対応する元映像の時刻を指定してください。

元映像の指定を取り消すには、対象アイテムを選択して`Clear original video association for selected items`を実行します。アクティブなTakeの関連付けを解除します。Sound側の映像を背景に重ねるかどうかは`Toggle Sound video background`でプロジェクトごとに切り替えます。VideoトラックがなくなるとSound側の映像を表示します。

Video用の派生素材はFFV1/BGRAで保存し、REAPERのリソースフォルダー内の`ReaMier/media`へキャッシュします。元ファイルとは別のディスク容量を使います。キャッシュを手動で削除するときはREAPERを終了してください。次回の準備時に原本から再生成します。破損を検出したキャッシュは名前に`.damaged-`を付けて退避し、再生成します。退避分は自動削除しません。原本や動作環境を直した後は`Refresh video`で素材の読み込みとGPUの初期化をやり直せます。

## Effect Controls

選択中の先頭のTakeを優先し、アイテム未選択時は選択トラックのReaMier FXを表示します。数値をクリックして編集し、`+ K` と `- K` でカーソル位置のキーを追加・削除します。左右の矢印は前後のキーに移動します。Automation Itemの編集はArrangeで行います。

FX見出しの左端を別の見出しにドラッグすると順序を変えられます。Optionsから複製や削除、同じ種類のFXへの値のコピーができます。値のコピーにはEnvelopeを含みません。既存FXの順序は保持されるため、初期プロパティを初めて変更すると末尾に追加されます。

## 調整レイヤーの使い方

1. 対象のVideoアイテムを選択して `ReaMier: Create Adjustment Layer` を実行します。選択した最上段のVideoトラックの上に調整アイテムができます。時間選択があればその範囲を使います。選択アイテムがなければ選択中のVideoトラックを使い、時間指定もなければ編集カーソルから5秒間に設定します。
2. 調整アイテムを選択した状態で `Add Brightness to selected items or tracks` を実行し、Take FXのGainを変更します。フォルダー内の下層と同一トラックで背面にある映像に作用します。Soundの背景は処理対象外です。
3. アイテムの音量を0〜100%の適用強度として使います。フェードと掛け合わせて調整し、Muteで効果を止められます。調整アイテム同士が重なる場合は背面から順に処理します。
4. `Add Adjustment mask Transform` を実行すると、画面サイズの長方形を移動、回転、拡縮して適用範囲を指定できます。`Add Transform` は映像自体を変形します。
5. `Toggle Adjustment Layer` で生成した調整アイテムの処理を一時停止できます。既存の動画では、元のTakeを保持したまま調整用に切り替え、もう一度実行すると動画に戻ります。

## レイヤーの管理

- `Create Solid` で白い平面を追加し、`Set Solid color` でRGBの16進数6桁を指定します。
- `Create Null and parent selected items` で共通のTransformを作成します。`Set parent` は単独のNullを優先し、ほかの場合はトラック順の先頭を親にします。設定と解除は編集カーソル時点の見た目を保ちます。補正を加えない場合は `without compensation` を使います。
- `Pre-compose selected items` は同一プロジェクト内の選択アイテムをまとめ、元の範囲に参照アイテムを追加します。元のアイテムはその位置で編集できます。`Select composition contents` で選択し、`Reverse composition` で参照側の再生方向を切り替えます。参照を複製すると内容を共有します。
- 展開には `Uncompose selected item` を使います。参照が1個で、元の位置・長さ・速度・順方向かつTake FXがない状態で実行します。参照アイテムを削除した場合はUndoで復元してください。
- 生成アイテムは空のMIDI Takeに種類を保存します。Vulkan合成が有効なら、調整マスク、Videoフォルダー、入れ子のコンポジションもGPUで合成します。テクスチャの上限を超えた場合はCPUで再試行します。

## Projectパネルで素材とコンポジションを整理する

Action Listで `ReaMier: Show Project panel` を実行します。初回は独立したウィンドウで開きます。`Dock` でREAPERにドッキングし、`Float` で切り離せます。

- 素材ファイルをパネルにドロップするか、`Import` で読み込みます。元のファイルは移動しません。素材のパスはRootのRPPに保存します。
- `+ Folder` でフォルダを作り、項目をフォルダにドラッグして整理します。上部の `Project` にドロップすると最上位に戻ります。フォルダをダブルクリックすると中に入れます。
- 左端の色をクリックするとラベルを選べます。右クリックで名前を変更できます。`Sort` で名前、ラベル、長さ、使用回数の順に並べ替えます。`Find` は全フォルダを検索します。
- 素材やコンポジションをArrangeのVideoトラックにドロップして配置します。編集カーソルの位置に置くには右クリックで `Insert at cursor` を選びます。
- コンポジションを複数箇所に置くと内容を共有します。循環参照が生じる配置はパネルが拒否します。特定の参照だけを独立させるには、参照アイテムを選んで `Make selected composition unique` を実行します。入れ子の内容も複製します。

Ctrlを押しながら複数の行を選ぶと、一括でフォルダ移動や色指定ができます。使用数はRoot内の同一パスの素材を使うアイテム数です。別Takeに同じ素材があっても1件として数えます。関連付けた外部映像は含みません。登録パスの変更は以後の配置にだけ反映されます。

### 映像と音声の配置

RootでVideoとSoundのトラックを選択して素材を右クリックします。`Insert linked Video + Sound` は同じ位置に2つのアイテムを配置し、REAPERのアイテムグループを設定します。連動編集にはREAPERのグループ編集を有効にしてください。`Insert native Sound` はSound側だけに配置します。音声のみを抽出する処理は行いません。

A/Vメニューで選択した2アイテムのリンク、解除、同期ずれ表示、Soundの位置合わせができます。同期は同じ素材で速度が等しく、ストレッチマーカーがない場合に使用します。ループや逆再生、Sectionを使った編集では同期点を目視確認してください。

### プレビュー用プロキシ

Videoアイテム1つを選び、A/Vメニューから `Attach preview proxy` を実行します。正規化後のFPS、開始時刻、長さ、フレーム数、縦横比の一致を確認できた場合に使います。原本が必要です。Statusで有効なプロキシ数を確認できます。オフラインレンダーは原本の映像を使います。プロキシの自動生成は行いません。

### コンポジションのプロキシとFeedback

Rootでコンポジションを1つ選び、再生を止めて `Pre-render selected composition proxy` を実行します。`1` は原寸、`2` と `4` は幅と高さをそれぞれ半分、4分の1に縮小します。書き出しでも原寸のプロキシを使うには `M` を指定してください。サブフレームの書き出しでは元のコンポジションを評価します。

同じコンポジションを参照するアイテムは作成時の映像を共有します。編集を反映するには作り直すか、`Toggle selected composition proxy` で無効にします。FP16とFP32は表示変換前のRGBAをOpenEXR連番に保存します。保存先はREAPERのリソースフォルダー内の `ReaMier/CompositionProxies` です。手動で作成したプロキシはDisk MiBの上限に含みません。

`Set feedback decay on selected Video items` で前の結果を混ぜる割合を0〜1で指定します。0で解除し、1では先頭の映像を保持します。Disk MiBを設定すると、条件の一致する途中結果を `ReaMier/Feedback` から再利用できます。プレビューと書き出しの履歴は別に管理します。

## コンポジションを別タブで編集する

パネルのコンポジションをダブルクリックするか、参照アイテムを選んで `Open composition in editing tab` を実行します。どの参照から開いても同じ編集タブに移ります。

VideoトラックのアイテムやTake FXを編集すると、最上位のプロジェクト（Root）に自動で反映されます。`Return to parent (sync pending edits)` で開いた元のタブに戻れます。同期が済んだ編集タブは、個別に保存せずに閉じられます。

どの階層でも、REAPERの標準の保存操作（既定はCtrl+S）で、開いている編集タブの変更をまとめてRootのRPPに保存します。保存後も編集中のタブに留まります。初回はRootの保存先を指定します。「名前を付けて保存」や独自の保存スクリプトは対象外です。

トラックFX、フォルダ構成、トラックの順番や音声はRootで編集してください。同じ内容をRoot側でも変更して競合した場合は同期と保存を中止します。編集タブを閉じずに変更内容を確認してください。Rootを閉じる前に、編集タブの作業を終えて保存してください。

## 親を変えても表示位置を保つ

- `Set parent and keep world transform` は、選択中のNullが1個ならそのNullを親にします。それ以外はトラック順で最初の選択アイテムを親にします。表示を維持する時刻に編集カーソルを置いて実行してください。
- `Clear parent and keep world transform` は、編集カーソル位置の見た目を保って親を解除します。
- `Bake parent transform to frame keys` は、親の動きをプロジェクトの各フレームで評価し、子に行列のキーを保存して親を解除します。キーはRPPのアイテム拡張情報に保存し、フレーム間は係数を線形補間します。標準のEnvelopeエディターで直接編集する用途には対応していません。1アイテムあたりの上限は20万フレームです。
- `Reset parent offset and baked keys` で位置補正とBakeしたキーを消せます。

## 現在の範囲と制約

Videoトラック上で元映像を指定していない音声ファイルとMIDIは、映像の合成から外します。音を鳴らす場合はSoundへ移してください。準備中の素材や読み込めない動画があっても、ほかの映像はプレビューできます。必要な動画が見つからないときは書き出し準備を止めます。`Show video preparation status`でファイル名を確認し、参照先を直すか、不要なアイテムをミュートしてください。

10bit素材、非正方画素、回転情報付きの動画、インターレース映像を、正方画素の8bit SDRプログレッシブ映像に変換します。BT.601などの色指定はBT.709に変換します。PQとHLGのHDR映像にはトーンマッピングを適用します。HDRのままの書き出し、ICC管理、リニアライト合成には対応していません。

ストレッチマーカーの位置と区間の速度変化を映像の再生時刻に反映します。PNGとJPEGの静止画はアイテム全体に表示します。複数フレームのGIF・APNGではファイル内のループ回数を解釈しません。

CPU合成の上限は各辺4,096ピクセル、合計4,096×2,304ピクセルです。Vulkanで横帯に分割できる構成では、各辺8,192ピクセル、合計8,192×4,608ピクセルまでの出力を受け付けます。素材のデコード上限は変わりません。外部エフェクト、OCIOなどを使う構成には通常の上限が適用されます。CPUの上限を超える出力ではGPU障害時にCPUで再試行できません。

Vulkanの中間バッファはコンポジションの精度に合わせます。メモリが不足すると、利用可能なシステムメモリのヒープを試し、分割できる場合は横帯の高さを半分にして再試行します。元画像、最終出力、エフェクトの作業領域も必要になるため、すべてのプロジェクトが収まる保証はありません。

オフライン出力では条件を満たす場合に次の1フレームを先読みします。診断情報の `ahead_hits` は先読みの再利用回数です。`gpu_node_hits` は同じ時刻と範囲のプリコンポを再利用した回数、`gpu_retries` は分割の再試行回数を示します。

プロジェクトと異なるFPSでも書き出せます。フレームの間にある時刻のEnvelope値は線形補間します。出力FPSを上げても、変換済み素材のコマ数は増えません。レンダー中に発生したデコードエラーをREAPERの出力ファイル作成そのものへ取り消しとして伝えるAPIは、この実装では使用していません。書き出し後にエラーが報告された出力は完成品として扱わないでください。

Videoトラックは音声を出さない構成になるため、Soundトラックの親フォルダーには使用しないでください。Video用として退避する音声ルーティングには、通常出力、Send、録音監視、Soloが含まれます。

Track FXはそのトラック内の映像に作用します。Videoフォルダーの親のFXは子の合成結果に作用します。アイテム端のFadeはREAPER 7.81以降の曲率とS字の設定から近似します。形を細かく調整する場合はOpacityのEnvelopeを使ってください。

初版のパラメータ制御はReaMierの固定パラメータとnative Envelopeを対象とします。音声依存のLFO・Audio Control Signal・パラメータリンク、native FXのWet／Delta、BypassのEnvelope、FX Container内の映像エフェクトは未対応です。独自のQMLパネルもまだ含めていません。

MasterのVideo BridgeとVideoトラック末尾のAudio Gateは内部処理用です。書き出し時のVideo BridgeはMasterの末尾に一つ、直列、Wet 100%、オンラインの状態を使います。重複、誤った配置、未対応のContainer構成は準備時に検出します。

## ソースからビルド

Linuxの例です。

```bash
sudo apt-get install ninja-build libmlt-dev libmlt-data ffmpeg libopenexr-dev libopencolorio-dev libvulkan-dev glslang-tools glslang-dev spirv-tools mesa-vulkan-drivers
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
cmake --install build --prefix build/package
```

WindowsではPowerShell 7でVisual Studio 2022のx64開発環境を読み込んで実行します。

```powershell
./tools/build_mlt_windows.ps1 -BuildRoot C:/reamier-deps
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DMLT_ROOT=C:/reamier-deps/mlt-runtime -DMLT_DEPENDENCY_INCLUDE_DIR=C:/reamier-deps/mlt-runtime/include
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
./tools/package_windows.ps1 -BuildDirectory build -DependencyRoot C:/reamier-deps
```

MLT・FFmpegを使わず、編集モデルとCLAPだけをビルドする場合は`-DREAMIER_BUILD_RENDERER=OFF -DREAMIER_BUILD_HOST=OFF`を指定できます。

レンダラーのビルドにはPython 3.9以降とSlang 2026.24.2が必要です。WindowsとLinuxのx64環境では、初回のCMake構成時にSlang SDKを取得し、SHA-256を照合します。手元のSDKを使う場合は `-DREAMIER_SLANG_ROOT=展開先` を指定します。利用時にSlang SDKをインストールする必要はありません。

GPU合成は既定でビルドします。CPUだけの構成にする場合は`-DREAMIER_BUILD_GPU=OFF`を指定します。GPU対応ビルドにはVulkan開発用ヘッダーとローダーが必要です。Windowsでは `./tools/build_loader.ps1 -Root C:\\build\\vk` を実行し、`VULKAN_SDK` に生成した `sdk`、`REAMIER_VK_PRIVATE` に `private` の絶対パスを指定します。

## 開発資料

- [アーキテクチャと保存の方針](docs/architecture.md)
- [試験の説明](docs/testing.md)
- [CI/CDと配布](docs/ci-cd.md)
- [依存ソフトウェアの通知](THIRD_PARTY_NOTICES.md)

パラメータの識別子やJSFXファイル名は保存互換性に関わります。効果の意味を変更するときは、既存のパラメータ枠を転用せず、新しいバージョンの効果として追加します。


## Time Remap

Videoアイテムまたはプリコンポを選択し、Effect Controlsの「+ Remap」で映像の参照時刻を編集できます。Source Time (s) は素材先頭または子コンポ先頭からの秒数です。隣接キーの値を下げると逆再生、同じ値を直線で結ぶと静止します。音声は変化しません。

「+ Remap」を初めて実行すると、現在のテイクの再生速度、開始オフセット、ストレッチマーカー、逆再生、ループ、Sectionの原点補正を初期キーに投影します。既存のTime Remapを開いてもキーは上書きしません。直線区間は可能な限り端点とマーカーだけで表現し、曲線やループで必要な場合は現在のプロジェクトフレームレートのサンプルキーを追加します。変換時のフレーム時刻を保持する設計ですが、フレーム間や後からフレームレートを変更した場合には曲線・ループの補間が元の写像と異なることがあります。

元のストレッチマーカーや再生速度は変更しません。Time Remapをオフにすると元の時間写像に戻ります。ストレッチマーカーはループ適用前の素材時刻がテイクの向きに沿っているか検査します。Source Timeの範囲は0〜86400秒で、1テイクに200002キーまで生成できます。範囲やキー数を超える場合は変換を中止します。

拡張本体と一緒にEffects/ReaMierのJSFXも更新してください。REAPER実機でのキー操作、Undo、RPP再読込は未確認です。既存プロジェクトはコピーでお試しください。
