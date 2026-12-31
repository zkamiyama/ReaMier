# ReaMier v0.30.0

## Windows のインストールと更新

通常のインストールには [Windows 版セットアップ](https://github.com/zkamiyama/ReaMier/releases/download/v0.30.0/ReaMier-windows-x64-setup.exe) を使います。依存ライブラリのソース一式は ZIP に分けているため、セットアップは軽量です。

更新前に RPP のコピーを保存し、REAPER を終了してから未署名のセットアップを実行してください。ポータブル版では `reaper.ini` があるリソースフォルダーを選びます。旧版が展開した `ReaMier/Distribution/DependencySources` は更新後も残ります。

## コンポジションとワークスペース

- 一つの RPP に一つの REAPER プロジェクトタブを使い、その下のコンポジションタブで Root と各コンポジションを切り替えます。タブのドラッグによる並べ替え、コンポジションごとの編集状態、Viewer の固定先の表示に対応しました。
- コンポジションタブの右端に映像編集の操作アイコンを配置し、右クリックメニューからも操作できます。専用ツールバーは自動表示しません。
- Video ワークスペースに合成編集を統合しました。標準配置は上部に Viewer、下部に Arrange、左に Project、右に Effect Controls を置きます。
- パネルは REAPER の Docker 系の配色に標準で追従します。HiDPI に対応し、Project パネルには既存の音声素材も表示します。幅のある動画アイテムにはサムネイルを表示します。

## モーショングラフィックス

- テキスト、シェイプ、Cloner を追加しました。単純な文字とシェイプは拡大や回転を適用してから出力解像度で輪郭を描画します。CPU と Vulkan は同じ走査変換を使います。
- 独立した Easing パネルでは、Read でキーフレーム区間を読み込み、曲線や数値を編集して Apply で反映できます。反転、グリッド吸着、プリセット、オーバーシュートにも対応しました。
- 複製数は切り捨てません。単一の描画命令を 513 個以上複製する場合や、複数の図形をまとめて複製する場合には既存の分割描画を使用します。
- フォントが見つからない場合や複数行の文字では保存済みマスクを使います。ネイティブエンベロープは REAPER のシェイプとテンションを使います。AE の式や Flow 形式のライブラリ入出力には対応していません。

## Viewer と表示設定

- 停止中のパラメータ編集と再生中の表示操作を改善しました。Vulkan エフェクトの準備はアイドル時に行い、コンパイル状況を Viewer に表示します。音声処理と編集操作を優先します。
- **ReaMier → Settings → Appearance → UI scale** で、システムの表示倍率を基準に UI を 75〜200% に調整できます。

Windows の実機検証では、標準テーマでの映像再生、音声出力、Easing の Undo/Redo、100% と 150% の表示倍率を確認しました。今回のベクター描画には処理負荷が増える場面もあり、すべての構成でのリアルタイム再生を保証するものではありません。Linux の実機 GUI と物理オーディオ機器の試験は行っていません。

## 対応ソースと手動インストール

- [Windows 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.30.0/ReaMier-windows-x64.zip) には、同じビルドの実行ファイル、依存ライブラリのソース、パッチ、ビルド手順が入っています。`DependencySources/README.txt` から参照してください。手動インストールにも使えます。
- [ReaMier 本体のソース](https://github.com/zkamiyama/ReaMier/releases/download/v0.30.0/ReaMier-source.tar.gz) と [Linux 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.30.0/ReaMier-linux-x64.zip) も同じリリースから入手できます。
