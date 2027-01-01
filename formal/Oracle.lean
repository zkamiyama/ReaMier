import Model
open ReaMier

def bit (b : Bool) : Nat := if b then 1 else 0

def emitCompositionSettings : IO Unit := do
  for mode in [:30] do
    for op in [6,1048604] do
      IO.println s!"mergeDispatch {mode} {op} {mergeDispatch op mode}"
  for mode in [:17] do
    for x in ([-1,0,1,2,4] : List Int) do
      for y in ([-1,0,1,2,4] : List Int) do
        IO.println s!"mergeOpaque {mode} {x} {y} {mergeOpaque mode x y}"
    for a in [:3] do
      for b in [:3] do
        IO.println s!"mergeCoverage {mode} {a} {b} {mergeCoverage mode a b}"
  let gib : Nat := 1073741824
  for total in [0,1,16*gib+1,64*gib,128*gib,18446744073709551615] do
    for used in [0,4*gib,8*gib] do
      for avail in [0,2*gib-1,2*gib,3*gib,64*gib,18446744073709551615] do
        IO.println s!"previewRam {total} {used} {avail} {previewRamAuto total} {previewRamLimit total used avail}"
  for total in [0,64*gib,18446744073709551615] do
    for (opening, retired, added) in [(4*gib,0,2*gib),(4*gib,2*gib,2*gib),
        (4*gib,4*gib,0),(4*gib,0,0),(0,0,2*gib)] do
      for avail in [0,2*gib-1,2*gib,2*gib+1,4*gib,18446744073709551615] do
        for request in [0,1,gib,2*gib] do
          let cap := previewRamSampleLimit total opening retired avail
          let fits := sharedPreviewAdmit (opening - retired + added) request cap
          IO.println s!"previewRamSample {total} {opening} {retired} {added} {avail} {request} {cap} {bit fits}"
  for enabled in [false,true] do
    for scale in [0,1,2,3,4,5,8] do
      IO.println s!"bindBake {bit enabled} {scale} {bit (bindBake enabled scale)}"
  for key in ["WORKING.", "working.", "WORKING.{7A}", "working.{7A}", "Working.ID", "OCIO_CONFIG",
      "OCIO_DISPLAY", "OCIO_VIEW", "Width", "HEIGHT", "working", "WORKING_OTHER", "OCIO_VIEW_2", "unrelated"] do
    IO.println s!"settingsKey {key} {bit (settingsOwned key)}"
  for i in [:16] do
    let write := settingsWrite (i.testBit 0) (i.testBit 1) (i.testBit 2) (i.testBit 3)
    let restore := settingsSnapshot (i.testBit 0) (i.testBit 1) (i.testBit 2)
    IO.println s!"settingsPolicy {i} {bit write} {bit restore}"

def emitMotionCases : IO Unit := do
  for i in [:8] do
    let remove := inlineCut (i.testBit 0) (i.testBit 1) (i.testBit 2)
    IO.println s!"inlineCut {i} {bit remove}"
  for last in [0, 1, 2, 4294967295, 18446744073709551614, 18446744073709551615] do
    IO.println s!"inlineToken {last} {inlineToken last}"
  for i in [:32] do
    let ok := inlineAccept (i.testBit 0) (i.testBit 1) (i.testBit 2) (i.testBit 3) (i.testBit 4)
    IO.println s!"inlineAccept {i} {bit ok}"
  for cached in [false,true] do
    for busy in [false,true] do
      for requested in [false,true] do
        let start := fontStart cached busy requested
        IO.println s!"fontCatalog {bit cached} {bit busy} {bit requested} {bit start} {bit (fontReplace cached requested)}"
  for i in [:16] do
    let ok := vectorReady (i.testBit 0) (i.testBit 1) (i.testBit 2) (i.testBit 3)
    IO.println s!"vectorReady {i} {bit ok}"
  for start in [0,32] do
    for h in [0,1,8] do
      for y in [0,1,31,32,33,39,40] do
        IO.println s!"vectorRow {start} {h} {y} {bit (vectorRow start h y)}"
  for y in ([-16001,-16000,-1,0,1000,1001,16000,16001] : List Int) do
    let ok := easeSegment true true false 345 y 750 (-y)
    IO.println s!"easeVertical {y} {bit ok}"
  for total in [1,64,65,1024,1025,16777216,16777217,2147483646,2147483647] do
    for first in [0,total/2,total-1] do
      for step in [1,8,1024,16777216,2147483647] do
        IO.println s!"cloneBatch {first} {step} {total} {cloneBatchEnd first step total}"
  for n in [:8] do
    for u in ([-1,0,270,1000,1001] : List Int) do
      let ok := easeSegment (n.testBit 0) (n.testBit 1) (n.testBit 2) u 10 720 1000
      IO.println s!"easeSegment {n} {u} {bit ok}"
  for u in [0,220,500,980,1000] do
    for a in [0,600,1000] do
      for b in [0,400,1000] do
        IO.println s!"easeMid {u} {a} {b} {easeMid a b}"
  for n in [0,1,2,63,64,65,4096,65535,65536,65537,1000000,16777216,16777217,
            2147483646,2147483647,2147483648] do
    let value := cloneCount n
    IO.println s!"cloneCount {n} {value}"
    IO.println s!"cloneWords {value} {cloneLow value} {cloneHigh value}"
  for s in ["shape","text","solid","composition","unknown"] do
    for n in [:8] do
      let ok := motionInsert s (n.testBit 0) (n.testBit 1) (n.testBit 2)
      IO.println s!"motionInsert {s} {n} {bit (motionKind s)} {bit ok}"

def emitOriginalAlphaCases : IO Unit := do
  for a in [false,true] do
    for d in [false,true] do
      for p in [false,true] do
        IO.println s!"originalAlpha {bit a} {bit d} {bit p} {bit (originalAlphaCanPresent a d p)}"

