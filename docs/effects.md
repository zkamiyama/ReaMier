# Effect Controls

選択中のアイテムがあれば、REAPERが返す先頭アイテムのアクティブTakeを優先します。アイテム未選択なら、REAPERが返す先頭トラックを表示します。複数選択時にクリック順は使いません。SolidのTakeを選ぶと、コンテキスト行に色見本と `Solid` が表示されます。タイムライン上のSolidを識別するもので、Projectパネルに素材として追加するわけではありません。数値をクリックして編集し、菱形でカーソル位置のキーを追加・削除します。青い塗りつぶしは現在の位置にキーがある状態です。菱形のすぐ左右に並ぶ矢印で前後のキーに移動します。各ボタンにマウスを置くと操作名が出ます。Automation Itemの編集はArrangeで行います。

見出しの左側に展開とエフェクト有効／無効のチェックボックス、右側に追加操作の「…」があります。パラメーターのグラフアイコンは、既存のネイティブエンベロープをArrangeで表示／非表示にします。青は表示中、灰色は非表示です。エンベロープ未作成時はアイコンが無効です。`Lost` はネイティブエンベロープが見つからない状態です。表示切替では値やキーは変わりません。既定値に戻すにはパラメーター名または値の上で右クリックして `Reset parameter to default` を選びます。編集できる値は狭いドックでも、左から名前、エンベロープ、値、キー操作を高さ22論理pxの1段に並べます。名前は省略表示され、ポインターを置くと全文を確認できます。表示幅が足りない値の単位はホバーで確認できます。狭いときの専用操作は右クリックメニューに入ります。エンベロープが欠落または編集できない場合は、理由と保存済みの値を独立して表示します。極端に狭い場合は、値の誤操作を防ぐためパネルを広げる案内だけを表示します。

## パラメーターを探す

上部の `Find parameter...` 欄に直接入力すると、名前に部分一致するパラメーターとその親エフェクトだけが残ります。大文字小文字を区別せず、例えば `Pos` で `Position X` と `Position Y` を表示します。確定は不要です。検索中は一致した行を展開し、`×` または検索欄で Esc を押して解除すると、元の展開状態に戻ります。

## エフェクトを追加する

すべての幅で `+ Add effect...` を押すと、その場で検索結果に切り替わり、すぐに名前やカテゴリを入力できます。マウスまたは上下キーで選び、クリックまたは Enter（英数字の検索）で追加します。Esc で閉じます。Transform、Opacity、Brightness は既存の REAPER アクションと同じく、選択中の映像アイテムすべて（なければ映像トラックすべて）に追加します。Time Remap はテイク表示だけに出て、選択中の対象テイクへ適用します。その他のエフェクトはパネルに表示中のテイク／トラック1つに追加します。検索を開いただけでは、既定の Transform／Opacity は保存しません。

選択肢やトラック参照は、現在値の右に小さな三角形が付いたフィールドです。値をクリックすると現在の項目にチェックが付いたメニューが開きます。狭いドックで名前が省略されたときは、ポインターを置くと全文を確認できます。数値のドラッグとオン・オフの切り替えは従来どおりです。

## 数値のキーフレーム

- 普通の数値欄は、値を打ち替えたりドラッグしたりするだけではREAPERのエンベロープや補助FXを作りません。最初に菱形を押したときだけ、その値専用のエンベロープを再生カーソル位置に1本作ります。時刻0に余分なキーは追加しません。
- 以後は、Effect ControlsとArrangeが同じキーを使います。菱形と前後矢印、直接入力、左右ドラッグ、中ボタンの値ラダー、右クリックのResetは、そのエンベロープを編集します。カーソル上のキーを更新する場合、補間形状・テンション・キー選択は維持します。ドラッグ中は表示プレビューのみで、指を離したときに1回だけ確定します。
- 旧形式の数値キーは、表示や再生だけでは移行しません。最初にキーまたは値を編集したとき、保存済みのキー時刻・値・直線／ホールドを移し、その編集も同時に確定します。すでに接続されているエンベロープを複製しません。Effect Controlsで最後のキーを消すと、その時点の値を固定値として残し、その補助FXを取り除きます。
- エンベロープが未作成・所在不明・無効の場合、表示切替ボタンから自動作成しません。すでにあったエンベロープが所在不明または無効になった場合、パネルでは数値を編集できません。Arrangeで接続先を戻すか、直前の変更をUndoしてください。プール等のオートメーションアイテムの編集はArrangeに限定します。
- RGBの色ピッカー、Viewerハンドルや専用ウィジェット管理の値、大小関係が必要な値のペア、選択肢・スイッチ・トラック参照、シェイプ／パスの独自キーはこの自動接続の対象外です。これらは既存のEffect Controlsの編集・内部キーを使います。手動でエンベロープに接続する操作はありません。過去に対象外の値へ保存された接続情報は無視します。プロジェクトを開いたりパネルに表示したりするだけでは、保存データやFXを変更・削除しません。トラックの時刻はプロジェクト秒、テイクはアイテム先頭からの時間に再生速度を掛けた秒です。

