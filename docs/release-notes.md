# ReaMier v0.2.0

## 調整レイヤー

Videoアイテムを選び、Action Listで `ReaMier: Create Adjustment Layer` を実行します。選択した映像の上に調整用のトラックとアイテムができます。続けて `Add Brightness to selected items or tracks` を実行し、Take FXで明るさを変更してください。

- アイテムの位置と長さで適用時間を、音量とフェードで適用強度を調整できます。
- `Add Adjustment mask Transform` で効果の範囲を移動・拡縮できます。通常のTransformは下層の映像を変形します。
- Videoフォルダー内に置くと、同じフォルダー内の下層だけに作用します。Sound側の背景はVideoの合成後に重なります。

## SolidとNullとプリコンポーズ

`Create Solid` で単色のアイテムを作成し、`Set Solid color` で色を指定できます。`Create Null and parent selected items` は選択した子に共通のTransformを追加します。

`Pre-compose selected items` は同じプロジェクト内に参照用のアイテムを作成します。元のアイテムはタイムライン上に残り、参照先として描画されます。`Select composition contents` で元のアイテムを選択できます。

新しいレイヤーとVideoフォルダーを含むシーンはCPUで合成します。既存のVideoフォルダーにもグループ合成が適用されるので、親のFXやMuteを使っている場合は更新後に映像をご確認ください。