def emitCoreCases : IO Unit := do
  for a in [false,true] do
    for b in [false,true] do
      for k in [false,true] do
        IO.println s!"videoSource {bit a} {bit b} {bit k} {videoRoute a b k}"
  for eligible in [false,true] do
    for target in [false,true] do
      for linked in [false,true] do
        for active in [false,true] do
          for keyed in [false,true] do
            IO.println s!"nativeCurveSource {bit eligible} {bit target} {bit linked} {bit active} {bit keyed} {videoRoute (videoNativeBound eligible target linked) active keyed}"
  for t in [:7] do
    IO.println s!"videoTime {t} {videoTime (Int.ofNat t) 2 3}"
  let nodes := [1,2,3]
  for mask in [:512] do
    let g := fun i => nodes.filter fun j => mask.testBit ((i-1)*3+j-1)
    IO.println s!"graph {mask} {bit (nodes.all (bounded g 32))}"
  for n in [:67] do
    let chain := fun i => if i < n then [i+1] else []
    IO.println s!"chain {n} {bit (bounded chain 32 0)} {bit (bounded chain 64 0)}"
  for i in [:5] do
    for j in [:5] do
      for k in [:5] do
        for scope in [:2] do
          let p : Project := ⟨nodes,fun _ => [],fun n =>
            let x := if n == 1 then i else if n == 2 then j else k
            if x == 0 then none else some x,fun n => if n == 3 then scope else 0⟩
          IO.println s!"parents {i} {j} {k} {scope} {bit (valid p)}"
  for i in [:9] do
    for j in [:9] do
      for t in [:11] do
        let a := (i : Int)-4
        let b := (j : Int)-4
        let s := (t : Int)-5
        IO.println s!"split {a} {b} {s} {bit (decide (a < s ∧ s < b))} {localTime a 3 (-2) s}"
  IO.println s!"empty {bit (bounded (fun _ => [0]) 32 1)}"
  for a in [(-1000000000001 : Int),-1000000000000,-1,0,1,1000000000000] do
    for d in [(-1 : Int),0,1,1999999,2000000,2000001] do
      IO.println s!"window {a} {a+d} {bit (window a (a+d))}"
  for mask in [:8] do
    let e := mask.testBit 0
    let b := mask.testBit 1
    let p := mask.testBit 2
    IO.println s!"ready {mask} {bit (ready e b p)}"
  for depth in [:65] do
    for live in [[],[1],[2],[1,2]] do
      let tab := (List.range depth).foldl child ⟨1,0⟩
      IO.println s!"root {depth} {bit (live.contains 1)} {bit (live.contains 2)} {(save tab live).getD 0}"
  for i in [:16] do
    IO.println s!"adjust {i} {bit (applies (i%2) ((i/2)%2) ((i/4)%2) (i/8))}"
  for i in [:32] do
    let fx := if i%2 == 0 then [(1, (i : Int)), (2, -1)] else [(2, -1), (1, (i : Int))]
    IO.println s!"fx {i} {((envelope fx 1).2).getD (-1)}"
  for i in [1:20] do
    let h := storeEdit (History.mk [] [20] []) [i,20]
    IO.println s!"history {i} {(undo h).now.headD 0} {((redo (undo h)).now.headD 0)}"
  for saved in [:8] do
    for current in [:8] do
      for active in [false,true] do
        let job : Worker := ⟨none,if active then some 1 else none,current,saved⟩
        IO.println s!"worker {saved} {current} {bit active} {bit (mayReport job)} {bit (cacheHit saved current active)}"
  for a in [:9] do
    for b in [:9] do
      let origin := (a : Int)-4
      let t := (b : Int)-4
      IO.println s!"wrap {origin} {t} {wrapTime origin t}"
  for flags in [:8] do
    IO.println s!"transition {flags} {bit (transition (flags.testBit 0) (flags.testBit 1) (flags.testBit 2))}"
  for flags in [:4] do
    IO.println s!"proxy {flags} {videoSource 1 2 (flags.testBit 0) (flags.testBit 1)}"
  for flags in [:16] do
    IO.println s!"blend {flags} {bit (canBlend (flags%2) (flags/2%2) (flags.testBit 2) (flags.testBit 3))}"

  for a in [:4] do
    for b in [:4] do
      for flag in [:2] do
        let rev := flag == 1
        IO.println s!"stretch {a} {b} {flag} {bit (orderedPair rev a b)}"
        let key : Option Int := if rev then some b else none
        IO.println s!"remap {a} {b} {flag} {videoTick a key}"
  for offset in [:4] do
    for speed in [1,2,3] do
      for looping in [false,true] do
        for tick in [:4] do
          IO.println s!"project {offset} {speed} {bit looping} {tick} {projectSource offset speed tick looping}"
  for n in [:33] do
    let order := renderOrder (List.range n)
    IO.println s!"stack {n} {order.length}"
    for idx in order do
      IO.println s!"track {idx}"
  for a in [:5] do
    for b in [:5] do
      for p in [false,true] do
        IO.println s!"reuse {a} {b} {bit p} {bit (reuseGraph a b p)}"
        IO.println s!"plugin {a} {b} {bit p} {selectPlugin a b p}"
  for n in [0,1,2,29,30,999,1000000,2147483646] do
    for fps in [24,25,30,60,240] do
      IO.println s!"mid {n} {fps} {midpointTick n / 2}"
  for r in [1,2,3,4] do
    for d in [:5] do
      for s in [:5] do
        IO.println s!"working {r} {d} {s} {workingValue r d * 10 + workingValue (5-r) s}"
  for src in [1,2,3,4] do
    for dst in [1,2,3,4] do
      for mode in [:4] do
        IO.println s!"view {src} {dst} {mode} {bit (needsView src dst mode)}"
  for f in [:16] do
    IO.println s!"directexr {f} {bit (directExr (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3))}"
  for f in [:32] do
    IO.println s!"route {f} {gpuRoute (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3) (f.testBit 4)}"
  for f in [:8] do
    IO.println s!"present {f} {bit (directPreview (f.testBit 0) (f.testBit 1) (f.testBit 2))}"
  for a in [:5] do
    for b in [:5] do
      for mask in [:5] do
        for dst in [:5] do
          IO.println s!"dispatch {a} {b} {mask} {dst} {bit (safeDispatch a b mask dst)}"
  for d in [:6] do
    for n in [:18] do
      for h in [:2] do
        IO.println s!"storage {d} {n} {h} {pixelBytes d} {bit (canReserve n (pixelBytes d) 16)} {bit (flushBatch n 16 (h == 1))}"
  for n in [:19] do
    for k in [:10] do
      for b in [:2] do
        IO.println s!"stripe {n} {k} {b} {stripeRows n k (b == 1)}"
  for n in [:8] do
    IO.println s!"device {n} {bit (deviceAllowed (n.testBit 0) (n.testBit 1) (n.testBit 2))}"
  for f in [:8] do
    for i in [:4] do
      for j in [:4] do
        IO.println s!"reuseframe {f} {i} {j} {bit (reuseSample (f.testBit 0) (f.testBit 1) (f.testBit 2) i j)}"
  for f in [:16] do
    IO.println s!"shaderview {f} {bit (shaderView (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3))}"
  for f in [:16] do
    let a := f.testBit 0
    let b := f.testBit 1
    let c := f.testBit 2
    let d := f.testBit 3
    IO.println s!"ahead {f} {bit (permitAhead a b c d)} {bit (hitAhead a b c d)}"
  for w in [0,1,4096,4097,8192,8193] do
    for h in [1,2304,2305,4608,4609] do
      for b in [:2] do
        IO.println s!"canvas {w} {h} {b} {bit (canvasFits w h (b == 1))} {retryRows h (b == 1)}"
  for f in [:16] do
    IO.println s!"reusenode {f} {bit (reuseNode (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3))}"
  for b in [:18] do
    for u in [:19] do
      IO.println s!"localheap {u} {b} {bit (allowLocal u b 2)}"
  for a in [:2] do
    for b in [:3] do
      for e in [0,1,2,33,128,129] do
        IO.println s!"lut {a} {b} {e} {bit (lutSupported a b e)}"
  for f in [:4] do
    IO.println s!"hostwait {f} {bit (hostWait (f.testBit 0) (f.testBit 1))}"
  for f in [:32] do
    IO.println s!"join {f} {bit (takePrediction (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3) (f.testBit 4))}"
  for f in [:8] do
    let a := f.testBit 0
    let b := f.testBit 1
    let c := f.testBit 2
    IO.println s!"playback {f} {playbackRoute a b c} {bit (publishPreview a b c)}"
  for u in [:10] do
    for n in [:10] do
      IO.println s!"admission {u} {n} {bit (admission u n 8)}"
  for f in [:16] do
    for n in [1,7,8,9,4095,4096] do
      IO.println s!"cachelevel {f} {n} {previewEdge n 4 (f.testBit 0)} {cacheShare n} {bit (archiveHit (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3))}"
  for y in [:16] do
    for h in [0,1,3,8,16] do
      IO.println s!"roi {y} {h} {roiStart y h} {roiEnd y 5 h 16}"
  for u in [0,1,16777215,16777216] do
    for n in [0,1,2,16777216] do
      IO.println s!"lutbuffer {u} {n} {bit (lutFits u n)}"
  for f in [:8] do
    for a in [:12] do
      IO.println s!"bank {f} {a} {bit (nextBank (f.testBit 0))} {bit (waitResource (f.testBit 0) (f.testBit 1) (f.testBit 2))} {trimBytes 5 a 3}"
  for f in [:16] do
    IO.println s!"paired {f} {bit (pairFrames (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3))}"
  for f in [:16] do
    IO.println s!"ofxsample {f} {bit (ofxSample (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3))}"
  for f in [:32] do
    IO.println s!"bake {f} {bit (useBake (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3) (f.testBit 4))}"
  for f in [:8] do
    IO.println s!"edge {f} {bit (demandEdge (f.testBit 0) (f.testBit 1) (f.testBit 2))}"
  for x in [:7] do
    for y in [:7] do
      IO.println s!"covers {x} {y} {bit (coversDemand 1 5 x y)}"
  for f in [:8] do
    for cost in [:6] do
      IO.println s!"job {f} {cost} {bit (admitJob 2 cost 5 (f.testBit 0) (f.testBit 1) (f.testBit 2))}"
      IO.println s!"resume {f} {cost} {bit (resumeAt (f.testBit 0) cost 3)}"
  for d in [:5] do
    for s in [:5] do
      IO.println s!"bits {d} {s} {proxyBits d s}"

