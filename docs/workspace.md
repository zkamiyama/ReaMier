# ツールバー、ワークスペースと Viewer

REAPER のメニューバーから **ReaMier → Workspace → Video** を選ぶと、映像編集用の表示を開けます。合成編集は **Compositing**、音声編集は **Audio** を選びます。パネルの表示や Viewer の固定・ドッキングは **ReaMier → Panels** にあります。

独立した ReaMier Timeline パネルは廃止しました。映像の編集には REAPER の Arrange を使います。[キャッシュ済みの区間](preview.md#アレンジビューでキャッシュ済みの区間を確認する)は時間ルーラーに表示されます。

## コンポジションの切り替えと Viewer の固定

REAPER のプロジェクトタブは RPP ごとに 1 つです。Windows と Linux では時間ルーラーの上にあるタブで、最上位の Root と[開いているコンポジション](project.md#コンポジションを別タブで編集する)を切り替えます。タブにポインターを置くと左に鍵が現れます。鍵をクリックすると Viewer にそのタブの映像を固定でき、もう一度クリックすると固定が解除されます。

コンポジションの名前を左右にドラッグし、移動先のタブに線が出たら離します。Root は左端に固定されます。並べ替えても、編集中のタブ、Viewer の固定先、Undo と Redo の履歴は変わりません。並び順を残すには、RPP を保存します。

コンポジションタブの色は REAPER のテーマに合わせて変わります。高さは標準のプロジェクトタブに合わせます。プロジェクトタブが非表示のときは、画面の表示倍率を使います。

時間ルーラーを検出できない環境や、表示領域が狭くてタブが見えないときは、ツールバーの `Compositions and Viewer target` を使えます。一覧で編集中のタブにはチェックが付き、Viewer の固定先には `Viewer:` が付きます。名前を選ぶと編集先が切り替わります。

編集中のタブに Viewer を固定するには、同じメニューで `Pin Viewer to active tab` を選びます。固定先のタブで `Unpin Viewer` を選ぶと解除できます。`Close active composition tab` は編集中のコンポジションのタブを閉じます。Root は閉じられません。

## 標準ツールバーを使う

Video または Compositing に切り替えると ReaMier のツールバーが開き、Audio に切り替えると閉じます。対象は名前が `ReaMier` で、ReaMier のボタンがあるツールバーだけです。ボタンの並び順は変えません。再生中や別のプロジェクトでの録音中にワークスペースを切り替えた場合は、停止後にツールバーの表示が変わります。現在のプロジェクトでの録音中や、読み込み・保存・レンダー中はワークスペースを切り替えられません。終了後にもう一度選んでください。

手動で閉じたツールバーは、次に Video または Compositing を選ぶまで閉じたままです。すぐに開くには **ReaMier → Workspace → Show ReaMier toolbar** を選びます。初回設定で自動追加をオフにした場合は、[手動で追加](install.md#ツールバーを手動で追加する)できます。アイコンの配置は REAPER のツールバー設定で変更できます。

映像トラックを作るには、ツールバーの `Create video track` を押します。トラックの左側を右クリックして **ReaMier → Create** を開くと、Video Track、Solid、Adjustment Layer、Null を追加できます。Video トラックに MP4 などをドロップし、アイテムのある位置に編集カーソルを置いてください。既存トラックを Video に変換すると元の音声のルーティングは一時退避されます。音声を残したい場合は、音源を別の Sound トラックに置きます。

メニューバーへの追加が利用できない場合は **Extensions → ReaMier** を開きます。カスタマイズしたメニューに項目が見つからない場合は、Action List で `ReaMier: Workspace` または `ReaMier: Create Video track` を検索できます。

## 文字やボタンの大きさを変える

**ReaMier → Settings → Appearance → UI scale...** で、75〜200の整数を入力します。100でシステムの表示倍率に合わせます。例えば、システムが150%のときに120を入力すると、180%で表示します。合成後の倍率は最大400%です。

変更は開いている Project、Effect Controls、Command Log、Viewer の操作部分に反映され、次回の起動後も有効です。標準ツールバー、プロジェクトタブ、コンポジションタブの大きさ、映像のズーム、書き出し解像度は変わりません。パネルが狭くて操作が隠れるときは、Docker の幅や高さを広げてください。

## パネルの配置を変更する

ツールバーの `Workspace layout` または **ReaMier → Workspace → Layout...** から、標準の配置（Built-in）か、REAPER に保存した Window set 01〜03 を選べます。ワークスペースごとに選択を記憶します。Window set を使う場合、Command Log は自動では開きません。

標準の配置では、初回に Project、Effect Controls、Viewer を自動でドッキングします。Video では Project を左、Effect Controls を右に置きます。Compositing では左右が入れ替わります。

希望の位置に Docker がない場合は、別の位置にある Docker を使います。空きが足りないときはタブで切り替えてください。Docker の位置と大きさは REAPER 側で管理します。

パネルを移動すると、移動先の Docker とドッキングの状態がワークスペースごとに保存されます。Video または Compositing で **ReaMier → Workspace → Reset Workspace** を選ぶと、現在の配置を初期状態に戻し、閉じたパネルも開き直します。選択していた Window set との関連付けは解除されますが、REAPER の Window set 自体は残ります。

## 数値を直接操作する

Effect Controls の数値をクリックしてその場で入力します。Enter で確定し、Esc で取り消します。左右のドラッグでも値を調整でき、Shift は高速、Ctrl は精密調整です。編集中のタブを Viewer に表示している場合、ドラッグ中の値を映像で確認できます。マウスを離すと確定します。確定前にコンポジションを切り替えると、調整中の値は破棄されます。一度の確定が一つの Undo 操作になり、確定しない限りプロジェクトは変更しません。公開済みの Envelope は従来どおり Arrange で編集します。

## Viewer の Action List コマンド

- Viewer を表示するには `ReaMier: Show workspace Viewer` を実行します。
- パネルをドッキングしたり独立したウィンドウに戻したりするには `ReaMier: Dock or float Viewer` を使います。
- 別のコンポジションを編集しながら同じ映像を確認するには、表示を固定したいタブで `ReaMier: Toggle Viewer Lock` を実行します。もう一度実行すると解除します。

## 更新を確認する

Windows では **ReaMier → Check for Updates...** で公式 GitHub リポジトリの最新安定版を確認します。インストール済みより新しいバージョンのみ対象です。確認操作だけではダウンロードや実行は行いません。利用可能な場合はダウンロードの確認が表示され、GitHub が掲載する SHA-256 を照合した後にだけ実行を選べます。SHA-256 の照合は Windows のコード署名の確認ではありません。

インストーラが開いたらプロジェクトを保存し、REAPER を通常どおり終了してから更新してください。自動で終了したりプロジェクトを変更したりしません。ポータブル版では現在の REAPER リソースフォルダーが引き継がれます。Windows 以外では[公式のリリースページ](https://github.com/zkamiyama/ReaMier/releases)を利用してください。
