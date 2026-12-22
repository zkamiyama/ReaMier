# ワークスペースと Viewer

REAPER のメニューバーから **ReaMier → Workspace → Video** を選ぶと、映像編集用の表示を開けます。合成編集は **Compositing**、音声編集は **Audio** を選びます。パネルの表示や Viewer の固定・ドッキングは **ReaMier → Panels** にあります。

トラックの左側を右クリックし、**ReaMier → Create** から Video Track、Solid、Adjustment Layer、Null を追加できます。新規映像トラックは **ReaMier → Create → Video Track** か、Video／Compositing ワークスペースの **+ Video Track** から作成します。MP4などをそのトラックにドロップし、アイテムのある位置に編集カーソルを置いてください。既存トラックを Video に変換すると元の音声のルーティングは一時退避されます。音声を残したい場合は、音源を別の Sound トラックに置きます。

メニューバーへの追加が利用できない場合は **Extensions → ReaMier** を開きます。カスタマイズしたメニューに項目が見つからない場合は、Action List で `ReaMier: Workspace` または `ReaMier: Create Video track` を検索できます。

## パネルの配置を変更する

Video／Compositing の初期配置では、利用できる上側の Docker を Viewer に確保し、Project と Effect Controls を左に置きます。左に空きが一つだけなら同じ Docker のタブで切り替えます。下側には Timeline（コンポジションのタブ列）と Command Log をまとめます。編集するトラック、波形、タイムラインは REAPER の Arrange に残ります。

Docker の初期位置がすべて下側の環境では、Viewer とその他のパネルを二つの Docker にまとめます。それぞれを狭い別々の枠には分割しません。Viewer とは別の下側 Docker がない場合、Command Log は自動表示せず、**ReaMier → Panels → Show Command Log** から開けます。既に保存したパネルの位置や Window Set は優先されます。

After Effects／Premiere に近づけるには、Docker のタブの余白を右クリックして REAPER 側で左または上への固定を選び、**Reset Workspace** で ReaMier の標準配置を適用してください。Docker の辺と大きさ、Arrange の位置は REAPER 側の管理です。ReaMier は既存の Docker を選べますが、Arrange を含む二段組みの分割は作りません。

パネルを移動すると、移動先の Docker とドッキングの状態がワークスペースごとに保存されます。**ReaMier → Workspace → Reset Workspace** または **Timeline → Layout → Reset Workspace** で、現在の配置を初期状態に戻せます。閉じたパネルも開き直します。選択していた Window set との関連付けは解除されますが、REAPER の Window set 自体は残ります。

## 数値を直接操作する

Effect Controls の数値をクリックしてその場で入力します。Enter で確定し、Esc で取り消します。左右のドラッグでも値を調整でき、Shift は高速、Ctrl は精密調整です。編集中のタブを Viewer に表示している場合、ドラッグ中の値を映像で確認できます。マウスを離すと確定します。一度の確定が一つの Undo 操作になり、確定しない限りプロジェクトは変更しません。公開済みの Envelope は従来どおり Arrange で編集します。

## Viewer の Action List コマンド

- Viewer を表示するには `ReaMier: Show workspace Viewer` を実行します。
- パネルをドッキングしたり独立したウィンドウに戻したりするには `ReaMier: Dock or float Viewer` を使います。
- 別のコンポジションを編集しながら同じ映像を確認するには、表示を固定したいタブで `ReaMier: Toggle Viewer Lock` を実行します。もう一度実行すると解除します。

## 更新を確認する

Windows では **ReaMier → Check for Updates...** で公式 GitHub リポジトリの最新安定版を確認します。インストール済みより新しいバージョンのみ対象です。確認操作だけではダウンロードや実行は行いません。利用可能な場合はダウンロードの確認が表示され、GitHub が掲載する SHA-256 を照合した後にだけ実行を選べます。SHA-256 の照合は Windows のコード署名の確認ではありません。

インストーラが開いたらプロジェクトを保存し、REAPER を通常どおり終了してから更新してください。自動で終了したりプロジェクトを変更したりしません。ポータブル版では現在の REAPER リソースフォルダーが引き継がれます。Windows 以外では[公式のリリースページ](https://github.com/zkamiyama/ReaMier/releases)を利用してください。