def emitWorkspaceCases : IO Unit := do
  for (a,b,p,n) in ([(0,0,17,4),(17,21,8,3),(8,21,19,7),(8,21,9,2),
                      (8,21,3,0),(8,21,32,-1)] : List (Int × Int × Int × Int)) do
    let (x,y) := precompSpan a b p n
    for offset in [-1,2,y-x] do
      IO.println s!"precompSpan {a} {b} {p} {n} {offset} {x} {y} {precompEntry x y offset}"
  for i in [0,50,74,75,99,100,125,150,175,200,250,300,400,401,800] do
    for h in [0,13,14,16,17,24,32,96,97,4096] do
      IO.println s!"scopeRow {i} {h} {scopeRow i h}"
  for h in [14:97] do
    IO.println s!"lockRadius {h} {lockRadius h}"
  for settings in [false,true] do
    for precompose in [false,true] do
      let (key,shift) := defaultChord settings precompose
      IO.println s!"defaultChord {bit settings} {bit precompose} {key} {bit shift}"
  for video in [false,true] do
    for tagged in [false,true] do
      for color in [0,0x40c0,0xffffff,0x1000000,0x14848c8,0x1c84848] do
        let (result,owned) := videoTint video tagged color 0x14848c8
        IO.println s!"videoTint {bit video} {bit tagged} {color} {result} {bit owned}"
  for rgb in [(-1 : Int),0,1,1122867,16777215,16777216] do
    IO.println s!"tabColor {rgb} {tabColor rgb 35}"
  for n in [:3] do
    let mode := if n = 0 then AppearanceTheme.follow else if n = 1 then .dark else .light
    for rgb in [(-2 : Int),-1,0,1,0x3c3c3c,0x757575,0x807060,0xffffff,0x1000000] do
      IO.println s!"panelCanvas {n} {rgb} {panelCanvas mode rgb}"
  for i in [:5] do
    for j in [:5] do
      let out := (moveRow [1,2,3] i j).foldl (fun n x => n*10+x) 0
      IO.println s!"moveRow {i} {j} {out}"
  for i in [:16] do
    let a := i.testBit 0
    let b := i.testBit 1
    let c := i.testBit 2
    let d := i.testBit 3
    IO.println s!"scopeGate {i} {bit (tabAllowed a b c d)} {viewerScopeDecision a b c d} {bit (scopeVisible a b c d)} {bit (restoreTransport a b)}"
    IO.println s!"scopeRestore {i} {bit (keepScope a b)} {bit (keepSelection c d)} {bit (captureAllowed a d)} {bit (rememberTransport b c)}"
  for i in [:3] do
    for j in [:3] do
      for l in [false,true] do
        let pin := afterPinClose (some i) j
        IO.println s!"scopeClose {i} {j} {bit l} {afterTabClose i j 3 l} {pin.getD 99}"
  for aliasName in ["", "煙"] do
    for takeName in ["", "Composition", "Intro", "変更"] do
      let a := if aliasName.isEmpty then "-" else aliasName
      let t := if takeName.isEmpty then "-" else takeName
      let name := tabName aliasName takeName "Comp123"
      IO.println s!"tabName {a} {t} {name}"
  let slots := (List.range 32).map (· + 1)
  for i in [:33] do
    let mask := 2 ^ i - 1
    IO.println s!"freeToolbar {mask} {firstFreeToolbar (fun n => mask.testBit (n-1)) slots}"
  for mask in [2863311530,2147483649,4294967293] do
    IO.println s!"freeToolbar {mask} {firstFreeToolbar (fun n => mask.testBit (n-1)) slots}"
  for f in [:16] do
    let a := f.testBit 0
    let b := f.testBit 1
    let c := f.testBit 2
    let d := f.testBit 3
    IO.println s!"nativeTab {f} {nativeDestination 17 23 a b c d} {bit (keepTabLink a b c)} {bit (nativeHandoff a b c d)} {bit (mayLabelTab a b c d)}"
  for h in [0,13,14,16,17,20,24,28,32,48,64,96,97] do
    let u := rowPitch h
    for w in [0,8*h-1,8*h,8*h+u-1,8*h+u,8*h+3*u,8*h+11*u,8*h+12*u-1,8*h+12*u,
              24*u-1,24*u,32768,32769] do
      IO.println s!"rowTools {w} {h} {u} {rowButtons w h}"
  for n in [:13] do
    for i in [:n+1] do
      IO.println s!"rowSettings {n} {i} {bit (rowSettings n i)}"
  for mask in [:32] do
    let ok := rowAllowed (mask.testBit 0) (mask.testBit 1) (mask.testBit 2) (mask.testBit 3) (mask.testBit 4)
    IO.println s!"rowAllowed {mask} {bit ok}"
  for mask in [:32] do
    let expected := toolbarRegister (mask.testBit 0) (mask.testBit 1) (mask.testBit 2) (mask.testBit 3) (mask.testBit 4)
    IO.println s!"toolbarRegister {mask} {bit expected}"
  for n in [0,1,8,9,16,17,32,33] do
    for s in [0,1,2] do
      for owned in [false,true] do
        IO.println s!"nativeToolbar {n} {s} {bit owned} {bit (nativeToolbar n s owned)}"
        for m in [:5] do
          IO.println s!"workspaceToolbar {n} {s} {m} {bit owned} {bit (workspaceToolbar n s m owned)}"
  for o in [false,true] do
    for v in [false,true] do
      for c in [false,true] do
        IO.println s!"updaterLaunch {bit o} {bit v} {bit c} {bit (updaterLaunchAllowed o v c)}"
  for n in [0,1,2,3,4,16] do
    for saved in [false,true] do
      IO.println s!"videoTop {n} {bit saved} {bit (videoTop n saved)}"
  for mask in [:16] do
    let showLog := videoLog (mask.testBit 0) (mask.testBit 1) (mask.testBit 2) (mask.testBit 3)
    IO.println s!"videoLog {mask} {bit showLog}"
  for dpi in [100,125,150,175,200,300,400] do
    let x := (120*dpi+99)/100
    let y := (54*dpi+99)/100
    for w in [0,x-1,x,x+1] do
      for h in [y-1,y,y+1] do
        for video in [false,true] do
          IO.println s!"thumb {bit video} {w} {h} {dpi} {bit (thumbnailVisible video w h dpi)}"
  for ms in [0,5000,5400,11000,52000] do
    for zoom in [2204,2222,2241,11530] do
      for width in [80,1136,1153] do
        IO.println s!"thumbPixel {ms} {zoom} {width} {thumbnailPixel ms zoom width}"
  for previous in [0,3,100] do
    for last in [3,10,100] do
      for left in [0,3,10,20,100] do
        let stop := thumbnailPrefix previous last
        IO.println s!"thumbPrefix {previous} {last} {left} {stop} {bit (decide (left < stop))}"
  for mask in [:8] do
    let start := thumbnailStart (mask.testBit 0) (mask.testBit 1) (mask.testBit 2)
    IO.println s!"thumbStart {mask} {bit start}"
  for w in [0,1,2,3] do
    for side in [0,1,2,3,4,5] do
      for used in [false,true] do
        IO.println s!"slotCost {w} {side} {bit used} {slotCost w side used}"
  for s in [false,true] do
    for r in [false,true] do
      for v in [false,true] do
        IO.println s!"keepLayout {bit s} {bit r} {bit v} {bit (keepLayout s r v)}"

def emitViewerColorCases : IO Unit := do
  for armed in [false,true] do
    for current in [false,true] do
      for single in [false,true] do
        for onCanvas in [false,true] do
          for covered in [false,true] do
            IO.println s!"colorPick {bit armed} {bit current} {bit single} {bit onCanvas} {bit covered} {bit (allowColorPick armed current single onCanvas covered)}"

def emitVecCases : IO Unit := do
  for a in [1,2,3,4,5] do
    for b in [0,1,2,3,4,5] do
      for k in [0,1,2,3,4,5] do
        for f in [:8] do
          IO.println s!"fixedVec {a} {b} {k} {bit (f.testBit 0)} {bit (f.testBit 1)} {bit (f.testBit 2)} {vecRoute a b k (f.testBit 0) (f.testBit 1) (f.testBit 2)}"


def emitHDRChipCases : IO Unit := do
  for same in [false,true] do
    for settled in [false,true] do
      for rgb in [false,true] do
        for profile in [false,true] do
          IO.println s!"hdrChip {bit same} {bit settled} {bit rgb} {bit profile} {bit (hdrChipReady same settled rgb profile)}"


def emitViewerCoverageCases : IO Unit := do
  emitOriginalAlphaCases
  emitVecCases
  emitHDRChipCases
  for i in [0, 1, 15, 51, 127, 255] do
    for b in [0, 1, 15, 51, 127, 255] do
      for a in [0, 1, 63, 127, 128, 254, 255] do
        IO.println s!"viewerCoverage {i} {b} {a} {viewerCoverage i b a}"

def gizmoCases : IO Unit := do
  for mask in [:8] do
    let flag := fun i => mask.testBit i
    IO.println s!"gizmoVisible {mask} {bit (gizmoVisible (flag 0) (flag 1) (flag 2))} {bit (gizmoPress (flag 0) (flag 1) (flag 2))}"
  for slot in [0,1,2,3,4,5,6,64] do
    for mask in [:8] do
      let flag := fun i => mask.testBit i
      IO.println s!"gizmoSlot {slot} {mask} {bit (gizmoSlot slot (flag 0) (flag 1) (flag 2))}"
  for mask in [:16] do
    let flag := fun i => mask.testBit i
    IO.println s!"gizmoApply {mask} {bit (gizmoApply (flag 0) (flag 1) (flag 2) (flag 3))}"

def emitContestedRows : IO Unit := do
  for h in [0,1,2,15,16,17,31,32,33,720,1081,4294967295] do
    for first in [0,1,15,16,45,719,1080,4294967294,4294967295] do
      IO.println s!"contestedEnd {h} {first} {contestedEnd h first}"

