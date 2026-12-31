# ReaMier v0.32.0

## Windows のインストールと更新

通常のインストールには [Windows 版セットアップ](https://github.com/zkamiyama/ReaMier/releases/download/v0.32.0/ReaMier-windows-x64-setup.exe) を使います。依存ライブラリのソース一式は ZIP に分けているため、セットアップは軽量です。

更新前に RPP のコピーを保存し、REAPER を終了してから未署名のセットアップを実行してください。ポータブル版では `reaper.ini` があるリソースフォルダーを選びます。旧版が展開した `ReaMier/Distribution/DependencySources` は更新後も残ります。

## Viewer でレイヤーを変形する

1. Video アイテムを選び、Effect Controls で **Transform** の名前かパラメーターをクリックします。**Transform / Default** からも始められます。
2. 停止中に Viewer の中央の十字をドラッグして移動、四隅で拡縮、丸いハンドルで回転します。
3. ボタンを離すと確定します。ドラッグ中に Esc を押すと取り消せます。名前をもう一度クリックすると枠が消えます。

枠を表示しただけではエフェクトは追加されません。変更はドラッグごとに 1 回の Undo で戻せます。

## 選択したエフェクトの操作点

Effect Controls でエフェクトの名前かパラメーターをクリックすると、Viewer にそのエフェクトの操作点が出ます。たとえば、Zoom Blur は中心、Beam は両端、Corner Pin は四隅をドラッグできます。再生中は自動表示を休止します。座標の行にある View と Hide も使えます。

位置を指定する操作点がないエフェクトや、バイパスしたエフェクトには表示しません。REAPER のエンベロープで制御している値は保護します。操作用の線や点は書き出しに含まれません。

## 対応ソースと手動インストール

- [Windows 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.32.0/ReaMier-windows-x64.zip) には、同じビルドの実行ファイル、依存ライブラリのソース、パッチ、ビルド手順が入っています。`DependencySources/README.txt` から参照してください。手動インストールにも使えます。
- [ReaMier 本体のソース](https://github.com/zkamiyama/ReaMier/releases/download/v0.32.0/ReaMier-source.tar.gz) と [Linux 版 ZIP](https://github.com/zkamiyama/ReaMier/releases/download/v0.32.0/ReaMier-linux-x64.zip) も同じリリースから入手できます。
