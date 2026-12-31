# インストール

**v0.22.0 は旧形式のエフェクトを読み込みません。** 新規プロジェクトで使用してください。以前のインストールを更新するときは、旧 Effects/ReaMier フォルダーを退避してから展開してください。

## 必要な環境

| 項目 | 条件 |
| --- | --- |
| REAPER | 64bit。実機試験に使用しているバージョンは7.86です。 |
| Windows | x64、MSVC ABIでビルド。MLT・FFmpegの専用ランタイムを同梱する構成です。Visual C++のx64ランタイムが必要です。 |
| Linux | x64。MLT 7とビルド時に選択した互換ABIのFFmpegライブラリを使用します。CIはUbuntu 24.04です。通常再生にFFmpeg CLI・ffprobe・Pythonは不要です。 |
| 素材準備用FFmpeg | `ffmpeg`と`ffprobe`の同じ構成の組。FFmpeg 6以降を対象とします。REAPERが使うデコード用ライブラリとは別に検出します。 |
| GPU（任意） | Vulkan Computeを使用します。Windows x64版には専用Vulkanローダーを同梱します。GPUを使えない環境ではCPU合成を使用します。 |
| Python | Python 3.10以降。素材の準備処理が使用します。REAPER本体のReaScript Python設定は不要です。 |

