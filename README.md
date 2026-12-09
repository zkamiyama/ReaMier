# ReaMier

ReaMierはREAPERのArrangeとEnvelopeを使って映像を編集する拡張です。映像を独立して編集するVideoトラックと、REAPER標準の音声・映像を扱うSoundトラックを組み合わせます。Sound側の映像はVideo側の透明な部分を通して最背面に表示できます。

現在はv0.1の開発段階です。独自のタイムラインやグラフエディターは持たず、アイテムの移動・トリム・分割、FXの並べ替え、Envelopeの編集にはREAPERの操作を使います。独自コードのライセンスは[Unlicense](LICENSE)です。依存ライブラリにはそれぞれのライセンスが適用されます。

## できること

| 操作 | ReaMierの扱い |
| --- | --- |
| アイテムをVideoトラックへ移動 | 映像を独立して評価します。元の音声用Mute・Gain・Fadeとnative FXを退避します。 |
| アイテムをSoundへ戻す | 元のソースと退避した音声状態を復元します。 |
| FXを追加・並べ替え・削除 | エフェクトごとに独立したJSFXを使い、native EnvelopeとFXの対応を保ちます。 |
| 不透明度・位置・拡大縮小・回転・明るさ | ReaMierのTake／Track FXのパラメータとEnvelopeで編集します。 |
| 同じトラックで2つのアイテムを重ねる | 通常の重なりには線形クロスディゾルブを作ります。3つ以上の重なりでは既存の遷移を保ち、新たな遷移を推測しません。 |
| Videoトラックを重ねる | Arrange上で上にあるVideoトラックを前面に合成します。隙間は透明です。 |
| VFR素材を使用 | Video用のCFR素材を生成します。Soundが参照する原本は変更しません。 |
| PNG・JPEGの静止画を配置 | 1枚の画像をItem全体に保持します。PNGのアルファも保持します。 |
| 抽出した音声を映像編集に利用 | 元映像と音声ソースの開始時刻の対応を指定し、同じアイテムから映像を参照できます。 |
| 書き出し | 素材とEnvelopeの準備後、REAPER標準のMasterレンダーへ映像を渡します。 |

映像と音声を同期したまま編集する場合は、Soundトラック上でREAPER標準の動画アイテムを使います。Videoへの移動時に、Sound用の相方を自動で作る処理はありません。

## 必要な環境

| 項目 | 条件 |
| --- | --- |
| REAPER | 64bit。実機試験に使用しているバージョンは7.86です。 |
| Windows | x64、MSVC ABIでビルド。MLT・FFmpegの専用ランタイムを同梱する構成です。Visual C++のx64ランタイムが必要です。 |
| Linux | x64。MLT 7の開発・実行環境、FFmpeg、ffprobeを使用します。CIはUbuntu 24.04です。 |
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

Pythonを通常の検索パスから起動できない場合は、REAPER起動時の環境変数`REAMIER_PYTHON`に実行ファイルを指定します。FFmpegとffprobeを明示する場合は`REAMIER_FFMPEG`と`REAMIER_FFPROBE`を使います。Windowsでは既定で同梱ランタイム内の実行ファイルを使用します。

## 基本操作

1. REAPERのProject Settingsでフレームレートを設定します。解像度は`ReaMier: Set project video dimensions`でも指定できます。Native Video Processorを併用するときも、プロジェクトの幅と高さを明示してください。
2. `ReaMier: Create Video track`でVideoトラックを作るか、選択したトラックに`ReaMier: Set selected tracks to Video`を実行します。
3. 動画アイテムをVideoトラックへ移動します。初回はVideo用素材の準備が始まります。状態は`ReaMier: Show video preparation status`で確認できます。
4. アイテムまたはVideoトラックを選択し、`Add Opacity`、`Add Transform`、`Add Brightness`を実行します。`Show Effect Controls`でREAPERのFXチェーンを開き、パラメータのEnvelopeを編集します。
5. 書き出しには`ReaMier: Prepare video and open Render`を使います。通常のRenderを開く操作でも準備処理が入ります。準備中は編集を続けられ、`Cancel pending render preparation`でダイアログを開く予約を取り消せます。

