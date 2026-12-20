# ReaMier v0.16.0

Slang エフェクトを83種類追加し、合計102種類になりました。Effect Controls の「More FX...」からカテゴリを選ぶか、「Search...」で名前を検索できます。色は R、座標は X のラベルをクリックするとまとめて編集できます。

- Fractal Noise、Surface Lighting、Corner Pin、Kaleidoscope、Particles などを追加しました。粒子とノイズは指定時刻とシードから再計算できます。
- Displacement Map、Texturize、Surface Lighting の Map Track は、0 で現在の画像を使います。1 以上では映像トラックの先頭を1として、指定時刻に有効な最初の素材または平面をエフェクト適用前に参照します。トラックを並べ替えた場合は番号を確認してください。
- Audio Display は8区間の波形または8帯域のスペクトルを表示します。時間範囲を選択し、Options の Bake audio で音声トラック番号を指定してください。選択範囲内の8本のバンドのキーが置き換わります。音声の編集後は再度ベイクしてください。
- 画面全体を参照する変形は、分割描画でも全画面分のメモリを使うことがあります。出力サイズはコンポジションの範囲内です。