def existingCases : IO Unit := do
  emitViewerCoverageCases
  emitViewerColorCases
  emitWorkspaceCases
  emitCoreCases
  for i in [0, 1, 2, 3, maxSignal - 1, maxSignal] do
    for c in [0, 1, 2, 3, maxSignal - 1, maxSignal] do
      for ok in [false, true] do
        IO.println s!"point {i} {c} {bit ok} {signalAfter i ok} {pendingSignal i c}"
  for f in [:16] do
    let a := f.testBit 0
    let b := f.testBit 1
    let c := f.testBit 2
    let d := f.testBit 3
    IO.println s!"terminal {f} {bit (demandRoom a b c)} {parallelPrefix [a,b,c,d]} {bit (canonicalState a b)}"
    IO.println s!"hostflight {f} {bit (keepPreview a b c d)} {bit (shareExport a b c d)}"
    IO.println s!"owner {f} {routeDemand a b c d} {bit (exactProxy a b c d)}"
    IO.println s!"cancel {f} {priority a b} {bit (stopWork a b c)}"
    IO.println s!"timeline {f} {bit (timelineEnabled a b c)} {bit (timelineEnabled a b (publishedTimeline c d))}"
  for used in [:7] do
    for cost in [:7] do
      for gpu in [:7] do
        IO.println s!"budgets {used} {cost} {gpu} {bit (permitsWork 5 used cost gpu 5 1)} {bit (bankReady used cost)}"
  for f in [:16] do
    let a := f.testBit 1
    let l := f.testBit 2
    IO.println s!"workspace {f} {bit (usePinned (f.testBit 0) a l (f.testBit 3))} {workspaceTarget a l 11 22}"
  for x in [(-4 : Int), 0, 2, 9] do
    IO.println s!"viewtime {x} {viewerParent 10 3 x}"
  for m in [:4] do
    for x in [:16] do
      IO.println s!"viewer {m} {x} {viewerSide m x 8} {bit (viewerInside 3 12 x)} {bit (viewerDirect (x.testBit 0) (x.testBit 1) (x.testBit 2) (x.testBit 3))}"
  for f in [:16] do
    IO.println s!"panel {f} {panelMode (f.testBit 0) (f.testBit 1) (f.testBit 2) (f.testBit 3)}"

  for s in [:7] do
    for op in [:16] do
      IO.println s!"kernel {s} {op} {bit (kernelAppend s op)} {kernelCode 3 s op}"
  for op in [0,15,2097151,spatialDispatch] do
    for id in [:185] do
      IO.println s!"catalogKey {op} {id} {catalogKey op id}"
  for first in [true,false] do
    for finished in [:3] do
      for cold in [:3] do
        IO.println s!"warmup {bit first} {finished} {cold} {bit (needsWarmup first finished cold)}"
  for used in [0,14,64,4096,4097] do
    for count in [0,1,14,15,65,4096] do
      IO.println s!"stream {used} {count} {bit (fitsStream used count 4096)}"
  for issued in [:4] do
    for completed in [:4] do
      IO.println s!"retire {issued} {completed} {(streamStart issued completed 27).getD 99}"
  for id in [:185] do
    for argc in [:20] do
      IO.println s!"pointProgram {id} {argc} {pointOperation id argc}"
    for stage in [:3] do
      for depth in [:5] do
        let axis := blurPassAxis id stage
        IO.println s!"blurPass {id} {stage} {depth} {blurPassCount id} {axis} {blurPassDepth axis depth} {blurPassHalo id 3 5 axis} {bit (blurPassNeeded axis 0)}"
    for x in [0,1,2,4,8,16] do
      for y in [0,1,2,4,8,16] do
        let n := spatialHalo id x y
        IO.println s!"spatialHalo {id} {x} {y} {n} {accumulateHalo 11 5 n}"
  for a in [:16] do
    for b in [:16] do
      for ok in [false,true] do
        IO.println s!"variant {a} {b} {bit ok} {specializedKey a b ok}"
  for bits in [:8] do
    IO.println s!"output {bits} {bit (fuseOutput (bits.testBit 0) (bits.testBit 1) (bits.testBit 2))}"
  for bits in [:4] do
    IO.println s!"computeWait {bits} {computeWaitMs (bits.testBit 0) (bits.testBit 1)}"
  for h in [0,1,17,1081] do
    for y in [0,1,16,1080] do
      for step in [1,8,64] do
        IO.println s!"cpuStripe {h} {y} {step} {stripeEnd h y step}"
  for a in [false,true] do
    for b in [false,true] do
      IO.println s!"retrySoftware {bit a} {bit b} {bit (retrySoftware a b)}"
      IO.println s!"chosenBackend {bit a} {bit b} {chosenBackend a b}"
      for h in [false,true] do
        for s in [false,true] do
          IO.println s!"privateLoader {bit a} {bit b} {bit h} {bit s} {loaderRoute a b h s}"

  for frame in [0,1,7,64,1000] do
    for distance in [0,1,7,16,256] do
      IO.println s!"earlier {frame} {distance} {earlierFrame frame distance}"
  for argc in [26,27,28,29] do
    IO.println s!"pointProgram 146 {argc} {pointOperation 146 argc}"
  for id in [:185] do
    IO.println s!"timeStage {id} {bit (timeStage id)}"
  for stages in [0,1,4,257] do
    for edge in [0,1,3,4,256,257] do
      IO.println s!"timePrefix {stages} {edge} {(timePrefix stages edge).getD 999}"
  for t in [:5] do
    for c in [:5] do
      for adj in [false,true] do
        IO.println s!"replayLayer {t} {c} {bit adj} {bit (replayLayer t c adj)}"
  for t in [:7] do
    IO.println s!"heldValue {t} {heldValue 5 1 4 t}"
  for n in [1,2,512,513] do
    for k in [:3] do
      IO.println s!"videoSlot {n} {k} {videoSlot (List.replicate k n)}"
  for a in [0,1,500000,1000000] do
    for b in [0,1,500000,1000000,1000001] do
      IO.println s!"validStop {a} {b} {bit (validStop a b)}"
  for a in [false,true] do
    for l in [false,true] do
      for p in [false,true] do
        for r in [false,true] do
          IO.println s!"guideEdit {bit a} {bit l} {bit p} {bit r} {bit (guideEdit a l p r)}"
  for id in [12,13,14] do
    for radius in [9,32,255,256] do
      let n := spatialHalo id radius radius
      IO.println s!"spatialHalo {id} {radius} {radius} {n} {accumulateHalo 11 5 n}"
  for w in [1,2,64,65] do
    for h in [1,2,64,65] do
      for c in [1,2,3,4] do
        IO.println s!"gridWords {w} {h} {c} {gridWords w h c}"
  for id in [86,97,103,104,109] do
    IO.println s!"stopStride {id} {stopStride id}"
  for n in [0,1,16,17,256,257] do
    IO.println s!"sampleCount {n} {sampleCount n}"
  for c in [:6] do
    for s in [:6] do
      IO.println s!"upstreamCut {c} {s} {(upstreamCut c s).getD 999}"
  for n in [0,1,7,8,9,16,32,64,127,128,129] do
    IO.println s!"audioBands {n} {bit (audioBands n)}"
  for p in [false,true] do
    for s in [false,true] do
      for m in [:8] do
        IO.println s!"guideMode {bit p} {bit s} {m} {guideMode p s m}"
  for n in [0,1,5,63,64,65] do
    IO.println s!"ghostCount {n} {bit (ghostCount n)}"
  for i in [false,true] do
    for d in [false,true] do
      for f in [false,true] do
        IO.println s!"shapeBlend {bit i} {bit d} {bit f} {bit (interpolateShape i d f)}"
  for a in [0,500000,1000000,1000001] do
    for b in [0,500000,1000000,1000001] do
      IO.println s!"handles {a} {b} {bit (validHandles a b)}"
  for n in [0,1,2,64,65] do
    for i in [0,1,63,64] do
      IO.println s!"guideSlot {n} {i} {bit (guideSlot n i)}"
  for s in [false,true] do
    for n in [0,1,2,16,65536] do
      IO.println s!"stabilize {bit s} {n} {stabilizationPass s n}"
  for i in [false,true] do
    for c in [false,true] do
      for s in [false,true] do
        for a in [false,true] do
          IO.println s!"allowSample {bit i} {bit c} {bit s} {bit a} {bit (allowSample i c s a)}"
  for f in [false,true] do
    for i in [:4] do
      for j in [:4] do
        IO.println s!"siblingStage {bit f} {i} {j} {bit (siblingStage f i j)}"
  for x in [0,1,7] do
    for k in [1,2,5] do
      for t in [0,3] do
        IO.println s!"handleAxis {x} {k} {t} {handleAxis x k t}"
  for n in [0,1,2,3,4,63,64,65] do
    IO.println s!"pathCount {n} {bit (pathCount n)}"
  for w in [0,1,1024,1025] do
    for h in [0,1,128,129] do
      IO.println s!"textMask {w} {h} {textMaskSize w h}"
  for id in [8,183,1023,1024,65535,65536] do
    for n in [0,1,8,9] do
      IO.println s!"packagePoint {id} {n} {bit (packagePoint id n)}"
  for id in [183,1023,1024,65535,65536] do
    for n in [0,1,9,64,65] do
      for h in [0,4095,4096,4097] do
        IO.println s!"spatialPackage {id} {n} {h} {bit (spatialPackage id n h)}"
  for f in [false,true] do
    for s in [1,16] do
      for i in [1,16,256] do
        IO.println s!"referenceDelta {bit f} {s} {i} {referenceDelta f s i}"
  for t in [false,true] do
    for s in [false,true] do
      for m in [false,true] do
        IO.println s!"remapBinding {bit t} {bit s} {bit m} {bit (remapBinding t s m)}"
  for s in [false,true] do
    for slot in [0,1,63,64] do
      for n in [0,1,64] do
        IO.println s!"packageInput {bit s} {slot} {n} {(packageInput s slot n).getD 999}"
  for old in [1,2,3] do
    IO.println s!"splitControl {old} {splitControl old [(1,2),(2,4)]}"
  for name in ["Audio", "Video", "Compositing", "video", "unknown"] do
    IO.println s!"workspaceMenu {name} {menuWorkspace name}"
  for s in [false,true] do
    for c in [false,true] do
      for m in [false,true] do
        IO.println s!"showScrub {bit s} {bit c} {bit m} {bit (showScrub s c m)}"
  for left in ([0,1,2,999997,999998,999999,1000000] : List Int) do
    for right in ([0,1,2,999997,999998,999999,1000000] : List Int) do
      IO.println s!"rampGap {left} {right} {bit (rampGap left right)}"