VideoのSoloは`Toggle independent Video solo on selected tracks`で切り替えます。Videoトラックでnative Soloを押した場合も映像側のSoloへ反映し、音声グラフのSoloは解除します。そのためnativeのSoloボタンは点灯を保持しません。

抽出した音声ファイルには元映像への参照が残っていない場合があります。その場合は`Associate original video with selected items`で元映像を選び、「音声ソースの0秒が元映像の何秒に対応するか」を入力します。全体を抽出した場合の既定値は0秒です。部分抽出した素材では対応する元映像の時刻を指定してください。

Video用の派生素材はFFV1/BGRAで保存し、REAPERのリソースフォルダー内の`ReaMier/media`へキャッシュします。元ファイルとは別のディスク容量を使います。キャッシュを手動で削除するときはREAPERを終了してください。次回の準備時に原本から再生成します。

## 現在の範囲と制約

映像処理は8bit SDR、正方画素、プログレッシブ素材を対象とします。HDR、広色域、10bit素材、インターレース、回転メタデータを持つ素材は、対応する変換を実装するまで準備時に拒否します。色の変換はFFmpegでデコードしたSDR RGBを基準とし、ICC管理やリニアライト合成は実装していません。

静止画も同じ画素形式・色・回転の制約を受けます。PNGとJPEGは実入力で確認しています。複数フレームのGIF・APNGは専用の回帰試験を行っておらず、ファイル内のループ回数は解釈しません。

キャンバスは各辺4,096ピクセル以下、合計4,096×2,304ピクセル以下です。CPU合成の作業バッファと保持するデコーダー数に上限を設けています。4Kでのリアルタイム再生速度を保証するものではありません。プロキシ、完成フレームのキャッシュ、GPU合成は今後の最適化対象です。

書き出しのFPSはプロジェクトFPSに合わせてください。Envelopeの評価表と異なるFPS、または評価表にない時刻をレンダーが要求すると、診断フレームとエラーを返します。レンダー中に発生したデコードエラーをREAPERの出力ファイル作成そのものへ取り消しとして伝えるAPIは、この実装では使用していません。書き出し後にエラーが報告された出力は完成品として扱わないでください。

Videoトラックは音声を出さない構成になるため、Soundトラックの親フォルダーには使用しないでください。Video用として退避する音声ルーティングには、通常出力、Send、録音監視、Soloが含まれます。

Track FXはそのトラック内の映像に作用します。フォルダー単位の映像グループ合成は含めていません。アイテム端のFadeは線形です。曲線でFadeを編集するときはOpacityのEnvelopeを使います。

初版のパラメータ制御はReaMierの固定パラメータとnative Envelopeを対象とします。音声依存のLFO・Audio Control Signal・パラメータリンク、native FXのWet／Delta、BypassのEnvelope、FX Container内の映像エフェクト、ストレッチマーカー、入れ子のSection Sourceは未対応です。独自のQMLパネルもまだ含めていません。

MasterのVideo BridgeとVideoトラック末尾のAudio Gateは内部処理用です。書き出し時のVideo BridgeはMasterの末尾に一つ、直列、Wet 100%、オンラインの状態を使います。重複、誤った配置、未対応のContainer構成は準備時に検出します。

## ソースからビルド

Linuxの例です。

```bash
sudo apt-get install ninja-build libmlt-dev libmlt-data ffmpeg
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

## 開発資料

- [アーキテクチャと保存の方針](docs/architecture.md)
- [試験の説明](docs/testing.md)
- [CI/CDと配布](docs/ci-cd.md)
- [依存ソフトウェアの通知](THIRD_PARTY_NOTICES.md)

パラメータの識別子やJSFXファイル名は保存互換性に関わります。効果の意味を変更するときは、既存のパラメータ枠を転用せず、新しいバージョンの効果として追加します。