映像エフェクトの順序、値、キーはトラックまたはテイクごとに RPP に保存されます。選択肢、オン・オフ、トラック番号は次のキーまで値を保持します。ほかの内部キーは線形補間します。範囲外では端の値を使います。キーがある項目の値を変更すると、カーソル位置に記録します。

見出しの Options から `Move up` / `Move down` で順序を変え、`Label color...` でエフェクトごとの色を設定できます。色は選択したテイク／トラックとエフェクトIDに紐付き、保存とUndoに対応します。`None` で色を解除します。効果や出力映像には影響しません。Duplicate で複製したエフェクトは元のエンベロープと共有しません。対応するカーブの複製条件は下記を参照してください。

## 数値をドラッグする

- 数値の上を左ボタンで横にドラッグすると、値が変わります。クリックして離すと直接入力できます。
- 数値の上で中ボタンを押し続けると Value Ladder が開きます。上下で桁を選び、左右で値を増減します。4論理pxで1刻みです。段を切り替えただけでは値は変わりません。整数値では整数の段だけを表示し、変更はパラメーターの範囲内に収めます。
- 操作中は、対応する内部エフェクトを Viewer で仮表示します。ボタンを離すと変更を1回だけ確定し、Escで取り消します。表示できないほど低いドックでは、中ボタンによる数値変更は行われません。外部に公開した読み取り専用の値は Arrange で編集してください。

## パネルをカスタマイズする

