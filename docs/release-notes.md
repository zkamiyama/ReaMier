# ReaMier v0.33.0

## Windows のインストールと更新

通常のインストールには [Windows 版セットアップ](https://github.com/zkamiyama/ReaMier/releases/download/v0.33.0/ReaMier-windows-x64-setup.exe) を使います。依存ライブラリのソース一式は ZIP に分けているため、セットアップは軽量です。

更新前に RPP のコピーを保存し、REAPER を終了してから未署名のセットアップを実行してください。ポータブル版では `reaper.ini` があるリソースフォルダーを選びます。旧版が展開した `ReaMier/Distribution/DependencySources` は更新後も残ります。

## 再生中の映像と音声のずれを調整する

**ReaMier → Settings → Preview and Memory...** に **Video sync (ms)** を追加しました。音声を基準に、Viewer と Video Bridge のプレビュー映像を全プロジェクトで同じ時間だけずらせます。

映像が音より早いときは正の値で映像を遅らせます。遅いときは負の値で映像を早めます。設定範囲は −500 ～ 500 ms、刻みは 1 ms です。初期値の `0` に戻すと補正を解除できます。

この設定は REAPER に保存されます。音声の再生、停止中の編集位置、RPP、書き出した映像には影響しません。

## プレビュー処理の変更

- Viewer が音声の再生位置を読み取る間隔にばらつきがあっても、映像の時刻を経過時間に応じて補正するようにしました。シーク後に古い処理の終了通知が次の描画を待たせる場合も修正しました。
- RAM の Auto 設定で、空きメモリの取得中に別の処理がメモリを確保すると、プレビューに使える残り容量を過大に見積もる場合がありました。この計算を修正しました。
- CPU 描画が重なったとき、並列処理用のスレッドが空いた時点で残りの行を分担できるようにしました。

## 対応ソースと手動インストール

- [Windows 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.33.0/ReaMier-windows-x64.zip) には、同じビルドの実行ファイル、依存ライブラリのソース、パッチ、ビルド手順が入っています。`DependencySources/README.txt` から参照してください。手動インストールにも使えます。
- [ReaMier 本体のソース](https://github.com/zkamiyama/ReaMier/releases/download/v0.33.0/ReaMier-source.tar.gz) と [Linux 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.33.0/ReaMier-linux-x64.zip) も同じリリースから入手できます。