def emitTransportCases : IO Unit := do
  let last : Nat := 18446744073709551615
  for playing in [false,true] do
    for presented in [false,true] do
      for continuous in [false,true] do
        for step in [0,1,2,19,last] do
          let (shown,drops) := viewerMeterDelta playing presented continuous step
          IO.println s!"viewerMeter {bit playing} {bit presented} {bit continuous} {step} {shown} {drops}"
  let stamps := [(0,0),(1,1),(2,2),(2,3),(2,4),(3,4),(last-1,last-1),
                 (last,last),(last,0),(last-1,0)]
  for (before,after) in stamps do
    IO.println s!"scrubStable {before} {after} {bit (scrubStable before after)}"
  -- QPC may report the next vblank. Probe the lead boundary, exact grid
  -- hits, samples up to two periods in either direction and both clock ends.
  let step := 16666667
  let lead := step / 6
  let clock := 100000000
  for (n,v,p) in [(0,0,step),(1,0,step),(1,2,step),(1,1,0),
                  (1,1,8333332),(1,1,8333333),(1,1,25000000),(1,1,25000001),
                  (1,1,step),(step,1,step),(step+1,1,step),(2*step,1,step),
                  (2*step+1,1,step),(2*step+2,1,step),(last,last,step),
                  (last-1,last-step,step),(last-1,last-step+1,step),(last,1,last),
                  (0,1,step),(0,lead-1,step),(0,lead,step),(0,lead+1,step),
                  (clock,clock+8000000,step),(clock,clock+15000000,step),
                  (clock,clock+lead-1,step),(clock,clock+lead,step),(clock,clock+lead+1,step),
                  (clock,clock+step+lead,step),(clock,clock+2*step,step),(clock,clock+2*step+1,step),
                  (clock,clock-2*step,step),(clock,clock-2*step-1,step),
                  (last-lead-1,last,step),(last-lead,last,step),
                  (last-1,last-step+lead,step),(last-1,last-step+lead+1,step),
                  (last-2*step,last,step),(last-2*step-1,last,step)] do
    IO.println s!"scrubPhase {n} {v} {p} {scrubPhase n v p}"
  for a in [false,true] do
    for b in [false,true] do
      IO.println s!"scrubMailbox {bit a} {bit b} {bit (scrubMailbox a b)}"
      for (v,origin,x,k,l,h) in ([(0,100,90,1,-100,100),(2,100,101,1,-10,10),
                              (0,0,0,1,0,1),(0,1,-30,2,0,10),(9,11,33,2,0,10),
                              (1,32767,-32768,1,-16384,16384)] : List (Int × Int × Int × Int × Int × Int)) do
        let result := scrubTenths v origin x k l h a b
        IO.println s!"scrubTenths {v} {origin} {x} {k} {l} {h} {bit a} {bit b} {result}"
      for c in [false,true] do
        IO.println s!"scrubReuse {bit a} {bit b} {bit c} {bit (scrubReuse a b c)}"
        for (n,t,l) in [(0,0,0),(0,0,1),(0,1,1),(116,100,17),(117,100,17),
                        (118,100,17),(last,last-1,2),(last,0,last),(0,last,1),(last,last,last)] do
          IO.println s!"scrubLive {bit a} {bit b} {bit c} {n} {t} {l} {bit (scrubLive a b c n t l)}"
        for d in [false,true] do
          IO.println s!"scrubCanShow {bit a} {bit b} {bit c} {bit d} {bit (scrubCanShow a b c d)}"
          for (before,after) in stamps do
            let expected := scrubSelect 42 (-17) a b c d before after
            IO.println s!"scrubSelect {bit a} {bit b} {bit c} {bit d} {before} {after} {expected}"
          for e in [false,true] do
            let flags := s!"{bit a} {bit b} {bit c} {bit d} {bit e}"
            IO.println s!"scrubSampleCursor {flags} {bit (scrubSampleCursor a b c d e)}"
            IO.println s!"scrubEligible {flags} {bit (scrubEligible a b c d e)}"
            IO.println s!"rawExactSource {flags} {bit (rawExactSource a b c d e)}"
            IO.println s!"rawDirectInput {flags} {bit (rawDirectInput a b c d e)}"
  for (a,t,n) in [(0,13333333,1),(13333333,13333333,12345),(1,2,2),(2,1,2),
      (0,0,0),(0,last,last-1),(last,1,0),(0,15000000,1000000)] do
    IO.println s!"armSlot {a} {t} {n} {armSlot a t n}"
  for l in [false,true] do
    for r in [false,true] do
      for (a,b) in [(0,last),(last,0),(1,1)] do
        IO.println s!"evictBefore {bit l} {bit r} {a} {b} {bit (evictBefore l r a b)}"
  for f in [false,true] do
    for (p,l) in [(0,0),(0,last),(1,0),(1,7),(1,8),(2,31),(2,32),(last,last),
        (last/16,last),(last/16+1,last),(last/8,last),(last/8+1,last)] do
      IO.println s!"bridgeSlots {bit f} {p} {l} {bridgeSlots f p l}"
  for r in [false,true] do
    for l in [false,true] do
      for c in [false,true] do
        IO.println s!"hostHeapOrder {bit r} {bit l} {bit c} {hostHeapOrder r l c}"
  for (s,r,p,e) in [(0,0,0,0),(last,last,last,last),(1,3000000,last,0),
      (30000000,16666667,250000,300000),(30000000,0,500000,500000),
      (500000,16666667,500000,1234),(500001,16666667,500000,0),
      (123456,1500,0,last),(last,3000000,300000,750000),(last,16,500000,0)] do
    IO.println s!"wakeTarget {s} {r} {p} {e} {wakeTarget s r p} {wakeEstimate p e}"
  for elapsed in [0,1,2,3,6,7,8,9,4294967295] do
    IO.println s!"bridgeHorizon {elapsed} {bridgeHorizon elapsed}"
  for flags in [:32] do
    let b := fun i => flags.testBit i
    let plan := bridgePlan (b 0) (b 1) (b 2) (b 3) (b 4)
    IO.println s!"bridgePlan {flags} {plan} {bit (bridgeDeliver (b 0) (b 2) (b 4))}"
  for (s,n) in [(85,33),(84,85),(85,86),(0,0),(last,0),(0,last),(last,last),(1,1)] do
    IO.println s!"frameDeadline {s} {n} {frameDeadline s n}"
  for (b,a) in [(0,0),(1,1),(2,2),(2,3),(2,4),(last,last),(last-1,last-1),(last,0)] do
    IO.println s!"bridgeStable {b} {a} {bit (bridgeStable b a)}"
  for active in [false,true] do
    for (r,l,h) in ([(300,270,300),(270,270,300),(269,270,300),(299,270,300),
      (-1,0,1),(2,1,1),(7,-1,3),(9,5,4)] : List (Int × Int × Int)) do
      IO.println s!"playbackFrame {bit active} {r} {l} {h} {playbackFrame active r l h}"
  -- Sample immediately around the grid and at the limits of a 64-bit clock.
  for (n,d,p) in [(0,0,0),(0,1,0),(0,0,1),(1,1,1),(0,1,1),
                  (99,100,17),(100,100,17),(116,100,17),(117,100,17),(118,100,17),
                  (50000000,0,16666667),(50000001,0,16666667),(last,0,1),(last,last,1),
                  (last-1,0,1),(last-1,last,last),(0,0,last),(1,1,last),
                  (last-1,last-17,17),(last-1,last-16,17)] do
    IO.println s!"scrubAdvance {n} {d} {p} {scrubAdvance n d p}"
  for align in [false,true] do
    for r in [0,2999999,3000000,3000001,16666666,16666667,24999999,25000000,25000001,last] do
      let h := r / 2
      let before := r - h
      for d in [0,before-1,before,before+1,1000000000,last-h-1,last-h,min last (last-h+1),last] do
        IO.println s!"handoffTarget {bit align} {d} {r} {handoffTarget align d r}"
  for (slot,deadline) in [(0,0),(0,last),(1,0),(1,1),(84999998,84999999),
                          (84999999,84999999),(85000000,84999999),
                          (last-1,last),(last,last),(last,last-1)] do
    IO.println s!"eligibleSlot {slot} {deadline} {eligibleSlot slot deadline}"
  -- Test the midpoint, both hysteresis thresholds, stale predictions,
  -- unavailable refresh data and grids on either side of overflow.
  for (d,e,r) in [(0,0,8),(1,0,8),(5,5,0),(7,8,8),(16,8,8),
                  (last-2,last-4,5),(last,last,1),(1,1,last),
                  (last-1,last-4,4),(last-2,last-4,4),
                  (1,1,last-1),(last/2,1,last-1),(last-1,1,last-1),
                  (8333333,1,16666667),(8333335,1,16666667),
                  (12500001,1,16666667),(12500002,1,16666667)] do
    for p in [0,e,min (e+r) last,last] do
      IO.println s!"chooseSlot {d} {e} {r} {p} {chooseSlot d e r p}"
  for r in [1,2,3,4,5,6,7,8,9] do
    for offset in [:r] do
      for p in [0,100,100+r,101+r] do
        let d := 100 + offset
        IO.println s!"chooseSlot {d} 100 {r} {p} {chooseSlot d 100 r p}"
  for a in [false,true] do
    for n in [0,1,2,3,last] do
      IO.println s!"transportCanIssue {bit a} {n} {bit (transportCanIssue a n)}"
    for b in [false,true] do
      for (now,target,deadline) in [(0,0,0),(1,0,1),(0,1,2),(1,1,2),(2,1,2),
                                    (3,1,2),(2,2,1),(last-1,last,last),(last,last,last)] do
        let result := transportCanPresent a b now target deadline
        IO.println s!"transportCanPresent {bit a} {bit b} {now} {target} {deadline} {bit result}"
      IO.println s!"transportPresented {bit a} {bit b} {bit (transportPresented a b)}"
      for c in [false,true] do
        for (now,sample,limit) in [(0,0,0),(0,0,1),(0,1,2),(33,1,33),(34,1,33),(35,1,33),
                                   (last,last-1,2),(last,0,last),(0,last,1)] do
          let result := transportLive a b c now sample limit
          IO.println s!"transportLive {bit a} {bit b} {bit c} {now} {sample} {limit} {bit result}"
  for (first,after) in ([(-1,5),(3,3),(4,3),(0,1),(0,9),(12,42),
                         (0,9223372036854775807),(9223372036854775804,9223372036854775807)] : List (Int × Int)) do
    for frame in [first-1,first,first+1,after-1,after] do
      for steps in [0,1,2,8,9,29,30,9223372036854775807,last] do
        let result := transportAdvance first after frame steps
        IO.println s!"transportAdvance {first} {after} {frame} {steps} {result}"

