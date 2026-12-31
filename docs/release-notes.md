# ReaMier v0.31.0

## Windows のインストールと更新

通常のインストールには [Windows 版セットアップ](https://github.com/zkamiyama/ReaMier/releases/download/v0.31.0/ReaMier-windows-x64-setup.exe) を使います。依存ライブラリのソース一式は ZIP に分けているため、セットアップは軽量です。

更新前に RPP のコピーを保存し、REAPER を終了してから未署名のセットアップを実行してください。ポータブル版では `reaper.ini` があるリソースフォルダーを選びます。旧版が展開した `ReaMier/Distribution/DependencySources` は更新後も残ります。

## Viewer とプレビュー

- RAM キャッシュの初期設定を Auto に変更しました。搭載 RAM の 50% まで使えます。従来の 8 GiB 上限はありません。手動の上限と無効設定は維持します。
- 操作停止から約 0.3 秒で先読みの判定を始めます。再生、録音、編集中は先読みを中断します。進まない場合は Status → Rendering で待機理由を確認できます。
- Viewer 下部に表示 FPS とドロップ数が出ます。ボタンを用途ごとに区切り、ツールチップを追加しました。
- Fit の隣で Auto / Full / Half / Third / Quarter を選べます。市松模様は T キーでも切り替えられます。いずれも書き出しには影響しません。
- 動画と静止画のサムネイルを再表示します。再生中は読み込み済みの画像を再利用します。

## レイヤーとコンポジション

- 映像アイテムを選び、Effect Controls の名前の横で Over など 30 種類の合成モードを選べます。既存のプロジェクトは Over で開きます。[演算と透明度の扱い](layers.md)を参照してください。
- Video トラックの作成時は未着色なら赤系の色を付けます。アイコン列は増えません。
- Video アイテムを選び、Ctrl+Shift+P でプリコンポーズできます。選択した最初の開始から最後の終了までを使います。作成したコンポジションをダブルクリックすると中に入れます。
- コンポジションタブの設定ボタン、または Ctrl+K で、作業色空間とビット深度などをまとめて変更できます。
- テキストのインライン編集、フォントの検索とプレビュー、数値のドラッグ操作を追加しました。Windows の共通入力欄では SWS なしでコピー、切り取り、貼り付けができます。

## 対応ソースと手動インストール

- [Windows 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.31.0/ReaMier-windows-x64.zip) には、同じビルドの実行ファイル、依存ライブラリのソース、パッチ、ビルド手順が入っています。`DependencySources/README.txt` から参照してください。手動インストールにも使えます。
- [ReaMier 本体のソース](https://github.com/zkamiyama/ReaMier/releases/download/v0.31.0/ReaMier-source.tar.gz) と [Linux 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.31.0/ReaMier-linux-x64.zip) も同じリリースから入手できます。
