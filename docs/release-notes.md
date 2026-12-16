# ReaMier v0.7.0

## OpenFX

Videoアイテムを選択し、REAPERのアクション一覧から「ReaMier: Choose or remove OpenFX filter on selected Video takes」を実行してください。表示された番号を入力すると、選択した各テイクの末尾にフィルターを1つ適用します。別の番号で置き換え、0で解除できます。選択はテイクに保存します。

Windows版はMLT 7.42のOpenFXモジュールを同梱します。LinuxではOpenFX対応のMLTが必要です。標準のプラグインフォルダーと環境変数 `OFX_PLUGIN_PATH` が検出対象です。プラグインを追加したらREAPERを再起動してください。プラグインはREAPERのプロセス内で読み込まれます。信頼できるものだけをインストールしてください。

OpenFXはCPUで処理します。今回はフィルターの初期値を使います。プラグイン独自の画面、パラメーター編集、GPU専用プラグインには対応していません。

## レンダリング

- プリコンポジションやフォルダーの描画にMLTのTractorを使います。解像度、フレームレート、描画するトラック数が同じなら、空いているTractorを再利用します。
- MLT 7.42では、速度変更とTime Remapの素材フレームをReaMierで決め、MLTのtimeremapリンクから取得します。CPUでの明るさ、不透明度エフェクト、ディゾルブには標準のbrightnessとlumaを使います。調整レイヤーの明るさと不透明度はfx_cutを通します。
- 親子付け、マスク、座標変換、レイヤーの重ね合わせ、OpenGLの画素処理はReaMierが担当します。古いMLTでは従来のCPU処理も使います。

REAPER実機でのUndo、RPPの保存と再読込、市販OpenFXプラグインとの互換性、実GPUでの再生性能は未確認です。