def emitViewportCases : IO Unit := do
  for r in [0,1,2,3,4,5] do
    for s in [1,1920,1921] do
      for d in [0,1,480,640,960,961,1920] do
        let k := previewScale r s d
        IO.println s!"previewScale {r} {s} {d} {k} {viewerExtent s k}"
  for active in [false,true] do
    for x in [0,7,8,16] do
      for y in [0,8] do
        for a in [0,1,127,128,254,255] do
          let b := backdrop active x y
          IO.println s!"overGrid {bit active} {x} {y} {a} {b} {overGrid a a b}"
  for n in [0,15999999,16000000,33000000,199999999,200000000,18446744073709551615] do
    IO.println s!"idleBackoff {n} {idleBackoff n}"

def emitThumbnails : IO Unit := do
  for mask in [:64] do
    let openItem := compositionClick (mask.testBit 0) (mask.testBit 1) (mask.testBit 2)
      (mask.testBit 3) (mask.testBit 4) (mask.testBit 5)
    IO.println s!"compClick {mask} {bit openItem}"
  for mask in [:16] do
    let reuse := thumbnailReuse (mask.testBit 0) (mask.testBit 1) (mask.testBit 2) (mask.testBit 3)
    IO.println s!"thumbReuse {mask} {bit reuse}"

def emitIdleCases : IO Unit := do
  for a in [false,true] do
    for n in [0,1,4,8,4294967295] do
      IO.println s!"idleThreads {bit a} {n} {idleThreads a n}"
    for b in [false,true] do
      for c in [false,true] do
        for d in [false,true] do
          IO.println s!"idleHit {bit a} {bit b} {bit c} {bit d} {bit (idleHit a b c d)}"
          for e in [false,true] do
            IO.println s!"idlePublish {bit a} {bit b} {bit c} {bit d} {bit e} {bit (idlePublish a b c d e)}"
            for f in [false,true] do
              for g in [false,true] do
                IO.println s!"idleAdmit {bit a} {bit b} {bit c} {bit d} {bit e} {bit f} {bit g} {bit (idleAdmit a b c d e f g)}"
  for (first,after) in ([(-1,5),(3,3),(4,3),(0,1),(0,9),(2,8),(7,10),
                         (0,9223372036854775807),(9223372036854775804,9223372036854775807)] : List (Int × Int)) do
    for cursor in [-1,0,first,first+1,after-1,after] do
      for offset in ([0,1,2,4,5,7,8,9,9223372036854775806,18446744073709551615] : List Nat) do
        IO.println s!"idleTarget {first} {after} {cursor} {offset} {idleTarget first after cursor offset}"
    for a in [first-1,first,after-1,after] do
      for b in [first,first+1,after] do
        IO.println s!"idleUntouched {first} {after} {a} {b} {bit (idleUntouched first after a b)}"

def emitRawCases : IO Unit := do
  for a in [false,true] do
    for b in [false,true] do
      IO.println s!"rawRetain {bit a} {bit b} {bit (rawRetain a b)}"
      for c in [false,true] do
        IO.println s!"rawRetry {bit a} {bit b} {bit c} {bit (rawRetry a b c)}"
        for d in [false,true] do
          IO.println s!"rawStable {bit a} {bit b} {bit c} {bit d} {bit (rawStable a b c d)}"
          for e in [false,true] do
            IO.println s!"rawReusable {bit a} {bit b} {bit c} {bit d} {bit e} {bit (rawReusable a b c d e)}"
  for index in [0,1,2,5,32,4294967295] do
    for cut in [0,1,2,5,32,4294967295] do
      for full in [false,true] do
        IO.println s!"rawPrefix {index} {cut} {bit full} {bit (rawPrefix index cut full)}"
  -- A UHD FP32 surface, overflows and disabled scratch.
  for used in [0,1,132710400,134217728,18446744073709551614,18446744073709551615] do
    for bytes in [0,1,2,132710400,18446744073709551615] do
      for limit in [0,1,134217728,265420800,18446744073709551615] do
        IO.println s!"rawAdmit {used} {bytes} {limit} {bit (rawAdmit used bytes limit)}"
  -- Align half-open boundaries with strip cuts, include the last short
  -- strip, empty/invalid intervals and overflow near the signed ceiling.
  let hi : Int := 9223372036854775807
  for (top,bottom) in [(-1,5),(0,0),(0,5),(5,10),(15,17),(hi-2,hi)] do
    for (first,after) in [(-1,0),(0,0),(0,5),(5,10),(6,8),(8,7),(10,15),(15,17),(hi-1,hi)] do
      for halo in [-1,0,1,2,5,16,hi] do
        IO.println s!"rawCovered {top} {bottom} {first} {after} {halo} {bit (rawCovered top bottom first after halo)}"

def emitPipelineCases : IO Unit := do
  let ids : List Int := [-2147483648,-1,0,1,12,13,168,1024,65535,65536,2147483646,2147483647]
  for i in ids do
    for j in ids do
      let same := pipelineCacheId i == pipelineCacheId j
      IO.println s!"pipelineCacheId {i} {j} {pipelineCacheId i} {pipelineCacheId j} {bit same}"
  for current in [false,true] do
    for id in [(-2147483648 : Int),-1,0,1,13,2147483647] do
      for elapsed in [0,99,100,101,18446744073709551615] do
        IO.println s!"pipelineShow {bit current} {id} {elapsed} {bit (pipelineShow current id elapsed)}"
  for a in [false,true] do
    for b in [false,true] do
      for c in [false,true] do
        for d in [false,true] do
          IO.println s!"pipelinePermit {bit a} {bit b} {bit c} {bit d} {bit (pipelinePermit a b c d)}"
        for n in [0,31,32,33,16777215,16777216,16777217,18446744073709551615] do
          IO.println s!"pipelineReusable {bit a} {bit b} {bit c} {n} {bit (pipelineReusable a b c n)}"
        let old := if c then some 42 else none
        let result := (pipelineInstall old 17 a b).getD 0
        IO.println s!"pipelinePublish {bit a} {bit b} {bit c} {bit (pipelinePublish a b c)} {result}"