macOS向けの配布と実機試験はまだ用意していません。Windowsのビルド試験と、Windows上のREAPER実機試験は別に扱っています。最新の実行結果は[Actions](https://github.com/zkamiyama/ReaMier/actions)と[試験の説明](testing.md)を参照してください。

Sound側の映像と最終的な書き出しにはREAPER標準の動画機能を使います。REAPER側でも、使用する素材のデコードと出力形式が利用できる環境が必要です。

## Windowsインストーラー

Windows では [最新のセットアップ](https://github.com/zkamiyama/ReaMier/releases/latest/download/ReaMier-windows-x64-setup.exe) でインストール・更新できます。REAPERを一度起動しておき、保存して終了してからセットアップを進めてください。通常はユーザーの `%APPDATA%\REAPER` が選ばれます。ポータブル版は REAPER の Options → Show REAPER resource path in explorer/finder に出るフォルダーを指定します（`reaper.ini` が必要です）。管理者権限を要求せず、実行中の REAPER を閉じたり、WindowsにVulkanやPythonを導入したりしません。

「Prepare the Vulkan cache for Slang effects」を選ぶと、セットアップの最後に、ぼかしなどのエフェクトをこのPCのVulkanドライバーで事前に準備します。初期設定はオフです。準備には最長で約2分かかります。完了したエフェクトから順に保存し、制限時間に達しても保存済みの分は残ります。ドライバーによっては数百MBのディスク容量を使います。準備に失敗してもインストールは完了し、[Viewer が必要に応じて準備します](preview.md#slangエフェクトの準備)。

セットアップは拡張、Bridge、専用ランタイム、JSFX を一緒に更新し、ライセンス文書と配布資料を `ReaMier/Distribution` に置きます。プロジェクトは変更しません。通常のインストールには EXE だけを使います。

### Video のパネルを上段に並べる

通常のセットアップでは「Prepare three unused top docks for Video (backs up reaper.ini, skips existing layouts)」が初期状態でオンです。上段の左から Project、Viewer、Effect Controls の順に並ぶように、未使用の Docker を 3 つ設定します。幅の目安は左から 20%、55%、25% です。上段の高さが未設定なら、画面の高さの約 40% にします。

変更時はリソースフォルダーに元の設定を `reaper.ini.reamier-video.bak` として保存します。上部に Docker がある場合、対象の Docker（12〜14）が使用済みの場合、Video の配置や旧 Compositing の Window set が保存されている場合は、設定を変更しません。バックアップがすでにある場合や、設定ファイルを安全に読み取れない場合も同様です。

サイレントインストールでは、`/TASKS` または `/MERGETASKS` で `videodocks` を明示した場合だけ設定します。ZIP で導入した場合や初期設定を省略した場合も、後から[手動で上段に並べる](workspace.md#パネルの配置を変更する)ことができます。

### 標準ツールバーを登録する

初回は「Add ReaMier to a free REAPER toolbar slot (first setup only)」がオンです。ReaMier のツールバーを REAPER の最初の空き枠に登録します。ワークスペースを切り替えても、このツールバーは自動で開きません。

初回にオフにすると、更新時も REAPER の起動時も自動で登録しません。登録しなくても[コンポジションタブの右クリックメニューとアイコン](workspace.md#タブ列の右クリックメニューとアイコン)を使えます。標準ツールバーは後から[手動で追加](#ツールバーを手動で追加する)できます。

### 依存ライブラリとキャッシュの初期設定

依存ライブラリのソースが必要な場合は、インストール先の `ReaMier/Distribution/docs/release-notes.md` から同じ版の `ReaMier-windows-x64.zip` を取得してください。ZIP 内の `DependencySources/README.txt` にビルド手順があります。旧版が展開した `ReaMier/Distribution/DependencySources` は更新時に削除しません。

Windows のインストーラーは初回に搭載 RAM の 50% を Viewer のディスクキャッシュ上限として計算し、MiB 単位で `ReaMier/viewer-cache-mib.txt` に記録します。再インストール時も記録を保持します。以前に上限を手動で指定した場合や無効にした場合は、その設定が優先されます。[上限と保存先の変更方法](preview.md#再起動後もプレビューを再利用する)を参照してください。

## ZIPで手動インストール

REAPER の Options → Show REAPER resource path in explorer/finder でリソースフォルダーを開き、REAPER を終了します。配布版の `UserPlugins`、`Effects`、`Data` をフォルダーごと同じ名前のフォルダーに統合してください。Lua スクリプトやランタイムも一緒に更新します。主なファイルを以下に示します。

| コピーする場所 | 内容 |
| --- | --- |
| `UserPlugins/reaper_reamier.dll` または `.so` | REAPER拡張 |
| `UserPlugins/FX/ReaMier.clap` | Master用Video Bridgeと音声遮断用の内部FX |
| `Effects/ReaMier/` | 共通の video_control_v1.jsfx 1本 |
| `UserPlugins/ReaMier/normalize_media.py` | 素材準備ツール |
| `UserPlugins/ReaMier/runtime/` | Windows用のMLT・FFmpegランタイム |
| `Data/toolbar_icons/` | REAPER標準ツールバー用のアイコン |

`CLAP_PATH`の設定は不要です。再起動後、Actionsで`ReaMier:`を検索します。Windows ZIP の `DependencySources` はビルド用です。REAPER のフォルダーにコピーする必要はありません。

## ツールバーを手動で追加する

自動追加が有効な場合、REAPER の起動時に ReaMier のツールバーがあるか確認します。未登録の場合や削除した場合は、最初の空き枠に追加します。既存のボタンの並び順は変えません。空き枠がない場合、`reaper-menu.ini` が不正な場合、ReaMier のツールバーが複数ある場合は自動で追加しません。

REAPER を終了し、リソースフォルダーの `UserPlugins/ReaMier` にある `reamier_toolbar.exe`（Windows）または `reamier_toolbar`（Linux）を実行します。空いている最初のツールバーに追加します。REAPER のツールバー設定から `UserPlugins/ReaMier/toolbar/ReaMier.ReaperMenu` を空き枠に読み込むこともできます。

追加後は **ReaMier → Workspace → Show ReaMier toolbar** で[標準ツールバー](workspace.md#標準ツールバーを使う)を開けます。空き枠がない場合も、トラック左側のコントロールパネルを右クリックして `ReaMier` を選ぶか、メニューバーや Action List から操作できます。

## 素材準備とデコードの設定

WindowsのMLT module loaderにはパス文字列の制約が残っています。ASCIIの短縮パスを取得できない非ASCIIのインストール先では、読込時に明示的なエラーになります。その場合はASCIIのパスへ配置したportable REAPERを使用してください。

Pythonを通常の検索パスから起動できない場合は、REAPER起動時の環境変数`REAMIER_PYTHON`に実行ファイルを指定します。FFmpegとffprobeを明示する場合は`REAMIER_FFMPEG`と`REAMIER_FFPROBE`を使います。

素材準備用の実行ファイルは、明示指定、REAPERのインストール先・リソースフォルダーの`UserPlugins`、同梱ランタイム、`PATH`の順で探します。二つの実行ファイルと主要ライブラリのバージョンを検査します。明示指定が壊れている場合は、その誤りを報告します。

WindowsのMLTデコードでは、REAPER内に既に読み込まれたFFmpegのDLL群を、ABI major・最低バージョン・配置・ビルド構成が合う場合に再利用します。まだ読み込まれていない場合も、REAPERの関連フォルダーに互換なDLL群があれば優先します。必要な六つのライブラリがそろわない場合や互換性がない場合まで、共有を保証するものではありません。同名の非互換DLLが既に読み込まれている場合は起動エラーにします。使用元と各ライブラリのバージョンは診断APIで確認できます。

`ffmpeg`／`ffprobe`が見つからない場合も拡張は起動します。Video用の素材準備は利用できませんが、Sound側はREAPER標準のデコードを使えます。独立したVideo描画をREAPERのデコーダへ切り替える機能はありません。公開SDKの確認範囲では、任意の動画ファイルと時刻を指定してフレームを取り出すAPIを確認できていません。