REAPER のリソースディレクトリにある `ReaMier/effects/<エフェクトのキー>/` に `ui.lua` または `viewer.lua` を入れ、**Reload UI** を押します。配布ファイルは変更されません。[宣言の書き方と Beam の例](effect-development.md#panel-and-viewer-declarations) を参照してください。

## 色とカーブを編集する

- 色の項目は名前・スウォッチ・スポイトが1行に並びます。スウォッチでインラインの色編集を開き、左の矢印または名前で RGB の数値欄を展開できます。展開した各欄では従来どおり数値、ドラッグ、独立したキーを操作できます。キー付きの色は `[Keys]` と表示し、スウォッチ／スポイトから3成分をまとめて上書きしません。
- スポイトを押して、停止したアクティブな ReaMier Viewer の A 画像内を1回クリックします。Esc で取り消せます。Viewer Lock、ROI、A/B 比較、診断オーバーレイ、古いフレーム、透明ピクセル、画像外は採色しません。タブ、時刻、対象が変わると取り消します。デスクトップや別のアプリは読みません。
- 採色値は表示用 OCIO・露出を適用する前の、アルファで割った Viewer ワーキング RGB です。各項目の範囲内に収め、3成分を1回の Undo で保存します。スポイトを有効にしている間だけワーキングピクセルを取得し、完了・取消後に通常の表示経路へ戻ります。色空間の自動変換は行いません。
- Effect Controls のエフェクト一覧から Curves を追加すると、RGB マスターと R/G/B 個別の単位カーブから始まります。正方形のグラフで点を追加・選択し、横に入力、縦に出力を調整します。旧形式の固定点モードは、最も近い 3 つの内点の高さを従来どおり調整できます。
- Gradient Map は色帯をクリックすると中央色の位置が変わります。Gradient Ramp と Radial Ramp の色帯は始点色と終点色を示します。

内部エフェクトの可変点、格子、フレアのゴースト、時間サンプルの重みは **+ Shape key** で現在の形を記録できます。最初のキーを作った後は、編集するとカーソル位置にキーが作成または更新されます。**- Shape key** で現在のキーを削除します。最後のキーを消すと、その形で固定されます。

点の ID と順序、格子の寸法、項目の構成が一致する区間では値を線形補間します。点の追加や削除、格子のリサイズなどで構成が変わると、次のキーまで直前の形を保持します。最初のキーより前と最後のキーより後は端の形を使います。元のコントロールに戻すと形のキーもすべて削除されます。

対応するランプと旧形式の Curves では **Edit variable stops from current values** で、現在の値から可変点のグラフを作れます。空いている位置をクリックすると点が増えます。点の位置をクリックして編集または削除します。両端は位置が固定され、削除できません。位置と RGB 値は 0〜1 で入力します。Curves では各チャンネルの出力値を個別に設定できます。

点をクリックすると、その点から次の点までの補間を選べます。**Linear** は直線、**Smooth** は両端で傾きがゼロになる S 字です。**Bezier handles** では、区間の横幅の 1/3 と 2/3 にある制御点の高さを、始点を 0、終点を 1 とする相対値で指定します。0 ≤ Outgoing ≤ Incoming ≤ 1 の範囲で、RGB と、対応する場合はサイズと不透明度に共通で適用します。元の色や制御点のアニメーションは保持されますが、可変点の使用中は反映されません。**Restore original controls** を押すと可変点を破棄し、元の値とキーに戻ります。

行の小さな色見本はパラメータの RGB 値を直接表示します。下記のエディターの Original／Current とは異なります。検索中や外部 Envelope に接続したエフェクトではグラフを非表示にします。

色見本をクリックすると、現在の色から始まるエディターが開きます。**Original** と **Current** を見比べながら、Hue／彩度・明度のパッド、R/G/B の個別欄、**RGB...** で編集できます。**Apply** または Enter で確定し、**Cancel**、Escape、対象・時刻の変更では保存しません。何も変えていない Apply は値の丸め直しも Undo の追加もしません。

**Fill** と **Gradient Map の固定色**は、コンポジションの原色（ACEScg または Rec.709）のシーンリニア RGB を使います。負値と 1 を超える値は有限の float として入力・保存できます。パッドは正値の選択用で、負値の入力は RGB 欄を使います。HDR をレンダーに保持するには、コンポジションの精度を 16f または 32f に設定します（8/16ビット整数の出力は従来どおり範囲外をクリップします）。Gradient Map の可変ストップは従来どおり 0〜1 専用なので、固定色に範囲外の RGB があるときは変換できません。その他の色パラメータは従来の型・範囲のまま **Effect-native RGB** と表示します。

これらのシーンリニア色では、同じプロジェクトの停止中の Viewer A/RGB が有効なら、Original/Current に Viewer と同じ OCIO Display・View・Look、Exposure、Gamma を適用した SDR の色見本を表示します。これはプレビューにだけ適用し、値やスポイトに逆変換をかけません。スポイトは従来どおり Viewer の表示変換前を読み、シーンリニア色に限って sRGB/Rec.709 の伝達関数を復号します。直接描画モードは明示した sRGB 参考表示、設定の読み込み失敗・Viewer Lock・別タブ・更新待ちはパターン表示で区別します。表示用パッドは RGB の入力補助で、OCIO が適用されるのは Original と Current の色見本です。

## 固定長 RGB と XY のキー

対象の色と位置にはグループの時計が付きます。最初に押した時刻にだけ、RGB は 3 本、XY は 2 本の独立した REAPER エンベロープを作成します。既に一部にキーがあればそのキーは変更せず、その時刻にない成分だけを補います。全成分にキーがある時刻で再度押すと、その時刻のキーだけを削除します。別の時刻のキー、カーブ形状、テンション、各エンベロープの表示設定はそのままです。

未アニメーションの色見本や XY 欄を編集してもエンベロープは作りません。全成分にネイティブエンベロープがある場合は、色見本の Apply や XY 入力で現在時刻の全成分を一度に更新できます。一部のみ接続されている場合は、まずグループの時計で補ってください。展開すると従来どおり成分ごとのキーや Arrange の表示を操作でき、グループ編集の Undo は 1 回です。Automation Item、非アクティブ・欠落したエンベロープ、復元を保証できないトラック／アイテムはグループ編集できません。

この版の対象はスキーマを確認した RGB 34、XY 36、および Transform の Position です。Fill と Gradient Map は HDR の正規化範囲との整合を取るまで対象外です。Curves の Alpha、色ランプの可変ストップ、形状データに対するものではありません。既存の RGB には第 4 の Alpha 成分は追加しません。

## Map Track を選ぶ

映像トラックを名前で選ぶと、そのトラックの素材または平面を参照します。0 は通常はエフェクト自身への入力です。トランジションの切り替え先に 0 を選ぶと透明になります。内部エフェクトでキーがない場合はトラックの GUID を保存するので、並べ替えても参照先が変わりません。参照先を削除した場合は選び直してください。

番号で指定するには Enter video index を選びます。音声トラックを除き、上から 1、2、3 と数えます。キーを追加する場合は先に番号指定に切り替えます。キー付きの項目と JSFX は番号を保存するため、並べ替え後に参照先を確認してください。

## REAPER の Envelope で編集する

1. 対応する数値パラメーターでは、最初のキーを打つまで固定値のままです。カーソルを置いてひし形を押すと、その位置に最初のキーと REAPER の標準 Envelope が作られます。`Link` は不要です。
2. 以後は Effect Controls と Arrange のどちらからでも同じカーブを編集できます。折れ線アイコンはエンベロープの表示・非表示だけを切り替えます。オートメーションアイテムを含むカーブは Arrange で編集してください。
3. Effect Controls で最後のキーを削除すると、その時点の値で固定されます。Undo でカーブを復元できます。

エフェクトの **Duplicate** は対応する標準カーブの時刻・値・補間形状を、元のカーブとは別のエンベロープへ複製します。カーブが見つからない場合やオートメーションアイテムなど未対応の内容を含む場合、固定値に置き換えず複製を中止します。**Copy values** はカーブを複製せず、現在のカーソル位置で評価した値をコピーします。

エンベロープの値ごとに共通の Video Control を 1 インスタンス使用します。Time Remap は同じファイルの別インスタンスで Source Time (s) を使います。

## Time Remap

Videoアイテムまたはプリコンポを選択し、Effect Controlsの「+ Remap」で映像の参照時刻を編集できます。Source Time (s) は素材先頭または子コンポ先頭からの秒数です。隣接キーの値を下げると逆再生、同じ値を直線で結ぶと静止します。音声は変化しません。

「+ Remap」を初めて実行すると、現在のテイクの再生速度、開始オフセット、ストレッチマーカー、逆再生、ループ、Sectionの原点補正を初期キーに投影します。既存のTime Remapを開いてもキーは上書きしません。直線区間は可能な限り端点とマーカーだけで表現し、曲線やループで必要な場合は現在のプロジェクトフレームレートのサンプルキーを追加します。変換時のフレーム時刻を保持する設計ですが、フレーム間や後からフレームレートを変更した場合には曲線・ループの補間が元の写像と異なることがあります。

元のストレッチマーカーや再生速度は変更しません。Time Remapをオフにすると元の時間写像に戻ります。ストレッチマーカーはループ適用前の素材時刻がテイクの向きに沿っているか検査します。Source Timeの範囲は0〜86400秒で、1テイクに200002キーまで生成できます。範囲やキー数を超える場合は変換を中止します。

拡張本体と一緒にEffects/ReaMierのJSFXも更新してください。REAPER実機でのキー操作、Undo、RPP再読込は未確認です。既存プロジェクトはコピーでお試しください。

## Viewer で制御点を移動する

中心、始点・終点、四隅、光源などに対応した内部エフェクトでは、X 座標の行の **View** を押すと、開いている Viewer に同じエフェクトの編集可能な点が水色のハンドルでまとめて表示されます。重なった点は **View** を押した行を優先します。ハンドルをドラッグして離すと、両方の値をまとめて変更します。ドラッグ中に Esc を押すと取り消せます。**Hide** で非表示にします。

操作できるのは停止中の A 表示で、Viewer Lock と ROI がオフのときです。テイクの後段、親、トラック、フォルダーの Transform に合わせて表示位置を変換し、ドラッグ位置を元の座標に戻します。Mesh Warp などの非線形変形は逆算しません。外部 Envelope に接続した座標は Arrange で編集してください。

## Readout で文字を表示する

**Use custom text** で 1 行の文字列を指定します。文字の行を押すと **Edit text**、**Choose font**、**Restore timecode or number** を選べます。フォントは候補から選ぶか、**Custom** でインストール済みのフォント名を入力します。フォントがない場合はホストが代替することがあります。

編集時に REAPER の描画機能で最大 1024×128 の濃淡マスクを作り、文字列とフォント名と一緒に保存します。再生中のフォントの読み込みは不要です。位置、高さ、色はアニメーションできます。文字列とフォントは固定で、大きく拡大すると輪郭がぼけます。

## 閉じたパスを編集する

Shape Fill と Shape Stroke は **Edit custom path** で現在の正多角形を 3〜64 頂点のパスに変換できます。**Path / Options** から **View vertices** を選ぶと Viewer で頂点を移動できます。中心と幅・高さは引き続き使えます。

- **Vertex** から位置と入出力ハンドルを編集します。中心が (0, 0)、幅と高さの半分が各軸の 1 です。ハンドルはその頂点からの相対値です。
- **Split next segment** は次の辺を中央で分割します。3 頂点を残して削除できます。曲線は描画時に各辺を 16 分割し、塗りは偶奇規則で決めます。
- **Shape key** でアニメーションできます。**Restore polygon** はパスとそのキーを破棄します。

## 格子を編集する

内部の Mesh Warp と Gradient Mesh は **Edit variable grid** から縦横それぞれ 2〜64 点に変更できます。セルをクリックし、Mesh Warp では X、Y の変位を −1〜1、Gradient Mesh では RGB を 0〜1 で入力します。

Resize grid は現在の格子を双線形補間して、新しい格子に引き継ぎます。Restore original grid を押すと可変格子を破棄し、元の 3×3 の値とキーに戻ります。

## 色と大きさを時間や距離で変える

Particles の可変点は誕生から消滅までの寿命、Beam の可変点は始点から終点までの距離を表します。左端が 0、右端が 1 です。各点の RGB に加え、Size で元の幅に対する倍率、Opacity で不透明度を指定できます。どちらも 0〜1 の範囲です。

False Color では Black と Span で定めた輝度範囲に可変点の色を割り当てます。

## 時間サンプルに重みを付ける

Echo、Motion Trail、Accumulation の **Set sample weights** では、直近の過去フレームから順に重みを空白区切りで指定します。各値は 0〜1 で、1〜256 個までです。例えば Step が 2 で `1 0 0.5` とすると、2 フレーム前と 6 フレーム前が寄与し、4 フレーム前の寄与はゼロになります。現在フレームの重みは 1 です。Motion Trail では各値が残像の不透明度に掛かります。Mix は最終結果に適用します。

## 時間参照の位置を選ぶ

内部の時間系エフェクトでは **Time reference** を開き、参照時刻に評価する範囲を選びます。

- Previous stage は対象エフェクトの直前までを評価します。
- Stack input はスタックに入る時点の映像を使います。
- エフェクト名を選ぶと、そのエフェクトまでを評価します。以降の処理は参照画像に含まれません。

同じスタックでは前にあるエフェクトを選べます。別のトラックから選ぶ場合は、同じフォルダー内で下にあるミュートされていない映像トラックと、そのアクティブテイクの内部エフェクトが候補です。トラック名やテイク名の後に処理の順番と名前が表示されます。選んだ処理段の直後の画像を使い、後続の処理は含めません。循環を防ぐため、並べ替えで上下が逆転した場合や参照先が見つからない場合はエラーになります。Time reference から選び直してください。

名前で選んだ参照先は ID で保存します。参照先を削除する場合や、参照元より後ろに移動する場合は、先に参照を解除します。

## カラーホイールと角度

Lift Gamma Gain と CDL では、各ホイールをクリックして RGB のバランスを変えます。3 成分の平均値を保った後、各成分を指定範囲に収めます。範囲の境界では平均値が変わる場合があります。角度のダイヤルはクリックした方向に最も近い回転数を使います。

## Audio Display

Options の **Bake audio** でトラックを選びます。内部エフェクトでは 8、16、32、64、128 バンドから選べます。前回の入力にはチェックが付きます。解析結果は選択範囲のキーとして保存するため、音声を編集した後はもう一度ベイクしてください。バンド数を減らすと、削除したバンドのキーは選択範囲外でも消えます。

Waveform は各区間の符号付きピークを使います。Spectrum は 24 kHz の音声を 256 サンプルずつ取り込み、ハン窓を掛けて FFT で解析します。8 バンドでは従来の対数間隔の周波数を使い、16 バンド以上では等間隔の周波数帯のピークを使います。

## Vulkan Viewer の診断表示

対応するエフェクトで **Show** を押すと、選んだエフェクトの出力を使って診断表示を作ります。Alpha はアルファを白黒で表示し、Alpha edges はアルファの境界を水色で示します。Clipping は半透明を考慮し、RGB が 0 未満またはアルファ値より大きい画素に赤い縞を重ねます。

Clipping が使えるエフェクトでは **Peak RGB histogram (sampled)** も選べます。選択段の出力から 32×18 点を抽出し、透明な点を除き、アルファで割った RGB の最大成分を 0〜1 に制限して集計します。左上に最大 64 階級を対数目盛で表示します。小さなハイライトを見逃すことがあるため、範囲外の画素を探すときは Clipping を使ってください。

Adaptive Motion Blur、Flow Interpolation、Motion Smear、Optical Distortion、Stabilization では **Show Motion vectors** で 8×8 画素ごとの動きを表示します。水色の線は参照フレーム方向を示し、先端はオレンジです。静止したブロックは表示せず、線の長さは最大 3 画素に制限します。Stabilization では画面全体の補正量を求める前の動きが見えます。

診断表示は Vulkan から Viewer へ直接表示できる場合に限ります。Viewer Lock、CPU 表示、ROI、A/B 比較、ピクセル検査、OCIO などで直接表示できないときや、選択した処理が省略されたときには出ません。後段の変形には追従しません。書き出しには含まれません。

## Lens Flare と Channel Mixer

Lens Flare の **Edit lens ghosts** で既定の 5 個を編集できます。光軸上の位置、半径、強さ、RGB を指定します。最大 64 個まで追加できます。最後の 1 個を削除すると強さが 0 になり、光源だけが残ります。Restore defaults で元に戻せます。

Channel Mixer は 3×3 の行列で、行は出力チャンネル、列は入力チャンネルです。セルをクリックして係数を編集します。個別の行でキーを追加できます。

## Gradient Wipe

Destination Track で切り替え先、Gradient Track で進行順を決める輝度マップを選びます。マップだけを指定すると、指定した輝度の順に透明になります。


### Curves interpolation

Curves uses automatic smooth cubic interpolation for the three tonal controls.
It passes through the five existing knots, preserves a straight diagonal when
Shadows/Midtones/Highlights are 0.25/0.50/0.75, and keeps each channel between
its segment's endpoint values. Add or edit variable stops to change the curve's
shape. Newly enabled variable stops start in **Auto curve** mode. Choose
**Linear**, **Smooth** (ease in/out), or **Bezier handles…** on a stop to change
the segment to its right. Existing variable-stop projects keep their saved
segment modes. Gradient Map and the other ramp editors are unchanged.

### Effect Controls in a narrow dock

At widths of 220–269 REAPER gfx units the whole panel scales from a
270-unit logical layout. Font, icons, sliders and pointer targets share
one scale, with a minimum scale of 22/27; long parameter names may clip.
At 270 units or wider the standard layout scale is unchanged. Below 220,
widen the panel to continue. Native menus/dialogs and REAPER's own window
position and DPI handling are unchanged. Vertical scrolling remains
available, and resizing cancels uncommitted drags rather than applying
them to a different control.

### Independent Curves channels

Curves instances added from the Effect Controls catalog start at identity. Select **RGB** to edit the master
transfer, **Red**, **Green**, or **Blue** for a color component, or **Alpha**
(**A** in a narrow dock) to adjust opacity.
The graph is square: horizontal is normalized input (black → white) and
vertical is output (black → white). Click to add/select a point, drag to
adjust its input and output, and use **Remove** or **Reset** (selected channel
only). Endpoint inputs stay at 0 and 1; endpoint outputs can move. Drag
previews stay in the graph until release, which commits one undoable edit.

Rendering applies RGB master first, then each independent component in the
scene-linear working space. Points can intentionally rise and fall; adjacent
segments share smooth bounded tangents rather than overshooting each segment.
Alpha is independent of RGB. When an Alpha curve has been edited, **Mix**
blends the original and adjusted premultiplied RGBA in scene-linear space
before re-encoding. At zero input alpha there is no stored straight color:
raising alpha reveals black. Reading an older four-channel curve or selecting
Alpha does not change its saved data or mix behavior; it receives an
identity alpha tab until an edit is committed.

Within the normal input range a fully diagonal curve is
identity; outside it the original excursion below black or above white is
added to the mapped endpoint rather than clipped. Older Curves instances
retain their existing fixed/legacy stop controls and saved rendering path.
Headless/programmatic Curves calls without the independent-channel payload
intentionally use the legacy scalar parameters, keeping previous projects
and scripts compatible.


### Color Ramp point editor (Gradient Ramp, Radial Ramp, Gradient Map)

Choose **Use Color Ramp editor** in an effect card to convert its normalized
colors and stops explicitly. A legacy project is not migrated on open. An
animated stop shape, linked/animated replaced scalar, nonrepresentable Pivot,
or signed/HDR stop is not converted; the old data is retained. Undo the
conversion to restore the original controls. Use **Duplicate** to copy a ramp
with all of its independent keys.

- Click a marker to select it; click empty space on the strip to add a point
  starting at the sampled color. Inserting on Hold preserves Hold; inserting
  inside a Bézier span can change its shape. Drag a marker or edit **Position**
  directly. Endpoint positions stay fixed at 0 and 1; their colors are editable.
  A point cannot cross its neighbor at any time, even at an off-screen key.
- The Position and Point Color diamonds key only their respective track. A
  color key is one grouped RGB value, not three separate channels. Both tracks
  interpolate linearly over time with held ends. Spatial interpolation to the
  next point is independently selectable: Linear, Hold, Smooth or explicit
  bounded Bézier Y handles. Removing a point removes only its own two tracks.
- **RGB** retains each effect's prior interpolation domain (working RGB for
  the generators, scene-linear working RGB for Gradient Map). **OKLCH**
  converts known project/owner working primaries to D65, uses shortest hue
  (an achromatic endpoint borrows its neighbor's hue), and converts back.
  This is not Houdini's interpolation algorithm. Stored stop colors remain
  normalized RGB; neither gamut mapping nor clipping is imposed on the
  floating-point rendered interpolation. A sample outside the stored RGB
  range cannot be inserted without changing the color, so insertion is refused.
- The strip samples the same Slang code and displays an sRGB reference; it
  is not the Viewer OCIO display transform. No alpha stop track is created;
  the effect's previously defined coverage, source alpha and Mix still apply.
  Use the separate Alpha Curves control when appropriate. Internal ramp keys
  are not native REAPER Arrange envelopes.
- Limits: 64 points, 64 keys per track, 256 distinct times and 4096 packed
  point/time pairs per effect, with an owner-level preparation budget.


### Which selection Effect Controls edits

Effect Controls shows one owner. If any items are selected, it shows the
active take of the **oldest selection the panel observed**. A track selected
as a side effect of selecting an item cannot replace that item. With no items,
the oldest observed selected track is shown. Deselecting the current owner
reveals the next one; reselecting moves the deselected item to the end of
the observed order. Changing the active take changes the controls, not the
item's rank. If the first item is not on a Video track or has no active
take, the panel says so instead of silently editing another selected owner.

At first observation, after changing tabs, and when multiple objects become
selected between two observations, their relative order is the host's
selection enumeration order. The panel does not claim to know which was
clicked first in an unobserved batch. This order is local to the session and
not written to the project.

The panel's own **FX Chain** opens the displayed owner. SDK effects, numeric
values, keys, and labels also target the displayed owner. The built-in
Transform, Opacity, Brightness, and eligible take-only Time Remap add actions
continue to operate across their existing selection, not just the displayed
owner. A changed selection invalidates an open edit instead of retargeting it.


### Gradient Ramp edges

**Gradient Ramp → Edges** changes what happens past the ramp ends, after
Angle, Scale and Offset. **Extend** is the default, including previously saved
projects: keep the first and last colors beyond the gradient. **Repeat** tiles
in the same direction; exactly at a tile boundary, including negative positions,
it starts again at the first color. **Mirror** alternates direction; each
join stays continuous, alternating the last color and the first color.

Use a smaller Scale to see more tiles. These modes work with the original
two colors, legacy variable stops, and both RGB and OKLCH Color Ramp stops.
The editor strip still shows one original 0–1 ramp. **Coverage** still
independently chooses source alpha or the whole canvas. Radial Ramp and
Gradient Map are unchanged.


**Direction** shows Up, Up Right, Right and Down Right. Click an arrow once
to choose that direction. Click the same arrow again to reverse it; a third
click goes back to the arrow direction. If the ramp already points along
the arrow, the first click reverses it. The diagonal follows the actual
render canvas: approximately 29.36° from horizontal for 16:9, 45° for a square,
and 60.64° for 9:16. It is not based on the Viewer window. If render dimensions
are unavailable, only the two diagonal buttons are disabled. These buttons
change Angle only; with an animated Angle they edit its key at the cursor.
