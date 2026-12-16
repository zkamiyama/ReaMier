# ReaMier v0.3.0

## コンポジションを別タブで編集

参照アイテムを選択し、`ReaMier: Open composition in editing tab` を実行します。元のVideoトラックに対応する行でアイテムやTake FXを編集し、タブを閉じる前に `Apply composition and return to parent` で反映します。トラックFXやフォルダーは親側で編集します。

複製した参照だけを変更したい場合は、先に `Make selected composition unique` を実行してください。入れ子の内容も独立します。

## 親子付けとBake

`Set parent and keep world transform` と `Clear parent and keep world transform` で、編集カーソルの位置で見た目を保ちながら親を変更できます。

`Bake parent transform to frame keys` は親のアニメーションをフレームごとに子へ保存します。キーはReaMierがアイテム内で管理します。位置補正とキーを消す操作は `Reset parent offset and baked keys` です。

## OpenGL合成

Videoフォルダー、調整レイヤー、マスク、Solid、親子付け、入れ子のコンポジションに対応しました。テクスチャのメモリー上限に達した場合はCPUで同じフレームを再描画します。自動試験ではソフトウェアOpenGLとCPUの画素を比較しています。
