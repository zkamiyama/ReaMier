# インストール

## 必要な環境

| 項目 | 条件 |
| --- | --- |
| REAPER | 64bit。実機試験に使用しているバージョンは7.86です。 |
| Windows | x64、MSVC ABIでビルド。MLT・FFmpegの専用ランタイムを同梱する構成です。Visual C++のx64ランタイムが必要です。 |
| Linux | x64。MLT 7の開発・実行環境、FFmpeg、ffprobeを使用します。CIはUbuntu 24.04です。 |
| 素材準備用FFmpeg | `ffmpeg`と`ffprobe`の同じ構成の組。FFmpeg 6以降を対象とします。REAPERが使うデコード用ライブラリとは別に検出します。 |
| GPU（任意） | Vulkan Computeを使用します。Windows x64版には専用Vulkanローダーを同梱します。GPUを使えない環境ではCPU合成を使用します。 |
| Python | Python 3.10以降。素材の準備処理が使用します。REAPER本体のReaScript Python設定は不要です。 |

macOS向けの配布と実機試験はまだ用意していません。Windowsのビルド試験と、Windows上のREAPER実機試験は別に扱っています。最新の実行結果は[Actions](https://github.com/zkamiyama/ReaMier/actions)と[試験の説明](testing.md)を参照してください。

Sound側の映像と最終的な書き出しにはREAPER標準の動画機能を使います。REAPER側でも、使用する素材のデコードと出力形式が利用できる環境が必要です。

## Windowsインストーラー

配布ページに `ReaMier-windows-x64-setup.exe` のある版では、これを実行してインストール・更新できます。REAPERを一度起動しておき、保存して終了してからセットアップを進めてください。通常はユーザーの `%APPDATA%\REAPER` が選ばれます。ポータブル版は REAPER の Options → Show REAPER resource path in explorer/finder に出るフォルダーを指定します（`reaper.ini` が必要です）。管理者権限を要求せず、実行中の REAPER を閉じたり、WindowsにVulkanやPythonを導入したりしません。

拡張、専用ランタイム、JSFXを一緒に更新します。REAPERの設定やプロジェクトは変更せず、配布ライセンスと対応ソースの入手先 `DISTRIBUTION-SOURCES.md` はリソースフォルダー内の `ReaMier/Distribution` に置きます。ソースアーカイブはインストールしません。ZIPでの手動導入も引き続き可能です。

## ZIPで手動インストール

REAPER の Options → Show REAPER resource path in explorer/finder でリソースフォルダーを開き、REAPER を終了します。配布版の `UserPlugins` と `Effects` をフォルダーごと同じ名前のフォルダーに統合してください。Lua スクリプトやランタイムも一緒に更新します。主なファイルを以下に示します。

| コピーする場所 | 内容 |
| --- | --- |
| `UserPlugins/reaper_reamier.dll` または `.so` | REAPER拡張 |
| `UserPlugins/FX/ReaMier.clap` | Master用Video Bridgeと音声遮断用の内部FX |
| `Effects/ReaMier/` | Envelopeを提供するJSFX |
| `UserPlugins/ReaMier/normalize_media.py` | 素材準備ツール |
| `UserPlugins/ReaMier/runtime/` | Windows用のMLT・FFmpegランタイム |

`CLAP_PATH`の設定は不要です。再起動後、Actionsで`ReaMier:`を検索します。ライセンス文書と `DISTRIBUTION-SOURCES.md` も保管してください。対応ソースが必要な場合は同じReleaseにある `ReaMier-source.tar.gz` とOS別の `ReaMier-*-x64-dependency-sources.zip` を入手できます。ランタイムの動作に、これらのソースアーカイブは不要です。

WindowsのMLT module loaderにはパス文字列の制約が残っています。ASCIIの短縮パスを取得できない非ASCIIのインストール先では、読込時に明示的なエラーになります。その場合はASCIIのパスへ配置したportable REAPERを使用してください。

Pythonを通常の検索パスから起動できない場合は、REAPER起動時の環境変数`REAMIER_PYTHON`に実行ファイルを指定します。FFmpegとffprobeを明示する場合は`REAMIER_FFMPEG`と`REAMIER_FFPROBE`を使います。

素材準備用の実行ファイルは、明示指定、REAPERのインストール先・リソースフォルダーの`UserPlugins`、同梱ランタイム、`PATH`の順で探します。二つの実行ファイルと主要ライブラリのバージョンを検査します。明示指定が壊れている場合は、その誤りを報告します。

WindowsのMLTデコードでは、REAPER内に既に読み込まれたFFmpegのDLL群を、ABI major・最低バージョン・配置・ビルド構成が合う場合に再利用します。まだ読み込まれていない場合も、REAPERの関連フォルダーに互換なDLL群があれば優先します。必要な六つのライブラリがそろわない場合や互換性がない場合まで、共有を保証するものではありません。同名の非互換DLLが既に読み込まれている場合は起動エラーにします。使用元と各ライブラリのバージョンは診断APIで確認できます。

`ffmpeg`／`ffprobe`が見つからない場合も拡張は起動します。Video用の素材準備は利用できませんが、Sound側はREAPER標準のデコードを使えます。独立したVideo描画をREAPERのデコーダへ切り替える機能はありません。公開SDKの確認範囲では、任意の動画ファイルと時刻を指定してフレームを取り出すAPIを確認できていません。
