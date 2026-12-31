# レイヤーと親子付け

## 調整レイヤーの使い方

1. 対象のVideoアイテムを選択して `ReaMier: Create Adjustment Layer` を実行します。選択した最上段のVideoトラックの上に調整アイテムができます。時間選択があればその範囲を使います。選択アイテムがなければ選択中のVideoトラックを使い、時間指定もなければ編集カーソルから5秒間に設定します。
2. 調整アイテムを選択した状態で `Add Brightness to selected items or tracks` を実行し、Take FXのGainを変更します。フォルダー内の下層と同一トラックで背面にある映像に作用します。Soundの背景は処理対象外です。
3. アイテムの音量を0〜100%の適用強度として使います。フェードと掛け合わせて調整し、Muteで効果を止められます。調整アイテム同士が重なる場合は背面から順に処理します。
4. `Add Adjustment mask Transform` を実行すると、画面サイズの長方形を移動、回転、拡縮して適用範囲を指定できます。`Add Transform` は映像自体を変形します。
5. `Toggle Adjustment Layer` で生成した調整アイテムの処理を一時停止できます。既存の動画では、元のTakeを保持したまま調整用に切り替え、もう一度実行すると動画に戻ります。

## レイヤーの管理

- `Create Solid` で白い平面を追加し、`Set Solid color` でRGBの16進数6桁を指定します。
- `Create Null and parent selected items` で共通のTransformを作成します。`Set parent` は単独のNullを優先し、ほかの場合はトラック順の先頭を親にします。設定と解除は編集カーソル時点の見た目を保ちます。補正を加えない場合は `without compensation` を使います。
- `Pre-compose selected items` は同一プロジェクト内の選択アイテムをまとめ、元の範囲に参照アイテムを追加します。元のアイテムはその位置で編集できます。`Select composition contents` で選択し、`Reverse composition` で参照側の再生方向を切り替えます。参照を複製すると内容を共有します。
- 展開には `Uncompose selected item` を使います。参照が1個で、元の位置・長さ・速度・順方向かつTake FXがない状態で実行します。参照アイテムを削除した場合はUndoで復元してください。
- 生成アイテムは空のMIDI Takeに種類を保存します。Vulkan合成が有効なら、調整マスク、Videoフォルダー、入れ子のコンポジションもGPUで合成します。テクスチャの上限を超えた場合はCPUで再試行します。

## 親を変えても表示位置を保つ

- `Set parent and keep world transform` は、選択中のNullが1個ならそのNullを親にします。それ以外はトラック順で最初の選択アイテムを親にします。表示を維持する時刻に編集カーソルを置いて実行してください。
- `Clear parent and keep world transform` は、編集カーソル位置の見た目を保って親を解除します。
- `Bake parent transform to frame keys` は、親の動きをプロジェクトの各フレームで評価し、子に行列のキーを保存して親を解除します。キーはRPPのアイテム拡張情報に保存し、フレーム間は係数を線形補間します。標準のEnvelopeエディターで直接編集する用途には対応していません。1アイテムあたりの上限は20万フレームです。
- `Reset parent offset and baked keys` で位置補正とBakeしたキーを消せます。

Track FXはそのトラック内の映像に作用します。Videoフォルダーの親のFXは子の合成結果に作用します。アイテム端のFadeはREAPER 7.81以降の曲率とS字の設定から近似します。形を細かく調整する場合はOpacityのEnvelopeを使ってください。

## Viewer で移動・拡縮・回転する

Effect Controls で **Transform** または **Transform / Default** の名前をクリックします。パラメーターの行からも選べます。名前をもう一度クリックすると枠が消えます。左の矢印はパネルの折りたたみに使います。

| ドラッグする場所 | 変わる値 |
| --- | --- |
| 中央の十字 | Position X / Y |
| 四隅の四角 | 中心を固定して Scale X / Y を個別に変更 |
| 丸いハンドル | Rotation |

再生を止めてから操作します。枠が画面からはみ出したら、Viewer をズームアウトしてください。枠はコンポジション全体の大きさを基準にしています。親レイヤーや後段の Transform による変形も反映します。

マウスを離して確定すると、ドラッグ 1 回分をまとめて Undo できます。ドラッグ中に Esc を押すと取り消せます。初期状態の Transform は値を変えて確定したときに追加されます。

Zoom Blur、Beam、Corner Pin など、操作点を持つエフェクトを選ぶと、その点が Viewer に表示されます。別のエフェクトを選ぶと表示も切り替わります。再生中は自動表示を休止します。対応するエフェクトの操作点を再生中にも使うときは、座標の行で **View** を選びます。REAPER のエンベロープに割り当てた軸を含む組はドラッグできません。Viewer がロック中、ROI 編集中、比較表示中、色の取得中の場合も操作できません。

## 選択範囲をプリコンポーズする

1. アレンジビューで同じコンポジションの Video アイテムを選びます。親子付けがある場合は親と子を一緒に選びます。
2. **Ctrl+Shift+P** を押します。時間選択の長さにかかわらず、最も早い開始から最も遅い終了までが新しいコンポジションの範囲です。アイテム間の空白と音声との位置関係は保たれます。
3. コンポジションのアイテムをダブルクリックして中を編集します。タブ列の親に戻るボタンで元の階層に戻ります。

ショートカットは REAPER のアクションリストで `ReaMier: Pre-compose selected items` を検索して変更できます。Ctrl+K は設定を開きます。

## レイヤーの合成モード

Video アイテムを一つ選び、Effect Controls の名前の横にある **Over** を開きます。モードはアイテム単位でプロジェクトに保存され、Undo できます。調整レイヤーと Null は対象外です。

前景を A、下の画像を B として、[Nuke の Merge 演算](https://learn.foundry.com/nuke/content/comp_environment/merging/merge_operations.html)を参考にした 30 種類を用意しました。

| 目的 | モード |
| --- | --- |
| 重ね順と置き換え | Over、Under、Copy、Matte、Conjoint Over、Disjoint Over |
| マットと切り抜き | In、Out、Atop、Xor、Mask、Stencil |
| 加減算と比較 | Plus、Minus、From、Difference、Min、Max、Average、Divide、Geometric、Hypot |
| 明暗とコントラスト | Multiply、Screen、Exclusion、Hard Light、Overlay、Soft Light、Color Burn、Color Dodge |

Minus は A から B を、From は B から A を引きます。Multiply は両方の値が負なら A を残し、Screen は両方が 1 を超えると大きい方を残します。色の演算では重なる部分をストレート RGB で計算し、重ならない部分を残します。出力のアルファは両方の被覆率の和から積を引いた値です。In、Out、Mask などは各演算のアルファを使います。Nuke の全チャンネルに同じ演算をかける設定とは結果が異なる場合があります。

同一トラック内では、上のアイテムが先に合成した画像に重なります。最下層のアイテムのモードはトラックのエフェクト処理後に下のトラックとの合成で使います。ディゾルブ中は切り替え元のモードを使います。
