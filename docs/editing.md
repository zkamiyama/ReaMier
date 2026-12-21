# 映像と音声の編集

映像と音声を同期したまま編集する場合は、Soundトラック上でREAPER標準の動画アイテムを使います。Videoへの移動時に、Sound用の相方を自動で作る処理はありません。

## 基本操作

1. REAPERのProject Settingsでフレームレートを設定します。解像度は`ReaMier: Set project video dimensions`でも指定できます。Native Video Processorを併用するときも、プロジェクトの幅と高さを明示してください。
2. `ReaMier: Create Video track`でVideoトラックを作るか、選択したトラックに`ReaMier: Set selected tracks to Video`を実行します。
3. 動画アイテムをVideoトラックへ移動します。初回はVideo用素材の準備が始まります。状態は`ReaMier: Show video preparation status`で確認できます。
4. VideoアイテムまたはVideoトラックを選択し、`Show Effect Controls` を開きます。[キーフレームの操作](effects.md)を参照してください。従来の画面は `Show native FX Chain` で開けます。
5. 書き出しには`ReaMier: Prepare video and open Render`を使います。通常のRenderを開く操作でも準備処理が入ります。準備中は編集を続けられ、`Cancel pending render preparation`でダイアログを開く予約を取り消せます。

VideoのSoloは`Toggle independent Video solo on selected tracks`で切り替えます。Videoトラックでnative Soloを押した場合も映像側のSoloへ反映し、音声グラフのSoloは解除します。そのためnativeのSoloボタンは点灯を保持しません。全トラックの映像Soloを解除するには`Clear all Video solos`を使います。

抽出した音声ファイルには元映像への参照が残っていない場合があります。その場合は`Associate original video with selected items`で元映像を選び、「音声ソースの0秒が元映像の何秒に対応するか」を入力します。全体を抽出した場合の既定値は0秒です。部分抽出した素材では対応する元映像の時刻を指定してください。

元映像の指定を取り消すには、対象アイテムを選択して`Clear original video association for selected items`を実行します。アクティブなTakeの関連付けを解除します。Sound側の映像を背景に重ねるかどうかは`Toggle Sound video background`でプロジェクトごとに切り替えます。VideoトラックがなくなるとSound側の映像を表示します。

Video用の派生素材はFFV1/BGRAで保存し、REAPERのリソースフォルダー内の`ReaMier/media`へキャッシュします。元ファイルとは別のディスク容量を使います。キャッシュを手動で削除するときはREAPERを終了してください。次回の準備時に原本から再生成します。破損を検出したキャッシュは名前に`.damaged-`を付けて退避し、再生成します。退避分は自動削除しません。原本や動作環境を直した後は`Refresh video`で素材の読み込みとGPUの初期化をやり直せます。
