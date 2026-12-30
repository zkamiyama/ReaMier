# ReaMier v0.29.0

## Windows のインストールと更新

[Windows 版セットアップ](https://github.com/zkamiyama/ReaMier/releases/download/v0.29.0/ReaMier-windows-x64-setup.exe) は、実行に必要なファイルとライセンス文書を残し、依存ライブラリのソース一式を ZIP に分けて軽量化しました。通常のインストールには EXE だけを使います。

更新前に RPP のコピーを保存し、REAPER を終了してから未署名のセットアップを実行してください。ポータブル版では `reaper.ini` があるリソースフォルダーを選びます。旧版が展開した `ReaMier/Distribution/DependencySources` は更新後も残ります。

## 対応ソースと手動インストール

- [Windows 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.29.0/ReaMier-windows-x64.zip) には、同じビルドの実行ファイル、依存ライブラリのソース、パッチ、ビルド手順が入っています。`DependencySources/README.txt` から参照してください。手動インストールにも使えます。
- [ReaMier 本体のソース](https://github.com/zkamiyama/ReaMier/releases/download/v0.29.0/ReaMier-source.tar.gz) と [Linux 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.29.0/ReaMier-linux-x64.zip) も同じリリースから入手できます。

## Viewer と表示設定

- **ReaMier → Settings → Appearance → UI scale** で、システムの表示倍率を基準に UI を 75〜200% に調整できます。
- REAPER のアレンジビューの時間ルーラーに、RAM を緑の実線、GPU を青の実線、ディスクを紫の破線で表示します。
- Viewer は操作を休んでいる間に表示用の画像を保存し、再起動後も素材や編集内容、描画条件が一致する画像を RAM に読み込みます。再生・録音・編集が始まると先読みと保存を中断します。
- **Settings → Preview and Memory** で保存先と上限を設定できます。Windows の初回インストール時に搭載 RAM の半分をディスク上限として記録します。既存の手動設定と無効設定は維持します。
- Windows では音声の再生位置を基準に、Viewer が次の映像を渡すタイミングを画面の更新周期に合わせるよう調整しました。