def emitPlayInputCases : IO Unit := do
  for warm in [false,true] do
    let top := 18446744073709551615
    for cap in [0,3999999,4000000,15999999,16000000,16000001,21000000,21000001,top] do
      for peak in [0,11999999,12000000,12000001,16999999,17000000,17000001,
                   cap-4000001,cap-4000000,cap-3999999,top-4000001,top-4000000,top] do
        IO.println s!"renderLead {cap} {peak} {bit warm} {renderLead cap peak warm}"
  for flags in [:16] do
    let b := fun i => flags.testBit i
    let emit := fun (oldEpoch newEpoch current now deadline : Nat) => do
      let ok := retireClockEnd (b 0) (b 1) (b 2) (b 3) oldEpoch newEpoch current now deadline
      IO.println s!"retireClockEnd {flags} {oldEpoch} {newEpoch} {current} {now} {deadline} {bit ok}"
    for oldEpoch in [1,2,3] do
      for newEpoch in [1,2,3] do
        for current in [1,2,3] do
          for now in [99,100,101] do
            emit oldEpoch newEpoch current now 100
    let top := 18446744073709551615
    emit (top-1) top top top top
    emit top 1 1 0 0
    emit 1 2 2 top (top-1)
  for flags in [:8] do
    let b := fun i => flags.testBit i
    let emit := fun (d p : Nat) => do
      let ok := clockSample (b 0) (b 1) (b 2) d p
      IO.println s!"clockSample {flags} {d} {p} {bit ok}"
    emit 29000 9000
    emit 40000 17000
    emit (-33000 : Int).natAbs 3000
    for d in [0,59999,60000,60001,18446744073709551615] do
      for p in [0,39999,40000,40001,18446744073709551615] do
        emit d p
  for flags in [:64] do
    let b := fun i => flags.testBit i
    let emit := fun (speed d p : Nat) => do
      let ok := recoverClock (b 0) (b 1) (b 2) (b 3) speed (b 4) d p (b 5)
      IO.println s!"recoverClock {flags} {speed} {d} {p} {bit ok}"
    emit 1000 45148 25548
    emit 1000 36827 19405
    emit 1000 40000 26000
    for speed in [999,1000,1001] do
      emit speed 50000 30000
    for d in [0,36827,45148,49999,50000,50001,18446744073709551615] do
      for p in [0,25548,29999,30000,30001,18446744073709551615] do
        emit 1000 d p
    for d in [59999,60000,60001] do
      for p in [39999,40000,40001] do
        emit 1000 d p
  let maxU64 := 18446744073709551615
  for flags in [:4] do
    let emit := fun (d p c b h : Nat) => do
      let ok := settledPair (flags.testBit 0) (flags.testBit 1) d p c b h
      IO.println s!"settledPair {flags} {d} {p} {c} {b} {h} {bit ok}"
    -- Adjacent Windows REAPER samples at 60 fps, 512 and 2048 frames at 48 kHz.
    emit 35641 12609 2684 10667 8334
    emit 27209 9942 7971 42667 8334
    for d in [59999,60000,60001,maxU64] do
      emit d 40000 25000 31666 8334
    for p in [39999,40000,40001,maxU64] do
      emit 60000 p 25000 50000 maxU64
    for p in [19000,19001,19002] do
      emit 35641 p 2684 10667 8334
    for c in [10666,10667,10668,24999,25000,25001,maxU64] do
      emit 35641 12609 c 10667 8334
      emit 35641 12609 c 50000 8334
    for b in [0,1,49999,50000,50001,maxU64] do
      emit 0 0 0 b 0
  for half in [0,8333,16667,20000,50000,50001,maxU64] do
    for block in [0,8333,10667,16666,16667,16668,49999,50000,50001,maxU64] do
      IO.println s!"phaseThreshold {half} {block} {phaseThreshold half block}"
  for observed in [0,1,2,maxU64-1,maxU64] do
    for planned in [0,1,2,maxU64-1,maxU64] do
      IO.println s!"allowPresent {observed} {planned} {bit (allowPresent observed planned)}"
  for flags in [:4] do
    let emit := fun (k e h : Nat) => do
      let ok := confirmPhase (flags.testBit 0) (flags.testBit 1) k e h
      IO.println s!"confirmPhase {flags} {k} {e} {h} {bit ok}"
    emit 0 25548 16667
    emit 1 3458 16667
    emit 1 26000 16667
    emit 2 26000 16667
    for k in [0,1,2,18446744073709551615] do
      for e in [0,16666,16667,16668,18446744073709551615] do
        for h in [0,8333,16667,20000,18446744073709551615] do
          emit k e h
  for flags in [:16] do
    let b := fun i => flags.testBit i
    IO.println s!"stagePixels {flags} {bit (stagePixels (b 0) (b 1) (b 2) (b 3))}"
    IO.println s!"playInput {flags} {bit (playInput (b 0) (b 1) (b 2) (b 3))}"
    IO.println s!"playRoute {flags} {bit (playRoute (b 0) (b 1) (b 2) (b 3))}"
    IO.println s!"playValid {flags} {bit (playValid (b 0) (b 1) (b 2) (b 3))}"
  for flags in [:4] do
    let hold := holdSource (flags.testBit 0) (flags.testBit 1)
    IO.println s!"holdSource {flags} {bit hold}"
    IO.println s!"playTransient {flags} {bit (playTransient (flags.testBit 0) (flags.testBit 1))}"
  for flags in [:8] do
    IO.println s!"playRetain {flags} {bit (playRetain (flags.testBit 0) (flags.testBit 1) (flags.testBit 2))}"
  for f in [:32] do
    let b := fun i => f.testBit i
    let direct := directDisplay (b 0) (b 1) (b 2) (b 3) (b 4)
    IO.println s!"directDisplay {f} {bit direct}"
    IO.println s!"playGuide {f} {bit (playGuide (b 0) (b 1) (b 2) (b 3) (b 4))}"
  for a in [false,true] do
    for b in [false,true] do
      IO.println s!"guideEditable {bit a} {bit b} {bit (guideEditable a b)}"
  for p in [false,true] do
    for s in [:8] do
      IO.println s!"panelFresh {bit p} {s} {bit (panelFresh p s)}"
  for f in [:16] do
    let b := fun i => f.testBit i
    let stale := staleGuide (b 0) (b 1) (b 2) (b 3)
    IO.println s!"staleGuide {bit (b 0)} {bit (b 1)} {bit (b 2)} {bit (b 3)} {bit stale}"
  for live in [false,true] do
    let last := 18446744073709551615
    for p in [0,1,7999999,8000000,8000001,16666666,16666667,16683333,25000000,25000001,33333333,last] do
      let d := p / 400
      for r in [0,1,p,p-d,p-d-1,min last (p+d),min last (p+d+1),16666667,16683333,last] do
        IO.println s!"playGrid {bit live} {p} {r} {bit (playOneToOne live p r)}"
  for flags in [:128] do
    let b := fun i => flags.testBit i
    let (saved, undo) := playRelease 41 57 [19] (b 0) (b 1) (b 2) (b 3) (b 4) (b 5) (b 6)
    IO.println s!"playRelease {flags} {saved} {undo.length} {undo.headD 0}"

def emitDragCases : IO Unit := do
  for flags in [:16] do
    let b := fun i => flags.testBit i
    IO.println s!"dragMappedView {flags} {bit (dragMappedView (b 0) (b 1) (b 2) (b 3))}"
  for initial in [false,true] do
    for now in [0,1,18446744073709551615] do
      for due in [0,1,18446744073709551615] do
        IO.println s!"dragWait {bit initial} {now} {due} {bit (dragWait initial now due)}"
  for current in [false,true] do
    for age in [0,149999999,150000000,150000001,499999999,500000000,500000001,18446744073709551615] do
      IO.println s!"dragWheelActive {bit current} {age} {bit (dragWheelActive current age)}"
  for flags in [:8] do
    let b := fun i => flags.testBit i
    for period in [0,1,2,3,4,5,6,8333333,16666666,16666667,25000000,18446744073709551615] do
      let delay := dragWheelDelay (b 0) (b 1) (b 2) period
      IO.println s!"dragWheelDelay {flags} {period} {delay}"
  for carry in [(-119:Int),-90,-30,-1,0,1,30,90,119] do
    for delta in [(-32768:Int),-240,-121,-120,-119,-30,-1,0,1,30,119,120,121,240,32767,32768] do
      let total := carry + delta
      IO.println s!"dragWheel {carry} {delta} {dragWheelSteps total} {dragWheelRest total}"
  for m in [:8] do
    let b := fun i => m.testBit i
    IO.println s!"dragReuseImage {m} {bit (dragReuseImage (b 0) (b 1) (b 2))}"
  for m in [:4] do
    IO.println s!"dragAcceptRelease {m} {bit (dragAcceptRelease (m.testBit 0) (m.testBit 1))}"
  for pct in [2,3,4,79,80,100,5120,5121,6400] do
    for up in [false,true] do
      IO.println s!"dragZoom {pct} {bit up} {dragZoom pct up}"
  -- A UHD source shown at half size maps each pixel center p to 2p+1.
  -- Exercise reversed drags, both viewport edges and fully clipped regions.
  let positions := [(-10:Int),-1,0,1,1079,1080,1919,1920]
  for a in positions do
    for b in positions do
      IO.println s!"dragPan {a} {b} {dragPan 13 a b} {dragPan (-41) b a}"
      let x := dragInterval (2*a+1) (2*b+1) 3840
      let y := dragInterval (2*b+1) (2*a+1) 2160
      IO.println s!"dragInterval {a} {b} {x.1} {y.1} {x.2} {y.2}"
  for m in [:64] do
    let b := fun i => m.testBit i
    let result := dragInteractive (b 0) (b 1) (b 2) (b 3) (b 4) (b 5)
    IO.println s!"dragInteractive {m} {bit result}"
  for m in [:8] do
    IO.println s!"dragDefer {m} {bit (dragDefer (m.testBit 0) (m.testBit 1) (m.testBit 2))}"
  for m in [:16] do
    let b := fun i => m.testBit i
    IO.println s!"dragGuide {m} {dragGuide (b 0) (b 1) (b 2) (b 3)}"
  for roi in [false,true] do
    for u in [(-1:Int),0,1,2,3837,3838,3839,3840] do
      for v in [(-1:Int),0,1,2,2157,2158,2159,2160] do
        for (x0,y0,x1,y1) in [((0:Int),0,3840,2160),(2,2,3838,2158),
                              (0,0,1,1),(2,2,2,2),(-1,-1,4000,3000)] do
          let result := dragVisible u v 3840 2160 roi x0 y0 x1 y1
          IO.println s!"dragVisible {u} {v} {bit roi} {x0} {y0} {x1} {y1} {bit result}"

def emitPreviewSync : IO Unit := do
  for ms in ([-501,-500,-499,-1,0,1,499,500,501] : List Int) do
    for parsed in [false,true] do
      let valid := parsed && syncValid ms
      IO.println s!"syncSetting {ms} {bit parsed} {bit valid} {syncSetting 41 ms parsed} {syncSetting 0 ms parsed}"
    for flags in [:4] do
      let playing := flags.testBit 0
      let offline := flags.testBit 1
      for rate in ([-1000,0,500,1000,1250,4000] : List Int) do
        for t in ([-1,0,1,100000,499999,500000,990000,1000000,1000001,1050000,1099999,1100000] : List Int) do
          let value := syncPosition t ms rate 1000000 1100000 playing offline
          IO.println s!"syncPosition {t} {ms} {rate} {flags} {value}"

