# ReaMier v0.34.0

## Windows のインストールと更新

通常のインストールには [Windows 版セットアップ](https://github.com/zkamiyama/ReaMier/releases/download/v0.34.0/ReaMier-windows-x64-setup.exe) を使います。依存ライブラリのソース一式は ZIP に分けているため、セットアップは軽量です。

更新前に RPP のコピーを保存し、REAPER を終了してから未署名のセットアップを実行してください。ポータブル版では `reaper.ini` があるリソースフォルダーを選びます。旧版が展開した `ReaMier/Distribution/DependencySources` は更新後も残ります。

## 再生中のプレビュー

- Viewer は GPU の表示キューにフレームを渡す直前に、音声の再生位置を基に表示期限を確認します。次のフレームの表示時刻に達していたら、遅れたフレームを飛ばします。
- Video Bridge は通常再生中に次のフレームを先読みします。描画が間に合わないときは音声を待たせず、そのフレームを飛ばします。古いフレームを代わりに返すこともありません。

## 映像同期オフセット

**ReaMier → Settings → Preview and Memory...** の **Video sync (ms)** は更新後も全プロジェクト共通で、これまでの設定値を引き継ぎます。補正はプレビューだけに適用され、音声や書き出しには影響しません。

設定範囲は −500 ～ 500 ms、初期値は `0`、刻みは 1 ms です。GPU に映像を渡す時刻と予定時刻の差が 1 ms 以内に収まる保証はありません。

## 対応ソースと手動インストール

- [Windows 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.34.0/ReaMier-windows-x64.zip) には、同じビルドの実行ファイル、依存ライブラリのソース、パッチ、ビルド手順が入っています。`DependencySources/README.txt` から参照してください。手動インストールにも使えます。
- [ReaMier 本体のソース](https://github.com/zkamiyama/ReaMier/releases/download/v0.34.0/ReaMier-source.tar.gz) と [Linux 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.34.0/ReaMier-linux-x64.zip) も同じリリースから入手できます。
