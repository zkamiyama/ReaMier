# ワークスペースと Viewer

REAPER のメニューバーから **ReaMier → Workspace → Video** を選ぶと、映像編集用の表示を開けます。合成編集は **Compositing**、音声編集は **Audio** を選びます。パネルの表示や Viewer の固定・ドッキングは **ReaMier → Panels** にあります。

トラックの左側を右クリックし、**ReaMier → Create** から Video Track、Solid、Adjustment Layer、Null を追加できます。新規映像トラックは **ReaMier → Create → Video Track** か、Video／Compositing ワークスペースの **+ Video Track** から作成します。MP4などをそのトラックにドロップし、アイテムのある位置に編集カーソルを置いてください。既存トラックを Video に変換すると元の音声のルーティングは一時退避されます。音声を残したい場合は、音源を別の Sound トラックに置きます。

メニューバーへの追加が利用できない場合は **Extensions → ReaMier** を開きます。カスタマイズしたメニューに項目が見つからない場合は、Action List で `ReaMier: Workspace` または `ReaMier: Create Video track` を検索できます。

## 数値を直接操作する

Effect Controls の数値をクリックしてその場で入力します。Enter で確定し、Esc で取り消します。左右のドラッグでも値を調整でき、Shift は高速、Ctrl は精密調整です。編集中のタブを Viewer に表示している場合、ドラッグ中の値を映像で確認できます。マウスを離すと確定します。一度の確定が一つの Undo 操作になり、確定しない限りプロジェクトは変更しません。公開済みの Envelope は従来どおり Arrange で編集します。

## Viewer の Action List コマンド

- Viewer を表示するには `ReaMier: Show workspace Viewer` を実行します。
- パネルをドッキングしたり独立したウィンドウに戻したりするには `ReaMier: Dock or float Viewer` を使います。
- 別のコンポジションを編集しながら同じ映像を確認するには、表示を固定したいタブで `ReaMier: Toggle Viewer Lock` を実行します。もう一度実行すると解除します。