def main : IO Unit := do
  emitPreviewSync
  emitCompositionSettings
  emitMotionCases
  emitPlayInputCases
  emitDragCases
  emitPipelineCases
  emitTransportCases
  emitViewportCases
  emitThumbnails
  emitIdleCases
  emitRawCases
  gizmoCases
  existingCases
  emitContestedRows
  for builtin in [false,true] do
    for frame in [0,1,7,1000000] do
      for old in [0,9] do
        IO.println s!"holdSlot {bit builtin} {frame} {old} {holdSlot builtin frame old}"
  for c in [0,1,2,3,4,6,8,64] do
    for p in [1,230399,230400,8294400] do
      for r in [0,1,2,4,16] do
        IO.println s!"originalWorkers {c} {p} {r} {originalWorkers c p r}"
  for rev in [false,true] do
    let cap := originalHistoryMiB rev
    for used in [0,1,cap-1,cap,cap+1] do
      for extra in [0,1,2,12,64,65] do
        IO.println s!"originalCharge {bit rev} {used} {extra} {bit (originalCharge used extra cap)}"
  for enable in [false,true] do
    for adaptive in [false,true] do
      for seen in [false,true] do
        for ms in [0,1,249,250,251,2000] do
          IO.println s!"originalSplit {bit enable} {bit adaptive} {bit seen} {ms} {bit (originalSplitHint enable adaptive seen ms)}"
  for live in [false,true] do
    for same in [false,true] do
      for ready in [false,true] do
        for stop in [false,true] do
          IO.println s!"aheadDeliver {bit live} {bit same} {bit ready} {bit stop} {bit (aheadDeliver live same ready stop)}"
  for n in [:8] do
    for used in [0,1,5,6,7,8] do
      for cost in [0,1,2,7,8] do
        for cap in [0,7] do
          IO.println s!"aheadReserve {n} {used} {cost} {cap} {bit (aheadReserve n used cost cap)}"
  for playing in [false,true] do
    for isolated in [false,true] do
      for neutral in [false,true] do
        for sized in [false,true] do
          for solidAlpha in [false,true] do
            IO.println s!"packedPreview {bit playing} {bit isolated} {bit neutral} {bit sized} {bit solidAlpha} {bit (packedPreview playing isolated neutral sized solidAlpha)}"
  for size in [0,1,9,1800] do
    for pixels in [0,1,921600,8294400] do
      for budget in [0,1,4,33177599,33177600,536870912] do
        IO.println s!"ram8Capacity {size} {pixels} {budget} {ram8Capacity size pixels budget}"
  for live in [false,true] do
    for same in [false,true] do
      for exact in [false,true] do
        for complete in [false,true] do
          IO.println s!"ram8Publish {bit live} {bit same} {bit exact} {bit complete} {bit (ram8Publish live same exact complete)}"
    for wanted in [0,1,3,30] do
      for ready in [0,1,2,3,29,30,31] do
        IO.println s!"ram8Start {wanted} {ready} {bit live} {bit (ram8Start wanted ready live)}"
  for first in [0,31] do
    for ready in [0,1,7,30] do
      for elapsed in [0,1,6,7,8,29,30,31,1800] do
        IO.println s!"ram8Loop {first} {ready} {elapsed} {ram8Loop first ready elapsed}"
  for bytes in [0,1,2,3,4,5,7,1024,536870913,4294967296,18446744073709551615] do
    for enabled in [false,true] do
      let (bridge, checkpoints, viewer) := ram8DiskShares bytes enabled
      IO.println s!"ram8Disk {bytes} {bit enabled} {bridge} {checkpoints} {viewer}"
  for first in [0,3,4,8,9,10,11] do
    for count in [0,1,2,5,16,65536] do
      IO.println s!"ram8Prefix {first} {count} {ram8Prefix first count 3 9}"
  for live in [false,true] do
    for same in [false,true] do
      for epoch in [false,true] do
        for quota in [false,true] do
          for complete in [false,true] do
            let result := ram8Commit 0 17 live same epoch quota complete
            IO.println s!"ram8Commit {bit live} {bit same} {bit epoch} {bit quota} {bit complete} {result}"
  for (num,den) in [(24,1),(25,1),(30,1),(24000,1001),(30000,1001)] do
    for (left,right) in [(0,0),(0,1),(1,2),(10,9),(39,40),(40,41),(999,1000),
                           (1000,1001),(1001,1002),(1001,2002),(2002,4004),(1,100000)] do
      let (first,count) := ram8Range left right num den
      IO.println s!"ram8Range {left} {right} {num} {den} {first} {count}"
  -- Clearing the cache or observing a zero budget also replaces its scope.
  for reset in [2,3] do
    IO.println s!"ram8Commit 1 1 1 {reset} 1 {ram8Commit 0 17 true true true false true}"
  for limit in [0,4,16,536870912,18446744073709551615] do
    for used in [0,4,8,33177600] do
      for bytes in [0,1,4,33177600] do
        for remaining in [0,4,8,12,497664000,18446744073709551615] do
          IO.println s!"ram8Duplicate {used} {bytes} {limit} {remaining} {bit (ram8Duplicate used bytes limit remaining)}"
  -- Include a long hold crossing 32-bit frame numbers. A new dependency
  -- may shorten a run but can never extend it past the previous bound.
  for first in [0,7,4294967294] do
    for duration in [1,30,1000000] do
      let after := first + duration
      for boundary in [first + 1, first + 5, after, after + 1] do
        for stable in [false,true] do
          IO.println s!"staticBound {first} {after} {boundary} {bit stable} {staticBound first after boundary stable}"
      for frame in [first - 1,first,after - 1,after,after + 1] do
        for same in [false,true] do
          for live in [false,true] do
            let (charge,pixel) := staticRead first after frame 4 0 17 same live
            IO.println s!"staticRead {first} {after} {frame} {bit same} {bit live} {charge} {pixel}"
  -- A moving input breaks the reusable prefix even if every subsequent
  -- track is static. Include consecutive extensions and an initial miss.
  for position in [:5] do
    for count in [:position + 1] do
      for stable in [false,true] do
        IO.println s!"staticExtend {count} {position} {bit stable} {staticExtend count position stable}"
  for sameOwner in [false,true] do
    for sameFolder in [false,true] do
      for fullPull in [false,true] do
        let accepted := staticGroup sameOwner sameFolder fullPull
        IO.println s!"staticGroup {bit sameOwner} {bit sameFolder} {bit fullPull} {bit accepted}"
  -- Reopening a longer selection from a resident one-frame hold.
  for frame in [6,7,8,36,37] do
    let (charge,pixel) := staticRead 7 37 frame 4 0 17 true true
    IO.println s!"staticReopen 7 37 {frame} 1 1 {charge} {pixel}"
  for warm in [false,true] do
    for verified in [false,true] do
      for identical in [false,true] do
        let reopen := staticReopenDecoder warm verified identical
        IO.println s!"staticDecoder {bit warm} {bit verified} {bit identical} {bit reopen}"
  for device in [100,125,150,175,200,250,300,400,500] do
    for request in [0,74,75,76,99,100,115,125,150,199,200,201,999] do
      IO.println s!"uiScale {device} {request} {uiChoice 125 request} {uiPercent device request}"
  for height in [0,3,4,7,8,16,32,64,100] do
    for scale in [75,100,125,150,200,300,400] do
      IO.println s!"rulerHeight {height} {scale} {rulerHeight height scale}"
  for a in [false,true] do
    for v in [false,true] do
      for p in [false,true] do
        for r in [false,true] do
          IO.println s!"rulerReusable {bit a} {bit v} {bit p} {bit r} {bit (rulerReusable a v p r)}"
          IO.println s!"rulerRecover {bit a} {bit v} {bit p} {bit r} {bit (rulerRecover a v p r)}"
          IO.println s!"diskPermit {bit a} {bit v} {bit p} {bit r} {bit (diskPermit a v p r)}"
          IO.println s!"diskAdmit {bit a} {bit v} {bit p} {bit r} {bit (diskAdmit a v p r)}"
  for used in [0,1,7,8,9,15] do
    for bytes in [0,1,2,8,9] do
      for budget in [0,1,8,16] do
        IO.println s!"diskFits {used} {bytes} {budget} {bit (diskFits used bytes budget)}"
  for thickness in [0,1,2,4,6,8,16] do
    for remaining in [0,1,3,4,17] do
      IO.println s!"diskDash {thickness} {remaining} {diskDash thickness remaining}"
  for saved in [0,1,16384,65536] do
    for k in [0,1,2047,2048,2049,33554432,33556479,68719476736] do
      IO.println s!"diskAutoMiB {saved} {k} {diskAutoMiB saved k}"
  for auto in [false,true] do
    for share in [0,1,2,3,1024,16777216] do
      for installed in [1073741824,17179869184] do
        for manual in [0,3221225472] do
          IO.println s!"diskBudget {bit auto} {share} {installed} {manual} {diskBudget auto share installed manual}"
  for limit in [false,true] do
    for folder in [false,true] do
      let (size, path) := diskEdit (2, "old") (8, "new") limit folder
      IO.println s!"diskEdit {bit limit} {bit folder} {size} {path}"
  for active in [false,true] do
    for next in [0,1,9,10,11,100] do
      IO.println s!"diskScan 10 {next} {bit active} {diskScan 10 next active}"
  for a in [false,true] do
    for b in [false,true] do
      for n in [0,64,128] do
        for m in [0,64,128] do
          IO.println s!"diskSame {bit a} {bit b} {n} {m} {bit (diskSame a b n m)}"
