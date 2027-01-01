import Std
namespace ReaMier

-- 0 is reserved for the Root. Targets may be empty definitions.
abbrev Graph := Nat → List Nat
def bounded (g : Graph) : Nat → Nat → Bool
  | 0, x => (g x).isEmpty
  | n+1, x => (g x).all fun y => y != 0 && bounded g n y

inductive Walk (g : Graph) : Nat → Nat → Nat → Prop
  | stop (x) : Walk g x x 0
  | edge {x y z n} : y ∈ g x → Walk g y z n → Walk g x z (n+1)

theorem walk_bound {g : Graph} {x y k n : Nat} (p : Walk g x y k)
    (ok : bounded g n x) : k ≤ n := by
  induction p generalizing n with
  | stop => omega
  | edge h _ ih =>
    cases n with
    | zero => simp [bounded] at ok; simp [ok] at h
    | succ n =>
      simp only [bounded, List.all_eq_true, Bool.and_eq_true] at ok
      exact Nat.succ_le_succ (ih (ok _ h).2)

theorem no_cycle {g : Graph} {x k n : Nat} (ok : bounded g n x)
    (p : Walk g x x (k+1)) : False := by
  have append : ∀ {a b c i j}, Walk g a b i → Walk g b c j → Walk g a c (j+i) := by
    intro a b c i j left right
    induction left with
    | stop => exact right
    | edge h _ ih => exact .edge h (ih right)
  have long : ∀ m, ∃ l, Walk g x x l ∧ m ≤ l := by
    intro m
    induction m with
    | zero => exact ⟨0,.stop x,by omega⟩
    | succ m ih =>
      obtain ⟨l,q,h⟩ := ih
      exact ⟨l+(k+1),append p q,by omega⟩
  obtain ⟨_,q,h⟩ := long (n+1)
  have := walk_bound q ok
  omega

structure Project where
  ids : List Nat
  children : Graph
  parent : Nat → Option Nat
  owner : Nat → Nat

def refs (p : Project) (i : Nat) := p.children i ++ (p.parent i).toList
def valid (p : Project) : Bool :=
  decide p.ids.Nodup && p.ids.all fun i =>
    (refs p i).all (fun j => p.ids.contains j && j != 0) &&
    (p.parent i).all (fun j => p.owner i == p.owner j) &&
    bounded p.children 32 i && bounded (fun j => (p.parent j).toList) 64 i

-- Batch edits include replacement, duplication, deletion and arbitrary host imports.
def commit (old candidate : Project) := if valid candidate then candidate else old

theorem preserved (p : Project) (edits : List Project) (h : valid p) :
    valid (edits.foldl commit p) := by
  induction edits generalizing p with
  | nil => exact h
  | cons a rest ih =>
    apply ih
    unfold commit
    split <;> assumption

theorem no_dangling {p : Project} (ok : valid p) {i j}
    (hi : i ∈ p.ids) (hj : j ∈ refs p i) : j ∈ p.ids := by
  simp only [valid, Bool.and_eq_true, List.all_eq_true] at ok
  simpa using (((ok.2 i hi).1.1.1 j hj).1)

structure Editor where
  root : Nat
  back : Nat

def child (tab : Editor) (id : Nat) : Editor := ⟨tab.root,id⟩
def save (tab : Editor) (live : List Nat) :=
  if tab.root ∈ live then some tab.root else none

theorem nested_save (e : Editor) (tabs live : List Nat) :
    save (tabs.foldl child e) live = save e live := by
  induction tabs generalizing e with
  | nil => rfl
  | cons t ts ih => exact ih (child e t)

structure History (α : Type) where
  past : List α
  now : α
  future : List α

def undo (h : History α) := match h.past with
  | [] => h
  | a::xs => ⟨xs,a,h.now::h.future⟩
def redo (h : History α) := match h.future with
  | [] => h
  | a::xs => ⟨h.now::h.past,a,xs⟩
theorem undo_redo (a b : α) (xs ys : List α) :
    redo (undo (History.mk (a::xs) b ys)) = ⟨a::xs,b,ys⟩ := by rfl

def inside (a b t : Int) := a ≤ t ∧ t < b
theorem partition (a b s t : Int) (h : inside a b s) :
    (inside a b t ↔ inside a s t ∨ inside s b t) ∧
    ¬(inside a s t ∧ inside s b t) := by unfold inside at *; omega

def localTime (start offset rate t : Int) := offset + (t-start)*rate
theorem trim (a b r s t : Int) :
    localTime s (localTime a b r s) r t = localTime a b r t := by
  unfold localTime
  rw [Int.add_assoc b, ← Int.add_mul]
  congr 2
  omega

-- Immutable job tokens must match both the project and renderer revisions.
def reusable (p r p' r' : Nat) := p == p' && r == r'
theorem stale (p r p' r' : Nat) (h : p ≠ p' ∨ r ≠ r') :
    reusable p r p' r' = false := by simp [reusable]; omega

def envelope (fx : List (Nat × Int)) (id : Nat) := (id, (fx.lookup id))
theorem reorder (fx : List (Nat × Int)) (i j : Nat) (x y : Int) (h : i ≠ j) :
    envelope ((i,x)::(j,y)::fx) i = envelope ((j,y)::(i,x)::fx) i := by
  simp [envelope,List.lookup, show (i == j) = false from by simp [h]]

def applies (owner folder targetOwner targetFolder : Nat) :=
  owner == targetOwner && folder == targetFolder
theorem isolated (a b c d : Nat) (h : a ≠ c ∨ b ≠ d) :
    applies a b c d = false := by simp [applies]; omega
-- 8-bit alpha compositing is a chrome-only operation over a known opaque base.
def viewerCoverage (ink background alpha : Nat) : Nat :=
  (ink * alpha + background * (255 - alpha) + 127) / 255

theorem viewer_coverage_clear (i b : Nat) : viewerCoverage i b 0 = b := by
  simp only [viewerCoverage, Nat.mul_zero, Nat.sub_zero, Nat.zero_add]
  omega

theorem viewer_coverage_solid (i b : Nat) : viewerCoverage i b 255 = i := by
  simp only [viewerCoverage, Nat.sub_self, Nat.mul_zero, Nat.add_zero]
  omega

end ReaMier
namespace ReaMier

def window (a b : Int) : Bool :=
  decide (-1000000000000 ≤ a ∧ a ≤ b ∧ b ≤ 1000000000000 ∧ b-a ≤ 2000000)
theorem allocation_safe (a b : Int) (h : window a b) :
    1 ≤ b-a+1 ∧ b-a+1 ≤ 2000001 := by simp [window] at h; omega

-- A history entry represents a single atomic native undo block.
def storeEdit (h : History α) (x : α) : History α := ⟨h.now::h.past,x,[]⟩
theorem undo_edit (h : History α) (x : α) : (undo (storeEdit h x)).now = h.now := rfl

-- Model a versioned payload. Unknown versions must not overwrite live state.
def encode (payload : List Nat) := 1 :: payload
def restore (old : List Nat) : List Nat → List Nat
  | 1 :: xs => xs
  | _ => old
theorem roundtrip (old xs : List Nat) : restore old (encode xs) = xs := rfl

def synchronize (old current proposed : List Nat) :=
  if old = current then proposed else current
theorem conflict (old current proposed : List Nat) (h : old ≠ current) :
    synchronize old current proposed = current := by simp [synchronize,h]

def ready (err blocked pending : Bool) := !(err || blocked || pending)
theorem export_safe (e b p : Bool) (h : ready e b p) :
    e = false ∧ b = false ∧ p = false := by
  cases e <;> cases b <;> cases p <;> simp_all [ready]

theorem closed_root (e : Editor) (live : List Nat) (h : e.root ∉ live) :
    save e live = none := by simp [save,h]

theorem reject_external (old candidate : Project) (h : valid candidate = false) :
    commit old candidate = old := by simp [commit,h]

theorem nested_time (a b t : Int) :
    localTime a b 1 t = t + (b-a) := by simp [localTime]; omega

theorem parent_scope {p : Project} (ok : valid p) {i j}
    (hi : i ∈ p.ids) (hj : p.parent i = some j) : p.owner i = p.owner j := by
  simp only [valid, Bool.and_eq_true, List.all_eq_true] at ok
  simpa [hj] using (ok.2 i hi).1.1.2
end ReaMier

namespace ReaMier

theorem project_dags {p : Project} (ok : valid p) {i n : Nat} (hi : i ∈ p.ids) :
    ¬ Walk p.children i i (n+1) ∧
    ¬ Walk (fun j => (p.parent j).toList) i i (n+1) := by
  simp only [valid, Bool.and_eq_true, List.all_eq_true] at ok
  exact ⟨no_cycle (ok.2 i hi).1.2, no_cycle (ok.2 i hi).2⟩

theorem refuse_delete (old candidate : Project) {i j : Nat}
    (kept : i ∈ candidate.ids) (used : j ∈ refs candidate i) (gone : j ∉ candidate.ids) :
    commit old candidate = old := by
  unfold commit
  split
  · exact False.elim (gone (no_dangling (by assumption) kept used))
  · rfl

-- An acquired job holds its own revision. A later publication or close only
-- changes the next acquisition. Configuration invalidation is independent.
structure Worker where
  current : Option Nat
  held : Option Nat
  config : Nat
  captured : Nat

inductive Event where
  | publish (revision : Nat)
  | close
  | configure
  | acquire

def step (s : Worker) : Event → Worker
  | .publish r => {s with current := some r}
  | .close => {s with current := none}
  | .configure => {s with config := s.config + 1}
  | .acquire => {s with held := s.current, captured := s.config}

def mayReport (s : Worker) := s.held.isSome && s.captured == s.config

theorem retained (s : Worker) (events : List Event) (h : Event.acquire ∉ events) :
    (events.foldl step s).held = s.held := by
  induction events generalizing s with
  | nil => rfl
  | cons a xs ih =>
    simp at h
    rw [List.foldl_cons, ih _ h.2]
    cases a <;> simp_all [step]

theorem invalidated (s : Worker) (h : s.captured ≤ s.config) :
    mayReport (step s .configure) = false := by
  simp [step,mayReport]
  omega

def cacheHit (old new : Nat) (pooled : Bool) := !pooled && old == new
theorem cache_safe (old new : Nat) (pooled : Bool) (ok : cacheHit old new pooled) :
    pooled = false ∧ old = new := by simpa [cacheHit] using ok
end ReaMier

namespace ReaMier
-- Matrices act on sample coordinates. Compensation is evaluated at the edit cursor.
theorem keep_world {α : Type} (offset old new inv : α → α)
    (cancel : ∀ x, inv (new x) = x) :
    (offset ∘ old ∘ inv) ∘ new = offset ∘ old := by
  funext x
  simp [Function.comp_def,cancel]

def wrapTime (origin t : Int) := origin + (t-origin)
-- Empty seed, then the tight hull of all selected half-open intervals.
def precompSpan (a b pos len : Int) : Int × Int :=
  if len ≤ 0 then (a,b)
  else if b ≤ a then (pos,pos+len)
  else (min a pos,max b (pos+len))
def precompEntry (a b offset : Int) : Int :=
  if 0 ≤ offset ∧ a + offset < b then a + offset else a
theorem precomp_span_exact (a b p n : Int) (valid : a < b) (positive : 0 < n) :
    precompSpan a b p n = (min a p,max b (p+n)) := by
  simp [precompSpan, Int.not_le.mpr valid, Int.not_le.mpr positive]
theorem precomp_span_first (p n : Int) (positive : 0 < n) :
    precompSpan 0 0 p n = (p,p+n) := by simp [precompSpan, Int.not_le.mpr positive]
theorem precomp_span_invalid (a b p n : Int) (bad : n ≤ 0) :
    precompSpan a b p n = (a,b) := by simp [precompSpan, bad]
theorem precomp_entry_inside (a b offset : Int) (ok : a < b) :
    a ≤ precompEntry a b offset ∧ precompEntry a b offset < b := by
  unfold precompEntry
  split <;> omega
theorem precompose_samples (origin t : Int) (sample : Int → α) :
    sample (wrapTime origin t) = sample t := by
  unfold wrapTime
  congr 1
  omega

structure Workspace (α : Type) where
  definitions : Nat → α
  labels : Nat → Nat
  active : Nat
  disk : Nat → α

def organize (p : Workspace α) (id label : Nat) :=
  {p with labels := fun i => if i = id then label else p.labels i}
def forkDef (p : Workspace α) (src dst : Nat) :=
  {p with definitions := fun i => if i = dst then p.definitions src else p.definitions i}
def persist (p : Workspace α) := {p with disk := p.definitions}
def reload (p : Workspace α) := {p with definitions := p.disk}
theorem organize_frames (p : Workspace α) (i c : Nat) :
    (organize p i c).definitions = p.definitions := rfl
theorem fork_original (p : Workspace α) (src dst : Nat) (h : src ≠ dst) :
    (forkDef p src dst).definitions src = p.definitions src ∧
    (forkDef p src dst).definitions dst = p.definitions src := by simp [forkDef,h]
theorem switch_tab (p : Workspace α) (t : Nat) :
    ({p with active := t}).definitions = p.definitions := rfl
theorem save_frames (p : Workspace α) (render : (Nat → α) → β) :
    render (reload (persist p)).definitions = render p.definitions := rfl

def linkedMove (v a d : Int) := (v+d,a+d)
theorem av_sync (v a d : Int) :
    (linkedMove v a d).1 - (linkedMove v a d).2 = v-a := by simp [linkedMove]; omega
end ReaMier

namespace ReaMier
def transition (automatic enabled allowAuto : Bool) := enabled && (!automatic || allowAuto)
theorem manual_transition (enabled allowAuto : Bool) :
    transition false enabled allowAuto = enabled := by simp [transition]
theorem disable_auto (enabled : Bool) : transition true enabled false = false := by simp [transition]
end ReaMier

namespace ReaMier
def videoSource (master proxy : Nat) (preview ready : Bool) :=
  if preview && ready then proxy else master
theorem master_export (master proxy : Nat) (ready : Bool) :
    videoSource master proxy false ready = master := rfl
theorem proxy_fallback (master proxy : Nat) (preview : Bool) :
    videoSource master proxy preview false = master := by simp [videoSource]
end ReaMier

namespace ReaMier
def canBlend (a b : Nat) (left right : Bool) := a == b && left && right
theorem separate_comps (a b : Nat) (left right : Bool) (h : a ≠ b) :
    canBlend a b left right = false := by simp [canBlend,h]
end ReaMier

namespace ReaMier

-- Before looping, orient source ticks along the native take direction.
def orderedPair (rev : Bool) (a b : Int) : Bool :=
  if rev then decide (b ≤ a) else decide (a ≤ b)

def stretchMap (rev : Bool) (f : Nat → Int) : Prop :=
  ∀ i, orderedPair rev (f i) (f (i+1)) = true

theorem stretch_order (rev : Bool) (f : Nat → Int) (h : stretchMap rev f)
    (i j : Nat) (le : i ≤ j) : orderedPair rev (f i) (f j) = true := by
  induction j with
  | zero =>
    have eq : i = 0 := by omega
    subst i
    cases rev <;> simp [orderedPair]
  | succ j ih =>
    by_cases eq : i = j + 1
    · subst i
      cases rev <;> simp [orderedPair]
    have prev := ih (by omega)
    have step := h j
    cases rev <;> simp [orderedPair] at prev step ⊢ <;> omega

def videoTick (native : Int) (remap : Option Int) := remap.getD native

theorem remap_independent (native value : Int) :
    videoTick native (some value) = value := rfl
theorem bypass_native (native : Int) : videoTick native none = native := rfl
theorem remap_turn (a b : Int) (h : a < b) :
    ¬stretchMap false (fun i => if i = 1 then b else a) := by
  intro bad
  have step := bad 1
  simp [orderedPair] at step
  omega

end ReaMier

namespace ReaMier

-- Projected keys preserve the native sample whenever the interval cannot
-- be represented by its linear endpoints on the render grid.
def projectedSample (native linear : Nat → Int) (linearOK : Bool) (i : Nat) : Int :=
  if linearOK then linear i else native i

theorem projection_preserves_sample (native linear : Nat → Int) (linearOK : Bool)
    (samples : List Nat) (valid : linearOK = true → ∀ i ∈ samples, linear i = native i)
    (i : Nat) (member : i ∈ samples) :
    projectedSample native linear linearOK i = native i := by
  cases linearOK with
  | false => simp [projectedSample]
  | true => simpa [projectedSample] using valid rfl i member

def projectSource (offset speed tick : Nat) (looping : Bool) : Nat :=
  if looping then (offset + speed * tick) % 5 else offset + speed * tick

end ReaMier

namespace ReaMier
def renderOrder (tracks : List Nat) := tracks.reverse
theorem render_stack_order (front : Nat) (rest : List Nat) :
    renderOrder (front :: rest) = renderOrder rest ++ [front] := by
  simp [renderOrder]
theorem render_stack_complete (tracks : List Nat) :
    (renderOrder tracks).length = tracks.length := by simp [renderOrder]
end ReaMier

namespace ReaMier
def reuseGraph (oldCount newCount : Nat) (sameProfile : Bool) : Bool :=
  sameProfile && oldCount == newCount
theorem reuse_safe (a b : Nat) (p : Bool) (h : reuseGraph a b p = true) :
    p = true ∧ a = b := by simpa [reuseGraph] using h
def selectPlugin (prior desired : Nat) (registered : Bool) :=
  if desired = 0 ∨ registered = true then desired else prior
theorem missing_preserves (a b : Nat) (h : b ≠ 0) :
    selectPlugin a b false = a := by simp [selectPlugin, h]
theorem plugin_clear (a : Nat) (p : Bool) :
    selectPlugin a 0 p = 0 := by simp [selectPlugin]
end ReaMier

namespace ReaMier
def midpointTick (n : Nat) := 2*n+1
theorem midpoint_frame (n : Nat) : midpointTick n / 2 = n := by
  unfold midpointTick
  omega
end ReaMier

namespace ReaMier
-- Zero denotes inheritance only on overrides. Reject malformed updates atomically.
def workingValue (root localValue : Nat) :=
  if localValue = 0 then root else localValue

def updateWorking (old depth space : Nat × Nat) (valid : Bool) :=
  if valid then (depth.1, space.2) else old

theorem working_root (r : Nat) : workingValue r 0 = r := by simp [workingValue]
theorem working_explicit (r s v : Nat) (h : v ≠ 0) :
    workingValue r v = v ∧ workingValue s v = v := by simp [workingValue,h]
theorem working_reject (o d s : Nat × Nat) : updateWorking o d s false = o := rfl

-- Only a complete Undo record belonging to the current project may restore
-- color settings. Normal project loads use the existing RPP extension keys.
def settingsSnapshot (undo valid current : Bool) := undo && valid && current
def settingsOwned (key : String) : Bool :=
  let k := key.toLower
  k.startsWith "working." || ["width", "height", "ocio_config", "ocio_display", "ocio_view"].contains k
theorem settings_key_case (a b : String) (h : a.toLower = b.toLower) :
    settingsOwned a = settingsOwned b := by simp [settingsOwned, h]
theorem settings_snapshot_guard (u v c : Bool)
    (h : settingsSnapshot u v c = true) : u = true ∧ v = true ∧ c = true := by
  simpa [settingsSnapshot, and_assoc] using h

-- A project with no explicit working profile must remain unconfigured on
-- unrelated edits. An absent target never accepts a local override.
def settingsWrite (valid target override changed : Bool) :=
  valid && (target || !override) && changed
def settingsApply (old draft : Nat) (valid target override changed : Bool) :=
  if settingsWrite valid target override changed then draft else old
theorem settings_no_change (old draft : Nat) (v t o : Bool) :
    settingsApply old draft v t o false = old := by simp [settingsApply, settingsWrite]
theorem settings_no_target (old draft : Nat) (v c : Bool) :
    settingsApply old draft v false true c = old := by simp [settingsApply, settingsWrite]
theorem settings_valid (old draft : Nat) (o : Bool) :
    settingsApply old draft true true o true = draft := by simp [settingsApply, settingsWrite]
theorem settings_invalid (old draft : Nat) (t o c : Bool) :
    settingsApply old draft false t o c = old := by simp [settingsApply, settingsWrite]
end ReaMier

namespace ReaMier
def needsView (src dst mode : Nat) : Bool :=
  mode == 2 || (mode == 0 && src == 4 && (dst == 1 || dst == 3))
theorem bypass_view (a b : Nat) : needsView a b 3 = false := by simp [needsView]
theorem scene_view : needsView 4 1 0 = true := rfl
theorem same_scene : needsView 4 4 0 = false := rfl
end ReaMier

namespace ReaMier
-- Per-render reuse. The whole map is discarded before the next scene snapshot.
def frameKey (source tick depth space : Nat) := (source,tick,depth,space)
theorem frame_precision (s t a b x y : Nat)
    (h : frameKey s t a x = frameKey s t b y) : a = b ∧ x = y := by
  simpa [frameKey] using h
end ReaMier

namespace ReaMier
def directExr (managed ready still exr : Bool) := managed && ready && still && exr
theorem exr_requires_source (a b c d : Bool) (h : directExr a b c d = true) :
    b = true ∧ c = true ∧ d = true := by
  cases a <;> cases b <;> cases c <;> cases d <;> simp_all [directExr]
end ReaMier

namespace ReaMier
-- A CPU bridge may run only when explicitly provided. No implicit HDR → byte conversion.
def gpuRoute (managed _exr finish byteFx high : Bool) : Nat :=
  if byteFx && managed && high then 3
  else if byteFx || finish then 2 else 1
theorem finish_cpu (a b d : Bool) : gpuRoute a b true false d = 2 := by simp [gpuRoute]
theorem exr_gpu (a h : Bool) : gpuRoute a true false false h = 1 := by simp [gpuRoute]
theorem reject_lossy_fx : gpuRoute true false false true true = 3 := rfl
theorem hybrid_fx : gpuRoute true false false true false = 2 := rfl
end ReaMier

namespace ReaMier
def directPreview (requested gpu ready : Bool) := requested && gpu && ready
theorem no_unready_preview (r g : Bool) : directPreview r g false = false := by simp [directPreview]
theorem no_cpu_preview_handle (r ok : Bool) : directPreview r false ok = false := by simp [directPreview]
end ReaMier

namespace ReaMier
def safeDispatch (a b mask dst : Nat) : Bool :=
  dst != 0 && dst != a && dst != b && dst != mask
theorem no_feedback (a b mask : Nat) : safeDispatch a b mask a = false := by simp [safeDispatch]
theorem no_mask_alias (a b mask : Nat) : safeDispatch a b mask mask = false := by simp [safeDispatch]
theorem no_null_output (a b mask : Nat) : safeDispatch a b mask 0 = false := by simp [safeDispatch]
end ReaMier

namespace ReaMier
def pixelBytes (depth : Nat) : Nat :=
  if depth == 1 then 4 else if depth == 2 || depth == 3 then 8 else 16
def canReserve (live size limit : Nat) : Bool := decide (live + size ≤ limit)
def flushBatch (count capacity : Nat) (host : Bool) : Bool :=
  count != 0 && (host || decide (capacity ≤ count))
theorem packed_bound (d : Nat) : pixelBytes d ≤ 16 := by
  unfold pixelBytes
  split <;> first | decide | (split <;> decide)
theorem reserve_limit (l s b : Nat) (h : canReserve l s b = true) : l+s ≤ b := by
  simpa [canReserve] using h
theorem host_flush (n k : Nat) : flushBatch (n+1) k true = true := by simp [flushBatch]
theorem empty_batch (k : Nat) (h : Bool) : flushBatch 0 k h = false := by simp [flushBatch]
end ReaMier

namespace ReaMier
def stripeRows (remaining limit : Nat) (localOnly : Bool) :=
  if localOnly then min remaining (max 1 limit) else remaining
theorem stripe_bound (n k : Nat) (b : Bool) : stripeRows n k b ≤ n := by
  unfold stripeRows
  split
  · exact Nat.min_le_left _ _
  · exact Nat.le_refl _
theorem stripe_progress (n k : Nat) (b : Bool) (h : 0 < n) : 0 < stripeRows n k b := by
  unfold stripeRows
  split <;> omega
theorem full_region (n k : Nat) : stripeRows n k false = n := by simp [stripeRows]
def deviceAllowed (cpu force opt : Bool) := if force then cpu else (!cpu || opt)
theorem software_only (opt : Bool) : deviceAllowed false true opt = false := rfl
end ReaMier

namespace ReaMier
def reuseSample (valid mapped previous : Bool) (sample cached : Int) :=
  valid && mapped == previous && sample == cached
theorem sample_identity (v m p : Bool) (i j : Int) (h : reuseSample v m p i j = true) : i = j := by
  simp [reuseSample] at h
  exact h.2
theorem evicted_sample (a b : Bool) (i j : Int) : reuseSample false a b i j = false := by simp [reuseSample]
end ReaMier

namespace ReaMier
def shaderView (aces sdr dynamic textures : Bool) := aces && sdr && !dynamic && !textures
theorem reject_unbound_textures (a b c : Bool) : shaderView a b c true = false := by simp [shaderView]
theorem reject_dynamic_uniforms (a b c : Bool) : shaderView a b true c = false := by simp [shaderView]
end ReaMier

namespace ReaMier
def permitAhead (offline grid pure assets : Bool) := offline && grid && pure && assets
def hitAhead (eligible sameSnapshot sameTime sameSettings : Bool) :=
  eligible && sameSnapshot && sameTime && sameSettings
theorem avoid_stateful (a b c : Bool) : permitAhead a b false c = false := by simp [permitAhead]
theorem avoid_preview (a b c : Bool) : permitAhead false a b c = false := by simp [permitAhead]
theorem no_old_snapshot (a b c : Bool) : hitAhead a false b c = false := by simp [hitAhead]
theorem no_old_settings (a b c : Bool) : hitAhead a b c false = false := by simp [hitAhead]
theorem no_wrong_time (a b c : Bool) : hitAhead a b false c = false := by simp [hitAhead]
end ReaMier

namespace ReaMier
def retryRows (rows : Nat) (localOnly : Bool) := if localOnly then rows / 2 else 0
theorem retry_decreases (n : Nat) (h : n > 0) (b : Bool) : retryRows n b < n := by
  unfold retryRows
  split <;> omega
theorem no_partial_retry (n : Nat) : retryRows n false = 0 := rfl
def canvasFits (w h : Nat) (gpu : Bool) : Bool :=
  let edge := if gpu then 8192 else 4096
  let limit := if gpu then 8192 * 4608 else 4096 * 2304
  decide (0 < w ∧ 0 < h ∧ w ≤ edge ∧ h ≤ edge ∧ w * h ≤ limit)
theorem output_bounded (w h : Nat) (ok : canvasFits w h true = true) : w * h ≤ 37748736 := by
  simp [canvasFits] at ok
  exact ok.2.2.2.2
end ReaMier

namespace ReaMier
def reuseNode (pure sameSource sameTime sameRegion : Bool) :=
  pure && sameSource && sameTime && sameRegion
theorem same_node (p s t r : Bool) (h : reuseNode p s t r = true) :
    p = true ∧ s = true ∧ t = true ∧ r = true := by
  simpa [reuseNode, and_assoc] using h
end ReaMier

namespace ReaMier
def allowLocal (usage budget bytes : Nat) :=
  decide (usage + bytes ≤ budget - budget / 8)
theorem local_headroom (u b s : Nat) (h : allowLocal u b s = true) :
    u + s + b / 8 ≤ b := by
  simp [allowLocal] at h
  omega
end ReaMier

namespace ReaMier
def lutSupported (oneD threeD edge : Nat) :=
  decide (oneD = 0 ∧ threeD = 1 ∧ 2 ≤ edge ∧ edge ≤ 128)
theorem lut_extent (a b c : Nat) (h : lutSupported a b c = true) :
    a = 0 ∧ b = 1 ∧ c ≤ 128 := by
  simp [lutSupported] at h
  exact ⟨h.1,h.2.1,h.2.2.2⟩
end ReaMier

namespace ReaMier
def hostWait (recording referenced : Bool) := recording && referenced
theorem preserve_upload (a b : Bool) (r : a = true) (s : b = true) :
    hostWait a b = true := by simp [hostWait,r,s]
theorem fresh_upload (a : Bool) : hostWait a false = false := by simp [hostWait]
end ReaMier

namespace ReaMier
def takePrediction (queued offline sameOwner sameRequest sameConfig : Bool) :=
  !queued || hitAhead offline sameOwner sameRequest sameConfig
theorem demand_priority (o a b c : Bool) (h : hitAhead o a b c = false) :
    takePrediction true o a b c = false := by simp [takePrediction,h]
theorem join_prediction (o a b c : Bool) (h : hitAhead o a b c = true) :
    takePrediction true o a b c = true := by simp [takePrediction,h]
end ReaMier

namespace ReaMier
-- 0 waits for exact export, 1 exact preview, 2 prior preview, 3 transparent.
def playbackRoute (offline exactFrame prior : Bool) : Nat :=
  if offline then 0 else if exactFrame then 1 else if prior then 2 else 3
theorem playback_never_waits (a b : Bool) : playbackRoute false a b ≠ 0 := by
  cases a <;> cases b <;> decide
theorem export_never_substitutes (a b : Bool) : playbackRoute true a b = 0 := rfl
def publishPreview (owner config requested : Bool) := owner && config && requested
theorem no_stale_completion (a b : Bool) : publishPreview a b false = false := by
  simp [publishPreview]
def admission (used incoming limit : Nat) := decide (used + incoming ≤ limit)
theorem cache_bounded (u n l : Nat) (h : admission u n l = true) : u + n ≤ l := by
  simpa [admission] using h
end ReaMier

namespace ReaMier
def previewEdge (pixels divisor : Nat) (live : Bool) :=
  if live && divisor > 1 then (pixels + divisor - 1) / divisor else pixels
theorem export_full_size (p d : Nat) : previewEdge p d false = p := by simp [previewEdge]
def archiveHit (preview sameEpoch exactTime validLength : Bool) :=
  preview && sameEpoch && exactTime && validLength
theorem export_bypasses_archive (a b c : Bool) : archiveHit false a b c = false := rfl
theorem reject_old_cache (a b c : Bool) : archiveHit a false b c = false := by simp [archiveHit]
def cacheShare (budget : Nat) := budget / 2
theorem split_budget (n : Nat) : cacheShare n + cacheShare n ≤ n := by unfold cacheShare; omega
end ReaMier

namespace ReaMier
def roiStart (row halo : Nat) := row - halo
def roiEnd (row rows halo height : Nat) := min height (row + rows + halo)
theorem roi_contains (row rows halo height y : Nat)
    (h : y < height) (a : row ≤ y + halo) (b : y < row + rows + halo) :
    roiStart row halo ≤ y ∧ y < roiEnd row rows halo height := by
  unfold roiStart roiEnd
  omega
theorem halo_composes (x y z a b : Nat) (p : x ≤ y + a) (q : y ≤ z + b) :
    x ≤ z + (a+b) := by omega
end ReaMier

namespace ReaMier
def lutFits (used next : Nat) := decide (0 < next ∧ used + next ≤ 16777216)
theorem lut_buffer_bound (u n : Nat) (ok : lutFits u n = true) :
    u + n ≤ 16777216 := by
  simp [lutFits] at ok
  exact ok.2
end ReaMier

namespace ReaMier
def waitResource (recorded pending referenced : Bool) := hostWait (recorded || pending) referenced
theorem submitted_stays_live (r : Bool) : waitResource r true true = true := by
  simp [waitResource,hostWait]
def nextBank (bank : Bool) := !bank
theorem bank_exclusive (b : Bool) : nextBank b ≠ b := by cases b <;> decide
def trimBytes (limit available reserve : Nat) := min limit (available - reserve)
theorem protect_other_apps (l a r : Nat) (h : a ≤ r) : trimBytes l a r = 0 := by
  unfold trimBytes
  omega
end ReaMier

namespace ReaMier
def pairFrames (eligible independent whole budget : Bool) :=
  eligible && independent && whole && budget
theorem pair_independent (e i w b : Bool) (ok : pairFrames e i w b = true) :
    e = true ∧ i = true ∧ w = true ∧ b = true := by
  simpa [pairFrames,and_assoc] using ok
theorem no_pair_under_pressure (a b c : Bool) : pairFrames a b c false = false := by
  simp [pairFrames]
def ofxSample (first inside exact budget : Bool) := first && inside && exact && budget
theorem ofx_sample_sound (a b c d : Bool) (ok : ofxSample a b c d = true) :
    a = true ∧ b = true ∧ c = true ∧ d = true := by
  simpa [ofxSample,and_assoc] using ok

-- The Auto setting is a ceiling in bytes. At each healthy sample only
-- additional history competes with the host's remaining free memory.
def previewRamAuto (total : Nat) := if total = 0 then 536870912 else total / 2
def previewRamLimit (total used available : Nat) :=
  if available < 2147483648 then 0
  else min (previewRamAuto total) (used + (available - 2147483648))
theorem preview_ram_half (total : Nat) (known : total ≠ 0) :
    2 * previewRamAuto total ≤ total ∧ total < 2 * previewRamAuto total + 2 := by
  simp only [previewRamAuto, if_neg known]
  omega
theorem preview_ram_growth (t u a : Nat) :
    previewRamLimit t u a ≤ previewRamAuto t ∧
    previewRamLimit t u a - u ≤ a - 2147483648 := by
  unfold previewRamLimit
  split <;> omega
theorem preview_ram_full (t u a : Nat) (room : previewRamAuto t + 2147483648 ≤ u + a)
    (healthy : 2147483648 ≤ a) : previewRamLimit t u a = previewRamAuto t := by
  unfold previewRamLimit
  split <;> omega
theorem preview_ram_pressure (t u a : Nat) (low : a < 2147483648) :
    previewRamLimit t u a = 0 := by
  simp [previewRamLimit, low]

-- The measured interval accounts for every retirement between the opening
-- history read and the OS reading. It may include additional retirements.
def previewRamSampleLimit (total opening retired available : Nat) :=
  previewRamLimit total (opening - retired) available

theorem preview_ram_sample_credit (opening retired retiredAtRead atRead : Nat)
    (covered : retiredAtRead ≤ retired) (balance : opening ≤ atRead + retiredAtRead) :
    opening - retired ≤ atRead := by omega

theorem preview_ram_sample_admission (total opening retired retiredAtRead atRead available used request : Nat)
    (covered : retiredAtRead ≤ retired) (balance : opening ≤ atRead + retiredAtRead)
    (positive : 0 < request)
    (accepted : used + request ≤ previewRamSampleLimit total opening retired available) :
    used + request ≤ previewRamAuto total ∧ used + request ≤ atRead + (available - 2147483648) := by
  have credit := preview_ram_sample_credit opening retired retiredAtRead atRead covered balance
  unfold previewRamSampleLimit previewRamLimit at accepted
  split at accepted <;> omega

theorem preview_ram_sample_late_growth_exhausts (total opening growth : Nat) :
    previewRamSampleLimit total opening 0 (2147483648 + growth) ≤ opening + growth := by
  unfold previewRamSampleLimit previewRamLimit
  split <;> omega

-- High bits identify the merge at the end of an ordinary or fused pass.
def mergeDispatch (op mode : Nat) := op + mode * 2097152
theorem merge_dispatch_exact (op mode : Nat) (bound : op < 2097152) :
    mergeDispatch op mode / 2097152 = mode ∧ mergeDispatch op mode % 2097152 = op := by
  unfold mergeDispatch
  omega
theorem merge_dispatch_legacy (op : Nat) : mergeDispatch op 0 = op := by
  simp [mergeDispatch]

-- Inputs are in half units, results in quarters. Test channels separately
-- so that the display's final 8-bit saturation cannot hide HDR regressions.
def mergeOpaque (mode : Nat) (x y : Int) : Int :=
  match mode with
  | 1 | 14 => 2*y
  | 2 => 2*(x+y)
  | 3 => 2*(x-y)
  | 4 => 2*(y-x)
  | 5 => if x < 0 ∧ y < 0 then 2*x else x*y
  | 6 => if x > 2 ∧ y > 2 then 2 * max x y else 2*(x+y)-x*y
  | 7 => if x < y then 2*(y-x) else 2*(x-y)
  | 8 => 2 * min x y
  | 9 => 2 * max x y
  | 11 | 13 | 15 => 0
  | _ => 2*x
theorem merge_negative (x y : Int) (a : x < 0) (b : y < 0) :
    mergeOpaque 5 x y = 2*x := by simp [mergeOpaque, a, b]
theorem merge_hdr (x y : Int) (a : x > 2) (b : y > 2) :
    mergeOpaque 6 x y = 2 * max x y := by simp [mergeOpaque, a, b]
theorem merge_direction (x y : Int) :
    mergeOpaque 3 x y = mergeOpaque 4 y x := by rfl
def mergeCoverage (mode a b : Nat) :=
  match mode with
  | 10 | 14 => a*b
  | 11 => a*(2-b)
  | 12 => 2*b
  | 13 => a*(2-b)+b*(2-a)
  | 15 => b*(2-a)
  | 16 => 2*a
  | _ => 2*a+2*b-a*b
theorem merge_stencil (b : Nat) : mergeCoverage 15 2 b = 0 := by simp [mergeCoverage]
theorem merge_copy (a b : Nat) : mergeCoverage 16 a b = 2*a := by rfl

def useBake (preview enabled valid full allow : Bool) :=
  enabled && valid && (preview || (full && allow))
-- Keeping a disabled proxy in the project must not install a reader on
-- the prepared scene. A disabled reader can never supply a preview/export.
def bindBake (enabled : Bool) (scale : Nat) :=
  enabled && decide (scale = 1 ∨ scale = 2 ∨ scale = 4)
theorem bake_disabled_inert (scale : Nat) (p v f a : Bool) :
    bindBake false scale = false ∧ useBake p false v f a = false := by
  simp [bindBake, useBake]
theorem bake_reader_enabled (scale : Nat) (enabled : Bool) :
    bindBake enabled scale = true ↔ enabled ∧ (scale = 1 ∨ scale = 2 ∨ scale = 4) := by
  simp [bindBake]
theorem bake_master (e v f a : Bool) (h : useBake false e v f a = true) :
    e = true ∧ v = true ∧ f = true ∧ a = true := by
  simpa [useBake,and_assoc] using h
theorem bake_missing (p e f a : Bool) : useBake p e false f a = false := by
  simp [useBake]
def demandEdge (earlier upstream sameNode : Bool) :=
  upstream || (sameNode && earlier)
theorem demand_progress (a b c : Bool) (h : demandEdge a b c = true) :
    b = true ∨ (c = true ∧ a = true) := by
  simpa [demandEdge] using h
theorem demand_no_self : demandEdge false false true = false := by decide
def coversDemand (a b x y : Nat) := decide (a ≤ x ∧ x < y ∧ y ≤ b)
theorem demand_contains (a b x y : Nat) (h : coversDemand a b x y = true) :
    a ≤ x ∧ y ≤ b := by
  simp [coversDemand] at h
  omega
def admitJob (used cost limit : Nat) (ready stale busy : Bool) :=
  ready && !stale && !busy && decide (used + cost ≤ limit)
theorem job_bound (u c l : Nat) (r s b : Bool)
    (h : admitJob u c l r s b = true) : u + c ≤ l := by
  simp [admitJob] at h
  exact h.2
theorem job_unique (u c l : Nat) (r s : Bool) : admitJob u c l r s true = false := by
  simp [admitJob]
theorem job_cancel (u c l : Nat) (r b : Bool) : admitJob u c l r true b = false := by
  simp [admitJob]
theorem job_dependency (u c l : Nat) (s b : Bool) : admitJob u c l false s b = false := by
  simp [admitJob]
def proxyBits (depth space : Nat) := if depth == 1 && space == 1 then 8 else if depth == 3 then 16 else 32
theorem proxy_exact (space : Nat) : proxyBits 4 space = 32 ∧ proxyBits 3 space = 16 := by
  simp [proxyBits]
def resumeAt (valid : Bool) (stored request : Nat) := valid && decide (stored < request)
theorem no_future_resume (valid : Bool) (a b : Nat) (h : resumeAt valid a b = true) : a < b := by
  simp [resumeAt] at h
  exact h.2
theorem no_stale_resume (a b : Nat) : resumeAt false a b = false := by simp [resumeAt]
theorem independent_order {α β : Type} (a : α) (b : β) :
    Prod.swap (b,a) = (a,b) := rfl
end ReaMier

namespace ReaMier
-- Each frame owns its table. Only the owner can publish. A consumer that
-- encounters a back edge must fail before waiting on its own dependency.
def routeDemand (cancelled cycle present ready : Bool) : Nat :=
  if cancelled || cycle then 0 else if present then 1 else if ready then 2 else 0

theorem reject_back_edge (s e r : Bool) : routeDemand s true e r = 0 := by
  simp [routeDemand]
theorem single_owner (s c e r : Bool) (h : routeDemand s c e r = 2) :
    s = false ∧ c = false ∧ e = false ∧ r = true := by
  cases s <;> cases c <;> cases e <;> cases r <;> simp_all [routeDemand]
theorem join_in_flight (r : Bool) : routeDemand false false true r = 1 := rfl

-- A cancelled or failed producer cannot replace a good result.
def retainResult (old value : Nat) (ok current : Bool) :=
  if ok && current then value else old
theorem failed_unchanged (a b : Nat) (c : Bool) : retainResult a b false c = a := rfl
theorem stale_unchanged (a b : Nat) (c : Bool) : retainResult a b c false = a := by
  simp [retainResult]

def priority (speculative live : Bool) : Nat := if speculative then 2 else if live then 1 else 0
theorem demand_before_prediction (p q : Bool) : priority false p < priority true q := by
  cases p <;> decide +revert

def permitsWork (limit used cost gpu free reserved : Nat) :=
  decide (used + cost ≤ limit ∧ gpu + reserved ≤ free)
theorem both_budgets (l u c g f r : Nat) (h : permitsWork l u c g f r = true) :
    u + c ≤ l ∧ g + r ≤ f := by simpa [permitsWork] using h
theorem release_restores (u c : Nat) : u + c - c = u := by omega

-- The owner must have enabled the feature. Device ownership itself is
-- irrelevant. On shared devices only the published chain is evidence.
def timelineEnabled (core khr feature : Bool) := (core || khr) && feature
theorem shared_core (khr : Bool) : timelineEnabled true khr true = true := rfl
theorem shared_extension : timelineEnabled false true true = true := rfl
theorem missing_feature_fence (c k : Bool) : timelineEnabled c k false = false := by
  simp [timelineEnabled]
theorem no_wait_api_fence (f : Bool) : timelineEnabled false false f = false := rfl

def publishedTimeline (positive negative : Bool) := positive && !negative
theorem no_ambiguous_features (p : Bool) : publishedTimeline p true = false := by
  simp [publishedTimeline]
theorem no_inferred_feature (n : Bool) : publishedTimeline false n = false := rfl

-- The counter belongs to this compositor. A failed submit must not move
-- the goal past a value the queue will actually signal.
def maxSignal : Nat := 18446744073709551615
def signalAfter (issued : Nat) (success : Bool) :=
  if success ∧ issued < maxSignal then issued + 1 else issued
theorem submit_failure_preserves (i : Nat) : signalAfter i false = i := by simp [signalAfter]
theorem accepted_advances (i : Nat) (h : i < maxSignal) :
    signalAfter i true = i + 1 := by simp [signalAfter, h]
theorem no_signal_wrap (ok : Bool) : signalAfter maxSignal ok = maxSignal := by
  simp [signalAfter]
theorem signal_bounded (i : Nat) (ok : Bool) (h : i ≤ maxSignal) :
    i ≤ signalAfter i ok ∧ signalAfter i ok ≤ maxSignal := by
  unfold signalAfter
  split <;> omega
def pendingSignal (issued completed : Nat) := if issued ≤ completed then 0 else issued
theorem await_own_signal (i c : Nat) (h : c < i) : pendingSignal i c = i := by
  simp [pendingSignal, Nat.not_le.mpr h]
theorem completed_no_wait (i c : Nat) (h : i ≤ c) : pendingSignal i c = 0 := by
  simp [pendingSignal, h]
def bankReady (issued completed : Nat) := decide (issued ≤ completed)
theorem no_early_recycle (i c : Nat) (h : bankReady i c = true) : i ≤ c := by
  simpa [bankReady] using h
theorem increasing_signal (i : Nat) : i < i+1 := by omega

def stopWork (strict current busy : Bool) := !strict && (!current || busy)
theorem strict_survives (a b : Bool) : stopWork true a b = false := rfl
theorem stale_stops (b : Bool) : stopWork false false b = true := by simp [stopWork]

-- The stored prefix need not end at a keyframe. A non-associative blend
-- has the same result provided that the original order is preserved.
theorem replay_suffix {α β : Type} (step : α → β → α) (seed : α) (pre post : List β) :
    (pre ++ post).foldl step seed = post.foldl step (pre.foldl step seed) :=
  List.foldl_append
theorem ordered_parallel {α β γ : Type} (work : α → β) (blend : γ → β → γ)
    (seed : γ) (xs : List α) :
    (xs.map work).foldl blend seed = xs.foldl (fun s x => blend s (work x)) seed := by
  induction xs generalizing seed with
  | nil => rfl
  | cons a rest ih => simp [ih]
def exactProxy (matchKey complete hdr checksum : Bool) := matchKey && complete && hdr && checksum
theorem intact_proxy (a b c d : Bool) (h : exactProxy a b c d = true) :
    a = true ∧ b = true ∧ c = true ∧ d = true := by simpa [exactProxy,and_assoc] using h
end ReaMier

namespace ReaMier
-- An admitted frame may feed the recent-frame cache during forward
-- playback. Only publishPreview can request an exact host refresh.
def keepPreview (valid precise admitted recent : Bool) :=
  valid && (precise || (admitted && recent))
theorem no_stale_history (a b c : Bool) : keepPreview false a b c = false := rfl
theorem playback_progress : keepPreview true false true true = true := rfl
theorem drop_old_queue (r : Bool) : keepPreview true false false r = false := rfl

def shareExport (eligible snapshot settings timestamp : Bool) :=
  eligible && snapshot && settings && timestamp
theorem identical_exports (a b c d : Bool) (h : shareExport a b c d = true) :
    a = true ∧ b = true ∧ c = true ∧ d = true := by
  simp [shareExport] at h
  exact ⟨h.1.1.1, h.1.1.2, h.1.2, h.2⟩
theorem capture_not_shared (b c d : Bool) : shareExport false b c d = false := rfl
end ReaMier

namespace ReaMier
-- Terminal samples have no outgoing requests. They still need a free
-- in-flight slot, but cannot exhaust the fuel reserved for expanding a graph.
def demandRoom (slot terminal fuel : Bool) := slot && (terminal || fuel)
theorem terminal_progress (fuel : Bool) : demandRoom true true fuel = true := rfl
theorem bounded_fanout (a b : Bool) : demandRoom false a b = false := rfl
theorem expanding_needs_fuel : demandRoom true false false = false := rfl
def parallelPrefix (xs : List Bool) := (xs.takeWhile id).length
theorem suffix_preserved {α : Type} (xs : List α) (f : α → Bool) :
    (xs.takeWhile f) ++ (xs.dropWhile f) = xs := by
  induction xs with
  | nil => rfl
  | cons x xs ih => cases h : f x <;> simp [List.takeWhile, List.dropWhile, h, ih]
-- The last GPU sample can have a different precision from CPU replay.
def canonicalState (gpu final : Bool) := !(gpu && final)
theorem canonical_replay : canonicalState true true = false := rfl
theorem prior_is_canonical (gpu : Bool) : canonicalState gpu false = true := by
  simp [canonicalState]

def usePinned (offline audio live sameRoot : Bool) : Bool :=
  !offline && !audio && live && sameRoot
theorem viewer_export (a l s : Bool) : usePinned true a l s = false := rfl
theorem viewer_closed (o a s : Bool) : usePinned o a false s = false := by
  simp [usePinned]
theorem viewer_isolation (o a l : Bool) : usePinned o a l false = false := by
  simp [usePinned]
def workspaceTarget (audio savedLive : Bool) (root saved : Nat) :=
  if audio || !savedLive then root else saved
theorem workspace_roundtrip (r t : Nat) :
    workspaceTarget true true r t = r ∧ workspaceTarget false true r t = t :=
  ⟨rfl, rfl⟩
theorem workspace_closed (a : Bool) (r t : Nat) :
    workspaceTarget a false r t = r := by simp [workspaceTarget]
def viewerParent (start origin localAt : Int) := start + (localAt - origin)
theorem viewer_inverse (a b t : Int) :
    viewerParent a b (localTime a b 1 t) = t := by
  unfold viewerParent localTime
  rw [Int.mul_one]
  omega
theorem viewer_nested (a b c d t : Int) :
    viewerParent a b (viewerParent c d t) = t + (a-b) + (c-d) := by
  unfold viewerParent
  omega

-- The viewer has no write path into the render document.
def viewerSide (mode x cut : Nat) : Nat :=
  if mode = 3 then 2 else if mode = 1 ∨ (mode = 2 ∧ x ≥ cut) then 1 else 0
def viewerInside (lo hi x : Nat) : Bool := decide (lo ≤ x ∧ x < hi)
def viewerDirect (rgb single neutral inspect : Bool) := rgb && single && neutral && !inspect
theorem wipe_left (x cut : Nat) (h : x < cut) : viewerSide 2 x cut = 0 := by
  simp [viewerSide, Nat.not_le.mpr h]
theorem wipe_right (x cut : Nat) (h : cut ≤ x) : viewerSide 2 x cut = 1 := by
  simp [viewerSide, h]
theorem difference_both (x cut : Nat) : viewerSide 3 x cut = 2 := rfl
theorem roi_excludes_end (lo hi : Nat) : viewerInside lo hi hi = false := by
  simp [viewerInside]
theorem roi_empty (lo hi x : Nat) (h : hi ≤ lo) : viewerInside lo hi x = false := by
  unfold viewerInside
  simp
  omega
theorem inspect_full (a b c : Bool) : viewerDirect a b c true = false := by
  simp [viewerDirect]
theorem viewer_transform_required (a b d : Bool) : viewerDirect a b false d = false := by
  simp [viewerDirect]

-- 0 = hidden, 1 = native floating window, 2 = REAPER docker.
def panelMode (audio enabled floating supported : Bool) : Nat :=
  if audio || !enabled then 0 else if floating || !supported then 1 else 2
theorem panel_audio (e f s : Bool) : panelMode true e f s = 0 := rfl
theorem panel_closed (a f s : Bool) : panelMode a false f s = 0 := by
  cases a <;> rfl
theorem panel_video : panelMode false true false true = 2 := rfl
theorem panel_fallback (f : Bool) : panelMode false true f false = 1 := by
  cases f <;> rfl

-- One invocation may evaluate a sampler, up to four same-pixel stages and a
-- terminal Over. A separate prefix/ROI request always starts a new plan.
def kernelAppend (slots op : Nat) : Bool :=
  slots < 4 && (op == 1 || op == 2)
def kernelCode (base slots op : Nat) : Nat :=
  if kernelAppend slots op then base + op * 16^(slots+1) else base
theorem kernel_barrier (s op : Nat) (a : op ≠ 1) (b : op ≠ 2) :
    kernelAppend s op = false := by simp [kernelAppend, a, b]
theorem kernel_capacity (s op : Nat) (h : 4 ≤ s) :
    kernelCode 3 s op = 3 := by simp [kernelCode, kernelAppend, Nat.not_lt.mpr h]
theorem kernel_reject (b s op : Nat) (h : kernelAppend s op = false) :
    kernelCode b s op = b := by simp [kernelCode, h]
theorem kernel_prefix (b s op : Nat) (h : b < 16^(s+1)) :
    kernelCode b s op % 16^(s+1) = b := by
  unfold kernelCode
  split <;> simp [Nat.add_mul_mod_self_right, Nat.mod_eq_of_lt h]

-- The supplied store function includes format rounding, including at the
-- internal edges of a fused pass. No algebraic reassociation is assumed.
def fusedPixel {α : Type} (store : α → α) (x : α) : List (α → α) → α
  | [] => x
  | f :: fs => fusedPixel store (store (f x)) fs
theorem kernel_order {α : Type} (store : α → α) (x : α) (fs : List (α → α)) :
    fusedPixel store x fs = fs.foldl (fun a f => store (f a)) x := by
  induction fs generalizing x with
  | nil => rfl
  | cons _ _ ih => simp [fusedPixel, ih]
theorem kernel_split {α : Type} (store : α → α) (x : α) (l r : List (α → α)) :
    fusedPixel store x (l ++ r) = fusedPixel store (fusedPixel store x l) r := by
  simp [kernel_order, List.foldl_append]
-- A standalone point pass has a fixed opcode and a typed ID and arity.
private def firstPointArity (id : Nat) : Nat :=
  match id with
  | 1 => 3 | 2 => 2 | 3 => 5 | 4 => 1 | 5 => 1
  | 6 => 3 | 7 => 7 | 8 => 2 | 9 => 3 | 10 => 2
  | 11 => 1 | 12 => 3 | 13 => 3 | 14 => 3 | 15 => 2
  | 16 => 4 | 17 => 3 | 18 => 3 | 19 => 2 | 20 => 4
  | 21 => 4 | 22 => 8 | 23 => 5 | 24 => 3 | 25 => 1
  | 26 => 4 | 27 => 4 | 28 => 7 | 29 => 2 | 30 => 3
  | 31 => 3 | 32 => 5 | 33 => 3 | 34 => 4 | 35 => 12
  | 36 => 11 | 37 => 12 | 38 => 11 | 39 => 4 | 40 => 8
  | 41 => 4 | 42 => 7 | 43 => 4 | 44 => 3 | 45 => 4
  | 46 => 3 | 47 => 3 | 48 => 8 | 49 => 3 | 50 => 6
  | 51 => 5 | 52 => 7 | 53 => 3 | 54 => 4 | 55 => 3
  | 56 => 4 | 57 => 4 | 58 => 4 | 59 => 5 | 60 => 4
  | 61 => 10 | 62 => 7 | 63 => 10 | 64 => 7 | 65 => 2
  | 66 => 6 | 67 => 5 | 68 => 4 | 69 => 6 | 70 => 6
  | 71 => 9 | 72 => 7 | 73 => 6 | 74 => 7 | 75 => 6
  | 76 => 6 | 77 => 5 | 78 => 5 | 79 => 9 | 80 => 3
  | 81 => 8 | 82 => 15 | 83 => 5 | 84 => 7 | 85 => 9
  | 86 => 9 | 87 => 10 | 88 => 8 | 89 => 7 | 90 => 7
  | 91 => 8 | 92 => 6 | 93 => 8 | 94 => 12 | 95 => 8
  | 96 => 4 | 97 => 13 | 98 => 9 | 99 => 5 | 100 => 5
  | _ => 0
-- Keep the pattern compiler's two decision trees small as the registry grows.
def pointArity (id : Nat) : Nat :=
  match id with
  | 101 => 14 | 102 => 8
  | 103 => 4
  | 104 => 11
  | 105 => 9
  | 106 => 2
  | 107 => 10
  | 108 => 9
  | 109 => 3
  | 110 => 2
  | 111 => 2
  | 112 => 7
  | 113 => 6
  | 114 => 7
  | 115 => 3
  | 116 => 1
  | 117 => 5
  | 118 => 5
  | 119 => 3
  | 120 => 2
  | 121 => 2
  | 122 => 1
  | 123 => 2
  | 124 => 5
  | 125 => 2
  | 126 => 2
  | 127 => 2
  | 128 => 2
  | 129 => 2
  | 130 => 2
  | 131 => 2
  | 132 => 2
  | 133 => 4
  | 134 => 5
  | 135 => 19
  | 136 => 3
  | 137 => 4
  | 138 => 4
  | 139 => 4
  | 140 => 1
  | 141 => 2
  | 142 => 3
  | 143 => 5
  | 144 => 4
  | 145 => 3
  | 146 => 28
  | 147 => 4
  | 148 => 8
  | 149 => 9
  | 150 => 5
  | 151 => 5
  | 152 => 3
  | 153 => 3
  | 154 => 4
  | 155 => 2
  | 156 => 2
  | 157 => 2
  | 158 => 3
  | 159 => 7
  | 160 => 4
  | 161 => 6
  | 162 => 5
  | 163 => 5
  | 164 => 4
  | 165 => 4
  | 166 => 3
  | 167 => 6
  | 168 => 5
  | 169 => 4
  | 170 => 2
  | 171 => 3
  | 172 => 3
  | 173 => 2
  | 174 => 3
  | 175 => 3
  | 176 => 4
  | 177 => 4
  | 178 => 2
  | 179 => 3
  | 180 => 5
  | 181 => 4
  | 182 => 4
  | 183 => 3
  | 184 => 11
  | _ => firstPointArity id
def spatialDispatch : Nat := 2^21 + 15
def pointOperation (id argc : Nat) : Nat :=
  if 0 < pointArity id && (argc == pointArity id || (id == 101 && pointArity id ≤ argc))
  then if (12 ≤ id && id ≤ 19) || 32 ≤ id then spatialDispatch else 15 else 0
theorem point_reject_oversized (id argc : Nat) (fixed : id ≠ 101) (h : pointArity id < argc) :
    pointOperation id argc = 0 := by
  simp [pointOperation, fixed, Nat.ne_of_gt h]
theorem point_unknown (id argc : Nat) (h : pointArity id = 0) :
    pointOperation id argc = 0 := by
  cases argc <;> simp [pointOperation, h]
theorem point_not_fused (id argc slots : Nat) :
    kernelAppend slots (pointOperation id argc) = false := by
  unfold pointOperation
  split
  · split <;> simp [kernelAppend, spatialDispatch]
  · simp [kernelAppend]

-- Strips are full width. Horizontal taps do not enlarge the vertical halo.
-- For a fractional-direction sample count one more row for bilinear support.
def fullSource (id : Nat) : Bool :=
  [40,42,51,52,61,89,92,96,99,100,117,118,134,135,136,137,138,139,164,165,168,184].contains id || (63 ≤ id && id ≤ 81)
def spatialHalo (id x y : Nat) : Nat :=
  if fullSource id then 4096 else
  match id with
  | 123 => 2*x
  | 119 | 120 | 121 | 124 | 125 | 126 | 127 | 131 | 132 | 156 | 157 => x
  | 122 => 1
  | 12 => y
  | 13 | 16 | 18 => x
  | 14 => if x = 0 then 0 else x+1
  | 15 | 17 => 1
  | 19 => y/2
  | 44 | 45 | 46 | 47 | 49 | 50 | 53 | 57 | 58 | 59 | 60 => x
  | _ => 0
theorem neighborhood_support (x y : Nat) :
    spatialHalo 44 x y = x ∧ spatialHalo 45 x y = x ∧
    spatialHalo 46 x y = x ∧ spatialHalo 47 x y = x := by simp [spatialHalo, fullSource]
theorem global_source_covered (id x y h : Nat) (g : fullSource id = true) (bound : h ≤ 4096) :
    min h (spatialHalo id x y) = h := by
  simp [spatialHalo, g, Nat.min_eq_left bound]
-- Bit 22 is outside both the fused operation and strip dispatch encodings.
def catalogKey (op id : Nat) : Nat :=
  if op = spatialDispatch ∧ ((12 ≤ id ∧ id ≤ 168) ∨ id = 184) then 4194304 + id else 0
theorem catalog_roundtrip (id : Nat) (lo : 12 ≤ id) (hi : id ≤ 168) :
    catalogKey spatialDispatch id - 4194304 = id := by
  simp [catalogKey, lo, hi] <;> omega
theorem catalog_generic (op id : Nat) (other : op ≠ spatialDispatch) :
    catalogKey op id = 0 := by simp [catalogKey, other]
theorem catalog_outside_chain (op id : Nat) (live : catalogKey op id ≠ 0) :
    4194304 < catalogKey op id := by
  by_cases h : op = spatialDispatch ∧ ((12 ≤ id ∧ id ≤ 168) ∨ id = 184)
  · rw [catalogKey, if_pos h]; omega
  · simp [catalogKey, h] at live
theorem cloner_dispatch (x y : Nat) :
    pointOperation 184 11 = spatialDispatch ∧ spatialHalo 184 x y = 4096 ∧
    catalogKey spatialDispatch 184 = 4194488 := by
  refine ⟨by decide, ?_, by decide⟩
  have h : fullSource 184 = true := by decide
  simp [spatialHalo,h]
def cloneBatchEnd (first step total : Nat) := first + min step (total-first)
theorem clone_batch_progress (first step total : Nat) (pending : first < total) (work : 1 ≤ step) :
    first < cloneBatchEnd first step total ∧ cloneBatchEnd first step total ≤ total := by
  unfold cloneBatchEnd
  omega
theorem clone_batch_final (first step total : Nat) (pending : first ≤ total) (last : total-first ≤ step) :
    cloneBatchEnd first step total = total := by
  unfold cloneBatchEnd
  omega
-- Slang's copy index is signed int32. Transmit it as two small numeric
-- words to avoid rounding odd indices above the FP32 mantissa boundary.
def cloneCount (n : Nat) := min 2147483647 (max 1 n)
theorem clone_count_bounded (n : Nat) : 1 ≤ cloneCount n ∧ cloneCount n ≤ 2147483647 := by
  unfold cloneCount
  omega
def cloneLow (n : Nat) := n % 65536
def cloneHigh (n : Nat) := n / 65536
theorem clone_words_exact (n : Nat) (valid : n ≤ 2147483647) :
    cloneLow n < 65536 ∧ cloneHigh n < 32768 ∧
    cloneLow n + 65536 * cloneHigh n = n := by
  unfold cloneLow cloneHigh
  omega
theorem clone_grid_tail (base column count : Nat)
    (live : column < count - base) (valid : count ≤ 2147483647) :
    base + column < count ∧ base + column < 2147483647 := by
  omega

-- Rasterize only supported generated artwork, after composing the transform.
-- If an outline is absent or the plan is incomplete, use the original stack.
def vectorReady (graphics complete outlines cancelled : Bool) :=
  graphics && complete && outlines && !cancelled
theorem vector_only_graphics (g c o k : Bool) :
    vectorReady g c o k = true ↔ g ∧ c ∧ o ∧ k = false := by
  simp [vectorReady, and_assoc]
theorem vector_missing_keeps_source (g c k : Bool) :
    vectorReady g c false k = false := by simp [vectorReady]
theorem vector_cancelled (g c o : Bool) :
    vectorReady g c o true = false := by simp [vectorReady]
def vectorRow (first height y : Nat) := decide (first ≤ y ∧ y < first + height)
theorem vector_row_safe (first height y : Nat) (h : vectorRow first height y = true) :
    y - first < height := by simp [vectorRow] at h; omega
-- Edit the chosen side only, preserving the handle of the adjacent segment.
def easeHandle (active : Bool) (old newValue : Int) := if active then newValue else old
theorem ease_opposite_preserved (old p : Int) : easeHandle false old p = old := rfl
theorem ease_applied (old p : Int) : easeHandle true old p = p := rfl

-- Time is normalized. Value handles allow overshoot. Only private, continuous two-key
-- segments have custom handles. Native automation owns its own curves.
def easePoint (a : Int) : Bool := decide (0 ≤ a ∧ a ≤ 1000)
def easeValue (a : Int) : Bool := decide (-16000 ≤ a ∧ a ≤ 16000)
def easeSegment (key next bound : Bool) (a b c d : Int) : Bool :=
  key && next && !bound && easePoint a && easeValue b && easePoint c && easeValue d
theorem ease_no_native (k n : Bool) (a b c d : Int) :
    easeSegment k n true a b c d = false := by simp [easeSegment]
theorem ease_no_last (k b : Bool) (u v x y : Int) :
    easeSegment k false b u v x y = false := by simp [easeSegment]
theorem ease_valid (a b c d : Int) (ok : easeSegment true true false a b c d = true) :
    0 ≤ a ∧ a ≤ 1000 ∧ -16000 ≤ b ∧ b ≤ 16000 ∧ 0 ≤ c ∧ c ≤ 1000 ∧ -16000 ≤ d ∧ d ≤ 16000 := by
  simp [easeSegment, easePoint, easeValue] at ok
  omega
-- At t = 1/2, symmetric time handles always reach x = 1/2.
-- The Bernstein weights are (1,3,3,1)/8.
def easeMid (a b : Nat) := 3*a + 3*b + 1000
theorem ease_symmetric_mid (u : Nat) (h : u ≤ 1000) :
    easeMid u (1000-u) = 4000 := by unfold easeMid; omega

-- Layer creation is one transaction. External text input can be cancelled
-- or change the active project/selection before the commit.
def motionKind (s : String) : Bool := s == "shape" || s == "text"
def motionInsert (s : String) (current ready recording : Bool) :=
  motionKind s && current && ready && !recording
theorem motion_insert_valid (s : String) (ok : motionKind s = true) :
    motionInsert s true true false = true := by simp [motionInsert,ok]
theorem motion_insert_reject (s : String) (c r b : Bool)
    (stop : c = false ∨ r = false ∨ b = true) : motionInsert s c r b = false := by
  rcases stop with h | h | h <;> simp [motionInsert,h]
theorem motion_excludes_solid : motionKind "solid" = false := by decide

-- Host routing is parked before constructing a generated take. Repeated
-- preparation preserves the first stored flag, even for already-muted tracks.
def motionRoute (video send : Bool) (saved : Option Bool) : Bool × Option Bool :=
  if video then (false, some (saved.getD send)) else (saved.getD send, none)
theorem motion_route_roundtrip (send : Bool) :
    let first := motionRoute true send none
    let again := motionRoute true first.1 first.2
    first.1 = false ∧ again = first ∧ motionRoute false again.1 again.2 = (send, none) := by
  simp [motionRoute]
def fitsStream (used count limit : Nat) : Bool := decide (used + count ≤ limit)
def streamStart (issued completed used : Nat) : Option Nat :=
  if issued ≤ completed then some 0 else some used
theorem stream_read_bound (used count limit i : Nat) (ok : fitsStream used count limit = true)
    (valid : i < count) : used + i < limit := by
  simp [fitsStream] at ok
  omega
theorem stream_no_overlap (used count i : Nat) (valid : i < count) :
    used ≤ used + i ∧ used + i < used + count := by omega
theorem stream_pending (issued completed used : Nat) (h : completed < issued) :
    streamStart issued completed used = some used := by simp [streamStart,Nat.not_le.mpr h]
theorem stream_retired (issued completed used : Nat) (h : issued ≤ completed) :
    streamStart issued completed used = some 0 := by simp [streamStart,h]
theorem stream_audio_tail (extra : Nat) : pointOperation 101 (14 + extra) = spatialDispatch := by
  have h : pointArity 101 = 14 := by decide
  simp [pointOperation, h]
def blurPassCount (id : Nat) : Nat := if id == 12 || id == 13 then 2 else 1
def blurPassAxis (id stage : Nat) : Nat :=
  if blurPassCount id == 2 && stage < 2 then stage+1 else 0
def blurPassNeeded (axis radius : Nat) : Bool := !(axis == 1 && radius == 0)
def blurPassDepth (axis depth : Nat) : Nat := if axis = 1 then 4 else depth
def blurPassHalo (id x y axis : Nat) : Nat :=
  if axis = 1 then 0 else spatialHalo id x y

theorem separable_axis_order (id : Nat) (h : blurPassCount id = 2) :
    blurPassAxis id 0 = 1 ∧ blurPassAxis id 1 = 2 := by
  simp [blurPassAxis, h]
theorem separable_one_precision_write (depth : Nat) :
    blurPassDepth 1 depth = 4 ∧ blurPassDepth 2 depth = depth := by
  simp [blurPassDepth]
theorem separable_vertical_support (id x y : Nat) :
    blurPassHalo id x y 1 + blurPassHalo id x y 2 = spatialHalo id x y := by
  simp [blurPassHalo]
theorem separable_zero_still_stores :
    blurPassNeeded 1 0 = false ∧ blurPassNeeded 2 0 = true := by decide
theorem separable_unsharp_unchanged : blurPassCount 16 = 1 ∧ blurPassAxis 16 0 = 0 := by
  decide

def accumulateHalo (height old contribution : Nat) : Nat :=
  min height (old + contribution)
theorem spatial_not_over : (spatialDispatch / 2^20) % 2 = 0 := by decide
theorem spatial_low_nibble : spatialDispatch % 16 = 15 := by decide
theorem spatial_accumulation_bound (h a b : Nat) :
    accumulateHalo h a b ≤ h := Nat.min_le_left h _
theorem spatial_accumulation_composes (h a b c : Nat) :
    accumulateHalo h (accumulateHalo h a b) c = accumulateHalo h a (b+c) := by
  unfold accumulateHalo
  omega
theorem spatial_strip_contains (start finish center offset radius image : Int)
    (lo : start ≤ center) (hi : center < finish)
    (left : -radius ≤ offset) (right : offset ≤ radius)
    (onscreenLo : 0 ≤ center+offset) (onscreenHi : center+offset < image) :
    max 0 (start-radius) ≤ center+offset ∧ center+offset < min image (finish+radius) := by
  omega
theorem mosaic_center_bounded (y block : Nat) (h : 0 < block) :
    (y / block) * block ≤ y ∧ y < (y / block) * block + block := by
  have := Nat.mod_add_div y block
  have rem := Nat.mod_lt y h
  rw [Nat.mul_comm] at this
  omega

theorem mosaic_half_extent (y block : Nat) (h : 0 < block) :
    let center := (y / block) * block + block / 2
    center ≤ y + block / 2 ∧ y ≤ center + block / 2 := by
  have bounds := mosaic_center_bounded y block h
  dsimp
  omega

theorem point_materialize {α : Type} (store f : α → α) (x : α)
    (before after : List (α → α)) :
    fusedPixel store x (before ++ [f] ++ after) =
      fusedPixel store (store (f (fusedPixel store x before))) after := by
  rw [kernel_split, kernel_split]
  rfl

def specializedKey (request ready : Nat) (ok : Bool) : Nat :=
  if ok && ready == request then ready else 0
theorem kernel_fallback (a b : Nat) : specializedKey a b false = 0 := rfl
theorem kernel_stale (a b : Nat) (h : b ≠ a) : specializedKey a b true = 0 := by
  simp [specializedKey, h]

-- A uniform solid is converted once per row on the host.
theorem kernel_solid {α β : Type} (f : α → β) (color : α) (width : Nat) :
    (List.replicate width color).map f = List.replicate width (f color) := by
  induction width with
  | zero => rfl
  | succ n ih => simp [List.replicate_succ, ih]

def needsWarmup (first : Bool) (completed cold : Nat) : Bool :=
  first || decide (completed < cold)
theorem warmup_complete (completed cold : Nat) (done : cold ≤ completed) :
    needsWarmup false completed cold = false := by
  simp [needsWarmup, Nat.not_lt.mpr done]
theorem warmup_pending (first : Bool) (completed cold : Nat) (pending : completed < cold) :
    needsWarmup first completed cold = true := by simp [needsWarmup,pending]
def computeWaitMs (software first : Bool) : Nat :=
  if software && first then 10000 else 2000
theorem wait_hardware (first : Bool) : computeWaitMs false first = 2000 := rfl
theorem wait_steady (sw : Bool) : computeWaitMs sw false = 2000 := by simp [computeWaitMs]
theorem wait_bounded (sw first : Bool) : computeWaitMs sw first ≤ 10000 := by
  unfold computeWaitMs
  split <;> decide

def fuseOutput (managed view finish : Bool) : Bool := managed && !view && !finish
theorem output_external (m v : Bool) : fuseOutput m v true = false := by simp [fuseOutput]
theorem output_display (m f : Bool) : fuseOutput m true f = false := by simp [fuseOutput]
theorem output_raw (v f : Bool) : fuseOutput false v f = false := rfl
theorem output_row (w y x : Nat) (h : x < w) :
    y*w ≤ y*w+x ∧ y*w+x < (y+1)*w := by
  rw [Nat.add_mul, Nat.one_mul]
  omega
def stripeEnd (h y step : Nat) := min h (y + step)

theorem cpu_stripe_progress (h y step : Nat) (inside : y < h) (positive : 0 < step) :
    y < stripeEnd h y step ∧ stripeEnd h y step ≤ h := by
  unfold stripeEnd
  omega

theorem stripe_disjoint (h y step z row : Nat) (next : y + step ≤ z)
    (part : row < stripeEnd h y step) : row < z := by
  unfold stripeEnd at part
  omega

theorem stripe_cover (h row step : Nat) (inside : row < h) (positive : 0 < step) :
    ∃ i, i * step ≤ row ∧ row < stripeEnd h (i * step) step := by
  refine ⟨row / step, Nat.div_mul_le_self row step, ?_⟩
  have e := Nat.mod_add_div row step
  have b := Nat.mod_lt row positive
  rw [Nat.mul_comm step] at e
  unfold stripeEnd
  omega

-- On a failed row-team claim the caller finishes a bounded prefix itself.
-- Only rows at or beyond its exclusive end are offered to the team again.
def contestedEnd (h first : Nat) := stripeEnd h first ((h + 15) / 16)

theorem contested_progress (h first : Nat) (inside : first < h) :
    first < contestedEnd h first ∧ contestedEnd h first ≤ h ∧
    contestedEnd h first - first ≤ (h + 15) / 16 := by
  unfold contestedEnd stripeEnd
  omega

theorem contested_complete (h first : Nat) (done : h ≤ first) :
    contestedEnd h first = h := by
  unfold contestedEnd stripeEnd
  omega

theorem contested_partition (h first row : Nat) :
    (first ≤ row ∧ row < h) ↔
      ((first ≤ row ∧ row < contestedEnd h first) ∨
       (contestedEnd h first ≤ row ∧ row < h)) := by
  unfold contestedEnd stripeEnd
  omega

theorem contested_disjoint (h first row : Nat) (localRow : row < contestedEnd h first) :
    ¬ contestedEnd h first ≤ row := by omega

-- After a failed Vulkan attempt only Auto can advance to software.
def retrySoftware (auto software : Bool) := auto && !software

theorem fallback_order : retrySoftware true false = true := rfl
theorem fallback_terminates (auto : Bool) : retrySoftware auto true = false := by
  simp [retrySoftware]
theorem fallback_explicit (sw : Bool) : retrySoftware false sw = false := rfl

def chosenBackend (hw sw : Bool) : Nat :=
  if hw then 0 else if retrySoftware true false && sw then 1 else 2

theorem hardware_first (sw : Bool) : chosenBackend true sw = 0 := rfl
theorem software_second : chosenBackend false true = 1 := rfl
theorem cpu_last : chosenBackend false false = 2 := rfl
-- The bundled module must be present and its complete dispatch table
-- validated before publishing any entry point. No system lookup.
def privateReady (found complete : Bool) := found && complete
def loaderRoute (found complete hw sw : Bool) :=
  if privateReady found complete then chosenBackend hw sw else 2
theorem loader_absent (complete hw sw : Bool) :
    loaderRoute false complete hw sw = 2 := rfl
theorem loader_partial (found hw sw : Bool) :
    loaderRoute found false hw sw = 2 := by cases found <;> rfl
theorem loader_preserves_order (hw sw : Bool) :
    loaderRoute true true hw sw = chosenBackend hw sw := rfl
-- An external envelope overrides a curve only while bound and active.
def videoRoute (bound active keyed : Bool) : Nat :=
  if bound && active then 2 else if keyed then 1 else 0
def videoNativeBound (eligible target linked : Bool) : Bool :=
  eligible && !target && linked

theorem obsolete_manual_uses_internal (target linked active keyed : Bool) :
    videoRoute (videoNativeBound false target linked) active keyed = if keyed then 1 else 0 := by
  simp [videoNativeBound, videoRoute]

theorem reference_never_native (eligible linked active keyed : Bool) :
    videoRoute (videoNativeBound eligible true linked) active keyed = if keyed then 1 else 0 := by
  cases eligible <;> rfl

theorem eligible_active_native :
    videoNativeBound true false true = true := by rfl

theorem private_video (active keyed : Bool) :
    videoRoute false active keyed = if keyed then 1 else 0 := by simp [videoRoute]
theorem exposed_video (keyed : Bool) : videoRoute true true keyed = 2 := rfl
theorem recover_video (keyed : Bool) :
    videoRoute true false keyed = videoRoute false false keyed := rfl
def commitStack (old next : List Nat) (valid : Bool) := if valid then next else old
theorem stack_rejected (old next : List Nat) : commitStack old next false = old := rfl
theorem stack_restored (old next : List Nat) :
    commitStack (commitStack old next true) old true = old := rfl
def videoTime (cursor start rate : Int) := (cursor-start)*rate
theorem video_moved (cursor start rate delta : Int) :
    videoTime (cursor+delta) (start+delta) rate = videoTime cursor start rate := by
  unfold videoTime
  rw [show cursor+delta-(start+delta) = cursor-start by omega]
theorem opening_support (r y : Nat) : spatialHalo 123 r y = 2*r := by
  simp [spatialHalo, fullSource]
def earlierFrame (current distance : Nat) := current - distance
theorem earlier_in_range (current distance : Nat) : earlierFrame current distance ≤ current := by
  unfold earlierFrame
  omega
theorem earlier_exact (current distance : Nat) (h : distance ≤ current) :
    earlierFrame current distance + distance = current := by
  unfold earlierFrame
  omega
theorem earlier_boundary (current distance : Nat) (h : current < distance) :
    earlierFrame current distance = 0 := by
  unfold earlierFrame
  omega
end ReaMier

namespace ReaMier
def timeStage (id : Nat) : Bool := decide (169 ≤ id ∧ id ≤ 183)
theorem temporal_no_spatial_pipeline (id : Nat) (h : timeStage id = true) :
    catalogKey spatialDispatch id = 0 := by
  simp [timeStage] at h
  have outside : ¬ id ≤ 168 := by omega
  have other : id ≠ 184 := by omega
  simp [catalogKey, outside, other]

def timePrefix (stages edge : Nat) : Option Nat :=
  if edge < stages then some edge else none
theorem temporal_strict_prefix (stages edge cut : Nat)
    (h : timePrefix stages edge = some cut) : cut < stages := by
  unfold timePrefix at h
  split at h
  · simp at h
    omega
  · contradiction
theorem temporal_missing (stages edge : Nat) (h : stages ≤ edge) :
    timePrefix stages edge = none := by
  simp [timePrefix, Nat.not_lt.mpr h]
end ReaMier

namespace ReaMier
-- Stack indexes increase from the front towards the background.
def replayLayer (target candidate : Nat) (adjustment : Bool) : Bool :=
  decide (candidate = target ∨ (adjustment = true ∧ target < candidate))
theorem replay_no_front (t c : Nat) (a : Bool) (h : c < t) :
    replayLayer t c a = false := by
  simp [replayLayer, Nat.ne_of_lt h, Nat.not_lt.mpr (Nat.le_of_lt h)]
theorem replay_track_only (t c : Nat) :
    replayLayer t c false = decide (c = t) := by simp [replayLayer]
theorem replay_lower (t c : Nat) (h : t < c) :
    replayLayer t c true = true := by simp [replayLayer,h]
end ReaMier

namespace ReaMier
def heldValue (left right boundary t : Nat) : Nat :=
  if t < boundary then left else right

theorem held_before (l r b t : Nat) (h : t < b) :
    heldValue l r b t = l := by simp [heldValue, h]
theorem held_at_or_after (l r b t : Nat) (h : b ≤ t) :
    heldValue l r b t = r := by simp [heldValue, Nat.not_lt.mpr h]
end ReaMier

namespace ReaMier
def videoSlot (indices : List Nat) : Nat :=
  match indices with
  | [n] => if n ≤ 512 then n else 0
  | _ => 0
theorem slot_unique (n : Nat) (h : n ≤ 512) : videoSlot [n] = n := by
  simp [videoSlot,h]
theorem slot_missing : videoSlot [] = 0 := rfl
theorem slot_ambiguous (a b : Nat) (rest : List Nat) :
    videoSlot (a::b::rest) = 0 := rfl
end ReaMier

namespace ReaMier
def validStop (prev x : Nat) : Bool := decide (prev < x ∧ x ≤ 1000000)
theorem stop_ordered (p x : Nat) (h : validStop p x = true) : p < x := by
  simp [validStop] at h
  exact h.1
theorem stop_duplicate (x : Nat) : validStop x x = false := by simp [validStop]
end ReaMier

namespace ReaMier
def guideEdit (active locked playing roi : Bool) : Bool :=
  active && !locked && !playing && !roi
theorem guide_locked (a p r : Bool) : guideEdit a true p r = false := by simp [guideEdit]
theorem guide_playing (a l r : Bool) : guideEdit a l true r = false := by simp [guideEdit]
theorem guide_roi (a l p : Bool) : guideEdit a l p true = false := by simp [guideEdit]
end ReaMier

namespace ReaMier
theorem gaussian_tap_in_record (radius tap : Nat) (h : tap ≤ radius) :
    3 + tap < 3 + (radius + 1) := by omega
end ReaMier

namespace ReaMier
def gridWords (w h channels : Nat) :=
  if 2 ≤ w ∧ w ≤ 64 ∧ 2 ≤ h ∧ h ≤ 64 ∧ (channels = 2 ∨ channels = 3)
  then w*h*channels else 0
theorem grid_width_rejected (w h c : Nat) (bad : w > 64) :
    gridWords w h c = 0 := by simp [gridWords,Nat.not_le.mpr bad]
theorem grid_height_rejected (w h c : Nat) (bad : h < 2) :
    gridWords w h c = 0 := by simp [gridWords,Nat.not_le.mpr bad]
end ReaMier

namespace ReaMier
def stopStride (id : Nat) : Nat := if id = 97 ∨ id = 86 then 8 else 6
theorem stop_payload_bound (id count index : Nat) (h : index < count) :
    index * stopStride id + stopStride id ≤ count * stopStride id := by
  rw [← Nat.succ_mul]
  exact Nat.mul_le_mul_right _ h
end ReaMier

namespace ReaMier
def sampleCount (n : Nat) : Nat := if n ≤ 256 then n else 0
theorem sample_limit (n : Nat) : sampleCount n ≤ 256 := by
  unfold sampleCount
  split <;> omega
theorem sample_reject (n : Nat) (h : n > 256) : sampleCount n = 0 := by
  simp [sampleCount,Nat.not_le.mpr h]
end ReaMier

namespace ReaMier
def upstreamCut (consumer source : Nat) : Option Nat :=
  if source < consumer then some (source+1) else none
theorem upstream_bound (consumer source cut : Nat)
    (h : upstreamCut consumer source = some cut) : cut ≤ consumer := by
  unfold upstreamCut at h
  split at h
  · simp at h
    omega
  · contradiction
theorem upstream_cycle (c s : Nat) (h : c ≤ s) : upstreamCut c s = none := by
  simp [upstreamCut,Nat.not_lt.mpr h]
end ReaMier

namespace ReaMier
def audioBands (n : Nat) : Bool := decide (n = 8 ∨ n = 16 ∨ n = 32 ∨ n = 64 ∨ n = 128)
theorem audio_bins_fit (n : Nat) (h : audioBands n = true) : n ≤ 128 := by
  simp [audioBands] at h
  omega
theorem audio_legacy : audioBands 8 = true := by decide
end ReaMier

namespace ReaMier
def guideMode (preview selected : Bool) (mode : Nat) :=
  if preview && selected && decide (mode ≤ 6) then mode else 0
theorem guide_export_clean (s : Bool) (m : Nat) : guideMode false s m = 0 := by simp [guideMode]
theorem guide_other_stage (p : Bool) (m : Nat) : guideMode p false m = 0 := by simp [guideMode]
theorem guide_mode_unknown (p s : Bool) (m : Nat) (h : 6 < m) : guideMode p s m = 0 := by
  simp [guideMode,Nat.not_le.mpr h]
end ReaMier

namespace ReaMier
theorem gradient_wipe_inputs : pointArity 159 = 7 := by decide
end ReaMier

namespace ReaMier
def ghostCount (n : Nat) : Bool := decide (n ≤ 64)
theorem ghost_record_limit (n : Nat) (h : ghostCount n = true) :
    7 + 6*n ≤ 391 := by
  simp [ghostCount] at h
  omega
end ReaMier

namespace ReaMier
def interpolateShape (ids dimensions fields : Bool) := ids && dimensions && fields
theorem shape_hold_ids (d f : Bool) : interpolateShape false d f = false := by rfl
theorem shape_hold_dimension (i f : Bool) : interpolateShape i false f = false := by simp [interpolateShape]
theorem shape_matching : interpolateShape true true true = true := by rfl
end ReaMier

namespace ReaMier
def validHandles (a b : Nat) := decide (a ≤ b ∧ b ≤ 1000000)
theorem handles_bounded (a b : Nat) (h : validHandles a b = true) :
    a ≤ 1000000 ∧ b ≤ 1000000 := by
  simp [validHandles] at h
  omega
end ReaMier

namespace ReaMier
-- Transform slots are local to the chosen stage. Disabled envelopes can
-- prevent editing just one group without changing the other bindings.
def gizmoVisible (selection playing loop : Bool) : Bool :=
  !loop && !(selection && playing)
theorem gizmo_no_loop (s p : Bool) : gizmoVisible s p true = false := by simp [gizmoVisible]
theorem gizmo_audio_first : gizmoVisible true true false = false := rfl
theorem gizmo_manual (p : Bool) : gizmoVisible false p false = true := by simp [gizmoVisible]
def gizmoPress (down stable current : Bool) := down && stable && current
theorem gizmo_stale_press (d c : Bool) : gizmoPress d false c = false := by simp [gizmoPress]
theorem gizmo_press_exact (d s c : Bool) :
    gizmoPress d s c = true ↔ d = true ∧ s = true ∧ c = true := by simp [gizmoPress,and_assoc]

def gizmoSlot (slot : Nat) (move size turn : Bool) : Bool :=
  if slot = 0 then move else if slot < 5 then size else decide (slot = 5) && turn
theorem gizmo_center (m s t : Bool) : gizmoSlot 0 m s t = m := by simp [gizmoSlot]
theorem gizmo_corner (m s t : Bool) (n : Nat) (lo : 0 < n) (hi : n < 5) :
    gizmoSlot n m s t = s := by simp [gizmoSlot, Nat.ne_of_gt lo, hi]
theorem gizmo_rotation (m s t : Bool) : gizmoSlot 5 m s t = t := by simp [gizmoSlot]
theorem gizmo_invalid (m s t : Bool) (n : Nat) (big : 5 < n) :
    gizmoSlot n m s t = false := by
  simp [gizmoSlot, show n ≠ 0 by omega, show ¬ n < 5 by omega, Nat.ne_of_gt big]
def gizmoApply (valid stopped moved released : Bool) : Bool :=
  valid && stopped && moved && released
def gizmoTransaction (old next : Nat) (history : List Nat) (v s m r : Bool) :=
  if gizmoApply v s m r then (next,old :: history) else (old,history)
theorem gizmo_no_write (o n : Nat) (h : List Nat) (v s m r : Bool)
    (bad : v = false ∨ s = false ∨ m = false ∨ r = false) :
    gizmoTransaction o n h v s m r = (o,h) := by
  rcases bad with e|e|e|e <;> simp [gizmoTransaction,gizmoApply,e]
theorem gizmo_one_undo (o n : Nat) (h : List Nat) :
    gizmoTransaction o n h true true true true = (n,o::h) := rfl

def guideSlot (n i : Nat) := decide (i < n ∧ n ≤ 64)
theorem guide_slot_bound (n i : Nat) (h : guideSlot n i = true) : i < 64 := by
  simp [guideSlot] at h
  omega
theorem guide_slot_invalid (n : Nat) : guideSlot n n = false := by simp [guideSlot]
end ReaMier

namespace ReaMier
def stabilizationPass (similarity : Bool) (blocks : Nat) :=
  if similarity && decide (blocks > 1) then 3 else 2
theorem single_block_translation (s : Bool) : stabilizationPass s 1 = 2 := by simp [stabilizationPass]
theorem disabled_similarity (n : Nat) : stabilizationPass false n = 2 := by simp [stabilizationPass]
end ReaMier

namespace ReaMier
def allowSample (inspect current single covered : Bool) := inspect && current && single && covered
theorem sample_stale (i s a : Bool) : allowSample i false s a = false := by simp [allowSample]
theorem sample_transparent (i c s : Bool) : allowSample i c s false = false := by simp [allowSample]
end ReaMier

namespace ReaMier
def siblingStage (sameFolder : Bool) (consumer source : Nat) := sameFolder && decide (consumer < source)
theorem sibling_no_reverse (same : Bool) (a b : Nat) (h : siblingStage same a b = true) :
    siblingStage same b a = false := by
  simp [siblingStage] at h
  simp [siblingStage,Nat.not_lt.mpr (Nat.le_of_lt h.2)]
theorem sibling_isolation (a b : Nat) : siblingStage false a b = false := by rfl
end ReaMier

namespace ReaMier
def handleAxis (position scale shift : Int) := scale * position + shift
theorem handle_axis_delta (x k t : Int) : handleAxis x k t - t = k*x := by
  simp [handleAxis]
theorem handle_axis_identity (x : Int) : handleAxis x 1 0 = x := by simp [handleAxis]
end ReaMier

namespace ReaMier
def pathCount (n : Nat) := decide (3 ≤ n ∧ n ≤ 64)
theorem path_handle_budget (n : Nat) (h : pathCount n = true) : n ≤ 64 ∧ n * 16 ≤ 1024 := by
  simp [pathCount] at h
  omega
theorem path_no_pair : pathCount 2 = false := by rfl
end ReaMier

namespace ReaMier
def textMaskSize (w h : Nat) := if 1 ≤ w ∧ w ≤ 1024 ∧ 1 ≤ h ∧ h ≤ 128 then w*h else 0
theorem text_mask_bound (w h : Nat) : textMaskSize w h ≤ 131072 := by
  unfold textMaskSize
  split
  · rename_i hb
    exact Nat.mul_le_mul hb.2.1 hb.2.2.2
  · omega
theorem empty_text_mask (w : Nat) : textMaskSize w 0 = 0 := by simp [textMaskSize]
end ReaMier

namespace ReaMier
def packagePoint (id fields : Nat) :=
  decide (1024 ≤ id ∧ id ≤ 65535 ∧ 1 ≤ fields ∧ fields ≤ 8)
theorem package_id_isolated (id n : Nat) (h : packagePoint id n = true) : 184 < id := by
  simp [packagePoint] at h
  omega
theorem package_stream_limit (id n : Nat) (h : packagePoint id n = true) : n ≤ 8 := by
  simp [packagePoint] at h
  omega
end ReaMier

namespace ReaMier
def spatialPackage (id fields halo : Nat) :=
  decide (1024 ≤ id ∧ id ≤ 65535 ∧ 1 ≤ fields ∧ fields ≤ 64 ∧ halo ≤ 4096)
theorem spatial_package_bounds (id n h : Nat) (ok : spatialPackage id n h = true) :
    184 < id ∧ n ≤ 64 ∧ h ≤ 4096 := by
  simp [spatialPackage] at ok
  omega
end ReaMier

namespace ReaMier
def referenceDelta (future : Bool) (step iteration : Nat) : Int :=
  if future then Int.ofNat step else -(Int.ofNat (iteration * step))
theorem reference_past_bounded (s i : Nat) (hs : s ≤ 16) (hi : i ≤ 256) :
    -4096 ≤ referenceDelta false s i ∧ referenceDelta false s i ≤ 0 := by
  have h : i * s ≤ 256 * 16 := Nat.mul_le_mul hi hs
  simp [referenceDelta]
  <;> omega
theorem reference_future_one_step (s i : Nat) :
    referenceDelta true s i = Int.ofNat s := by simp [referenceDelta]
end ReaMier

namespace ReaMier
def remapBinding (take shared matched : Bool) := take && shared && matched
theorem remap_requires_owned_control (t s m : Bool) (h : remapBinding t s m = true) :
    t = true ∧ s = true ∧ m = true := by
  cases t <;> cases s <;> cases m <;> simp_all [remapBinding]
end ReaMier

namespace ReaMier
def packageInput (spatial : Bool) (slot count : Nat) :=
  if spatial && decide (slot < count) then some slot else none
theorem package_input_in_bounds (s : Bool) (slot count n : Nat)
    (h : packageInput s slot count = some n) : n < count := by
  unfold packageInput at h
  split at h
  · simp_all
  · contradiction
end ReaMier

namespace ReaMier
def splitControl (old : Nat) (copies : List (Nat × Nat)) : Nat :=
  (copies.lookup old).getD old
theorem split_control_unmodified (old : Nat) : splitControl old [] = old := by rfl
theorem split_control_rebound (old fresh : Nat) :
    splitControl old [(old,fresh)] = fresh := by simp [splitControl, List.lookup]
def menuWorkspace (workspace : String) : Nat :=
  if workspace == "Audio" then 1 else if workspace == "Video" then 2
  else if workspace == "Compositing" then 2 else 0

theorem workspace_legacy_video : menuWorkspace "Compositing" = menuWorkspace "Video" := by rfl
theorem workspace_audio_distinct : menuWorkspace "Audio" ≠ menuWorkspace "Video" := by decide
theorem workspace_menu_empty : menuWorkspace "" = 0 := by rfl
theorem workspace_menu_bounded (workspace : String) : menuWorkspace workspace ≤ 2 := by
  unfold menuWorkspace
  split <;> try omega
  split <;> try omega
  split <;> omega

-- The panel polls one background scan. A failed refresh keeps the last list.
def fontStart (cached busy refresh : Bool) := !busy && (!cached || refresh)
def fontReplace (cached nonempty : Bool) := !cached || nonempty
theorem font_pending (cached refresh : Bool) : fontStart cached true refresh = false := by
  simp [fontStart]
theorem font_cached : fontStart true false false = false := by decide
theorem font_refresh (cached : Bool) : fontStart cached false true = true := by
  simp [fontStart]
theorem font_failed : fontReplace true false = false := by decide
theorem font_ready (cached : Bool) : fontReplace cached true = true := by
  simp [fontReplace]

def numericCommit (current finished valid changed : Bool) :=
  current && finished && valid && changed

theorem numeric_stale (f v c : Bool) : numericCommit false f v c = false := by rfl
theorem numeric_preview (s v c : Bool) : numericCommit s false v c = false := by simp [numericCommit]
theorem numeric_invalid (s f c : Bool) : numericCommit s f false c = false := by simp [numericCommit]
theorem numeric_noop (s f v : Bool) : numericCommit s f v false = false := by simp [numericCommit]
theorem numeric_ready : numericCommit true true true true = true := by rfl

-- Coordinates shared by the value input and the three key controls.
def effectControlColumns (w : Nat) : Nat × Nat × Nat :=
  if w < 360 then (w - 138, w - 66, w - 26) else (w - 172, w - 80, w - 32)

def effectControlKeyWidth (w : Nat) : Nat := if w < 360 then 20 else 24
def effectControlGraphWidth (w : Nat) : Nat := if w < 360 then 24 else 44
def effectControlInset (w : Nat) : Nat := if w < 360 then 6 else 8
def effectControlValueOffset (readOnly : Bool) : Nat := if readOnly then 22 else 0

theorem effect_controls_value_visible (w : Nat) (h : 220 ≤ w) :
    (effectControlColumns w).1 + 6 < (effectControlColumns w).2.1 := by
  by_cases compact : w < 360
  · simp [effectControlColumns, compact]
    omega
  · simp [effectControlColumns, compact]
    omega

theorem effect_controls_keys_partition (w : Nat) (h : 220 ≤ w) :
    (effectControlColumns w).2.1 + effectControlKeyWidth w + effectControlKeyWidth w = (effectControlColumns w).2.2 ∧
    (effectControlColumns w).2.2 + effectControlKeyWidth w + effectControlInset w = w := by
  by_cases compact : w < 360
  · simp [effectControlColumns, effectControlKeyWidth, effectControlInset, compact]
    omega
  · simp [effectControlColumns, effectControlKeyWidth, effectControlInset, compact]
    omega

theorem effect_controls_label_room (w : Nat) (h : 220 ≤ w) :
    16 + 40 + effectControlGraphWidth w ≤ (effectControlColumns w).1 := by
  by_cases compact : w < 360
  · simp [effectControlColumns, effectControlGraphWidth, compact]
    omega
  · simp [effectControlColumns, effectControlGraphWidth, compact]
    omega

theorem effect_controls_editable_single_row : effectControlValueOffset false = 0 := by rfl
theorem effect_controls_warning_separate_row : effectControlValueOffset true = 22 := by rfl

-- A visibility switch targets only an existing, recognized FX envelope.
def toggleFxEnvelopeVisibility (present visible : Bool) : Bool :=
  if present then !visible else visible
theorem fx_envelope_visibility_absent (visible : Bool) :
    toggleFxEnvelopeVisibility false visible = visible := by rfl
theorem fx_envelope_visibility_roundtrip (visible : Bool) :
    toggleFxEnvelopeVisibility true (toggleFxEnvelopeVisibility true visible) = visible := by
  cases visible <;> rfl

-- A bound scalar has one native source or is blocked; static fields stay
-- static unless the user animates explicitly or edits an existing legacy curve.
inductive NumericCurveRoute where
  | blocked | native | create | static
  deriving DecidableEq, Repr

def numericCurveRoute (bound active legacy keyAction : Bool) : NumericCurveRoute :=
  if bound then if active then .native else .blocked
  else if legacy || keyAction then .create else .static

theorem scalar_curve_bound_exclusive (legacy keyAction : Bool) :
    numericCurveRoute true true legacy keyAction = .native := by rfl

theorem scalar_curve_missing_blocked (legacy keyAction : Bool) :
    numericCurveRoute true false legacy keyAction = .blocked := by rfl

theorem scalar_curve_static_no_bridge (active : Bool) :
    numericCurveRoute false active false false = .static := by rfl

theorem scalar_curve_first_key (active : Bool) :
    numericCurveRoute false active false true = .create := by rfl

theorem scalar_curve_legacy_edit (active : Bool) :
    numericCurveRoute false active true false = .create := by rfl

-- Duplicating a native envelope may not silently flatten an uncopyable source.
def nativeDuplicateAllowed (active : Bool) (items points : Nat) : Bool :=
  active && items == 0 && points > 0

theorem native_duplicate_active_points (n : Nat) :
    nativeDuplicateAllowed true 0 (n + 1) = true := by
  simp [nativeDuplicateAllowed]

theorem native_duplicate_no_automation_items (active : Bool) (n points : Nat) :
    nativeDuplicateAllowed active (n + 1) points = false := by
  simp [nativeDuplicateAllowed]

theorem native_duplicate_no_inactive_source (items points : Nat) :
    nativeDuplicateAllowed false items points = false := by rfl

theorem native_duplicate_no_empty_source (active : Bool) (items : Nat) :
    nativeDuplicateAllowed active items 0 = false := by simp [nativeDuplicateAllowed]

-- Matched descendants alone decide whether a parent appears during search.
def searchRowVisible (active searching matched : Bool) : Bool :=
  active && (!searching || matched)

def searchParentVisible (rows : List Bool) : Bool := rows.any id

theorem effect_search_inactive (searching matched : Bool) :
    searchRowVisible false searching matched = false := by rfl

theorem effect_search_excludes_unmatched (active : Bool) :
    searchRowVisible active true false = false := by simp [searchRowVisible]

theorem effect_search_empty_parent :
    searchParentVisible [] = false := by rfl

theorem effect_search_retains_parent (a b : List Bool) :
    searchParentVisible (a ++ true :: b) = true := by
  simp [searchParentVisible, List.any_append]

def showScrub (same current moving : Bool) := same && current && moving
theorem scrub_stale (s m : Bool) : showScrub s false m = false := by simp [showScrub]
theorem scrub_other (c m : Bool) : showScrub false c m = false := by rfl
theorem scrub_end (s c : Bool) : showScrub s c false = false := by simp [showScrub]

-- Encode missing/floating positions as 4. A used slot remains preferable
-- to detaching a panel, but any free attached slot wins.
-- Use a native top strip when three top dockers exist. Keep any saved
-- screenset or placement authoritative. Never start a log on a fresh profile.
def allowDockSeed (opted closed safe fresh : Bool) := opted && closed && safe && fresh
theorem dock_seed_protected (o c s f : Bool) : allowDockSeed o c s f = true ↔
    o = true ∧ c = true ∧ s = true ∧ f = true := by simp [allowDockSeed, and_assoc]
theorem dock_seed_once (o c s : Bool) : allowDockSeed o c s false = false := by simp [allowDockSeed]
def videoTop (count : Nat) (saved : Bool) : Bool := !saved && decide (3 ≤ count)
def videoLog (video builtin running optedIn : Bool) := video && builtin && !running && optedIn
theorem video_top_needs_three (n : Nat) (s : Bool) (h : videoTop n s = true) :
    3 ≤ n ∧ s = false := by simp [videoTop] at h; exact ⟨h.2, h.1⟩
theorem video_top_saved (n : Nat) : videoTop n true = false := by simp [videoTop]
theorem video_top_ready (n : Nat) (h : 3 ≤ n) : videoTop n false = true := by simp [videoTop, h]
theorem video_log_off (v d r : Bool) : videoLog v d r false = false := by simp [videoLog]
theorem video_log_audio (d r e : Bool) : videoLog false d r e = false := by simp [videoLog]
theorem video_log_no_duplicate (v d e : Bool) : videoLog v d true e = false := by simp [videoLog]

def slotCost (wanted side : Nat) (used : Bool) : Nat :=
  if side ≥ 4 then 32 else
    (if used then 8 else 0) + (if wanted = side then 0 else 1 + side)

theorem slot_attached (w s : Nat) (u : Bool) (h : s < 4) :
    slotCost w s u < 32 := by
  unfold slotCost
  split
  · omega
  · split <;> split <;> omega

theorem slot_shared_last (w a b : Nat) (h : a < 4) :
    slotCost w a false < slotCost w b true := by
  have low : slotCost w a false < 8 := by
    simp [slotCost, Nat.not_le.mpr h]
    split <;> omega
  have high : 8 ≤ slotCost w b true := by
    unfold slotCost
    split
    · omega
    · simp
  exact Nat.lt_of_lt_of_le low high
theorem slot_preferred (w : Nat) (h : w < 4) : slotCost w w false = 0 := by
  simp [slotCost, Nat.not_le.mpr h]

def keepLayout (sameEpoch resetting valid : Bool) := sameEpoch && !resetting && valid
theorem reset_discards (s v : Bool) : keepLayout s true v = false := by simp [keepLayout]
theorem stale_layout (r v : Bool) : keepLayout false r v = false := by rfl
theorem layout_restored : keepLayout true false true = true := by rfl
end ReaMier

namespace ReaMier
def updaterLaunchAllowed (official verified confirmed : Bool) :=
  official && verified && confirmed

theorem updater_only_official (v c : Bool) : updaterLaunchAllowed false v c = false := by rfl
theorem updater_verified (o c : Bool) : updaterLaunchAllowed o false c = false := by simp [updaterLaunchAllowed]
theorem updater_confirmed (o v : Bool) : updaterLaunchAllowed o v false = false := by simp [updaterLaunchAllowed]
end ReaMier

namespace ReaMier

-- Physical coordinate differences are signed integer logical pixels.
def ladderTicks (distance : Int) : Int :=
  if distance < 0 then -((-distance) / 4) else distance / 4
def ladderPixels (delta residual : Int) (changed : Bool) : Int × Int :=
  if changed then (0,0)
  else
    let distance := delta + residual
    let ticks := ladderTicks distance
    (ticks,distance-ticks*4)

theorem value_ladder_rebase (d r : Int) : ladderPixels d r true = (0,0) := by rfl
theorem value_ladder_conserves_pixels (d r : Int) :
    (ladderPixels d r false).1 * 4 + (ladderPixels d r false).2 = d + r := by
  simp [ladderPixels] <;> omega
theorem value_ladder_residual_bound (d r : Int) (c : Bool) :
    -4 < (ladderPixels d r c).2 ∧ (ladderPixels d r c).2 < 4 := by
  cases c
  · simp [ladderPixels, ladderTicks]
    split <;> omega
  · simp [ladderPixels]
end ReaMier

namespace ReaMier

-- A model of the UI-only mapping per selected track or take. An immutable
-- numeric key abstracts the namespaced stable effect identity.
def updateEffectLabels (readable : Bool) (before : Nat → Nat) (id label : Nat) : Nat → Nat :=
  fun key => if readable && decide (label ≤ 16) && decide (key = id) then label else before key

theorem effect_label_bad_metadata (before : Nat → Nat) (id label key : Nat) :
    updateEffectLabels false before id label key = before key := by rfl

theorem effect_label_out_of_palette (before : Nat → Nat) (id label key : Nat) (h : 16 < label) :
    updateEffectLabels true before id label key = before key := by
  simp [updateEffectLabels, Nat.not_le.mpr h]

theorem effect_label_unrelated (readable : Bool) (before : Nat → Nat) (id label key : Nat) (h : key ≠ id) :
    updateEffectLabels readable before id label key = before key := by
  simp [updateEffectLabels, h]

theorem effect_label_selected (before : Nat → Nat) (id label : Nat) (h : label ≤ 16) :
    updateEffectLabels true before id label id = label := by
  simp [updateEffectLabels, h]

end ReaMier

namespace ReaMier
def allowColorPick (armed current single onCanvas covered : Bool) : Bool :=
  armed && current && single && onCanvas && covered

-- The inline color editor owns only a draft. In particular, accepting the
-- current visual display must not normalize the stored working-space color.
def swatchColor (confirmed current : Bool) (original : α) (draft : Option α) : α :=
  if confirmed && current then draft.getD original else original

-- A fixed vector is switched only at one cursor. Ordinary editing can update a
-- complete native group or a static group, never implicitly finish a partial one.
def vecRoute (arity bound keyed : Nat) (clock changed safe : Bool) : Nat :=
  if !(safe && decide (2 ≤ arity ∧ arity ≤ 4 ∧ bound ≤ arity ∧ keyed ≤ bound)) then 0
  else if clock then (if keyed == arity then 4 else 3)
  else if !changed then 1
  else if bound == 0 then 2
  else if bound == arity then 5 else 0

theorem vec_route_stale (a b k : Nat) (clock changed : Bool) :
    vecRoute a b k clock changed false = 0 := by simp [vecRoute]

theorem vec_four_member_group_completes :
    vecRoute 4 2 1 true false true = 3 := by decide

theorem vec_static_does_not_allocate :
    vecRoute 3 0 0 false true true = 2 := by decide

theorem vec_partial_apply_is_blocked :
    vecRoute 3 2 2 false true true = 0 := by decide

theorem vec_full_clock_removes_cursor_key :
    vecRoute 3 3 3 true false true = 4 := by decide

def vecPublish (before after : List α) (success sameOwner : Bool) : List α :=
  if success && sameOwner then after else before

theorem vec_rollback_preserves_every_component (old candidate : List α) (same : Bool) :
    vecPublish old candidate false same = old := by simp [vecPublish]

theorem vec_wrong_owner_preserves_every_component (old candidate : List α) (success : Bool) :
    vecPublish old candidate success false = old := by simp [vecPublish]

-- A preview is a forward-only read from the matching, completed Viewer
-- transform. Stale/error/unsupported states have no displayed color.
def hdrChipReady (same settled rgb profile : Bool) : Bool := same && settled && rgb && profile

theorem hdr_chip_wrong_owner (settled rgb profile : Bool) :
    hdrChipReady false settled rgb profile = false := by simp [hdrChipReady]

theorem hdr_chip_stale (same rgb profile : Bool) :
    hdrChipReady same false rgb profile = false := by simp [hdrChipReady]

theorem hdr_chip_wrong_space (same settled rgb : Bool) :
    hdrChipReady same settled rgb false = false := by simp [hdrChipReady]

theorem swatch_cancel_preserves (current : Bool) (old : α) (draft : Option α) :
    swatchColor false current old draft = old := by simp [swatchColor]

theorem swatch_untouched_preserves (confirmed current : Bool) (old : α) :
    swatchColor confirmed current old none = old := by
  cases confirmed <;> cases current <;> rfl

theorem swatch_stale_preserves (confirmed : Bool) (old : α) (draft : Option α) :
    swatchColor confirmed false old draft = old := by simp [swatchColor]

theorem color_pick_requires_arm (c s x a : Bool) :
    allowColorPick false c s x a = false := by rfl

theorem color_pick_rejects_stale (armed s x a : Bool) :
    allowColorPick armed false s x a = false := by simp [allowColorPick]

theorem color_pick_rejects_outside (armed c s a : Bool) :
    allowColorPick armed c s false a = false := by simp [allowColorPick]

theorem color_pick_requires_image (armed c s x : Bool) :
    allowColorPick armed c s x false = false := by simp [allowColorPick]

end ReaMier

namespace ReaMier

-- Scale Bézier ordinates by six, with left/right the (span-scaled) endpoint
-- tangents. The runtime clamps both to 1.5 times the absolute secant.
theorem tone_auto_orders_controls (a b l r : Int)
    (hl : 0 ≤ l) (hr : 0 ≤ r) (lcap : 2*l ≤ 3*(b-a)) (rcap : 2*r ≤ 3*(b-a)) :
    6*a ≤ 6*a+2*l ∧ 6*a+2*l ≤ 6*b-2*r ∧ 6*b-2*r ≤ 6*b := by omega

theorem tone_auto_orders_descending (a b l r : Int)
    (hl : l ≤ 0) (hr : r ≤ 0) (lcap : 2*l ≥ 3*(b-a)) (rcap : 2*r ≥ 3*(b-a)) :
    6*a ≥ 6*a+2*l ∧ 6*a+2*l ≥ 6*b-2*r ∧ 6*b-2*r ≥ 6*b := by omega

-- Nonnegative weights at every point in a cubic Bézier; a weighted
-- combination stays between the two endpoints (after normalizing).
def toneBlend (a b c d w x y z : Int) := a*w+b*x+c*y+d*z

theorem tone_auto_bounded (a b c d w x y z : Int)
    (hw : 0 ≤ w) (hx : 0 ≤ x) (hy : 0 ≤ y) (hz : 0 ≤ z)
    (hab : a ≤ b) (hbc : b ≤ c) (hcd : c ≤ d) :
    toneBlend a a a a w x y z ≤ toneBlend a b c d w x y z ∧
    toneBlend a b c d w x y z ≤ toneBlend d d d d w x y z := by
  have h1 := Int.mul_le_mul_of_nonneg_right hab hx
  have h2 := Int.mul_le_mul_of_nonneg_right (Int.le_trans hab hbc) hy
  have h3 := Int.mul_le_mul_of_nonneg_right (Int.le_trans (Int.le_trans hab hbc) hcd) hz
  have h4 := Int.mul_le_mul_of_nonneg_right (Int.le_trans (Int.le_trans hab hbc) hcd) hw
  have h5 := Int.mul_le_mul_of_nonneg_right (Int.le_trans hbc hcd) hx
  have h6 := Int.mul_le_mul_of_nonneg_right hcd hy
  unfold toneBlend
  omega

-- At a shared point the two tangent offsets are proportional to their
-- respective input spans, so the endpoint slopes in input space agree.
theorem tone_auto_join (t leftSpan rightSpan : Int) :
    (t*leftSpan)*rightSpan = (t*rightSpan)*leftSpan := by
  rw [Int.mul_assoc, Int.mul_comm leftSpan rightSpan, ← Int.mul_assoc]

end ReaMier


namespace ReaMier

def toneSet (table : Nat → Nat → Int) (channel point : Nat) (value : Int) : Nat → Nat → Int :=
  fun c n => if c == channel && n == point then value else table c n

theorem tone_point_channel_isolated (a : Nat → Nat → Int) (selected point c n : Nat) (v : Int)
    (h : c ≠ selected) : toneSet a selected point v c n = a c n := by
  simp [toneSet, h]

theorem tone_point_identity_preserved (a : Nat → Nat → Int) (channel point other : Nat) (v : Int)
    (h : other ≠ point) : toneSet a channel point v channel other = a channel other := by
  simp [toneSet, h]

def toneMoveX (endpoint : Bool) (previous original next proposed : Int) : Int :=
  if endpoint then original else min (next-1) (max (previous+1) proposed)

theorem tone_move_keeps_endpoint (p x n proposal : Int) :
    toneMoveX true p x n proposal = x := rfl

theorem tone_move_between_neighbours (p x n proposal : Int) (h : p+1 < n) :
    p < toneMoveX false p x n proposal ∧ toneMoveX false p x n proposal < n := by
  simp only [toneMoveX, Bool.false_eq_true, if_false]
  omega

def toneCompose (master component : Int → Int) (x : Int) := component (master x)

theorem tone_identity_input (x : Int) : toneCompose id id x = x := rfl

end ReaMier


namespace ReaMier

def tonePremul (straight alpha : Int) := straight * alpha

def toneMixPremul (oldColor oldAlpha newColor newAlpha headroom wet : Int) :=
  headroom * tonePremul oldColor oldAlpha + wet * tonePremul newColor newAlpha

theorem tone_alpha_no_hidden_rgb (rgb : Int) : tonePremul rgb 0 = 0 := by simp [tonePremul]

theorem tone_alpha_mix_keeps_straight (rgb original adjusted dry wet : Int) :
    toneMixPremul rgb original rgb adjusted dry wet = tonePremul rgb (dry*original+wet*adjusted) := by
  simp only [toneMixPremul, tonePremul, Int.mul_add]
  congr 1
  · rw [← Int.mul_assoc, Int.mul_comm dry rgb, Int.mul_assoc]
  · rw [← Int.mul_assoc, Int.mul_comm wet rgb, Int.mul_assoc]

theorem tone_alpha_zero_lift_black (hidden targetAlpha dry wet : Int) :
    toneMixPremul hidden 0 0 targetAlpha dry wet = 0 := by simp [toneMixPremul, tonePremul]

theorem tone_alpha_mix_clear (oldColor newColor dry wet : Int) :
    toneMixPremul oldColor 0 newColor 0 dry wet = 0 := by simp [toneMixPremul, tonePremul]

end ReaMier


namespace ReaMier

abbrev slimEffectDock (width : Nat) := width >= 220 ∧ width < 270

def effectDockScale (width : Nat) : Nat × Nat :=
  if slimEffectDock width then (width, 270) else (1, 1)

theorem effect_scale_no_enlarge (w : Nat) :
    (effectDockScale w).1 ≤ (effectDockScale w).2 := by
  unfold effectDockScale
  split <;> simp_all [slimEffectDock] <;> omega

theorem effect_scale_minimum (w : Nat) :
    22*(effectDockScale w).2 ≤ 27*(effectDockScale w).1 := by
  unfold effectDockScale
  split <;> simp_all [slimEffectDock] <;> omega

theorem effect_scale_normal (w : Nat) (h : w ≥ 270) : effectDockScale w = (1,1) := by
  simp [effectDockScale, slimEffectDock, Nat.not_lt.mpr h]

theorem effect_scale_below_guard (w : Nat) (h : w < 220) : effectDockScale w = (1,1) := by
  simp [effectDockScale, slimEffectDock, Nat.not_le.mpr h]

-- Cross-multiplication preserves exact half-open ownership: an adjacent
-- logical target cannot also consume the same physical pointer position.
def effectDockHit (s : Nat × Nat) (left right physical : Nat) :=
  left*s.1 ≤ physical*s.2 ∧ physical*s.2 < right*s.1

theorem effect_scale_disjoint_adjacent (s : Nat × Nat) (l boundary r x : Nat)
    (h : effectDockHit s l boundary x) : ¬ effectDockHit s boundary r x := by
  unfold effectDockHit at *
  omega

end ReaMier

namespace ReaMier

-- A catalog activation uses the exact captured scope and a visible matching row.
def effectCatalogActivation (sameScope shown requested : Bool) : Bool :=
  sameScope && shown && requested

theorem effect_catalog_stale (shown requested : Bool) :
    effectCatalogActivation false shown requested = false := rfl

theorem effect_catalog_hidden (sameScope requested : Bool) :
    effectCatalogActivation sameScope false requested = false := by
  cases sameScope <;> rfl

theorem effect_catalog_ready : effectCatalogActivation true true true = true := rfl

def effectChoiceTextRight (right : Nat) : Nat := right - 18

theorem effect_choice_arrow_disjoint (right : Nat) (h : right ≥ 18) :
    effectChoiceTextRight right + 6 = right - 12 := by
  unfold effectChoiceTextRight
  omega

end ReaMier

namespace ReaMier

def rampGap (left right : Int) : Bool := decide (left + 2 ≤ right)

-- On a segment of the union of adjacent tracks' key times, both point
-- positions are affine. Integer weights represent exact rational fractions.
theorem ramp_gap_affine (a b c d n m : Int)
    (left : rampGap a c = true) (right : rampGap b d = true)
    (n0 : 0 ≤ n) (m0 : 0 ≤ m) :
    n*a + m*b + 2*(n+m) ≤ n*c + m*d := by
  have h₁ : a + 2 ≤ c := of_decide_eq_true left
  have h₂ : b + 2 ≤ d := of_decide_eq_true right
  have h₃ := Int.mul_le_mul_of_nonneg_left h₁ n0
  have h₄ := Int.mul_le_mul_of_nonneg_left h₂ m0
  rw [Int.mul_add] at h₃ h₄
  rw [Int.mul_add, Int.mul_comm 2 n, Int.mul_comm 2 m]
  omega

def rampEditTrack (editColor : Bool) (position color newValue : Int) : Int × Int :=
  if editColor then (position,newValue) else (newValue,color)

theorem ramp_color_keeps_position (x c next : Int) : (rampEditTrack true x c next).1 = x := rfl
theorem ramp_position_keeps_color (x c next : Int) : (rampEditTrack false x c next).2 = c := rfl
theorem ramp_collision_rejected (x : Int) : rampGap x x = false := by
  unfold rampGap
  simp
  omega
theorem ramp_edge_gap : rampGap 999998 1000000 = true := rfl

end ReaMier

namespace ReaMier

-- The host supplies a unique ordered selection snapshot, not click events.
-- Previously selected IDs still present keep their relative order.
def observedSelection (old fresh : List Nat) : List Nat :=
  old.filter fresh.contains ++ fresh.filter (fun id => !(old.contains id))

theorem selection_start_host_order (fresh : List Nat) :
    observedSelection [] fresh = fresh := by simp [observedSelection]

theorem selection_oldest_survives (first : Nat) (old fresh : List Nat)
    (present : fresh.contains first = true) :
    (observedSelection (first::old) fresh).head? = some first := by
  have h : first ∈ fresh := by simpa using present
  simp [observedSelection, h]

theorem selection_empty_clears (old : List Nat) :
    observedSelection old [] = [] := by simp [observedSelection]

def effectsOwner (items tracks : List Nat) : Option Nat := items.head?.orElse (fun _ => tracks.head?)

theorem selection_item_first (first : Nat) (items tracks : List Nat) :
    effectsOwner (first::items) tracks = some first := rfl

theorem selection_track_only (tracks : List Nat) : effectsOwner [] tracks = tracks.head? := rfl

def selectionCommit (ownerReady sameProject sameEpoch sameRevision : Bool) : Bool :=
  ownerReady && sameProject && sameEpoch && sameRevision

theorem selection_stale_epoch (owner project rev : Bool) :
    selectionCommit owner project false rev = false := by cases owner <;> cases project <;> rfl

theorem selection_stale_project (owner epoch rev : Bool) :
    selectionCommit owner false epoch rev = false := by cases owner <;> rfl

end ReaMier

namespace ReaMier

inductive AppearanceTheme where | follow | dark | light deriving DecidableEq
def appearanceRead (wire : String) : AppearanceTheme :=
  if wire = "1:light" then .light else if wire = "1:dark" then .dark else .follow

def appearanceChange (wire : String) (desired : AppearanceTheme) : Bool :=
  appearanceRead wire != desired

theorem appearance_default_follow : appearanceRead "" = .follow := by decide
theorem appearance_unknown_follow (raw : String) (h : raw ≠ "1:light") (d : raw ≠ "1:dark") :
    appearanceRead raw = .follow := by simp [appearanceRead, h, d]
theorem appearance_read_dark : appearanceRead "1:dark" = .dark := by decide
theorem appearance_read_follow : appearanceRead "1:follow" = .follow := by decide
theorem appearance_read_light : appearanceRead "1:light" = .light := by decide
theorem appearance_no_redundant_write (raw : String) :
    appearanceChange raw (appearanceRead raw) = false := by simp [appearanceChange]
theorem appearance_other_theme_writes (raw : String) (desired : AppearanceTheme)
    (different : appearanceRead raw ≠ desired) : appearanceChange raw desired = true := by
  simpa [appearanceChange, bne_iff_ne] using different

end ReaMier

namespace ReaMier

-- Effect labels are sRGB metadata. Their display tint never mutates the label
-- or any effect data: only a derived chrome background is painted.
def inspectorTint (header : Bool) (base label : Nat) : Nat :=
  if header then (90*base + 10*label + 50)/100 else (95*base + 5*label + 50)/100

theorem inspector_tint_bounded (header : Bool) (base label : Nat)
    (validBase : base ≤ 255) (validLabel : label ≤ 255) : inspectorTint header base label ≤ 255 := by
  cases header <;> simp [inspectorTint] <;> omega

theorem inspector_tint_identity (header : Bool) (base : Nat) : inspectorTint header base base = base := by
  cases header <;> simp [inspectorTint] <;> omega

end ReaMier

namespace ReaMier

def projectDensityPitch (raw : String) : Nat :=
  if raw = "1:comfortable" then 26 else 18

def projectKeyReady (focused rowsOwned modified pointing : Bool) : Bool :=
  focused && rowsOwned && !modified && !pointing

def projectKeyMove (count current top direction : Nat) : Nat :=
  if count = 0 then 0
  else min count (max 1 (
    if direction = 1 then (if current = 0 then top else current-1)
    else if direction = 2 then (if current = 0 then top else current+1)
    else if direction = 3 then 1 else count))

def projectKeepVisible (count index scroll page : Nat) : Nat :=
  min (count-page) (if index ≤ scroll then index-1
                    else if scroll+page < index then index-page else scroll)

theorem project_density_default : projectDensityPitch "" = 18 := by decide
theorem project_density_comfortable : projectDensityPitch "1:comfortable" = 26 := by decide
theorem project_key_hidden_rows (focus mod press : Bool) :
    projectKeyReady focus false mod press = false := by cases focus <;> rfl
theorem project_key_focus_required (rows mod press : Bool) :
    projectKeyReady false rows mod press = false := rfl
theorem project_key_no_pointer_capture (focus rows mod : Bool) :
    projectKeyReady focus rows mod true = false := by
  cases focus <;> cases rows <;> cases mod <;> rfl
theorem project_key_target_bounded (count current top direction : Nat) :
    projectKeyMove count current top direction ≤ count := by
  unfold projectKeyMove
  split
  · omega
  · exact Nat.min_le_left _ _
theorem project_key_scroll_bounded (count index scroll page : Nat) :
    projectKeepVisible count index scroll page ≤ count-page := by
  unfold projectKeepVisible
  omega

end ReaMier

namespace ReaMier

-- A ready report is about the recorded sources only, never about output frames.
def mediaStatus (snapshot tracked problems preparing : Bool) : Nat :=
  if !snapshot then 0 else if !tracked then 1 else if problems then 2 else if preparing then 3 else 4

def recordedWorkerFrame (cpu gpu direct : Bool) : Bool := cpu || gpu || direct
def backendMenuChange (same : Bool) : Bool := !same

theorem media_status_unknown (t p w : Bool) : mediaStatus false t p w = 0 := rfl
theorem media_status_empty (p w : Bool) : mediaStatus true false p w = 1 := rfl
theorem media_status_problem_precedes_wait (w : Bool) : mediaStatus true true true w = 2 := rfl
theorem media_status_wait_is_not_ready : mediaStatus true true false true = 3 := rfl
theorem media_status_ready : mediaStatus true true false false = 4 := rfl
theorem media_status_no_frame_without_counter : recordedWorkerFrame false false false = false := rfl
theorem backend_menu_noop : backendMenuChange true = false := rfl

end ReaMier

namespace ReaMier

def gradientOptions (coverage edge : Nat) : Nat := coverage + 2*edge

theorem gradient_coverage_independent (coverage edge : Nat) (h : coverage < 2) :
    gradientOptions coverage edge % 2 = coverage := by
  unfold gradientOptions
  omega

theorem gradient_edge_independent (coverage edge : Nat) (h : coverage < 2) :
    gradientOptions coverage edge / 2 = edge := by
  unfold gradientOptions
  omega

-- A signed quarter-unit lattice is sufficient to pin orientation, exact
-- integer seams, and either side of seams without rounding ambiguity.
def gradientRepeatQuarter (x : Int) : Int := x % 4
def gradientMirrorQuarter (x : Int) : Int :=
  let q := x % 8
  min q (8-q)

theorem gradient_repeat_negative_seam : gradientRepeatQuarter (-4) = 0 := rfl
theorem gradient_repeat_negative_wrap : gradientRepeatQuarter (-1) = 3 := rfl
theorem gradient_mirror_even_seam : gradientMirrorQuarter (-8) = 0 := rfl
theorem gradient_mirror_odd_seam : gradientMirrorQuarter (-4) = 4 := rfl
theorem gradient_mirror_adjacent_seam :
    gradientMirrorQuarter (-5) = 3 ∧ gradientMirrorQuarter (-3) = 3 := by decide

end ReaMier

namespace ReaMier

def gradientReverse (angle : Int) : Int := angle % 360 - 180

theorem gradient_reverse_range (angle : Int) :
    -180 ≤ gradientReverse angle ∧ gradientReverse angle < 180 := by
  unfold gradientReverse
  omega

theorem gradient_reverse_involutive (angle : Int)
    (lo : -180 ≤ angle) (hi : angle < 180) :
    gradientReverse (gradientReverse angle) = angle := by
  unfold gradientReverse
  omega

end ReaMier

namespace ReaMier
-- A non-destructive read sees only retained rows, starting after the cursor.
def commandLogRows (available covered limit : Nat) : Nat := min limit (available-covered)

theorem command_log_bounded (a c b : Nat) : commandLogRows a c b ≤ b := Nat.min_le_left _ _
theorem command_log_no_replay (a b : Nat) : commandLogRows a a b = 0 := by simp [commandLogRows]
theorem command_log_empty (c b : Nat) : commandLogRows 0 c b = 0 := by simp [commandLogRows]
theorem command_log_rows_retained (a c b : Nat) : commandLogRows a c b ≤ a := by
  exact Nat.le_trans (Nat.min_le_right _ _) (Nat.sub_le _ _)

def commandLogPoll (paused elapsed : Bool) : Bool := !paused && elapsed
theorem command_log_pause_stops_reads (elapsed : Bool) : commandLogPoll true elapsed = false := rfl

end ReaMier

namespace ReaMier
def acceptedViewerReads (generation snapshot playing frame : Bool) (before after : Nat) : Nat :=
  if generation && snapshot && (playing || frame) then after-before else 0

theorem viewer_decode_stale_generation (snapshot playing frame : Bool) (b a : Nat) :
    acceptedViewerReads false snapshot playing frame b a = 0 := rfl
theorem viewer_decode_stale_snapshot (playing frame : Bool) (b a : Nat) :
    acceptedViewerReads true false playing frame b a = 0 := rfl
theorem viewer_decode_stale_stopped_frame (b a : Nat) :
    acceptedViewerReads true true false false b a = 0 := rfl
theorem viewer_decode_lifetime_not_replayed (g s p f : Bool) (n : Nat) :
    acceptedViewerReads g s p f n n = 0 := by simp [acceptedViewerReads]
end ReaMier

namespace ReaMier
def viewerTraceOwns (running : Bool) (capture expected id : Nat) : Bool :=
  running && capture == expected && id != 0

-- 0 accepted, 1 stale, 2 failed. Does not drive render admission.
def viewerTraceCompletion (current success : Bool) : Nat :=
  if !success then 2 else if current then 0 else 1

theorem viewer_trace_stopped (c e i : Nat) : viewerTraceOwns false c e i = false := by rfl
theorem viewer_trace_no_zero (a : Bool) (c e : Nat) : viewerTraceOwns a c e 0 = false := by
  simp [viewerTraceOwns]
theorem viewer_trace_no_cross_capture (running : Bool) (c e i : Nat) (h : c ≠ e) :
    viewerTraceOwns running c e i = false := by
  simp [viewerTraceOwns, h]
theorem viewer_trace_not_accepted_stale : viewerTraceCompletion false true = 1 := by rfl
theorem viewer_trace_error (current : Bool) : viewerTraceCompletion current false = 2 := by rfl
end ReaMier

namespace ReaMier
-- UI and native submissions use separately instrumented gates; this models
-- the complete latest/still versus deadline/playing acceptance predicate.
def viewerRequestAccept (requestEpoch wantedEpoch requestId wantedId last clock deadline : Nat)
    (wasPlaying nowPlaying : Bool) : Bool :=
  decide (wantedId ≠ 0) && decide (requestEpoch = wantedEpoch) &&
    decide (wasPlaying = nowPlaying) && decide (requestId > last) &&
    decide (requestId ≤ wantedId) &&
    (if wasPlaying then decide (clock ≤ deadline) else decide (requestId = wantedId))

theorem viewer_scheduler_stale_epoch (a b r w l c d : Nat) (p q : Bool) (h : a ≠ b) :
    viewerRequestAccept a b r w l c d p q = false := by
  simp [viewerRequestAccept, h]

theorem viewer_scheduler_stopped_is_latest (a b r w l c d : Nat) (h : r ≠ w) :
    viewerRequestAccept a b r w l c d false false = false := by
  simp [viewerRequestAccept, h]

theorem viewer_scheduler_expired_playback (a b r w l c d : Nat) (h : d < c) :
    viewerRequestAccept a b r w l c d true true = false := by
  have miss : ¬ c ≤ d := by omega
  simp [viewerRequestAccept, miss]

theorem viewer_scheduler_no_replay (a b r w l c d : Nat) (p q : Bool) (h : r ≤ l) :
    viewerRequestAccept a b r w l c d p q = false := by
  have old : ¬ r > l := by omega
  simp [viewerRequestAccept, old]

theorem viewer_scheduler_mode_boundary (a b r w l c d : Nat) :
    viewerRequestAccept a b r w l c d true false = false := by
  simp [viewerRequestAccept]

-- Only an inert end-of-clock notice has this transition. A frame-bearing
-- result is not a clock end. Retirement does not grant native admission.
def retireClockEnd (failed playing transport newPlaying : Bool)
    (oldEpoch newEpoch current now deadline : Nat) : Bool :=
  !failed && playing && transport && newPlaying && decide (oldEpoch < newEpoch) &&
    decide (newEpoch = current) && decide (now ≤ deadline)

theorem viewer_retire_clock_exact (f p t q : Bool) (a b c n d : Nat) :
    retireClockEnd f p t q a b c n d = true ↔
      ¬ f ∧ p ∧ t ∧ q ∧ a < b ∧ b = c ∧ n ≤ d := by
  simp [retireClockEnd, and_assoc]

theorem viewer_retire_clock_keep (f p t q : Bool) (a b c n d : Nat)
    (keep : f = true ∨ p = false ∨ t = false ∨ q = false ∨ b ≤ a ∨ b ≠ c ∨ d < n) :
    retireClockEnd f p t q a b c n d = false := by
  apply Bool.eq_false_iff.mpr
  intro h
  obtain ⟨hf, hp, ht, hq, hab, hbc, hnd⟩ := (viewer_retire_clock_exact _ _ _ _ _ _ _ _ _).mp h
  rcases keep with k | k | k | k | k | k | k
  · exact hf k
  · simp [k] at hp
  · simp [k] at ht
  · simp [k] at hq
  · exact Nat.not_lt.mpr k hab
  · exact k hbc
  · exact Nat.not_le.mpr k hnd

theorem viewer_retire_clock_stale (f p t q : Bool) (a b c n d r w l oldDeadline : Nat)
    (retired : retireClockEnd f p t q a b c n d = true) :
    viewerRequestAccept a c r w l n oldDeadline p q = false := by
  obtain ⟨_, _, _, _, hab, hbc, _⟩ := (viewer_retire_clock_exact _ _ _ _ _ _ _ _ _).mp retired
  exact viewer_scheduler_stale_epoch _ _ _ _ _ _ _ _ _ (by omega)
end ReaMier

namespace ReaMier
-- The renderer wrapper and its move-only present lease are independent
-- owners. Generation/queue admission remains the separate Viewer policy.
def previewLeaseAllowsRender (held : Bool) : Bool := !held
def previewLeaseAllowsConsume (held consumer : Bool) : Bool := held && consumer
def previewLeaseKeepsStorage (wrapper : Bool) (lease : Option Nat) : Bool :=
  wrapper || lease.isSome

def previewLeaseReturn (lease : Option Nat) (id : Nat) : Option Nat :=
  if lease = some id then none else lease

theorem preview_lease_no_reuse_while_held : previewLeaseAllowsRender true = false := rfl
theorem preview_lease_empty_unconsumable (consumer : Bool) :
    previewLeaseAllowsConsume false consumer = false := rfl
theorem preview_lease_outlives_wrapper (id : Nat) : previewLeaseKeepsStorage false (some id) = true := rfl
theorem preview_lease_old_token_preserves_new (old current : Nat) (h : current ≠ old) :
    previewLeaseReturn (some current) old = some current := by simp [previewLeaseReturn, h]
theorem preview_lease_return_reclaims_last_owner (id : Nat) :
    previewLeaseKeepsStorage false (previewLeaseReturn (some id) id) = false := by
  simp [previewLeaseReturn, previewLeaseKeepsStorage]
end ReaMier

namespace ReaMier
-- Actual Vulkan completion and destruction order still require native tests.
-- Bytes include all allocated history slots, pending copies and retirement.
def viewerResidentRoom (used pending retiring allocation budget live maxSlots : Nat) : Bool :=
  decide (allocation > 0 ∧ used + pending + retiring + allocation ≤ budget ∧ live < maxSlots)
def viewerResidentHit (sameScope sameTime sameShape complete current : Bool) : Bool :=
  sameScope && sameTime && sameShape && complete && current

theorem viewer_resident_bound (u p r a b l m : Nat)
    (h : viewerResidentRoom u p r a b l m = true) : u + p + r + a ≤ b := by
  simp [viewerResidentRoom] at h
  omega
theorem viewer_resident_slots (u p r a b l m : Nat)
    (h : viewerResidentRoom u p r a b l m = true) : l < m := by
  simp [viewerResidentRoom] at h
  omega
theorem viewer_resident_retiring_not_reusable (u p r a b l m : Nat)
    (h : b < u + p + r + a) : viewerResidentRoom u p r a b l m = false := by
  have no : ¬ u + p + r + a ≤ b := by omega
  simp [viewerResidentRoom, no]
theorem viewer_resident_pending_no_use (s t f c : Bool) :
    viewerResidentHit s t f false c = false := by
  simp [viewerResidentHit]
theorem viewer_resident_scope_no_use (t f ready current : Bool) :
    viewerResidentHit false t f ready current = false := by
  simp [viewerResidentHit]
theorem viewer_resident_stale_no_use (s t f ready : Bool) :
    viewerResidentHit s t f ready false = false := by
  simp [viewerResidentHit]

-- Phase 8a is independent of WSI acceptance and never grants reuse early.
-- "spent" already includes the host bytes of ready, pending and stale/retiring buffers.
def viewerRamAdmit (spent alloc limit frameMax slots slotMax : Nat) (accepted playing pending : Bool) : Bool :=
  accepted && !playing && !pending && decide (slots < slotMax ∧ alloc > 0 ∧ alloc ≤ frameMax ∧
                                                spent ≤ limit ∧ alloc ≤ limit-spent)

def viewerRamPublish (same signaled retained : Bool) : Bool := same && signaled && retained

theorem viewer_ram_bound (u a b f n m : Nat) (accepted playing pending : Bool)
    (h : viewerRamAdmit u a b f n m accepted playing pending = true) : u+a ≤ b ∧ n+1 ≤ m := by
  simp [viewerRamAdmit] at h
  omega

theorem viewer_ram_no_playback (u a b f n m : Nat) (accepted pending : Bool) :
    viewerRamAdmit u a b f n m accepted true pending = false := by
  simp [viewerRamAdmit]
theorem viewer_ram_one_pending (u a b f n m : Nat) (accepted playing : Bool) :
    viewerRamAdmit u a b f n m accepted playing true = false := by
  simp [viewerRamAdmit]
theorem viewer_ram_no_unaccepted (u a b f n m : Nat) (playing pending : Bool) :
    viewerRamAdmit u a b f n m false playing pending = false := by rfl
theorem viewer_ram_needs_completion (same retained : Bool) : viewerRamPublish same false retained = false := by
  simp [viewerRamPublish]
theorem viewer_ram_stale_not_published (signaled retained : Bool) : viewerRamPublish false signaled retained = false := by rfl

def viewerRamRetireSource (submitted sourceMatches : Bool) : Bool := submitted && sourceMatches
theorem viewer_ram_source_held : viewerRamRetireSource true true = true := rfl
theorem viewer_ram_other_source_free (submitted : Bool) : viewerRamRetireSource submitted false = false := by
  simp [viewerRamRetireSource]

def sharedPreviewAdmit (used request cap : Nat) : Bool :=
  decide (request > 0 ∧ used ≤ cap ∧ request ≤ cap-used)

theorem shared_preview_single_budget (u a b c : Nat)
    (first : sharedPreviewAdmit u a c = true) (second : sharedPreviewAdmit (u+a) b c = true) :
    a > 0 ∧ u+a+b ≤ c := by
  simp [sharedPreviewAdmit] at first
  have ha : 0 < a := first.1
  simp [sharedPreviewAdmit] at second
  exact ⟨ha,by omega⟩

theorem shared_preview_no_new_on_shrink (u r c : Nat) (over : c < u) :
    sharedPreviewAdmit u r c = false := by
  have no : ¬ u ≤ c := by omega
  simp [sharedPreviewAdmit, no]

theorem shared_preview_no_history_zero (u r : Nat) : sharedPreviewAdmit u r 0 = false := by
  simp [sharedPreviewAdmit]
  omega

end ReaMier

namespace ReaMier
def heapStaticCap (heap working : Nat) (dedicated : Bool) : Nat :=
  min (2*working) (if dedicated then heap - heap/4 else min (heap/4) 2048)

def heapOptionalCap (hard budget reported : Nat) (software : Bool) : Nat :=
  if budget = 0 then (if software then hard/8 else 0)
  else min (hard/8) (budget - min (budget/4) 256 - reported)

def heapCanAdmit (u o bytes hard opt : Nat) (optional : Bool) : Bool :=
  sharedPreviewAdmit u bytes hard && (!optional || sharedPreviewAdmit o bytes opt)

theorem heap_optional_preserves_working (h b r : Nat) (s : Bool) :
    heapOptionalCap h b r s ≤ h/8 := by
  unfold heapOptionalCap
  split
  · split <;> omega
  · exact Nat.min_le_left _ _

theorem heap_zero_unknown_hardware (h r : Nat) :
    heapOptionalCap h 0 r false = 0 := by simp [heapOptionalCap]

theorem heap_no_double_credit (u o a b hard opt : Nat) (oa ob : Bool)
    (first : heapCanAdmit u o a hard opt oa = true)
    (second : heapCanAdmit (u+a) (o + if oa then a else 0) b hard opt ob = true) :
    u+a+b ≤ hard := by
  simp only [heapCanAdmit, Bool.and_eq_true] at first second
  exact (shared_preview_single_budget u a b hard first.1 second.1).2
end ReaMier

namespace ReaMier
-- A committed range is never inferred from a paint or a pending transfer.
def nativeCoverageReady (scope retained complete certified : Bool) : Bool :=
  scope && retained && complete && certified
def nativeCoverageCell (frame left right : Int) : Bool :=
  decide (frame < right ∧ left < frame+1)
theorem native_coverage_stale (r c s : Bool) :
    nativeCoverageReady false r c s = false := by simp [nativeCoverageReady]
theorem native_coverage_pending (k r s : Bool) :
    nativeCoverageReady k r false s = false := by simp [nativeCoverageReady]
theorem native_coverage_retired (k c s : Bool) :
    nativeCoverageReady k false c s = false := by simp [nativeCoverageReady]
theorem native_coverage_unverified (k c r : Bool) :
    nativeCoverageReady k r c false = false := by simp [nativeCoverageReady]
theorem native_coverage_half_open (i : Int) :
    nativeCoverageCell i (i+1) (i+2) = false := by simp [nativeCoverageCell]
end ReaMier

namespace ReaMier
def viewerFastPresent (playing complete : Bool) : Bool := playing && complete
def viewerRenew (playing : Bool) (wanted accepted clock deadline : Nat) : Bool :=
  playing && decide (accepted < wanted ∧ deadline < clock)
theorem viewer_fast_stopped (complete : Bool) : viewerFastPresent false complete = false := rfl
theorem viewer_fast_incomplete (playing : Bool) : viewerFastPresent playing false = false := by
  simp [viewerFastPresent]
theorem viewer_renew_no_duplicate (p : Bool) (a c d : Nat) : viewerRenew p a a c d = false := by
  simp [viewerRenew]
theorem viewer_renew_late (a w c d : Nat) (h : a < w) (t : d < c) :
    viewerRenew true w a c d = true := by simp [viewerRenew,h,t]

def originalPresentationArrived (target next : Int) : Bool := decide (next ≤ target)

theorem original_presentation_on_boundary (pts : Int) :
    originalPresentationArrived pts pts = true := by simp [originalPresentationArrived]

theorem original_presentation_before_boundary (target next : Int) (h : target < next) :
    originalPresentationArrived target next = false := by
  have outside : ¬ next ≤ target := by omega
  simp [originalPresentationArrived, outside]

theorem original_presentation_advancing_target (target next later : Int)
    (h : originalPresentationArrived target next = true) (g : target ≤ later) :
    originalPresentationArrived later next = true := by
  have h' : next ≤ target := of_decide_eq_true h
  exact decide_eq_true (Int.le_trans h' g)

inductive MediaOpenPolicy where | normalOriginal | explicitDerivative deriving DecidableEq
def mayStartDerivative (p : MediaOpenPolicy) : Bool := decide (p = .explicitDerivative)

theorem original_media_no_automatic_derivative :
    mayStartDerivative .normalOriginal = false := by decide
end ReaMier


namespace ReaMier
def originalInterval (t start stop : Int) : Bool := decide (start ≤ t ∧ t < stop)
theorem original_interval_excludes_successor (start stop : Int) :
    originalInterval stop start stop = false := by simp [originalInterval]
theorem original_interval_owns_first (start stop : Int) (h : start < stop) :
    originalInterval start start stop = true := by simp [originalInterval, h]
end ReaMier

namespace ReaMier
def originalAlphaCanPresent (unsupported declared decoded : Bool) : Bool :=
  !unsupported && (!declared || decoded)

theorem original_alpha_unsupported_no_frame (d p : Bool) :
    originalAlphaCanPresent true d p = false := rfl
theorem original_alpha_missing_plane_no_frame :
    originalAlphaCanPresent false true false = false := rfl
theorem original_alpha_decoded_plane_allowed :
    originalAlphaCanPresent false true true = true := rfl
theorem original_opaque_keeps_path :
    originalAlphaCanPresent false false false = true := rfl
end ReaMier

namespace ReaMier
def viewerOriginalMatch (known equal : Bool) : Bool := known && equal
theorem viewer_original_changed (known : Bool) : viewerOriginalMatch known false = false := by
  simp [viewerOriginalMatch]
theorem viewer_original_unknown (equal : Bool) : viewerOriginalMatch false equal = false := rfl
end ReaMier

namespace ReaMier
-- The absolute hold consumes the first control. Relative and third-party
-- temporal modes keep their own offset contract.
def holdSlot (builtin : Bool) (first third : Nat) := if builtin then first else third
theorem hold_direct (f old : Nat) : holdSlot true f old = f := rfl
theorem hold_external_preserved (f old : Nat) : holdSlot false f old = old := rfl

-- Integer numerator of the linear/smoothstep blend over a single dip leg.
def dipNumerator (x width : Nat) := (100-width)*x*10000 + width*x*x*(300-2*x)
theorem dip_start (w : Nat) : dipNumerator 0 w = 0 := by simp [dipNumerator]
theorem dip_finish (w : Nat) (h : w ≤ 100) : dipNumerator 100 w = 100000000 := by
  unfold dipNumerator
  omega
theorem dip_hard (x : Nat) : dipNumerator x 0 = x*1000000 := by
  simp [dipNumerator,Nat.mul_comm,Nat.mul_assoc,Nat.mul_left_comm]
end ReaMier

namespace ReaMier
-- Auto leaves capacity for the host, even with simultaneous frame and row workers.
def originalWorkers (cores pixels requested : Nat) : Nat :=
  if requested > 0 then min requested 4
  else if pixels < 230400 then 1
  else max 1 (min 4 (cores / 2))
theorem original_workers_bound (c p r : Nat) :
    1 ≤ originalWorkers c p r ∧ originalWorkers c p r ≤ 4 := by
  by_cases h : r > 0 <;> by_cases hp : p < 230400 <;> simp [originalWorkers,h,hp] <;> omega
theorem original_small_serial (c p : Nat) (h : p < 230400) : originalWorkers c p 0 = 1 := by
  simp [originalWorkers, h]
theorem original_serial_override (c p : Nat) : originalWorkers c p 1 = 1 := by
  rfl
-- Per-cursor native interval storage. Extra capacity only after a backward request.
def originalHistoryMiB (reverse : Bool) := if reverse then 64 else 12
theorem original_history_bound (r : Bool) : originalHistoryMiB r ≤ 64 := by
  cases r <;> decide
def originalCharge (used extra cap : Nat) : Bool :=
  decide (used ≤ cap ∧ extra ≤ cap - used)
theorem original_charge_bounded (used extra cap : Nat)
    (h : originalCharge used extra cap = true) : used + extra ≤ cap := by
  simp [originalCharge] at h
  omega
theorem original_charge_denied_overflow (used extra cap : Nat) (h : cap < used + extra) :
    originalCharge used extra cap = false := by
  simp [originalCharge]
  omega
end ReaMier

namespace ReaMier
-- A second cursor is optional. Auto needs a return to a previous local window.
def originalSplitHint (force autoMode seen : Bool) (deltaMs : Nat) : Bool :=
  force || (autoMode && seen && decide (deltaMs ≤ 250))
theorem original_hint_unseen (d : Nat) : originalSplitHint false true false d = false := rfl
theorem original_hint_outside (d : Nat) (h : 250 < d) :
    originalSplitHint false true true d = false := by
  simp [originalSplitHint, Nat.not_le.mpr h]
theorem original_hint_disabled (s : Bool) (d : Nat) :
    originalSplitHint false false s d = false := rfl
end ReaMier

namespace ReaMier
-- Times are exact rational source requests, abstracted by equality here.
def aheadDeliver (current same ready stopped : Bool) : Bool :=
  current && same && ready && !stopped
theorem ahead_stale_rejected (same ready stopped : Bool) :
    aheadDeliver false same ready stopped = false := rfl
theorem ahead_wrong_time (current ready stopped : Bool) :
    aheadDeliver current false ready stopped = false := by simp [aheadDeliver]
theorem ahead_no_partial (current same stopped : Bool) :
    aheadDeliver current same false stopped = false := by simp [aheadDeliver]
theorem ahead_no_stop (current same ready : Bool) :
    aheadDeliver current same ready true = false := by simp [aheadDeliver]
def aheadReserve (count used cost cap : Nat) : Bool :=
  decide (count < 6 ∧ cost > 0 ∧ used ≤ cap ∧ cost ≤ cap - used)
theorem ahead_reserve_bound (n used cost cap : Nat) (h : aheadReserve n used cost cap = true) :
    n+1 ≤ 6 ∧ used+cost ≤ cap := by
  simp [aheadReserve] at h
  omega
theorem ahead_zero_quota (n used cost : Nat) : aheadReserve n used cost 0 = false := by
  simp [aheadReserve]
  omega
theorem ahead_full (used cost cap : Nat) : aheadReserve 6 used cost cap = false := by
  simp [aheadReserve]
end ReaMier

namespace ReaMier
-- The packed presentation lease is only valid for an exact, neutral,
-- opaque playback frame without a history/capture/overlay consumer.
def packedPreview (playback isolated neutral sized solidAlpha : Bool) : Bool :=
  playback && isolated && neutral && sized && solidAlpha
theorem packed_preview_guard (p i n s o : Bool)
    (h : packedPreview p i n s o = true) :
    p = true ∧ i = true ∧ n = true ∧ s = true ∧ o = true := by
  simp [packedPreview] at h
  exact ⟨h.1.1.1.1, h.1.1.1.2, h.1.1.2, h.1.2, h.2⟩
theorem packed_preview_alpha (p i n s : Bool) :
    packedPreview p i n s false = false := by simp [packedPreview]
-- Integer half-up quantization of the premultiplied channel over clear black.
theorem packed_opaque_channel (c : Nat) (h : c ≤ 255) :
    min 255 ((c * 255 + 127) / 255) = c := by omega
end ReaMier

namespace ReaMier
-- Half-open edit range, one immutable, post-view 8-bit frame per index.
def ram8Capacity (frames pixels budget : Nat) : Nat :=
  min frames (budget / (4 * pixels))
theorem ram8_fits (frames pixels budget : Nat) :
    ram8Capacity frames pixels budget * (4 * pixels) ≤ budget := by
  exact Nat.le_trans (Nat.mul_le_mul_right _ (Nat.min_le_right _ _)) (Nat.div_mul_le_self _ _)
theorem ram8_off (frames pixels : Nat) : ram8Capacity frames pixels 0 = 0 := by
  simp [ram8Capacity]
def ram8Publish (live unchanged exact complete : Bool) : Bool :=
  live && unchanged && exact && complete
theorem ram8_no_stale (unchanged exact complete : Bool) :
    ram8Publish false unchanged exact complete = false := rfl
theorem ram8_no_changed (live exact complete : Bool) :
    ram8Publish live false exact complete = false := by simp [ram8Publish]
theorem ram8_no_wrong_time (live unchanged complete : Bool) :
    ram8Publish live unchanged false complete = false := by simp [ram8Publish]
theorem ram8_no_partial (live unchanged exact : Bool) :
    ram8Publish live unchanged exact false = false := by simp [ram8Publish]
def ram8Loop (first ready elapsed : Nat) : Nat :=
  if ready = 0 then first else first + elapsed % ready
theorem ram8_loop_inside (first ready elapsed : Nat) (h : 0 < ready) :
    first ≤ ram8Loop first ready elapsed ∧ ram8Loop first ready elapsed < first + ready := by
  simp only [ram8Loop, if_neg (Nat.ne_of_gt h)]
  have := Nat.mod_lt elapsed h
  omega
theorem ram8_wrap (first ready : Nat) : ram8Loop first ready ready = first := by
  simp [ram8Loop]
-- A finite RAM preview must never play into an unrendered gap.
def ram8Start (wanted filled : Nat) (live : Bool) : Bool :=
  live && decide (wanted > 0 ∧ filled = wanted)
theorem ram8_wait (wanted filled : Nat) (live : Bool) (h : filled < wanted) :
    ram8Start wanted filled live = false := by simp [ram8Start, Nat.ne_of_lt h]
theorem ram8_cancel (wanted filled : Nat) : ram8Start wanted filled false = false := rfl
end ReaMier

namespace ReaMier
-- A committed span [lo, hi) containing the selection start. Later spans cannot
-- extend this prefix past a hole, even when the total frame count would fit.
def ram8Prefix (first count lo hi : Nat) : Nat :=
  if lo ≤ first then min count (hi - first) else 0

theorem ram8_prefix_inside (first count lo hi offset : Nat)
    (h : offset < ram8Prefix first count lo hi) :
    offset < count ∧ lo ≤ first + offset ∧ first + offset < hi := by
  unfold ram8Prefix at h
  split at h <;> omega

theorem ram8_prefix_missing (first count lo hi : Nat) (h : first < lo ∨ hi ≤ first) :
    ram8Prefix first count lo hi = 0 := by
  unfold ram8Prefix
  split <;> omega

-- Only the ready generation can advance the display. A missing lease or a
-- cancelled job leaves the previous display untouched. The image is an opaque
-- value here. Equality of actual GPU/CPU pixels belongs to integration tests.
structure Ram8Display where
  image : Nat
  decodes : Nat
  composites : Nat

def ram8Replay (before : Ram8Display) (saved : Nat → Option Nat)
    (first ready elapsed : Nat) (current : Bool) : Ram8Display :=
  if current && ready != 0 then
    match saved (ram8Loop first ready elapsed) with
    | some image => {before with image}
    | none => before
  else before

theorem ram8_replay_no_work (s : Ram8Display) (saved : Nat → Option Nat)
    (first ready elapsed : Nat) (current : Bool) :
    let after := ram8Replay s saved first ready elapsed current
    after.decodes = s.decodes ∧ after.composites = s.composites := by
  dsimp only [ram8Replay]
  split
  · split <;> exact ⟨rfl, rfl⟩
  · exact ⟨rfl, rfl⟩

theorem ram8_replay_cancelled (s : Ram8Display) (saved : Nat → Option Nat)
    (first ready elapsed : Nat) :
    ram8Replay s saved first ready elapsed false = s := by simp [ram8Replay]

theorem ram8_replay_missing (s : Ram8Display) (saved : Nat → Option Nat)
    (first ready elapsed : Nat) (h : saved (ram8Loop first ready elapsed) = none) :
    ram8Replay s saved first ready elapsed true = s := by simp [ram8Replay, h]

theorem ram8_two_laps (s : Ram8Display) (saved : Nat → Option Nat)
    (first ready offset image : Nat) (inside : offset < ready)
    (retained : saved (first + offset) = some image) :
    let lap1 := ram8Replay s saved first ready offset true
    lap1.image = image ∧ ram8Replay lap1 saved first ready (offset + ready) true = lap1 := by
  have nonempty : ready ≠ 0 := by omega
  simp [ram8Replay, ram8Loop, nonempty, Nat.add_mod_right, Nat.mod_eq_of_lt inside, retained]
end ReaMier

namespace ReaMier
-- Viewer reserves one quarter for its temporary spool. The Bridge takes the
-- remainder after the optional checkpoint allocation, including odd bytes.
def ram8DiskShares (bytes : Nat) (enabled : Bool) : Nat × Nat × Nat :=
  let viewer := bytes / 4
  let checkpoints := if enabled then bytes / 2 else 0
  (bytes - viewer - checkpoints, checkpoints, viewer)

theorem ram8_disk_bounded (bytes : Nat) (enabled : Bool) :
    let shares := ram8DiskShares bytes enabled
    shares.1 + shares.2.1 + shares.2.2 = bytes := by
  cases enabled <;> simp [ram8DiskShares] <;> omega

theorem ram8_disk_off (enabled : Bool) : ram8DiskShares 0 enabled = (0, 0, 0) := by
  cases enabled <;> rfl
end ReaMier

namespace ReaMier
-- Swapping the shared accounting object invalidates in-flight reservations,
-- even if an epoch number is reused. A rejected transfer preserves prior pixels.
def ram8Commit (previous image : Nat) (live unchanged sameEpoch sameQuota complete : Bool) :=
  if ram8Publish live unchanged (sameEpoch && sameQuota) complete then image else previous

theorem ram8_transfer_old_quota (prev image : Nat) (live same epoch complete : Bool) :
    ram8Commit prev image live same epoch false complete = prev := by
  simp [ram8Commit, ram8Publish]

theorem ram8_transfer_preserves (prev image : Nat) (live same epoch quota complete : Bool)
    (h : ram8Commit prev image live same epoch quota complete ≠ prev) :
    live = true ∧ same = true ∧ epoch = true ∧ quota = true ∧ complete = true := by
  unfold ram8Commit at h
  split at h
  · rename_i accepted
    simpa [ram8Publish, and_assoc] using accepted
  · contradiction

-- Exact host milliseconds on a positive rational composition frame rate.
def ram8CeilFrame (ms num den : Nat) : Nat := (ms*num + 1000*den - 1) / (1000*den)
def ram8Range (left right num den : Nat) : Nat × Nat :=
  if left < right then
    let first := ram8CeilFrame left num den
    (first, ram8CeilFrame right num den - first)
  else (0, 0)

theorem ram8_range_invalid (left right num den : Nat) (h : right ≤ left) :
    ram8Range left right num den = (0, 0) := by simp [ram8Range, Nat.not_lt.mpr h]

theorem ram8_range_exclusive (left right num den k : Nat)
    (h : k < (ram8Range left right num den).2) :
    (ram8Range left right num den).1 + k < ram8CeilFrame right num den := by
  unfold ram8Range at *
  split <;> simp_all <;> omega
end ReaMier

namespace ReaMier
-- On unified memory a GPU duplicate must leave the next display frames
-- enough room. A host-backed copy is optional, the RAM prefix has priority.
def ram8Duplicate (used bytes limit remaining : Nat) : Bool :=
  decide (remaining ≤ limit) && sharedPreviewAdmit used bytes (limit - remaining)

theorem ram8_duplicate_preserves_prefix (used bytes limit remaining : Nat)
    (h : ram8Duplicate used bytes limit remaining = true) :
    bytes > 0 ∧ used + bytes + remaining ≤ limit := by
  simp [ram8Duplicate, sharedPreviewAdmit] at h
  omega

theorem ram8_duplicate_no_room (used bytes limit remaining : Nat)
    (h : limit ≤ used + remaining) :
    ram8Duplicate used bytes limit remaining = false := by
  simp [ram8Duplicate, sharedPreviewAdmit]
  omega
end ReaMier

namespace ReaMier
-- A stable node supplies its first possible change. Fold one dependency at
-- a time into the end of the interval proved for the other inputs. Unknown
-- or time-varying dependencies guarantee only the requested frame.
def staticBound (first after boundary : Nat) (stable : Bool) :=
  if stable then min after boundary else first + 1

theorem static_bound_exact (first after boundary k : Nat) :
    k < staticBound first after boundary true ↔ k < after ∧ k < boundary := by
  simp [staticBound]; omega

theorem static_bound_unknown (first after boundary k : Nat)
    (later : first < k) : staticBound first after boundary false ≤ k := by
  simp [staticBound]; omega

theorem static_bound_valid (first after boundary : Nat) (stable : Bool)
    (span : first < after) (input : first < boundary) :
    first < staticBound first after boundary stable ∧
    staticBound first after boundary stable ≤ after ∧
    staticBound first after boundary stable ≤ boundary := by
  cases stable <;> simp [staticBound] <;> omega

def staticContains (first after frame : Nat) (same live : Bool) :=
  same && live && decide (first ≤ frame) && decide (frame < after)

theorem static_reuse_exact (first after frame : Nat) (same live : Bool) :
    staticContains first after frame same live = true ↔
    same = true ∧ live = true ∧ first ≤ frame ∧ frame < after := by
  simp [staticContains, and_assoc]

-- Extending the logical coverage of a resident image only references its
-- original lease. A rejected lookup leaves both usage and the image intact.
def staticRead (first after frame used prev image : Nat) (same live : Bool) :=
  (used, if staticContains first after frame same live then image else prev)

theorem static_reuse_one_charge (first after frame used prev image : Nat)
    (start : first ≤ frame) (stop : frame < after) :
    staticRead first after frame used prev image true true = (used, image) := by
  simp [staticRead, staticContains, start, stop]

theorem static_reuse_preserves (first after frame used prev image : Nat) (same live : Bool)
    (reject : same = false ∨ live = false ∨ frame < first ∨ after ≤ frame) :
    staticRead first after frame used prev image same live = (used, prev) := by
  have h : staticContains first after frame same live ≠ true := by
    unfold Ne
    rw [static_reuse_exact]
    intro ok
    rcases reject with h | h | h | h
    · simp [h] at ok
    · simp [h] at ok
    · omega
    · omega
  simp [staticRead, h]
end ReaMier

namespace ReaMier
-- The unrounded background can only be extended in compositing order.
-- After the first moving track, later static tracks cannot join the prefix.
def staticExtend (count position : Nat) (stable : Bool) :=
  if count = position ∧ stable then count + 1 else count

theorem static_extend_next (count : Nat) :
    staticExtend count count true = count + 1 := by simp [staticExtend]

theorem static_extend_moving (count position : Nat) :
    staticExtend count position false = count := by simp [staticExtend]

theorem static_extend_blocked (count position : Nat) (stable : Bool) (gap : count < position) :
    staticExtend count position stable = count ∧ staticExtend count position stable < position + 1 := by
  simp [staticExtend, Nat.ne_of_lt gap]
  omega

-- Given correct upstream bounds, a deterministic combine preserves the
-- output over the entire intersection. The foreground may be time-varying
-- when only the lower prefix is reused.
def constantSpan {α : Type} (node : Nat → α) (first after : Nat) :=
  ∀ k, first ≤ k → k < after → node k = node first

theorem static_combine_same {α : Type} (lower layer : Nat → α) (combine : α → α → α)
    (first after boundary : Nat) (stable : Bool)
    (base : constantSpan lower first after)
    (known : stable = true → constantSpan layer first boundary) :
    constantSpan (fun k => combine (lower k) (layer k))
      first (staticBound first after boundary stable) := by
  intro k fromFirst beforeEnd
  change combine (lower k) (layer k) = combine (lower first) (layer first)
  cases stable with
  | false =>
    have eq : k = first := by simp [staticBound] at beforeEnd; omega
    rw [eq]
  | true =>
    obtain ⟨low, top⟩ := (static_bound_exact first after boundary k).mp beforeEnd
    rw [base k fromFirst low, known rfl k fromFirst top]

theorem static_prefix_same {α : Type} (lower layer : Nat → α) (combine : α → α → α)
    (first after k : Nat) (base : constantSpan lower first after)
    (fromFirst : first ≤ k) (beforeEnd : k < after) :
    combine (lower first) (layer k) = combine (lower k) (layer k) := by
  rw [base k fromFirst beforeEnd]
end ReaMier

namespace ReaMier
-- Subfolder results are isolated from their parent's accumulator. A pull
-- ending inside a track (temporal history) must not reuse its final result.
def staticGroup (sameOwner sameFolder fullPull : Bool) :=
  sameOwner && sameFolder && fullPull

theorem static_group_exact (sameOwner sameFolder fullPull : Bool) :
    staticGroup sameOwner sameFolder fullPull = true ↔
    sameOwner = true ∧ sameFolder = true ∧ fullPull = true := by
  simp [staticGroup, and_assoc]

theorem static_group_stopped (sameOwner sameFolder : Bool) :
    staticGroup sameOwner sameFolder false = false := by simp [staticGroup]

-- An independent foreground folder can be reused without freezing the
-- changing background or changing the order of floating-point operations.
theorem static_foreground_same {α : Type} (lower layer : Nat → α) (combine : α → α → α)
    (first after k : Nat) (fixed : constantSpan layer first after)
    (fromFirst : first ≤ k) (beforeEnd : k < after) :
    combine (lower k) (layer first) = combine (lower k) (layer k) := by
  rw [fixed k fromFirst beforeEnd]
end ReaMier

namespace ReaMier
-- A mode change may reuse a previously warm decoder only if its source
-- identity is verified and unchanged. A rejected display transfer must not
-- leave older decoder pixels available to the next request.
def staticReopenDecoder (hadSources verified identical : Bool) :=
  hadSources && (!verified || !identical)

theorem static_decoder_unverified (identical : Bool) :
    staticReopenDecoder true false identical = true := by simp [staticReopenDecoder]

theorem static_decoder_changed (verified : Bool) :
    staticReopenDecoder true verified false = true := by simp [staticReopenDecoder]

theorem static_decoder_retained (verified identical : Bool)
    (keep : staticReopenDecoder true verified identical = false) :
    verified = true ∧ identical = true := by
  simpa [staticReopenDecoder] using keep

theorem static_decoder_cold (verified identical : Bool) :
    staticReopenDecoder false verified identical = false := by simp [staticReopenDecoder]
end ReaMier

namespace ReaMier
-- A key models the exact ordered set of upstream evaluations (including
-- child time, requested temporal samples and history seed), stage controls,
-- working precision and render contract. Only deterministic nodes qualify.
def rawReusable (certified inputs contract complete live : Bool) : Bool :=
  certified && inputs && contract && complete && live

-- A change after the first read invalidates that result. Only the current
-- stopped caret may retry, once, with the RAW path disabled.
def rawRetry (allowed playing current : Bool) := allowed && !playing && current

theorem raw_retry_once (playing current : Bool) :
    rawRetry false playing current = false := rfl

theorem raw_retry_current (allowed playing current : Bool) :
    rawRetry allowed playing current = true ↔
      allowed = true ∧ playing = false ∧ current = true := by
  simp [rawRetry, and_assoc]

-- Even a display-only replay must retire optional storage between frames.
def rawRetain (budget pressure : Bool) := budget && !pressure

theorem raw_retire_zero (pressure : Bool) : rawRetain false pressure = false := rfl

theorem raw_retire_pressure (budget : Bool) : rawRetain budget true = false := by
  simp [rawRetain]

def rawStable (known inputs controls clock : Bool) : Bool :=
  known && inputs && controls && clock

def rawAdmit (used bytes limit : Nat) : Bool :=
  decide (0 < bytes ∧ used + bytes ≤ limit)

def rawPrefix (index cut : Nat) (full : Bool) : Bool :=
  full && decide (index < cut)

-- Vertical half-open intervals. An empty dirty interval affects no tiles.
-- Invalid geometry is rejected before considering a hit.
def rawCovered (top bottom first after halo : Int) : Bool :=
  decide (0 ≤ top ∧ top < bottom ∧ 0 ≤ first ∧ first ≤ after ∧ 0 ≤ halo ∧
    (first = after ∨ bottom + halo ≤ first ∨ after + halo ≤ top))

theorem raw_hit_exact (certified inputs contract complete live : Bool) :
    rawReusable certified inputs contract complete live = true ↔
    certified = true ∧ inputs = true ∧ contract = true ∧ complete = true ∧ live = true := by
  simp [rawReusable, and_assoc]

theorem raw_stable_exact (known inputs controls clock : Bool) :
    rawStable known inputs controls clock = true ↔
    known = true ∧ inputs = true ∧ controls = true ∧ clock = true := by
  simp [rawStable, and_assoc]

theorem raw_edit_downstream (known controls clock : Bool) :
    rawStable known false controls clock = false := by simp [rawStable]

theorem raw_temporal_unresolved (known inputs controls : Bool) :
    rawStable known inputs controls false = false := by simp [rawStable]

def rawPublish {α : Type} (old next : α) (certified inputs contract complete live : Bool) :=
  if rawReusable certified inputs contract complete live then next else old

theorem raw_reject_preserves {α : Type} (old next : α) (a b c d e : Bool)
    (reject : a = false ∨ b = false ∨ c = false ∨ d = false ∨ e = false) :
    rawPublish old next a b c d e = old := by
  rcases reject with h|h|h|h|h <;> simp [rawPublish, rawReusable, h]

theorem raw_budget_preserved (used bytes limit : Nat) (ok : rawAdmit used bytes limit = true) :
    0 < bytes ∧ used + bytes ≤ limit := by simpa [rawAdmit] using ok

theorem raw_two_leases (used a b limit : Nat)
    (first : rawAdmit used a limit = true) (second : rawAdmit (used+a) b limit = true) :
    used + a + b ≤ limit ∧ 0 < a ∧ 0 < b :=
  ⟨(raw_budget_preserved _ _ _ second).2, (raw_budget_preserved _ _ _ first).1,
    (raw_budget_preserved _ _ _ second).1⟩

theorem raw_prefix_bounded (index cut : Nat) (full : Bool) :
    rawPrefix index cut full = true ↔ full = true ∧ index < cut := by simp [rawPrefix]

theorem raw_halo_disjoint (top bottom first after halo x : Int)
    (ok : rawCovered top bottom first after halo = true)
    (row : top - halo ≤ x ∧ x < bottom + halo) :
    ¬ (first ≤ x ∧ x < after) := by
  simp [rawCovered] at ok
  omega

theorem raw_tile_unchanged {α : Type} (old next : Int → α)
    (top bottom first after halo : Int) (ok : rawCovered top bottom first after halo = true)
    (locality : ∀ x, ¬ (first ≤ x ∧ x < after) → old x = next x) :
    ∀ x, top - halo ≤ x ∧ x < bottom + halo → old x = next x := by
  intro x hx
  exact locality x (raw_halo_disjoint _ _ _ _ _ _ ok hx)

-- Reuse any two independent deterministic stages with a changing branch in
-- between. This law requires no associativity or distributivity of blending.
theorem raw_ordered_branches {α β : Type} (combine : α → α → α) (a b : β → α)
    (x y x' y' : β) (moving : α) (sameA : x = x') (sameB : y = y') :
    combine (combine (a x) moving) (b y) = combine (combine (a x') moving) (b y') := by
  rw [sameA, sameB]

theorem raw_effect_suffix {α : Type} (stages : List (α → α)) (old input : α)
    (same : old = input) :
    stages.foldl (fun v f => f v) old = stages.foldl (fun v f => f v) input := by rw [same]

theorem raw_child_time {α : Type} (child : Nat → α) (parent : Nat → α → α)
    (time saved first after : Nat) (fixed : constantSpan child first after)
    (offset : Nat → Nat) (prev : first ≤ saved ∧ saved < after)
    (mapped : first ≤ offset time ∧ offset time < after) :
    parent time (child saved) = parent time (child (offset time)) := by
  rw [fixed saved prev.1 prev.2, fixed (offset time) mapped.1 mapped.2]

theorem raw_history_order {α β : Type} (step : α → β → α) (a b : List β) (x y : α)
    (samples : a = b) (seed : x = y) :
    a.foldl step x = b.foldl step y := by rw [samples, seed]
end ReaMier

namespace ReaMier
-- Keys here stand for complete dependency values, not abbreviated hashes.
-- A request can see an entry computed for an older revision. It is usable
-- only when the branch's inputs and render contract remain identical.
structure RawRequest (Key Pixel : Type) where
  inputs : Key
  storedInputs : Key
  contract : Nat
  storedContract : Nat
  compute : Key → Nat → Pixel
  stored : Pixel
  certified : Bool
  complete : Bool
  live : Bool
  -- A completed certified producer must preserve its exact working pixels.
  lossless : certified = true → complete = true → stored = compute storedInputs storedContract

def rawResolve {Key Pixel : Type} [DecidableEq Key] (r : RawRequest Key Pixel) :=
  if rawReusable r.certified (decide (r.inputs = r.storedInputs))
      (decide (r.contract = r.storedContract)) r.complete r.live then
    r.stored
  else r.compute r.inputs r.contract

theorem raw_resolve_exact {Key Pixel : Type} [DecidableEq Key] (r : RawRequest Key Pixel) :
    rawResolve r = r.compute r.inputs r.contract := by
  unfold rawResolve
  split
  · rename_i hit
    obtain ⟨cert, inputs, contract, done, _⟩ := (raw_hit_exact _ _ _ _ _).mp hit
    rw [of_decide_eq_true inputs, of_decide_eq_true contract, r.lossless cert done]
  · rfl

-- The proof allows arbitrary mixtures of stale entries, misses, fresh
-- branches and repeated subgraphs, in the original compositing order.
theorem raw_graph_exact {Key Pixel : Type} [DecidableEq Key]
    (combine : Pixel → Pixel → Pixel) (requests : List (RawRequest Key Pixel)) (base : Pixel) :
    requests.foldl (fun acc r => combine acc (rawResolve r)) base =
    requests.foldl (fun acc r => combine acc (r.compute r.inputs r.contract)) base := by
  induction requests generalizing base with
  | nil => rfl
  | cons r rest ih =>
    rw [List.foldl_cons, List.foldl_cons, raw_resolve_exact r]
    exact ih _

theorem raw_cache_independent {Key Pixel : Type} [DecidableEq Key]
    (a b : RawRequest Key Pixel) (sameCompute : a.compute = b.compute)
    (sameInputs : a.inputs = b.inputs) (sameContract : a.contract = b.contract) :
    rawResolve a = rawResolve b := by
  rw [raw_resolve_exact, raw_resolve_exact, sameCompute, sameInputs, sameContract]
end ReaMier

namespace ReaMier

-- Resolution is local to the viewer. Auto uses the largest factor whose
-- sampled image still covers the projected extent. Empty views fail to Full.
def previewScale (requested source drawn : Nat) : Nat :=
  if requested = 0 then
    if drawn = 0 then 1 else max 1 (min 4 (source / drawn))
  else if requested ≤ 4 then requested else 1

def viewerExtent (n d : Nat) := (n + d - 1) / d
def backdrop (enabled : Bool) (x y : Nat) : Nat :=
  if enabled then if (x / 8 + y / 8) % 2 = 0 then 96 else 144 else 0
def overGrid (p a bg : Nat) := min 255 (p + ((255 - a) * bg + 127) / 255)
def idleBackoff (elapsed : Nat) := max 4000000 (min 50000000 (elapsed / 4))

theorem preview_scale_bounds (r s d : Nat) :
    1 ≤ previewScale r s d ∧ previewScale r s d ≤ 4 := by
  unfold previewScale
  split <;> split <;> omega
theorem preview_full_exact (s d : Nat) : previewScale 1 s d = 1 ∧ viewerExtent s 1 = s := by
  simp [previewScale, viewerExtent]
theorem grid_off (x y : Nat) : backdrop false x y = 0 := rfl
theorem grid_transparent (b : Nat) (h : b ≤ 255) : overGrid 0 0 b = b := by
  simp only [overGrid, Nat.sub_zero, Nat.zero_add]
  omega
theorem grid_opaque (p bg : Nat) (h : p ≤ 255) : overGrid p 255 bg = p := by
  simp [overGrid, Nat.min_eq_right h]
theorem grid_bounded (p a b : Nat) : overGrid p a b ≤ 255 := Nat.min_le_left _ _
theorem idle_backoff_bounds (n : Nat) :
    4000000 ≤ idleBackoff n ∧ idleBackoff n ≤ 50000000 := by unfold idleBackoff; omega

-- Idle work has a single admission slot. Quiet time is insufficient if
-- transport is active, a foreground request is pending or a resource is busy.
def idleAdmit (stopped quiet foregroundFree cpu gpu budget inRange : Bool) :=
  stopped && quiet && foregroundFree && cpu && gpu && budget && inRange

-- The private idle workers must not enlist foreground row or codec workers.
-- Zero is a valid decoder setting meaning automatic thread selection.
def idleThreads (background : Bool) (ordinary : Nat) : Nat :=
  if background then 1 else ordinary

theorem idle_threads_serial (n : Nat) : idleThreads true n = 1 := rfl
theorem idle_threads_preserve (n : Nat) : idleThreads false n = n := rfl

def idlePublish (current unchanged complete budget uninterrupted : Bool) :=
  current && unchanged && complete && budget && uninterrupted

def idleHit (exactTime sameDisplay complete current : Bool) :=
  exactTime && sameDisplay && complete && current

-- Each pass covers a half-open range. The caller visits the selected pass
-- first, then the cursor neighbourhood, skipping entries already resident.
def idleTarget (first after cursor : Int) (offset : Nat) : Int :=
  let start := if first ≤ cursor ∧ cursor < after then cursor else first
  if first < 0 ∨ after - first ≤ (offset : Int) then -1
  else if (offset : Int) < after - start then start + offset
  else first + ((offset : Int) - (after - start))

def idleCommit {α : Type} (old proposed : α)
    (current unchanged complete budget uninterrupted : Bool) : α :=
  if idlePublish current unchanged complete budget uninterrupted then proposed else old

theorem idle_admit_exact (a b c d e f g : Bool) :
    idleAdmit a b c d e f g = true ↔
    a = true ∧ b = true ∧ c = true ∧ d = true ∧ e = true ∧ f = true ∧ g = true := by
  simp [idleAdmit, and_assoc]

theorem idle_foreground_first (a b d e f g : Bool) :
    idleAdmit a b false d e f g = false := by simp [idleAdmit]

theorem idle_transport_first (b c d e f g : Bool) :
    idleAdmit false b c d e f g = false := rfl

theorem idle_publish_exact (a b c d e : Bool) :
    idlePublish a b c d e = true ↔
    a = true ∧ b = true ∧ c = true ∧ d = true ∧ e = true := by
  simp [idlePublish, and_assoc]

theorem idle_reject_preserves {α : Type} (old proposed : α) (a b c d e : Bool)
    (h : a = false ∨ b = false ∨ c = false ∨ d = false ∨ e = false) :
    idleCommit old proposed a b c d e = old := by
  rcases h with h|h|h|h|h <;> simp [idleCommit, idlePublish, h]

theorem idle_hit_exact (a b c d : Bool) :
    idleHit a b c d = true ↔ a = true ∧ b = true ∧ c = true ∧ d = true := by
  simp [idleHit, and_assoc]

theorem idle_target_inside (a b c : Int) (i : Nat)
    (h : idleTarget a b c i ≠ -1) :
    0 ≤ a ∧ a ≤ idleTarget a b c i ∧ idleTarget a b c i < b := by
  simp only [idleTarget] at *
  omega

theorem idle_target_end (a b c : Int) (i : Nat)
    (h : b - a ≤ (i : Int)) : idleTarget a b c i = -1 := by
  simp [idleTarget, h]

theorem idle_target_cursor (a b c : Int) (ha : 0 ≤ a) (hc : a ≤ c) (hb : c < b) :
    idleTarget a b c 0 = c := by
  simp only [idleTarget]
  omega

theorem idle_target_outside (a b c : Int) (ha : 0 ≤ a) (hb : a < b)
    (hc : c < a ∨ b ≤ c) : idleTarget a b c 0 = a := by
  simp only [idleTarget]
  omega

theorem idle_target_unique (a b c : Int) (i j : Nat)
    (live : idleTarget a b c i ≠ -1)
    (same : idleTarget a b c i = idleTarget a b c j) : i = j := by
  simp only [idleTarget] at *
  omega

-- Every requested frame is reachable in at most one pass, even when
-- starting midway through a selection.
theorem idle_target_coverage (a b c frame : Int)
    (ha : 0 ≤ a) (hf : a ≤ frame) (hb : frame < b) :
    ∃ i : Nat, (i : Int) < b - a ∧ idleTarget a b c i = frame := by
  let start := if a ≤ c ∧ c < b then c else a
  refine ⟨(if start ≤ frame then frame - start else b - start + (frame - a)).toNat, ?_⟩
  simp only [idleTarget, start]
  omega

-- A stored image is lossless for its own time and display contract. A
-- rejected read uses the foreground renderer, never the mismatching image.
theorem idle_pixel_equivalence {Time Display Pixel : Type}
    [DecidableEq Time] [DecidableEq Display] (draw : Time → Display → Pixel)
    (atTime storedTime : Time) (view storedView : Display) (image : Pixel)
    (complete current : Bool)
    (lossless : complete = true → image = draw storedTime storedView) :
    (if idleHit (decide (atTime = storedTime)) (decide (view = storedView)) complete current
      then image else draw atTime view) = draw atTime view := by
  split
  · rename_i hit
    obtain ⟨time, display, done, _⟩ := (idle_hit_exact _ _ _ _).mp hit
    rw [of_decide_eq_true time, of_decide_eq_true display, lossless done]
  · rfl

-- Carry an image across a local edit only if its entire held interval
-- is disjoint from the certified dirty interval. Empty bounds fail closed.
def idleUntouched (first after dirtyFirst dirtyAfter : Int) :=
  decide (0 ≤ first ∧ first < after ∧ 0 ≤ dirtyFirst ∧ dirtyFirst < dirtyAfter ∧
    (after ≤ dirtyFirst ∨ dirtyAfter ≤ first))

theorem idle_untouched_disjoint (a b c d frame : Int)
    (kept : idleUntouched a b c d = true) (inside : a ≤ frame ∧ frame < b) :
    frame < c ∨ d ≤ frame := by
  simp [idleUntouched] at kept
  omega

theorem idle_untouched_invalid (a b c d : Int)
    (bad : a < 0 ∨ b ≤ a ∨ c < 0 ∨ d ≤ c) :
    idleUntouched a b c d = false := by
  simp [idleUntouched]
  omega

-- Successful native handoffs are the only events in the playback meter.
-- The first frame after a seek has no predecessor in its time domain.
def viewerMeterDelta (playing presented continuous : Bool) (step : Nat) : Nat × Nat :=
  if !playing || !presented then (0, 0)
  else if !continuous then (1, 0)
  else if step == 0 then (0, 0)
  else (1, step - 1)

theorem viewer_meter_stopped (p c : Bool) (n : Nat) :
    viewerMeterDelta false p c n = (0, 0) := by simp [viewerMeterDelta]
theorem viewer_meter_rejected (p c : Bool) (n : Nat) :
    viewerMeterDelta p false c n = (0, 0) := by simp [viewerMeterDelta]
theorem viewer_meter_seek (n : Nat) :
    viewerMeterDelta true true false n = (1, 0) := by simp [viewerMeterDelta]
theorem viewer_meter_repeat :
    viewerMeterDelta true true true 0 = (0, 0) := by rfl
theorem viewer_meter_gap (n : Nat) :
    viewerMeterDelta true true true (n + 1) = (1, n) := by simp [viewerMeterDelta]

-- A transport sample is a short permission to advance the display clock.
-- Reject future samples as well as an expired or cancelled permission.
def transportLive (current playing unchanged : Bool) (now sampled horizon : Nat) :=
  current && playing && unchanged && decide (sampled ≤ now ∧ now - sampled < horizon)

theorem transport_live_exact (c p u : Bool) (t s h : Nat) :
    transportLive c p u t s h = true ↔
      c = true ∧ p = true ∧ u = true ∧ s ≤ t ∧ t < s + h := by
  simp [transportLive, and_assoc]
  omega

theorem transport_interrupted (c p u : Bool) (t s h : Nat)
    (stop : c = false ∨ p = false ∨ u = false) :
    transportLive c p u t s h = false := by
  rcases stop with stop|stop|stop <;> simp [transportLive, stop]

theorem transport_expired (c p u : Bool) (t s h : Nat) (expired : s + h ≤ t) :
    transportLive c p u t s h = false := by
  have late : ¬ (s ≤ t ∧ t - s < h) := by omega
  simp [transportLive, late]

-- Ordinary transport can resume at any frame of a half-open interval.
-- Derive the next sample from elapsed slots even when UI polls are irregular.
def transportAdvance (first after frame : Int) (steps : Nat) : Int :=
  if 0 ≤ first ∧ first ≤ frame ∧ frame < after then
    first + ↑(((frame - first).toNat + steps) % (after - first).toNat)
  else -1

theorem transport_invalid (a b f : Int) (n : Nat)
    (bad : a < 0 ∨ f < a ∨ b ≤ f) :
    transportAdvance a b f n = -1 := by
  unfold transportAdvance
  split <;> omega

theorem transport_inside (a b f : Int) (n : Nat) (ok : 0 ≤ a ∧ a ≤ f ∧ f < b) :
    a ≤ transportAdvance a b f n ∧ transportAdvance a b f n < b := by
  simp only [transportAdvance, if_pos ok]
  have := Nat.mod_lt ((f - a).toNat + n) (show 0 < (b - a).toNat by omega)
  omega

theorem transport_consecutive (a b f : Int) (n : Nat)
    (ok : 0 ≤ a ∧ a ≤ f ∧ f + ↑n < b) :
    transportAdvance a b f n = f + ↑n := by
  rw [transportAdvance, if_pos (by omega), Nat.mod_eq_of_lt (by omega)]
  omega

theorem transport_wrap (a b : Int) (ok : 0 ≤ a ∧ a < b) :
    transportAdvance a b (b - 1) 1 = a := by
  rw [transportAdvance, if_pos (by omega),
      show (b - 1 - a).toNat + 1 = (b - a).toNat by omega, Nat.mod_self]
  simp

theorem transport_period (a b f : Int) (n : Nat) :
    transportAdvance a b f (n + (b - a).toNat) = transportAdvance a b f n := by
  simp only [transportAdvance, ← Nat.add_assoc, Nat.add_mod_right]

-- The UI may observe a submission only after a wrap or seek. A successful
-- API handoff and a display scanout are separate observations.
def transportPresented (direct cpu : Bool) := direct || cpu

theorem transport_handoff (direct cpu : Bool) :
    transportPresented direct cpu = true ↔ direct = true ∨ cpu = true := by
  simp [transportPresented]

theorem transport_direct (cpu : Bool) : transportPresented true cpu = true := rfl

-- The host can report "playing" before its audio clock starts moving.
-- Show the initial frame once and wait for motion before advancing.
def transportCanIssue (moving : Bool) (sequence : Nat) :=
  decide (1 ≤ sequence) && (decide (sequence = 1) || moving)

theorem transport_start_first (moving : Bool) : transportCanIssue moving 1 = true := rfl

theorem transport_start_wait (n : Nat) : transportCanIssue false n = true ↔ n = 1 := by
  simp [transportCanIssue]
  omega

theorem transport_start_moving (n : Nat) : transportCanIssue true n = true ↔ 1 ≤ n := by
  simp [transportCanIssue]

-- Neighbouring refresh slots straddle the ideal audio-derived submission
-- time. Zero asks the worker to use ordinary pacing instead of a bad grid.
abbrev slotGrid (desired earlier refresh : Nat) :=
  0 < earlier ∧ earlier ≤ desired ∧ desired < earlier + refresh ∧ earlier + refresh ≤ maxSignal

-- A small change in the audio estimate must not flip a regular cadence
-- across the midpoint. Keep the predicted slot within 3/4 of a refresh.
abbrev slotStable (desired earlier refresh predicted : Nat) :=
  (predicted = earlier ∨ predicted = earlier + refresh) ∧
  4 * desired ≤ 4 * predicted + 3 * refresh ∧ 4 * predicted ≤ 4 * desired + 3 * refresh

def chooseSlot (desired earlier refresh predicted : Nat) : Nat :=
  if slotGrid desired earlier refresh then
    if slotStable desired earlier refresh predicted then predicted
    else if 2 * desired ≤ 2 * earlier + refresh then earlier else earlier + refresh
  else 0

theorem slot_invalid (d e r p : Nat) (bad : ¬slotGrid d e r) :
    chooseSlot d e r p = 0 := by simp [chooseSlot, bad]

theorem slot_inside (d e r p : Nat) (ok : slotGrid d e r) :
    (chooseSlot d e r p = e ∨ chooseSlot d e r p = e + r) ∧
    0 < chooseSlot d e r p ∧ chooseSlot d e r p ≤ maxSignal := by
  simp only [chooseSlot, if_pos ok]
  unfold slotGrid at ok
  unfold slotStable
  split <;> first | omega | split <;> omega

theorem slot_bounded (d e r p : Nat) (ok : slotGrid d e r) :
    4 * chooseSlot d e r p ≤ 4 * d + 3 * r ∧ 4 * d ≤ 4 * chooseSlot d e r p + 3 * r := by
  simp only [chooseSlot, if_pos ok]
  unfold slotGrid at ok
  unfold slotStable
  split <;> first | omega | split <;> omega

-- The slot is floor(refresh / 2) ns after the previous vblank, so the
-- next one follows it by the complementary half, including for odd periods.
def toVblank (r : Nat) : Nat := r - r / 2

theorem handoff_complement (r : Nat) : r / 2 + toVblank r = r := by
  unfold toVblank
  omega

def handoffTarget (align : Bool) (due refresh : Nat) : Nat :=
  if refresh < 3000000 ∨ 25000000 < refresh then 0
  else if align then due - toVblank refresh
  else if due + refresh / 2 ≤ maxSignal then due + refresh / 2 else 0

theorem handoff_target_invalid (a : Bool) (d r : Nat) (bad : r < 3000000 ∨ 25000000 < r) :
    handoffTarget a d r = 0 := by simp [handoffTarget, bad]

theorem handoff_target_underflow (d r : Nat) (small : d ≤ toVblank r) :
    handoffTarget true d r = 0 := by simp [handoffTarget, Nat.sub_eq_zero_of_le small]

theorem handoff_target_overflow (d r : Nat) (large : maxSignal < d + r / 2) :
    handoffTarget false d r = 0 := by simp [handoffTarget, Nat.not_le.mpr large]

theorem handoff_vblank_bounded (d e r p : Nat) (grid : slotGrid (handoffTarget true d r) e r) :
    4 * (chooseSlot (handoffTarget true d r) e r p + toVblank r) ≤ 4 * d + 3 * r ∧
    4 * d ≤ 4 * (chooseSlot (handoffTarget true d r) e r p + toVblank r) + 3 * r := by
  have h := slot_bounded _ _ _ p grid
  have pos : 0 < handoffTarget true d r := Nat.lt_of_lt_of_le grid.1 grid.2.1
  have back : handoffTarget true d r + toVblank r = d := by
    have valid : ¬(r < 3000000 ∨ 25000000 < r) :=
      fun bad => (Nat.ne_of_gt pos) (handoff_target_invalid true d r bad)
    simp [handoffTarget, valid] at pos ⊢
    omega
  omega

theorem slot_keeps_phase (d e r p : Nat) (ok : slotGrid d e r) (stable : slotStable d e r p) :
    chooseSlot d e r p = p := by simp only [chooseSlot, if_pos ok, if_pos stable]

theorem slot_resync (d e r p : Nat) (ok : slotGrid d e r) (changed : ¬slotStable d e r p) :
    chooseSlot d e r p = if d - e ≤ e + r - d then e else e + r := by
  simp only [chooseSlot, if_pos ok, if_neg changed]
  unfold slotGrid at ok
  split <;> first | omega | split <;> omega

-- The last audio observation authorizes only slots up to its deadline.
-- Zero requests the ordinary, unsnapped due time before preparing the frame.
def eligibleSlot (slot deadline : Nat) : Nat :=
  if slot ≤ deadline then slot else 0

theorem slot_fallback (s d : Nat) :
    eligibleSlot s d = 0 ↔ s = 0 ∨ d < s := by
  unfold eligibleSlot
  split <;> omega

theorem slot_keeps_authorized (s d : Nat) (ok : s ≤ d) :
    eligibleSlot s d = s := by simp [eligibleSlot, ok]

theorem slot_within_deadline (s d : Nat) : eligibleSlot s d ≤ d := by
  unfold eligibleSlot
  split <;> omega

-- Revalidate after waiting. A cancelled edit, a stop or an expired audio
-- observation cannot authorize the queued image.
def transportCanPresent (current playing : Bool) (now target deadline : Nat) :=
  current && playing && decide (0 < target ∧ target ≤ now ∧ now ≤ deadline)

theorem slot_present_exact (c p : Bool) (n t d : Nat) :
    transportCanPresent c p n t d = true ↔
    c = true ∧ p = true ∧ 0 < t ∧ t ≤ n ∧ n ≤ d := by
  simp [transportCanPresent, and_assoc]

theorem slot_invalidated (c p : Bool) (n t d : Nat)
    (stop : c = false ∨ p = false ∨ d < n ∨ n < t ∨ t = 0) :
    transportCanPresent c p n t d = false := by
  apply Bool.eq_false_iff.mpr
  intro yes
  have ok := (slot_present_exact c p n t d).mp yes
  rcases stop with h|h|h|h|h <;> simp [h] at ok <;> omega

end ReaMier

namespace ReaMier
-- UI preferences never enter project data or frame coordinates.
def uiChoice (previous requested : Nat) : Nat :=
  if 75 ≤ requested ∧ requested ≤ 200 then requested else previous

def uiPercent (device custom : Nat) : Nat :=
  min 400 (max 75 ((min 400 device * uiChoice 100 custom + 50) / 100))

theorem ui_choice_valid (p n : Nat) (h : 75 ≤ n ∧ n ≤ 200) : uiChoice p n = n := by
  simp [uiChoice, h]
theorem ui_choice_invalid (p n : Nat) (h : n < 75 ∨ n > 200) : uiChoice p n = p := by
  unfold uiChoice
  split <;> omega
theorem ui_scale_bounded (d n : Nat) : 75 ≤ uiPercent d n ∧ uiPercent d n ≤ 400 := by
  unfold uiPercent
  omega
theorem ui_scale_default (d : Nat) (h : 100 ≤ d ∧ d ≤ 400) : uiPercent d 100 = d := by
  simp [uiPercent, uiChoice, Nat.min_eq_right h.2]
  omega

-- A native ruler may be hidden or almost collapsed. Keep at least 3/4
-- of its height clear for REAPER. A zero width/height removes the strip.
def rulerHeight (height percent : Nat) := min (height / 4) ((4 * percent + 50) / 100)
theorem ruler_height_bound (height percent : Nat) :
    4 * rulerHeight height percent ≤ height := by
  unfold rulerHeight
  omega
theorem ruler_hidden (percent : Nat) : rulerHeight 0 percent = 0 := by
  simp [rulerHeight]

def rulerReusable (active sameView sameProject sameRevision : Bool) :=
  active && sameView && sameProject && sameRevision
theorem ruler_stale (a v p r : Bool) (stale : v = false ∨ p = false ∨ r = false) :
    rulerReusable a v p r = false := by
  rcases stale with h|h|h <;> simp [rulerReusable, h]
theorem ruler_disabled (v p r : Bool) : rulerReusable false v p r = false := by
  simp [rulerReusable]
end ReaMier

namespace ReaMier
-- A completed manual loop may move into ordinary playback between timer
-- ticks. Only read the published inventory when the matching bank is free.
def rulerRecover (active acquired sameEpoch current : Bool) :=
  active && acquired && sameEpoch && current
theorem ruler_recover_busy (a e c : Bool) : rulerRecover a false e c = false := by
  simp [rulerRecover]
theorem ruler_recover_stale (a b : Bool) : rulerRecover a b false true = false := by
  simp [rulerRecover]
theorem ruler_recover_exact (a b e c : Bool) :
    rulerRecover a b e c = true ↔ a ∧ b ∧ e ∧ c := by simp [rulerRecover, and_assoc]
end ReaMier

namespace ReaMier
-- Idle work may use disk only under an unexpired idle permit. The
-- authority to publish bytes is checked again after I/O and decoding.
def diskPermit (idle current healthy known : Bool) := idle && current && healthy && known
def diskAdmit (current sameKey valid complete : Bool) :=
  current && sameKey && valid && complete
def diskOutcome (old next : Nat) (current sameKey valid complete : Bool) :=
  if diskAdmit current sameKey valid complete then next else old
theorem disk_permit_exact (i c h k : Bool) :
    diskPermit i c h k = true ↔ i ∧ c ∧ h ∧ k := by simp [diskPermit, and_assoc]
theorem disk_foreground (c h k : Bool) : diskPermit false c h k = false := by
  simp [diskPermit]
theorem disk_reuse_exact (c k v a : Bool) :
    diskAdmit c k v a = true ↔ c ∧ k ∧ v ∧ a := by simp [diskAdmit, and_assoc]
theorem disk_rejected_preserves (old next : Nat) (c k v a : Bool)
    (reject : c = false ∨ k = false ∨ v = false ∨ a = false) :
    diskOutcome old next c k v a = old := by
  rcases reject with h|h|h|h <;> simp [diskOutcome, diskAdmit, h]
theorem disk_hit_restores (old next : Nat) :
    diskOutcome old next true true true true = next := by simp [diskOutcome, diskAdmit]

-- The budget covers the complete file including its format header.
def diskFits (used bytes budget : Nat) := decide (0 < bytes ∧ used + bytes ≤ budget)
theorem disk_capacity (u n b : Nat) (ok : diskFits u n b = true) : u + n ≤ b := by
  simp [diskFits] at ok
  exact ok.2
theorem disk_disabled (u n : Nat) : diskFits u n 0 = false := by
  simp [diskFits] <;> omega
def diskDash (thickness remaining : Nat) := min remaining (max 1 thickness)
theorem disk_dash_bounded (t r : Nat) : diskDash t r ≤ r := by
  unfold diskDash
  omega
theorem disk_dash_visible (t r : Nat) (valid : 0 < r) : 0 < diskDash t r := by
  unfold diskDash
  omega
end ReaMier

namespace ReaMier
-- Legacy installations keep saved settings. New disk budgets are independent of RAM.
def diskAutoMiB (saved _totalKiB : Nat) :=
  if saved > 0 then saved else 1024
theorem disk_install_independent (k n : Nat) : diskAutoMiB 0 k = diskAutoMiB 0 n := rfl
theorem disk_install_preserved (saved k : Nat) (ok : 0 < saved) :
    diskAutoMiB saved k = saved := by simp [diskAutoMiB, ok]
theorem disk_install_unknown : diskAutoMiB 0 0 = 1024 := by decide

-- Only legacy numeric MiB shares the Viewer allowance with the session archive.
def diskBudget (auto : Bool) (viewer installed manual : Nat) :=
  if auto then installed else if manual > 0 then manual else viewer / 2
theorem disk_budget_shared (v i : Nat) :
    diskBudget false v i 0 + (v - diskBudget false v i 0) = v := by
  change v / 2 + (v - v / 2) = v
  omega
theorem disk_budget_optout (i : Nat) : diskBudget false 0 i 0 = 0 := by rfl
theorem disk_budget_auto (v i m : Nat) : diskBudget true v i m = i := by rfl
theorem disk_budget_manual (v i m : Nat) (ok : 0 < m) :
    diskBudget false v i m = m := by simp [diskBudget, ok]

-- A malformed edit must not move the cache or change the budget.
def diskEdit (old next : Nat × String) (validLimit validPath : Bool) :=
  if validLimit && validPath then next else old
theorem disk_edit_rollback (old next : Nat × String) (a b : Bool) (bad : ¬a ∨ ¬b) :
    diskEdit old next a b = old := by
  rcases bad with h|h <;> simp [diskEdit, h]
theorem disk_edit_commit (old next : Nat × String) :
    diskEdit old next true true = next := by rfl
end ReaMier

namespace ReaMier
-- A full bank may contain unarchived manual frames even when the timeline
-- has gaps. Cancellation must keep the cursor on the interrupted candidate.
def diskScan (cursor after : Nat) (current : Bool) :=
  if current then max cursor after else cursor
theorem disk_scan_cancel (i j : Nat) : diskScan i j false = i := by simp [diskScan]
theorem disk_scan_progress (i j : Nat) (more : i < j) : diskScan i j true = j := by
  simp [diskScan, Nat.max_eq_right (Nat.le_of_lt more)]
end ReaMier

namespace ReaMier
-- Auto and off both give the Bridge zero bytes. They must still invalidate
-- the previous Viewer configuration when switched in a running session.
def diskSame (a b : Bool) (n m : Nat) := (a == b) && (n == m)
theorem disk_auto_distinct (n : Nat) : diskSame true false n n = false := by
  simp [diskSame]
theorem disk_same_exact (a b : Bool) (n m : Nat) :
    diskSame a b n m = true ↔ a = b ∧ n = m := by simp [diskSame]
end ReaMier

namespace ReaMier
-- The drag worker is a temporary preview owner. Only the REAPER thread
-- may renew it, and obsolete inputs never replace the last visible image.
def scrubEligible (stopped direct sameEditor safe continuous : Bool) :=
  stopped && direct && sameEditor && safe && continuous
def scrubLive (current dragging changed : Bool) (now heartbeat limit : Nat) :=
  current && dragging && changed && decide (heartbeat ≤ now ∧ now < heartbeat + limit)
def scrubCanShow (current dragging sameInput ready : Bool) :=
  current && dragging && sameInput && ready
def scrubImage (old next : Nat) (current dragging sameInput ready : Bool) :=
  if scrubCanShow current dragging sameInput ready then next else old

theorem scrub_eligible_exact (s d e h c : Bool) :
    scrubEligible s d e h c = true ↔ s ∧ d ∧ e ∧ h ∧ c := by
  simp [scrubEligible, and_assoc]
theorem scrub_audio_priority (d e h c : Bool) : scrubEligible false d e h c = false := by
  simp [scrubEligible]
theorem scrub_live_exact (c d m : Bool) (n t l : Nat) :
    scrubLive c d m n t l = true ↔ c ∧ d ∧ m ∧ t ≤ n ∧ n < t + l := by
  simp [scrubLive, and_assoc]
theorem scrub_live_age (c d m : Bool) (n t l : Nat) :
    scrubLive c d m n t l = true ↔ c ∧ d ∧ m ∧ t ≤ n ∧ n - t < l := by
  rw [scrub_live_exact]
  have age : (t ≤ n ∧ n < t + l) ↔ (t ≤ n ∧ n - t < l) := by omega
  rw [age]

theorem scrub_dead_heartbeat (c d m : Bool) (n t l : Nat) (expired : t + l ≤ n) :
    scrubLive c d m n t l = false := by
  simp [scrubLive, Nat.not_lt.mpr expired]
theorem scrub_show_exact (c d s r : Bool) :
    scrubCanShow c d s r = true ↔ c ∧ d ∧ s ∧ r := by
  simp [scrubCanShow, and_assoc]
theorem scrub_preserve_image (old next : Nat) (c d s r : Bool)
    (reject : c = false ∨ d = false ∨ s = false ∨ r = false) :
    scrubImage old next c d s r = old := by
  rcases reject with h|h|h|h <;> simp [scrubImage, scrubCanShow, h]

-- Skip obsolete sampling instants without shifting the cadence by the
-- processing time. The integer clock must not wrap around at its limit.
def scrubNext (now due period : Nat) :=
  if now < due then due else due + period * ((now - due) / period + 1)
def scrubAdvance (now due period : Nat) :=
  if 0 < period ∧ scrubNext now due period ≤ maxSignal then scrubNext now due period else 0
theorem scrub_clock_early (n d p : Nat) (early : n < d) (positive : 0 < p) (fits : d ≤ maxSignal) :
    scrubAdvance n d p = d := by simp [scrubAdvance, scrubNext, early, positive, fits]
theorem scrub_clock_due (n d p : Nat) (late : d ≤ n) (positive : 0 < p) :
    d + p * ((n - d) / p) ≤ n ∧ n < scrubNext n d p ∧ scrubNext n d p ≤ n + p := by
  have := Nat.mod_add_div (n - d) p
  have rem := Nat.mod_lt (n - d) positive
  rw [scrubNext, if_neg (Nat.not_lt.mpr late), Nat.mul_succ]
  omega
-- This remainder form computes the same deadline without a potentially
-- overflowing product, even if more than one period was missed.
theorem scrub_clock_remainder (n d p : Nat) (late : d ≤ n) (positive : 0 < p)
    (fits : n ≤ maxSignal) :
    scrubAdvance n d p =
      let wait := p - (n - d) % p
      if maxSignal - n < wait then 0 else n + wait := by
  have sum := Nat.mod_add_div (n - d) p
  have rem := Nat.mod_lt (n - d) positive
  have next : scrubNext n d p = n + (p - (n - d) % p) := by
    rw [scrubNext, if_neg (Nat.not_lt.mpr late), Nat.mul_succ]
    omega
  rw [scrubAdvance, next]
  dsimp
  split <;> split <;> omega
theorem scrub_clock_valid (n d p : Nat) (ok : scrubAdvance n d p ≠ 0) :
    n < scrubAdvance n d p ∧ scrubAdvance n d p ≤ maxSignal := by
  unfold scrubAdvance at *
  split <;> rename_i h
  · refine ⟨?_, h.2⟩
    by_cases early : n < d
    · simp [scrubNext, early]
    exact (scrub_clock_due n d p (Nat.le_of_not_gt early) h.1).2.1
  · simp [h] at ok
theorem scrub_clock_off (n d : Nat) : scrubAdvance n d 0 = 0 := by simp [scrubAdvance]
theorem scrub_clock_overflow (n d p : Nat) (bad : maxSignal < scrubNext n d p) :
    scrubAdvance n d p = 0 := by simp [scrubAdvance, Nat.not_le.mpr bad]
end ReaMier

namespace ReaMier
-- A moving source is cacheable only when the source timestamp participates
-- in the key. A certified still has no per-frame variation.
def rawExactSource (certified still timeKeyed interactive temporalOrMapped : Bool) :=
  certified && (still || (timeKeyed && (interactive || temporalOrMapped)))
theorem raw_source_exact (c s t i m : Bool) :
    rawExactSource c s t i m = true ↔ c ∧ (s ∨ t ∧ (i ∨ m)) := by simp [rawExactSource]
theorem raw_uncertified_source (s t i m : Bool) :
    rawExactSource false s t i m = false := by simp [rawExactSource]
theorem raw_moving_key (c t i m : Bool) (hit : rawExactSource c false t i m = true) :
    t = true := by
  simp [rawExactSource] at hit
  exact hit.2.1
end ReaMier

namespace ReaMier
def rawDirectInput (interactive ready full storage writable : Bool) :=
  interactive && ready && full && storage && !writable
theorem raw_direct_exact (i r f s w : Bool) :
    rawDirectInput i r f s w = true ↔ i ∧ r ∧ f ∧ s ∧ w = false := by
  simp [rawDirectInput, and_assoc]
theorem raw_direct_no_alias (i r f s : Bool) :
    rawDirectInput i r f s true = false := by simp [rawDirectInput]
theorem raw_direct_completed (i f s w : Bool) :
    rawDirectInput i false f s w = false := by simp [rawDirectInput]
end ReaMier

namespace ReaMier
-- Each authoritative panel sample resets the physical pointer anchor.
-- In the integer model values are expressed in tenths of one unit.
def scrubTenths (base anchor x step lo hi : Int) (ctrl shift : Bool) :=
  let modifier : Int := if ctrl then 1 else if shift then 100 else 10
  max (10 * lo) (min (10 * hi) (10 * base + (x - anchor) * (step * modifier)))
theorem scrub_anchor (b x k l h : Int) (c s : Bool) (low : l ≤ b) (high : b ≤ h) :
    scrubTenths b x x k l h c s = 10 * b := by
  simp [scrubTenths]
  omega
theorem scrub_clamp (b a x k l h : Int) (c s : Bool) (bounds : l ≤ h) :
    10 * l ≤ scrubTenths b a x k l h c s ∧ scrubTenths b a x k l h c s ≤ 10 * h := by
  dsimp [scrubTenths]
  omega
theorem scrub_ctrl_priority (b a x k l h : Int) :
    scrubTenths b a x k l h true true = scrubTenths b a x k l h true false := by rfl
-- A source replacement or a restarted gesture retires the transient copy.
def scrubReuse (sameSource sameDrag active : Bool) := sameSource && sameDrag && active
theorem scrub_reuse_exact (s d a : Bool) : scrubReuse s d a = true ↔ s ∧ d ∧ a := by
  simp [scrubReuse, and_assoc]
theorem scrub_released (s d : Bool) : scrubReuse s d false = false := by simp [scrubReuse]
end ReaMier

namespace ReaMier
-- Only replace queued frames during a drag when the surface supports MAILBOX.
def scrubMailbox (interactive supported : Bool) := interactive && supported
theorem scrub_mailbox_exact (i s : Bool) : scrubMailbox i s = true ↔ i ∧ s := by
  simp [scrubMailbox]
theorem scrub_fifo_playback (s : Bool) : scrubMailbox false s = false := by rfl

-- QPC can refer to the next vblank. A phase modulo one period covers past
-- and future samples and leaves one sixth of a refresh for rendering.
def scrubOrigin (v p : Nat) := (v + (p - p / 6)) % p
theorem scrub_origin_reduced (v p : Nat) :
    scrubOrigin v p = (v % p + (p - p / 6)) % p := by
  rw [Nat.mod_add_mod, scrubOrigin]
theorem scrub_grid_aligned (n v p : Nat) :
    (scrubNext n (scrubOrigin v p) p + p / 6) % p = v % p := by
  have grid : scrubNext n (scrubOrigin v p) p % p = scrubOrigin v p % p := by
    unfold scrubNext
    split
    · rfl
    · rw [Nat.add_mul_mod_self_left]
  rw [← Nat.mod_add_mod, grid, Nat.mod_add_mod, scrubOrigin, Nat.mod_add_mod,
      Nat.add_assoc, Nat.sub_add_cancel (by omega), Nat.add_mod_right]
theorem scrub_grid_bound (n v p : Nat) (pos : 0 < p) :
    n < scrubNext n (scrubOrigin v p) p ∧ scrubNext n (scrubOrigin v p) p ≤ n + p := by
  by_cases early : n < scrubOrigin v p
  · have bound : scrubOrigin v p < p := Nat.mod_lt _ pos
    rw [scrubNext, if_pos early]
    omega
  exact (scrub_clock_due n _ p (Nat.le_of_not_gt early) pos).2

def scrubPhase (now vblank period : Nat) :=
  let next := scrubNext now (scrubOrigin vblank period) period
  if 0 < vblank ∧ vblank ≤ now + 2 * period ∧ now ≤ vblank + 2 * period ∧
      8333333 ≤ period ∧ period ≤ 25000000 ∧ next ≤ maxSignal
  then next else now
theorem scrub_phase_exact (n v p : Nat) :
    n < scrubPhase n v p ↔ 0 < v ∧ n - v + (v - n) ≤ 2 * p ∧
      8333333 ≤ p ∧ p ≤ 25000000 ∧ scrubNext n (scrubOrigin v p) p ≤ maxSignal := by
  dsimp [scrubPhase]
  split
  · rename_i valid
    have future := (scrub_grid_bound n v p (by omega)).1
    omega
  · omega
theorem scrub_phase_valid (n v p : Nat) (wait : n < scrubPhase n v p) :
    scrubPhase n v p = scrubAdvance n (scrubOrigin v p) p ∧ scrubPhase n v p ≤ n + p := by
  dsimp [scrubPhase] at *
  split <;> rename_i h
  · have pos : 0 < p := by omega
    have fits : scrubNext n (scrubOrigin v p) p ≤ maxSignal := by omega
    rw [scrubAdvance, if_pos (And.intro pos fits)]
    exact ⟨rfl,(scrub_grid_bound n v p pos).2⟩
  · simp [h] at wait
theorem scrub_phase_fallback (n v p : Nat) (bad : v = 0 ∨ 2 * p < n - v + (v - n) ∨
    p < 8333333 ∨ 25000000 < p ∨ maxSignal < scrubNext n (scrubOrigin v p) p) :
    scrubPhase n v p = n := by
  dsimp [scrubPhase]
  split <;> omega
end ReaMier

namespace ReaMier
-- A panel update holds an odd stamp. Accept a captured cursor sample only
-- when every anchor field was read under the same completed update.
def scrubStable (before after : Nat) := decide (before = after ∧ before % 2 = 0)
def scrubSampleCursor (capture held fresh stable available : Bool) :=
  capture && held && fresh && stable && available
def scrubSelect (panel cursor : Int) (capture held fresh available : Bool) (before after : Nat) :=
  if scrubSampleCursor capture held fresh (scrubStable before after) available then cursor else panel
theorem scrub_stable_exact (b a : Nat) : scrubStable b a = true ↔ b = a ∧ b % 2 = 0 := by
  simp [scrubStable]
theorem scrub_sample_exact (c h f s v : Bool) :
    scrubSampleCursor c h f s v = true ↔ c ∧ h ∧ f ∧ s ∧ v := by
  simp [scrubSampleCursor, and_assoc]
theorem scrub_cursor_invalid (panel cursor : Int) (c h f v : Bool) (b a : Nat)
    (bad : c = false ∨ h = false ∨ f = false ∨ v = false ∨ b ≠ a ∨ b % 2 ≠ 0) :
    scrubSelect panel cursor c h f v b a = panel := by
  unfold scrubSelect
  split
  · rename_i ok
    rw [scrub_sample_exact, scrub_stable_exact] at ok
    obtain ⟨hc,hh,hf,⟨same,even⟩,hv⟩ := ok
    simp [hc,hh,hf,hv,same] at bad
    exact False.elim (bad (same ▸ even))
  · rfl
theorem scrub_cursor_valid (panel cursor : Int) (b : Nat) (even : b % 2 = 0) :
    scrubSelect panel cursor true true true true b b = cursor := by
  simp [scrubSelect,scrubSampleCursor,scrubStable,even]
end ReaMier

namespace ReaMier
-- Before hashing, the stable effect ID distinguishes spatial cache keys.
-- Fusion keeps its original identity. A nonpositive ID cannot select an effect.
def pipelineCacheId (id : Int) := if 0 < id then id else 0
theorem pipeline_cache_stable (i : Int) (pos : 0 < i) : pipelineCacheId i = i := by
  simp [pipelineCacheId, pos]
theorem pipeline_cache_fusion (i : Int) (nonpos : i ≤ 0) : pipelineCacheId i = 0 := by
  simp [pipelineCacheId, Int.not_lt.mpr nonpos]
theorem pipeline_cache_separate (i : Int) (pos : 0 < i) :
    pipelineCacheId i ≠ pipelineCacheId 0 := by
  rw [pipeline_cache_stable i pos, pipeline_cache_fusion 0 (by decide)]
  omega
theorem pipeline_cache_distinct (i j : Int) (pi : 0 < i) (pj : 0 < j) (different : i ≠ j) :
    pipelineCacheId i ≠ pipelineCacheId j := by
  rw [pipeline_cache_stable i pi, pipeline_cache_stable j pj]
  exact different

-- Only the current request may announce a slow, identified effect.
def pipelineShow (current : Bool) (id : Int) (elapsedMs : Nat) :=
  current && decide (0 < id ∧ 100 ≤ elapsedMs)
def pipelinePermit (stopped quiet free healthy : Bool) :=
  stopped && quiet && free && healthy
def pipelineReusable (identity header checksum : Bool) (bytes : Nat) :=
  identity && header && checksum && decide (32 ≤ bytes ∧ bytes ≤ 16 * 1024 * 1024)
def pipelinePublish (running success occupied : Bool) :=
  running && success && !occupied
-- Model the slot using an opaque handle. Never overwrite a foreground result.
def pipelineInstall (old : Option Nat) (candidate : Nat) (running success : Bool) :=
  if pipelinePublish running success old.isSome then some candidate else old

theorem pipeline_show_exact (c : Bool) (i : Int) (t : Nat) :
    pipelineShow c i t = true ↔ c ∧ 0 < i ∧ 100 ≤ t := by
  simp [pipelineShow]
theorem pipeline_show_stale (i : Int) (t : Nat) : pipelineShow false i t = false := by
  simp [pipelineShow]
theorem pipeline_permit_exact (s q f h : Bool) :
    pipelinePermit s q f h = true ↔ s ∧ q ∧ f ∧ h := by
  simp [pipelinePermit, and_assoc]
theorem pipeline_permit_transport (q f h : Bool) : pipelinePermit false q f h = false := by
  simp [pipelinePermit]
theorem pipeline_reuse_exact (i h c : Bool) (n : Nat) :
    pipelineReusable i h c n = true ↔ i ∧ h ∧ c ∧ 32 ≤ n ∧ n ≤ 16777216 := by
  simp [pipelineReusable, and_assoc]
theorem pipeline_publish_exact (r s o : Bool) :
    pipelinePublish r s o = true ↔ r ∧ s ∧ o = false := by
  simp [pipelinePublish, and_assoc]
theorem pipeline_install_ready (next : Nat) :
    pipelineInstall none next true true = some next := by rfl
theorem pipeline_keep_foreground (old next : Nat) (r s : Bool) :
    pipelineInstall (some old) next r s = some old := by
  simp [pipelineInstall, pipelinePublish]
theorem pipeline_keep_rejected (old : Option Nat) (next : Nat) (r s : Bool)
    (bad : r = false ∨ s = false) : pipelineInstall old next r s = old := by
  rcases bad with h | h <;> simp [pipelineInstall, pipelinePublish, h]
end ReaMier

namespace ReaMier
-- A selection from a native popup is a snapshot. Validate it again after
-- the host's modal loop and after the edit flush. Never select by index.
def nativeDestination (current chosen : Nat) (sameDoc sameFamily live synced : Bool) :=
  if sameDoc && sameFamily && live && synced then chosen else current

theorem native_tab_select (a b : Nat) :
    nativeDestination a b true true true true = b := by rfl
theorem native_tab_preserved (a b : Nat) (d f l s : Bool)
    (bad : d = false ∨ f = false ∨ l = false ∨ s = false) :
    nativeDestination a b d f l s = a := by
  rcases bad with h | h | h | h <;> simp [nativeDestination, h]

-- A tab can be loaded in place. A retired document must lose both its
-- pending navigation destination and its Viewer association.
def keepTabLink (openTab sameDoc sameRoot : Bool) := openTab && sameDoc && sameRoot
theorem tab_link_valid (l d f : Bool) : keepTabLink l d f = true ↔ l ∧ d ∧ f := by
  simp [keepTabLink, and_assoc]
theorem tab_reload_clears_pin (l f : Bool) : keepTabLink l false f = false := by
  simp [keepTabLink]

-- Flush the family being left, even if the newly active tab belongs to
-- another project. Do not run host edits recursively during RPP loads.
def nativeHandoff (changed live hasEditors loading : Bool) :=
  changed && live && hasEditors && !loading
theorem tab_handoff_exact (c l e b : Bool) :
    nativeHandoff c l e b = true ↔ c ∧ l ∧ e ∧ b = false := by
  simp [nativeHandoff, and_assoc]
theorem tab_handoff_loading (c l e : Bool) : nativeHandoff c l e true = false := by
  simp [nativeHandoff]

-- Root sound sources appear as read-only rows until explicitly organized.
def discoverSound (sound file quarter known : Bool) :=
  sound && file && !quarter && !known
theorem sound_discovery_exact (a b c d : Bool) :
    discoverSound a b c d = true ↔ a ∧ b ∧ c = false ∧ d = false := by
  simp [discoverSound, and_assoc]
theorem sound_no_duplicate (a b c : Bool) : discoverSound a b c true = false := by
  simp [discoverSound]

-- No automatic registration while the host is busy. Ambiguous, full and
-- deliberately opted-out configurations retain their original menu.
def toolbarRegister (valid installed optOut idle free : Bool) :=
  valid && !installed && !optOut && idle && free
theorem toolbar_register_exact (a b c d e : Bool) :
    toolbarRegister a b c d e = true ↔ a ∧ b = false ∧ c = false ∧ d ∧ e := by
  simp [toolbarRegister, and_assoc]
theorem toolbar_busy_preserved (a b c e : Bool) : toolbarRegister a b c false e = false := by
  simp [toolbarRegister]
theorem toolbar_keep_custom (a c d e : Bool) : toolbarRegister a true c d e = false := by
  simp [toolbarRegister]

-- 0 = no request, 1..3 = workspace switches, 4 = explicit Show.
-- A workspace transition never changes a user's native toolbar visibility.
def workspaceToolbar (slot state request : Nat) (owned : Bool) :=
  request == 4 && owned && decide (1 ≤ slot ∧ slot ≤ 32) && state == 0
theorem workspace_toolbar_exact (n s m : Nat) (o : Bool) :
    workspaceToolbar n s m o = true ↔ m = 4 ∧ o ∧ (1 ≤ n ∧ n ≤ 32) ∧ s = 0 := by
  simp [workspaceToolbar, and_assoc]
theorem workspace_toolbar_foreign (n s m : Nat) :
    workspaceToolbar n s m false = false := by simp [workspaceToolbar]
theorem workspace_toolbar_stable (n s : Nat) (o : Bool) :
    workspaceToolbar n s 1 o = false ∧ workspaceToolbar n s 2 o = false ∧
    workspaceToolbar n s 3 o = false := by simp [workspaceToolbar]

-- Same native tab height. Reserve room for Root, a comp and paging arrows
-- before budgeting a bounded number of controls. A narrow row has a menu.
def rowPitch (h : Nat) := (5*h+3)/4
def rowButtons (w h : Nat) :=
  if h < 14 ∨ 96 < h ∨ 32768 < w then 0 else
    min 12 (min (w - 8*h) (w/2) / rowPitch h)
theorem row_buttons_bounded (w h : Nat) : rowButtons w h ≤ 12 := by
  unfold rowButtons
  split
  · omega
  · exact Nat.min_le_left _ _
theorem row_buttons_room (w h : Nat) (fits : 8*h ≤ w) :
    8*h + rowButtons w h * rowPitch h ≤ w := by
  unfold rowButtons
  split
  · simp [fits]
  · have remaining := Nat.mul_le_mul_right (rowPitch h)
      (Nat.min_le_right 12 (min (w - 8*h) (w/2) / rowPitch h))
    have bound := Nat.div_mul_le_self (min (w - 8*h) (w/2)) (rowPitch h)
    omega
theorem row_buttons_tight (w h : Nat) (narrow : w ≤ 8*h) : rowButtons w h = 0 := by
  simp [rowButtons, Nat.sub_eq_zero_of_le narrow]

-- The menu keeps the last slot. On a compact row the two preview
-- controls precede Settings. A full row puts Settings next to the menu.
def rowSettings (buttons index : Nat) :=
  decide (4 ≤ buttons ∧ index = if buttons = 12 then 10 else 2)
theorem row_settings_before_menu (n i : Nat) (h : rowSettings n i) : i + 1 < n := by
  simp [rowSettings] at h
  split at h <;> omega
theorem row_settings_available (n : Nat) (h : 4 ≤ n) : ∃ i, rowSettings n i = true := by
  exact ⟨if n = 12 then 10 else 2, by simp [rowSettings, h]⟩
theorem row_settings_unique (n i j : Nat) (a : rowSettings n i) (b : rowSettings n j) :
    i = j := by
  simp [rowSettings] at a b
  exact a.2.trans b.2.symm

-- Revalidate a deferred click and a native popup result, including the
-- current RPP and tab generation. A dismissed or stale request is inert.
def rowAllowed (current generation editing safe chosen : Bool) :=
  current && generation && editing && safe && chosen
theorem row_allowed_exact (a b c d e : Bool) :
    rowAllowed a b c d e = true ↔ a ∧ b ∧ c ∧ d ∧ e := by
  simp [rowAllowed, and_assoc]
theorem row_allowed_stale (a c d e : Bool) : rowAllowed a false c d e = false := by
  simp [rowAllowed]
theorem row_allowed_cancelled (a b c d : Bool) : rowAllowed a b c d false = false := by
  simp [rowAllowed]

-- Opening is implemented with REAPER's toggle actions. Only act on a
-- positively identified preset and a known closed toolbar (state zero).
def nativeToolbar (slot state : Nat) (owned : Bool) :=
  owned && (decide (1 ≤ slot ∧ slot ≤ 32)) && state == 0
theorem native_toolbar_guard (n s : Nat) (o : Bool) :
    nativeToolbar n s o = true ↔ o ∧ (1 ≤ n ∧ n ≤ 32) ∧ s = 0 := by
  simp [nativeToolbar, and_assoc]
theorem native_toolbar_custom (n s : Nat) : nativeToolbar n s false = false := rfl
end ReaMier

namespace ReaMier
def firstFreeToolbar (busy : Nat → Bool) : List Nat → Nat
  | [] => 0
  | slot :: rest => if busy slot then firstFreeToolbar busy rest else slot

theorem toolbar_skips_occupied (busy : Nat → Bool) (slots : List Nat) :
    firstFreeToolbar busy slots = 0 ∨
      (firstFreeToolbar busy slots ∈ slots ∧ busy (firstFreeToolbar busy slots) = false) := by
  induction slots with
  | nil => exact Or.inl rfl
  | cons n rest ih =>
    by_cases h : busy n
    · simp only [firstFreeToolbar, h, ↓reduceIte]
      rcases ih with h0 | ⟨mem, free⟩
      · exact Or.inl h0
      · exact Or.inr ⟨List.mem_cons_of_mem n mem, free⟩
    · simp [firstFreeToolbar, h]

theorem toolbar_full (slots : List Nat) : firstFreeToolbar (fun _ => true) slots = 0 := by
  induction slots with
  | nil => rfl
  | cons n rest ih => exact ih
end ReaMier

namespace ReaMier
-- The host owns the tab strip. Suppress the optional annotation whenever
-- the available patch is occupied, too small, vertical or has no caption.
def mayLabelTab (horizontal room clean named : Bool) :=
  horizontal && room && clean && named
theorem tab_label_safe (h r c n : Bool) : mayLabelTab h r c n = true ↔ h ∧ r ∧ c ∧ n := by
  simp [mayLabelTab, and_assoc]
theorem tab_label_occupied (h r n : Bool) : mayLabelTab h r false n = false := by
  simp [mayLabelTab]
end ReaMier

namespace ReaMier
-- The Project panel alias overrides the first native reference. Generic
-- and empty take names use the same stable short identifier as Project.
def tabName (aliasName takeName fallback : String) :=
  if aliasName != "" then aliasName else
    if takeName == "" || takeName == "Composition" then fallback else takeName
theorem tab_alias_first (a t f : String) (named : a ≠ "") : tabName a t f = a := by
  simp [tabName, named]
theorem tab_take_current (t f : String) (named : t ≠ "") (specific : t ≠ "Composition") :
    tabName "" t f = t := by simp [tabName, named, specific]
theorem tab_take_fallback (f : String) :
    tabName "" "" f = f ∧ tabName "" "Composition" f = f := ⟨rfl,rfl⟩
end ReaMier

namespace ReaMier
-- One RPP is the sole owner of content and history. Navigation stores
-- only a per-scope view. Zero is Root, distinct from no Viewer pin.
structure EditorBook (α β : Type) where
  document : Nat
  history : α
  active : Nat
  views : Nat → β
  pin : Option Nat

def tabAllowed (sameDoc present loading busy : Bool) :=
  sameDoc && present && !loading && !busy

def EditorBook.selectScope (s : EditorBook α β) (id : Nat) (old : β) (ok : Bool) :=
  if ok then { s with active := id, views := fun i => if i == s.active then old else s.views i }
  else s

theorem scope_keeps_rpp_history (s : EditorBook α β) (i : Nat) (x : β) (ok : Bool) :
    (s.selectScope i x ok).document = s.document ∧ (s.selectScope i x ok).history = s.history ∧
    (s.selectScope i x ok).pin = s.pin := by cases ok <;> simp [EditorBook.selectScope]
theorem scope_preserves_other_view (s : EditorBook α β) (i : Nat) (x : β) (ne : i ≠ s.active) :
    (s.selectScope i x true).views i = s.views i := by simp [EditorBook.selectScope,ne]
theorem scope_roundtrip (s : EditorBook α β) (i : Nat) (x y : β) (ne : i ≠ s.active) :
    ((s.selectScope i x true).selectScope s.active y true).views s.active = x := by
  simp [EditorBook.selectScope, Ne.symm ne]
theorem scope_reject (s : EditorBook α β) (i : Nat) (x : β) (d e l b : Bool)
    (bad : d = false ∨ e = false ∨ l = true ∨ b = true) :
    s.selectScope i x (tabAllowed d e l b) = s := by
  rcases bad with h|h|h|h <;> simp [EditorBook.selectScope,tabAllowed,h]

def afterTabClose (current closed parent : Nat) (parentLive : Bool) :=
  if closed != 0 && current == closed then (if parentLive then parent else 0) else current
def afterPinClose (pin : Option Nat) (closed : Nat) :=
  if closed != 0 && pin == some closed then none else pin
theorem root_never_closed (a p : Nat) (l : Bool) (q : Option Nat) :
    afterTabClose a 0 p l = a ∧ afterPinClose q 0 = q := by simp [afterTabClose,afterPinClose]
theorem close_releases_only_target (c : Nat) (ne : c ≠ 0) :
    afterPinClose (some c) c = none ∧ ∀ p, p ≠ c → afterPinClose (some p) c = some p := by
  refine ⟨by simp [afterPinClose,ne], ?_⟩
  intro p h
  simp [afterPinClose,h]
theorem close_missing_parent (c p : Nat) : afterTabClose c c p false = 0 := by
  by_cases h : c = 0 <;> simp [afterTabClose,h]

def viewerScopeDecision (present root sameSnapshot sameOwner : Bool) : Nat :=
  if !present || root then 0 else if sameSnapshot && sameOwner then 1 else 2
theorem scope_cache_pair (a b c d : Bool) : viewerScopeDecision a b c d = 1 ↔ a ∧ b = false ∧ c ∧ d := by
  cases a <;> cases b <;> cases c <;> cases d <;> decide
-- REAPER sizes its project tabs independently of ReaMier panel zoom.
def scopeRow (dpi h : Nat) :=
  if 14 ≤ h ∧ h ≤ 96 then h else (16 * min 400 (max 100 dpi) + 50) / 100
theorem scope_row_bounds (p h : Nat) : 14 ≤ scopeRow p h ∧ scopeRow p h ≤ 96 := by
  unfold scopeRow
  split <;> omega
theorem scope_row_native (p h : Nat) (ok : 14 ≤ h ∧ h ≤ 96) : scopeRow p h = h := by
  simp [scopeRow,ok]

-- Leave room for the keyhole and a distinct shackle at compact heights.
def lockRadius (h : Nat) := (h + 2) / 4
theorem lock_clearance (h : Nat) (ok : 14 ≤ h ∧ h ≤ 96) :
    4 ≤ lockRadius h ∧ lockRadius h + lockRadius h / 2 < h / 2 := by
  unfold lockRadius
  omega

-- Only unmodified Arrange double clicks on a live composition instance
-- are consumed. Recheck project identity and scope before deferred opening.
def compositionClick (plain video safe hit sameScope fresh : Bool) : Bool :=
  plain && video && safe && hit && sameScope && fresh
theorem composition_click_exact (a b c d e f : Bool) :
    compositionClick a b c d e f = true ↔ a ∧ b ∧ c ∧ d ∧ e ∧ f := by
  simp [compositionClick, and_assoc]
theorem composition_click_stale (a b c d e : Bool) :
    compositionClick a b c d e false = false := by simp [compositionClick]

-- Only original video or stills on an eligible, visible item. Pixel bounds are
-- device-scaled once; playback, input and host work preempt new decodes.
def thumbnailVisible (video : Bool) (w h dpi : Nat) : Bool :=
  video && decide (120 * dpi ≤ 100 * w ∧ 54 * dpi ≤ 100 * h)
def thumbnailStart (busy editing live : Bool) : Bool := !busy && !editing && live
-- During ordinary playback only existing cached pixels may be displayed.
-- Recording, an underrun and project loads revoke the playback permit.
def thumbnailReuse (busy playback editing live : Bool) : Bool :=
  busy && playback && !editing && live
theorem thumbnail_reuse_exact (b p e l : Bool) :
    thumbnailReuse b p e l = true ↔ b ∧ p ∧ e = false ∧ l := by
  cases b <;> cases p <;> cases e <;> cases l <;> decide
theorem thumbnail_reuse_no_decode (b p e l : Bool) (ok : thumbnailReuse b p e l = true) :
    thumbnailStart b e l = false := by
  have busy := ((thumbnail_reuse_exact b p e l).mp ok).1
  simp [thumbnailStart, busy]
-- A prefix may be skipped only if even its latest end is out of view.
-- Milliseconds and hundredths of a pixel/second. Scrollbar width changes
-- clipping only; the host's native horizontal zoom determines the pixel.
def thumbnailPixel (ms zoom width : Nat) := min width ((ms * zoom + 50000) / 100000)
theorem thumbnail_client (ms zoom width : Nat) : thumbnailPixel ms zoom width ≤ width :=
  Nat.min_le_left _ _
theorem thumbnail_scrollbar (ms zoom a b : Nat)
    (fit : (ms * zoom + 50000) / 100000 ≤ min a b) :
    thumbnailPixel ms zoom a = thumbnailPixel ms zoom b := by
  unfold thumbnailPixel
  omega
def thumbnailPrefix (previous last : Nat) := max previous last
theorem thumbnail_overlap (previous last left : Nat) (visible : left < previous) :
    left < thumbnailPrefix previous last := by unfold thumbnailPrefix; omega
theorem thumbnail_skip (previous last left : Nat) (skip : thumbnailPrefix previous last ≤ left) :
    previous ≤ left ∧ last ≤ left := by unfold thumbnailPrefix at skip; omega
theorem thumbnail_sound (w h dpi : Nat) : thumbnailVisible false w h dpi = false := by
  simp [thumbnailVisible]
theorem thumbnail_narrow (w h dpi : Nat) (small : 100 * w < 120 * dpi) :
    thumbnailVisible true w h dpi = false := by simp [thumbnailVisible, Nat.not_le.mpr small]
theorem thumbnail_short (w h dpi : Nat) (small : 100 * h < 54 * dpi) :
    thumbnailVisible true w h dpi = false := by simp [thumbnailVisible, Nat.not_le.mpr small]
theorem thumbnail_no_play (e l : Bool) : thumbnailStart true e l = false := by simp [thumbnailStart]
theorem thumbnail_no_edit (b l : Bool) : thumbnailStart b true l = false := by simp [thumbnailStart]
theorem thumbnail_no_stale (b e : Bool) : thumbnailStart b e false = false := by simp [thumbnailStart]

-- Default Main-section bindings. Preserve native Ctrl+Shift+C and leave
-- unrelated actions unbound, including ambiguous command classifications.
def defaultChord (settings precompose : Bool) : Nat × Bool :=
  if settings && !precompose then (75, false)
  else if precompose && !settings then (80, true) else (0, false)

theorem chord_precompose : defaultChord false true = (80,true) := rfl
theorem chord_settings : defaultChord true false = (75,false) := rfl
theorem chord_exclusive (x : Bool) : defaultChord x x = (0,false) := by cases x <;> rfl
theorem chord_reserve_native (a b : Bool) : defaultChord a b ≠ (67,true) := by
  cases a <;> cases b <;> decide

-- REAPER can retain a nonzero RGB payload while the custom bit is clear. The ownership
-- marker may be stale if the user has since recolored the track.
def videoTint (video tagged : Bool) (color red : Nat) : Nat × Bool :=
  if video ∧ color.testBit 24 = false then (red, true)
  else if tagged ∧ color = red then (if video then red else 0, video)
  else (color, false)
theorem video_tint_custom (v t : Bool) (c r : Nat) (custom : c.testBit 24 = true) (other : c ≠ r) :
    videoTint v t c r = (c, false) := by simp [videoTint, custom, other]
theorem video_tint_payload (c r : Nat) (off : c.testBit 24 = false) :
    videoTint true false c r = (r,true) := by simp [videoTint, off]
theorem video_tint_unowned (c r : Nat) :
    videoTint false false c r = (c, false) := by simp [videoTint]
theorem video_tint_default (t : Bool) (r : Nat) : videoTint true t 0 r = (r, true) := by
  simp [videoTint]
theorem video_tint_restore (r : Nat) : videoTint false true r r = (0, false) := by
  simp [videoTint]

-- A failed host query is distinct from valid black.
def tabColor (rgb : Int) (fallback : Nat) :=
  if 0 ≤ rgb ∧ rgb ≤ 16777215 then rgb.toNat else fallback
theorem tab_color_host (rgb : Int) (fallback : Nat) (ok : 0 ≤ rgb ∧ rgb ≤ 16777215) :
    tabColor rgb fallback = rgb.toNat := by simp [tabColor,ok]
theorem tab_color_missing (fallback : Nat) : tabColor (-1) fallback = fallback := by
  simp [tabColor]

-- The panel canvas shares its native sample and missing-value policy with
-- the composition strip. A fixed profile never depends on host colors.
def panelCanvas (mode : AppearanceTheme) (docker : Int) : Nat :=
  match mode with
  | .follow => tabColor docker 0x202327
  | .dark => 0x202327
  | .light => 0xf3f5f8

theorem panel_canvas_native (rgb : Int) (ok : 0 ≤ rgb ∧ rgb ≤ 16777215) :
    panelCanvas .follow rgb = rgb.toNat := tab_color_host rgb 0x202327 ok
theorem panel_canvas_missing : panelCanvas .follow (-1) = panelCanvas .dark 0 := by decide
theorem panel_canvas_fixed (mode : AppearanceTheme) (fixed : mode ≠ .follow) (a b : Int) :
    panelCanvas mode a = panelCanvas mode b := by
  cases mode <;> simp_all [panelCanvas]

-- Index zero denotes Root. The remaining indices address stable IDs in
-- the current project. Removing the moved ID leaves all other IDs in order.
def moveComp (xs : List Nat) (i j : Nat) : List Nat :=
  if ok : i < xs.length ∧ j < xs.length then (xs.eraseIdx i).insertIdx j xs[i] else xs
def moveRow (xs : List Nat) : Nat → Nat → List Nat
  | i+1, j+1 => 0 :: moveComp xs i j
  | _, _ => 0 :: xs
theorem move_root_fixed (xs : List Nat) (i j : Nat) : (moveRow xs i j).head? = some 0 := by
  cases i <;> cases j <;> rfl
theorem move_root_refused (xs : List Nat) (i : Nat) :
    moveRow xs i 0 = 0 :: xs ∧ moveRow xs 0 i = 0 :: xs := by
  cases i <;> exact ⟨rfl,rfl⟩
theorem move_missing (xs : List Nat) (i j : Nat) (bad : xs.length ≤ i ∨ xs.length ≤ j) :
    moveComp xs i j = xs := by
  unfold moveComp
  split <;> first | rfl | omega
theorem move_others_ordered (xs : List Nat) (i j : Nat) (ok : i < xs.length ∧ j < xs.length) :
    (moveComp xs i j).eraseIdx j = xs.eraseIdx i := by
  simp only [moveComp,dif_pos ok,List.eraseIdx_insertIdx]
theorem move_id_at_target (xs : List Nat) (i j : Nat) (ok : i < xs.length ∧ j < xs.length) :
    (moveComp xs i j)[j]? = xs[i]? := by
  simp only [moveComp,dif_pos ok]
  have h : j ≤ (xs.eraseIdx i).length := by rw [List.length_eraseIdx, if_pos ok.1]; omega
  have k : j < ((xs.eraseIdx i).insertIdx j xs[i]).length := by
    rw [List.length_insertIdx_of_le_length h]; omega
  rw [List.getElem?_eq_getElem k, List.getElem_insertIdx_self, List.getElem?_eq_getElem ok.1]

def scopeVisible (root same mixed visible : Bool) :=
  if root then visible && (same || mixed) else same || mixed
theorem scope_hidden_other (r v : Bool) : scopeVisible r false false v = false := by
  cases r <;> cases v <;> rfl
def restoreTransport (playing recording : Bool) := !playing && !recording
theorem scope_no_seek (a : Bool) : restoreTransport true a = false ∧ restoreTransport a true = false := by
  cases a <;> decide
end ReaMier

namespace ReaMier
-- A full native Undo can remove an entire definition or restore an older
-- selection, even after closing its last page. Root is always a valid scope.
def keepScope (root defined : Bool) := root || defined
def keepSelection (same mixed : Bool) := same || mixed
def captureAllowed (loading recording : Bool) := !loading && !recording
def rememberTransport (borrowed seen : Bool) := !borrowed || !seen
theorem undo_keeps_root (a : Bool) : keepScope true a = true ∧ keepScope false a = a := by
  cases a <;> decide
theorem undo_rejects_foreign : keepSelection false false = false := rfl
theorem capture_outside_record (a : Bool) : captureAllowed a true = false ∧ captureAllowed true a = false := by
  cases a <;> decide
theorem playing_view_unchanged : rememberTransport true true = false := rfl

-- An interactive render may change a scalar, a guide or the view transform
-- (pan, zoom or ROI). The host owns the stop/safety decision for every path.
def dragInteractive (stopped direct safe scalar guide navigation : Bool) :=
  stopped && direct && safe && (scalar || guide || navigation)
theorem drag_interactive_exact (s d h a g n : Bool) :
    dragInteractive s d h a g n = true ↔ s ∧ d ∧ h ∧ (a ∨ g ∨ n) := by
  simp [dragInteractive, and_assoc, or_assoc]
theorem drag_yields (s d h a g n : Bool) (bad : s = false ∨ h = false) :
    dragInteractive s d h a g n = false := by
  rcases bad with p | p <;> simp [dragInteractive, p]
theorem drag_navigation (d : Bool) : dragInteractive true d true false false true = d := by
  simp [dragInteractive]

-- The fallback keeps one outstanding request during a gesture. A changed
-- sample replaces the pending position. A new target cannot inherit the old one.
def dragDefer (same busy changed : Bool) := same && busy && changed
def dragQueue (current latest : Nat) (same busy changed : Bool) : Nat × Option Nat :=
  if dragDefer same busy changed then (current, some latest)
  else if same && !changed then (current, none) else (latest, none)
theorem drag_defer_exact (s b c : Bool) : dragDefer s b c = true ↔ s ∧ b ∧ c := by
  simp [dragDefer, and_assoc]
theorem drag_latest_only (a b c : Nat) :
    dragQueue (dragQueue a b true true true).1 c true true true = (a, some c) := rfl
theorem drag_finishes (a b : Nat) : dragQueue a b true false true = (b, none) := rfl
theorem drag_forget_other (a b : Nat) (busy changed : Bool) :
    dragQueue a b false busy changed = (b, none) := rfl

-- 0 = ignore, 1 = transient preview, 2 = one release commit.
def dragGuide (valid held inside cancelled : Bool) : Nat :=
  if valid && inside && !cancelled then (if held then 1 else 2) else 0
def dragSaved (old next : Nat) (valid held inside cancelled : Bool) :=
  if dragGuide valid held inside cancelled = 2 then next else old
theorem drag_preview_exact (v h i c : Bool) :
    dragGuide v h i c = 1 ↔ v ∧ h ∧ i ∧ ¬ c := by
  cases v <;> cases h <;> cases i <;> cases c <;> decide
theorem drag_commit_exact (v h i c : Bool) :
    dragGuide v h i c = 2 ↔ v ∧ ¬ h ∧ i ∧ ¬ c := by
  cases v <;> cases h <;> cases i <;> cases c <;> decide
theorem drag_save_once (a b : Nat) : dragSaved a b true false true false = b := rfl
theorem drag_preserve_edit (a b : Nat) (v h i c : Bool)
    (bad : v = false ∨ h = true ∨ i = false ∨ c = true) : dragSaved a b v h i c = a := by
  unfold dragSaved
  apply if_neg
  rw [drag_commit_exact]
  rcases bad with p | p | p | p <;> simp [p]

-- A view transform changes presentation only. The caller also rejects
-- an absent or invalidated cached image before checking its provenance.
def dragReuseImage (sameSnapshot sameTime changesScene : Bool) :=
  sameSnapshot && sameTime && !changesScene
theorem drag_image_exact (s t c : Bool) :
    dragReuseImage s t c = true ↔ s ∧ t ∧ ¬ c := by
  cases s <;> cases t <;> cases c <;> decide
theorem drag_navigation_reuses : dragReuseImage true true false = true := rfl
theorem drag_edit_redraws (s t : Bool) : dragReuseImage s t true = false := by
  simp [dragReuseImage]
theorem drag_ignores_stale_image (s t c : Bool) (bad : s = false ∨ t = false) :
    dragReuseImage s t c = false := by
  rcases bad with p | p <;> simp [dragReuseImage,p]

-- At pointer-event time a new press supersedes any older queued release.
-- A release arriving after that press remains eligible for its own commit.
def dragAcceptRelease (queued newPress : Bool) := queued && !newPress
theorem drag_release_exact (q p : Bool) :
    dragAcceptRelease q p = true ↔ q ∧ ¬ p := by
  cases q <;> cases p <;> decide
theorem drag_repress_preserves (q : Bool) (old next : Nat) :
    dragSaved old next (dragAcceptRelease q true) false true false = old := by
  apply drag_preserve_edit
  exact Or.inl (by simp [dragAcceptRelease])
theorem drag_release_after_press (old next : Nat) :
    dragSaved old next (dragAcceptRelease true false) false true false = next := rfl

-- While the transport owns time, preview input is subordinate to host
-- safety, foreground ownership and audio health. Rendering a frame never
-- commits a value. A later release must still belong to this edit.
def playInput (playing safe foreground healthy : Bool) :=
  playing && safe && foreground && healthy
theorem play_input_exact (p s f h : Bool) :
    playInput p s f h = true ↔ p ∧ s ∧ f ∧ h := by
  simp [playInput, and_assoc]
theorem play_input_interrupted (p s f h : Bool)
    (bad : s = false ∨ f = false ∨ h = false) : playInput p s f h = false := by
  rcases bad with k | k | k <;> simp [playInput, k]

def playRoute (normal interactive supported safe : Bool) :=
  safe && supported && (normal || interactive)
theorem play_route_exact (n i d s : Bool) :
    playRoute n i d s = true ↔ s ∧ d ∧ (n ∨ i) := by
  simp [playRoute, and_assoc]
theorem play_route_ordinary (d s : Bool) :
    playRoute true false d s = (s && d) := by simp [playRoute]
theorem play_route_gesture : playRoute false true true true = true := rfl
theorem play_route_preempted (n i d : Bool) : playRoute n i d false = false := rfl

-- A temporary effect may not use the unedited frame as a completed
-- composition. Navigation alone leaves the underlying scene unchanged.
def playTransient (editing navigation : Bool) := editing && !navigation
theorem play_transient_exact (e n : Bool) :
    playTransient e n = true ↔ e ∧ ¬ n := by simp [playTransient]
theorem play_navigation_pure (e : Bool) : playTransient e true = false := by
  simp [playTransient]

-- The private scene can only be reused for exactly the same sample.
-- Advancing media or replacing the project requires fresh automation.
def playRetain (sameSource sameTime editing : Bool) :=
  sameSource && sameTime && editing
theorem play_retain_exact (s t e : Bool) :
    playRetain s t e = true ↔ s ∧ t ∧ e := by simp [playRetain, and_assoc]
theorem play_advance_resamples (s e : Bool) : playRetain s false e = false := by
  simp [playRetain]
theorem play_source_replaced (t e : Bool) : playRetain false t e = false := rfl

def playValid (active beganPlaying playing current : Bool) :=
  active && current && (beganPlaying == playing)
theorem play_valid_exact (a b p c : Bool) :
    playValid a b p c = true ↔ a ∧ c ∧ b = p := by simp [playValid, and_assoc]
theorem play_crossing_revokes (a p c : Bool) :
    playValid a (!p) p c = false := by cases p <;> simp [playValid]

-- State here is the latest user edit and its Undo history, not the
-- snapshot captured by the preview. Only a valid release consumes it.
def playRelease (saved next : Nat) (history : List Nat)
    (active beganPlaying playing current held inside cancelled : Bool) :=
  if dragGuide (playValid active beganPlaying playing current) held inside cancelled = 2
  then (next, saved :: history) else (saved, history)
theorem play_release_once (now next : Nat) (history : List Nat) (p : Bool) :
    playRelease now next history true p p true false true false = (next, now :: history) := by
  cases p <;> rfl
theorem play_preserve_edit (now next : Nat) (history : List Nat) (a b p c h i x : Bool)
    (invalid : a = false ∨ b ≠ p ∨ c = false ∨ h = true ∨ i = false ∨ x = true) :
    playRelease now next history a b p c h i x = (now, history) := by
  unfold playRelease
  apply if_neg
  rw [drag_commit_exact, play_valid_exact]
  rcases invalid with k | k | k | k | k | k <;> simp [k]

-- During playback only a point with a known binding on the current
-- foreground transport may be picked. An unarmed viewer keeps its old rule.
def playGuide (active locked playing armed blocked : Bool) :=
  active && !locked && (!playing || armed) && !blocked
theorem play_guide_exact (a l p r b : Bool) :
    playGuide a l p r b = true ↔ a ∧ ¬ l ∧ (¬ p ∨ r) ∧ ¬ b := by
  simp [playGuide, and_assoc]
theorem play_guide_reject_unarmed (a l b : Bool) :
    playGuide a l true false b = false := by simp [playGuide]
theorem play_guide_armed : playGuide true false true true false = true := rfl

-- A native envelope on either axis makes the pair read-only in the
-- Viewer. A release cannot partially change the other coordinate.
def guideEditable (firstFree secondFree : Bool) := firstFree && secondFree
theorem play_guide_editable (a b : Bool) :
    guideEditable a b = true ↔ a ∧ b := by simp [guideEditable]
theorem play_guide_bound_preserves (now next : Nat) (history : List Nat)
    (a b p q c h i x : Bool) (bound : a = false ∨ b = false) :
    playRelease now next history (guideEditable a b) p q c h i x = (now, history) := by
  apply play_preserve_edit
  left
  rcases bound with k | k <;> simp [guideEditable, k]

-- The numeric panel can complete an edit begun while stopped after Play.
-- Edits started during playback expire on Stop, Pause or Record.
def panelFresh (beganPlaying : Bool) (state : Nat) := !beganPlaying || decide (state = 1)
theorem play_panel_started (s : Nat) : panelFresh true s = true ↔ s = 1 := by simp [panelFresh]
theorem play_panel_stopped (s : Nat) : panelFresh false s = true := rfl

def staleGuide (before after changed recording : Bool) :=
  (before != after) || changed || recording
theorem play_panel_guide_valid (p q c r : Bool) :
    staleGuide p q c r = false ↔ p = q ∧ ¬ c ∧ ¬ r := by
  cases p <;> cases q <;> cases c <;> cases r <;> decide
theorem play_panel_guide_preserve (now next : Nat) (history : List Nat) (p q c r : Bool)
    (bad : p ≠ q ∨ c = true ∨ r = true) :
    playRelease now next history true p q (!staleGuide p q c r) false true false = (now, history) := by
  apply play_preserve_edit
  right; right; left
  have stale : staleGuide p q c r = true := by
    rcases bad with h | h | h <;> simp [staleGuide, h]
  simp [stale]

-- Moving sources advance with playback. Exact temporal/remapped keys
-- and still images retain their regular eligibility.
def holdSource (editing playing : Bool) := editing && !playing
theorem play_hold_exact (e p : Bool) : holdSource e p = true ↔ e ∧ ¬ p := by
  simp [holdSource]
theorem play_hold_moving (c e : Bool) :
    rawExactSource c false (holdSource e true) (holdSource e true) false = false := by
  simp [rawExactSource, holdSource]
theorem play_hold_temporal (c e p : Bool) :
    rawExactSource c false true (holdSource e p) true = rawExactSource c false true e true := by
  simp [rawExactSource]
theorem play_hold_still (c e p m : Bool) :
    rawExactSource c true false (holdSource e p) m = rawExactSource c true false e m := by
  simp [rawExactSource]

-- A private GPU output may bypass the host-visible display allocation
-- only when no strip, capture or history consumer still needs its pixels.
def directDisplay (playback packed full retained capture : Bool) :=
  playback && packed && full && !retained && !capture
theorem play_display_exact (p b f r c : Bool) :
    directDisplay p b f r c = true ↔ p ∧ b ∧ f ∧ ¬ r ∧ ¬ c := by
  simp [directDisplay, and_assoc]
theorem play_display_readback (p b f r c : Bool) (consumer : r = true ∨ c = true) :
    directDisplay p b f r c = false := by
  rcases consumer with h | h <;> simp [directDisplay, h]
theorem play_display_strips (p b r c : Bool) :
    directDisplay p b false r c = false := by simp [directDisplay]
theorem play_display_full : directDisplay true true true false false = true := rfl

-- A command batch can stage the SDR source in the private display plane
-- only at the matching extent. No host transport state is read here.
def stagePixels (direct sdr sameSize recording : Bool) := direct && sdr && sameSize && recording
theorem play_stage_exact (d s z r : Bool) :
    stagePixels d s z r = true ↔ d ∧ s ∧ z ∧ r := by simp [stagePixels, and_assoc]
theorem play_stage_closed (d s z : Bool) : stagePixels d s z false = false := by simp [stagePixels]
theorem play_stage_exclusive (p b f r c s z w : Bool)
    (hit : stagePixels (directDisplay p b f r c) s z w = true) :
    p ∧ b ∧ f ∧ ¬ r ∧ ¬ c := by
  exact (play_display_exact p b f r c).mp ((play_stage_exact _ _ _ _).mp hit).1

-- Absolute adjacent and phase errors are in microseconds. This gate
-- applies only after the independent transport age and loop checks.
def clockSample (adjacentOk realtime forward : Bool) (deltaUs phaseUs : Nat) :=
  adjacentOk || (realtime && forward && decide (deltaUs ≤ 60000) && decide (phaseUs ≤ 40000))
theorem play_clock_adjacent (r f : Bool) (d p : Nat) : clockSample true r f d p = true := rfl
theorem play_clock_recovery (r f : Bool) (d p : Nat) :
    clockSample false r f d p = true ↔ r ∧ f ∧ d ≤ 60000 ∧ p ≤ 40000 := by
  simp [clockSample, and_assoc]
theorem play_clock_reject (r f : Bool) (d p : Nat)
    (bad : r = false ∨ f = false ∨ 60000 < d ∨ 40000 < p) :
    clockSample false r f d p = false := by
  apply Bool.eq_false_iff.mpr
  intro ok
  obtain ⟨hr, hf, hd, hp⟩ := (play_clock_recovery r f d p).mp ok
  rcases bad with h | h | h | h
  · simp [h] at hr
  · simp [h] at hf
  · exact Nat.not_le.mpr h hd
  · exact Nat.not_le.mpr h hp
theorem play_clock_jitter :
    clockSample false true true 29000 9000 = true ∧
    clockSample false true true 40000 17000 = true ∧
    clockSample false true true (-33000 : Int).natAbs 3000 = true := by decide

-- Only consulted after clockSample fails on an advancing observation.
-- The fallback tolerances are in playback time at 1x (speed in thousandths).
-- No heartbeat or deadline is extended. The caller still checks freshness.
def recoverClock (live starting looping recovered : Bool) (speedMilli : Nat)
    (forward : Bool) (deltaUs phaseUs : Nat) (highRate : Bool) :=
  live && !starting && !looping && !recovered && decide (speedMilli = 1000) &&
    forward && decide (deltaUs ≤ if highRate then 60000 else 50000) &&
    decide (phaseUs ≤ if highRate then 40000 else 30000)
theorem play_clock_recover_exact (l s o r : Bool) (speed : Nat) (f : Bool) (d p : Nat) (hi : Bool) :
    recoverClock l s o r speed f d p hi = true ↔
      l ∧ ¬ s ∧ ¬ o ∧ ¬ r ∧ speed = 1000 ∧ f ∧
      d ≤ (if hi then 60000 else 50000) ∧ p ≤ (if hi then 40000 else 30000) := by
  simp [recoverClock, and_assoc]
theorem play_clock_recover_no_repeat (l s o : Bool) (speed : Nat) (f : Bool) (d p : Nat) (hi : Bool) :
    recoverClock l s o true speed f d p hi = false := by
  simp [recoverClock]
theorem play_clock_recover_high (f : Bool) (d p : Nat) :
    recoverClock true false false false 1000 f d p true = clockSample false true f d p := by
  simp [recoverClock, clockSample]
-- On accepted changes only. Equal positions and rejected samples preserve state.
def clockRecoveredAfter (recovered ordinary forward : Bool) :=
  if !ordinary then true else if forward then false else recovered
theorem play_clock_recover_rearm (ordinary forward : Bool) :
    clockRecoveredAfter true ordinary forward = false ↔ ordinary ∧ forward := by
  cases ordinary <;> cases forward <;> decide
theorem play_clock_recover_jitter :
    clockSample false false true 45148 25548 = false ∧
    recoverClock true false false false 1000 true 45148 25548 false = true ∧
    clockSample false false true 36827 19405 = false ∧
    recoverClock true false false false 1000 true 36827 19405 false = true := by decide

-- A high-rate advancing observation may cancel the preceding recovery
-- once. Eligibility includes tracking, a pending recovery and opposite signs.
def settledPair (eligible forward : Bool) (delta phase combined block half : Nat) :=
  eligible && forward && decide (0 < block ∧ block ≤ 50000) &&
    decide (delta ≤ 60000 ∧ phase ≤ 40000 ∧ phase ≤ block + half) &&
    decide (combined ≤ 25000 ∧ combined ≤ block)

theorem play_settled_exact (e f : Bool) (d p c b h : Nat) :
    settledPair e f d p c b h = true ↔ e ∧ f ∧ 0 < b ∧ b ≤ 50000 ∧
      d ≤ 60000 ∧ p ≤ 40000 ∧ p ≤ b + h ∧ c ≤ 25000 ∧ c ≤ b := by
  simp [settledPair, and_assoc]

theorem play_settled_subtract (p b h : Nat) :
    p ≤ b + h ↔ p ≤ b ∨ p - b ≤ h := by omega

-- Consuming this exception clears the pending flag but is not an ordinary
-- advance. It cannot authorize a third consecutive exceptional sample.
theorem play_settled_consumed (f : Bool) (d p c b h : Nat) :
    clockRecoveredAfter true false f = true ∧
    settledPair false f d p c b h = false ∧
    recoverClock true false false true 1000 f d p true = false := by
  simp [clockRecoveredAfter, settledPair, recoverClock]

-- A block estimate may enlarge the phase tolerance only up to 50 ms.
def phaseThreshold (halfUs blockUs : Nat) :=
  if blockUs ≤ 50000 then max halfUs blockUs else halfUs
theorem play_phase_threshold_bounds (h b : Nat) :
    h ≤ phaseThreshold h b ∧ phaseThreshold h b ≤ max h 50000 := by
  unfold phaseThreshold
  split <;> omega
theorem play_phase_threshold_ignore (h b : Nat) (bad : b = 0 ∨ 50000 < b) :
    phaseThreshold h b = h := by
  unfold phaseThreshold
  split <;> omega

-- A phase revision supplements (and does not replace) the epoch/deadline gate.
def allowPresent (observed planned : Nat) := decide (observed = planned)
theorem play_revision_exact (observed planned : Nat) :
    allowPresent observed planned = true ↔ observed = planned := by simp [allowPresent]
theorem play_revision_stale (planned delta : Nat) :
    allowPresent (planned + delta + 1) planned = false := by
  simp only [allowPresent, decide_eq_false_iff_not]
  omega

-- Count earlier same-sign excesses only. An isolated spike cannot confirm
-- a phase shift. A new observation at exactly half a frame is in bounds.
def confirmPhase (forward sameDirection : Bool) (consecutive errorUs halfFrameUs : Nat) :=
  forward && sameDirection && decide (2 ≤ consecutive) && decide (halfFrameUs < errorUs)
theorem play_confirm_phase_exact (f s : Bool) (k e h : Nat) :
    confirmPhase f s k e h = true ↔ f ∧ s ∧ 2 ≤ k ∧ h < e := by
  simp [confirmPhase, and_assoc]
theorem play_confirm_phase_keep (f s : Bool) (k e h : Nat)
    (keep : f = false ∨ s = false ∨ k < 2 ∨ e ≤ h) :
    confirmPhase f s k e h = false := by
  apply Bool.eq_false_iff.mpr
  intro yes
  obtain ⟨hf, hs, hk, he⟩ := (play_confirm_phase_exact _ _ _ _ _).mp yes
  rcases keep with bad | bad | bad | bad
  · simp [bad] at hf
  · simp [bad] at hs
  · exact Nat.not_le.mpr bad hk
  · exact Nat.not_lt.mpr bad he
theorem play_confirm_phase_examples :
    confirmPhase true true 0 25548 16667 = false ∧
    confirmPhase true true 1 3458 16667 = false ∧
    confirmPhase true true 1 26000 16667 = false ∧
    confirmPhase true true 2 26000 16667 = true := by decide

-- Nanoseconds. A warm history may move scheduled work closer to the
-- handoff, never earlier than the original lead. Nat adds before clamping.
def renderLead (ceiling peak : Nat) (warm : Bool) :=
  if warm then min ceiling (max 16000000 (peak + 4000000)) else ceiling
theorem play_render_lead_bounds (c p : Nat) (w : Bool) :
    min c 16000000 ≤ renderLead c p w ∧ renderLead c p w ≤ c ∧
    min c (p + 4000000) ≤ renderLead c p w := by
  cases w <;> simp only [renderLead, Bool.false_eq_true, if_false, if_true] <;> omega
theorem play_render_lead_monotone (c a b : Nat) (w : Bool) (h : a ≤ b) :
    renderLead c a w ≤ renderLead c b w := by
  cases w <;> simp [renderLead] <;> omega
theorem play_render_lead_keep (c p : Nat) (w : Bool)
    (guard : w = false ∨ c ≤ 16000000 ∨ c - 4000000 ≤ p) :
    renderLead c p w = c := by
  cases w <;> simp [renderLead] at guard ⊢ <;> omega
theorem play_render_lead_add_safe (c p : Nat)
    (limit : c ≤ 18446744073709551615) (room : p < c - 4000000) :
    p + 4000000 ≤ 18446744073709551615 := by omega

-- One live input sample per refresh is appropriate only around a
-- one-to-one ratio. The display can change phase, never the audio cursor.
def playOneToOne (live : Bool) (period refresh : Nat) :=
  live && decide (8000000 ≤ period) && decide (period ≤ 25000000) &&
    decide (period - refresh + (refresh - period) ≤ period / 400)
theorem play_grid_exact (l : Bool) (p r : Nat) :
    playOneToOne l p r = true ↔
      l ∧ 8000000 ≤ p ∧ p ≤ 25000000 ∧ p ≤ r + p / 400 ∧ r ≤ p + p / 400 := by
  cases l <;> simp [playOneToOne] <;> omega
theorem play_grid_inactive (p r : Nat) : playOneToOne false p r = false := rfl
theorem play_grid_nonzero (l : Bool) (p r : Nat)
    (h : playOneToOne l p r = true) : 0 < r ∧ r < 2 * p := by
  rw [play_grid_exact] at h
  omega
theorem play_grid_fractional :
    playOneToOne true 16666667 16683333 = true ∧
    playOneToOne true 16683333 16666667 = true := by decide

-- Stay on the mapped GPU path across exact 1:1 zoom only when it is
-- already warm. Ordinary fit must not create a pipeline or resample.
def dragMappedView (transformed interactive exactExtent ready : Bool) :=
  transformed || (interactive && exactExtent && ready)
theorem drag_mapped_transformed (i e r : Bool) : dragMappedView true i e r = true := rfl
theorem drag_mapped_identity (i e r : Bool) :
    dragMappedView false i e r = true ↔ i ∧ e ∧ r := by
  simp [dragMappedView, and_assoc]
theorem drag_mapped_no_setup (i e : Bool) : dragMappedView false i e false = false := by
  simp [dragMappedView]
theorem drag_mapped_preserves_fit (i r : Bool) : dragMappedView false i false r = false := by
  simp [dragMappedView]

-- Startup samples do not wait for the first display boundary. A retry
-- (including a busy renderer) waits just like any other later sample.
def dragWait (initial : Bool) (now due : Nat) := !initial && decide (now < due)
theorem drag_initial_immediate (n d : Nat) : dragWait true n d = false := rfl
theorem drag_retry_wait (n d : Nat) : dragWait false n d = true ↔ n < d := by
  simp [dragWait]
theorem drag_due_immediate (first : Bool) (n d : Nat) (ready : d ≤ n) :
    dragWait first n d = false := by simp [dragWait, Nat.not_lt.mpr ready]

-- A zoom burst may span multiple host ticks. A changed session ends it
-- immediately, independently of the current host timeout.
def dragWheelActive (current : Bool) (age : Nat) := current && decide (age < 500000000)
theorem drag_wheel_canceled (age : Nat) : dragWheelActive false age = false := rfl
theorem drag_wheel_continues (age : Nat) (recent : age < 500000000) :
    dragWheelActive true age = true := by simp [dragWheelActive, recent]
theorem drag_wheel_expires (current : Bool) (age : Nat) (old : 500000000 ≤ age) :
    dragWheelActive current age = false := by simp [dragWheelActive, Nat.not_lt.mpr old]

-- Zoom may move the sampling phase just once per gesture, when coalesced
-- input is followed by an unchanged viewport. Only positive delays count.
def dragWheelDelay (adjusted coalesced unchanged : Bool) (period : Nat) :=
  if !adjusted && coalesced && unchanged then period / 3 else 0
theorem drag_wheel_delay_trigger (a c u : Bool) (p : Nat) :
    0 < dragWheelDelay a c u p ↔ a = false ∧ c = true ∧ u = true ∧ 3 ≤ p := by
  cases a <;> cases c <;> cases u <;> simp [dragWheelDelay] <;> omega
theorem drag_wheel_delay_bound (a c u : Bool) (p : Nat) (positive : 0 < p) :
    dragWheelDelay a c u p < p := by
  unfold dragWheelDelay
  split <;> omega

def dragWheelShifts : Bool → List (Bool × Bool × Nat) → Nat
  | _, [] => 0
  | adjusted, (c, u, p) :: rest =>
    if dragWheelDelay adjusted c u p = 0 then dragWheelShifts adjusted rest
    else 1 + dragWheelShifts true rest
theorem drag_wheel_delay_once (adjusted : Bool) (samples : List (Bool × Bool × Nat)) :
    dragWheelShifts adjusted samples ≤ (if adjusted then 0 else 1) := by
  induction samples generalizing adjusted with
  | nil => simp [dragWheelShifts]
  | cons sample tail ih =>
    rcases sample with ⟨c, u, p⟩
    cases adjusted
    · rw [dragWheelShifts]
      split
      · exact ih false
      · have h : dragWheelShifts true tail ≤ 0 := ih true
        simp
        omega
    · simpa [dragWheelShifts, dragWheelDelay] using ih true

-- A Windows wheel message may contain a fraction or several detents.
-- Divide the magnitude before restoring the sign, keeping the remainder.
def dragWheelSteps (delta : Int) := if delta < 0 then -((-delta) / 120) else delta / 120
def dragWheelRest (delta : Int) := delta - 120 * dragWheelSteps delta
theorem drag_wheel_small (d : Int) : dragWheelSteps d = 0 ↔ -120 < d ∧ d < 120 := by
  unfold dragWheelSteps
  split <;> omega
theorem drag_wheel_antisymmetric (d : Int) :
    dragWheelSteps (-d) = -dragWheelSteps d := by
  unfold dragWheelSteps
  split <;> split <;> omega
theorem drag_wheel_carry (d : Int) :
    -120 < dragWheelRest d ∧ dragWheelRest d < 120 := by
  unfold dragWheelRest dragWheelSteps
  split <;> omega
theorem drag_wheel_exact (d : Int) :
    120 * dragWheelSteps d + dragWheelRest d = d := by
  unfold dragWheelRest
  omega
theorem drag_wheel_conserves (a b : Int) :
    120 * (dragWheelSteps a + dragWheelSteps (dragWheelRest a + b)) +
      dragWheelRest (dragWheelRest a + b) = a + b := by
  have h := drag_wheel_exact a
  have k := drag_wheel_exact (dragWheelRest a + b)
  omega
theorem drag_wheel_no_overflow (carry msg : Int)
    (old : -120 < carry ∧ carry < 120) (word : -32768 ≤ msg ∧ msg ≤ 32767) :
    -32887 ≤ carry + msg ∧ carry + msg ≤ 32886 := by omega

-- Pan uses the original press and a single latest position, even when
-- intermediate samples are skipped. Wheel inputs are in hundredths of fit,
-- with output in 1/2000 units to represent both 5/4 and 4/5 exactly.
def dragPan (base press current : Int) := base + (current - press)
theorem drag_pan_anchor (a b : Int) : dragPan a b b = a := by simp [dragPan]
theorem drag_pan_coalesces (a b c d : Int) :
    dragPan (dragPan a b c) c d = dragPan a b d := by
  unfold dragPan
  omega
def dragZoom (percent : Nat) (up : Bool) :=
  if up then min 128000 (25 * percent) else max 40 (16 * percent)
theorem drag_zoom_bounds (z : Nat) (up : Bool) (lo : 2 ≤ z) (hi : z ≤ 6400) :
    40 ≤ dragZoom z up ∧ dragZoom z up ≤ 128000 := by
  cases up <;> simp [dragZoom] <;> omega
theorem drag_zoom_direction (z : Nat) (lo : 2 ≤ z) (hi : z ≤ 6400) :
    dragZoom z false ≤ 20 * z ∧ 20 * z ≤ dragZoom z true := by
  simp [dragZoom]
  omega

-- An ROI consists of two independent axes in integer source space.
-- A drag entirely outside the source produces an empty interval.
def dragInterval (a b size : Int) : Int × Int :=
  (max 0 (min size (min a b)), max 0 (min size (max a b + 1)))
theorem drag_interval_reverse (a b n : Int) : dragInterval a b n = dragInterval b a n := by
  unfold dragInterval
  rw [Int.min_comm a b, Int.max_comm a b]
theorem drag_interval_bounds (a b n : Int) (nonneg : 0 ≤ n) :
    0 ≤ (dragInterval a b n).1 ∧ (dragInterval a b n).1 ≤ (dragInterval a b n).2 ∧
    (dragInterval a b n).2 ≤ n := by
  dsimp [dragInterval]
  omega
theorem drag_interval_pixel (a b n x : Int) (valid : 0 ≤ n) :
    (dragInterval a b n).1 ≤ x ∧ x < (dragInterval a b n).2 ↔
      0 ≤ x ∧ x < n ∧ min a b ≤ x ∧ x ≤ max a b := by
  dsimp [dragInterval]
  omega
theorem drag_interval_empty (a b n : Int) (off : max a b < 0 ∨ n ≤ min a b) :
    (dragInterval a b n).1 = (dragInterval a b n).2 := by
  dsimp [dragInterval]
  omega

-- Source pixels after inverse pan/zoom. Right and bottom are exclusive.
def dragVisible (u v w h : Int) (roi : Bool) (x0 y0 x1 y1 : Int) : Bool :=
  decide (0 ≤ u ∧ u < w ∧ 0 ≤ v ∧ v < h ∧
    (roi = false ∨ (x0 ≤ u ∧ u < x1 ∧ y0 ≤ v ∧ v < y1)))
theorem drag_source_bounds (u v w h x y a b : Int) (r : Bool)
    (ok : dragVisible u v w h r x y a b = true) : 0 ≤ u ∧ u < w ∧ 0 ≤ v ∧ v < h := by
  simp only [dragVisible, decide_eq_true_eq] at ok
  exact ⟨ok.1, ok.2.1, ok.2.2.1, ok.2.2.2.1⟩
theorem drag_roi_clip (u v w h x y a b : Int) :
    dragVisible u v w h true x y a b = true ↔
      max 0 x ≤ u ∧ u < min w a ∧ max 0 y ≤ v ∧ v < min h b := by
  simp [dragVisible]
  omega
theorem drag_no_roi (u v w h x y a b : Int) :
    dragVisible u v w h false x y a b = true ↔ 0 ≤ u ∧ u < w ∧ 0 ≤ v ∧ v < h := by
  simp [dragVisible]
end ReaMier

namespace ReaMier
-- A deferred edit must still own its token, project and original selection.
-- All setting types draw from one sequence. Zero means no token issued.
def inlineToken (last : Nat) : Nat :=
  if last < 18446744073709551615 then last + 1 else 0

theorem inline_token_fresh (last : Nat) :
    inlineToken last = 0 ∨ inlineToken last > last := by
  unfold inlineToken
  split <;> omega

-- A copy must never delete text. A cut may remove the selection only
-- after the clipboard owner has accepted its entire contents.
def inlineCut (cut selected written : Bool) := cut && selected && written
theorem inline_cut_exact (cut selected written : Bool) :
    inlineCut cut selected written = true ↔ cut = true ∧ selected = true ∧ written = true := by
  simp [inlineCut, and_assoc]
theorem inline_cut_failed (cut selected : Bool) : inlineCut cut selected false = false := by
  simp [inlineCut]

def inlineAccept (token project unchanged valid busy : Bool) : Bool :=
  token && project && unchanged && valid && !busy

def inlineValue (old draft : Nat) (token project unchanged valid busy : Bool) : Nat :=
  if inlineAccept token project unchanged valid busy then draft else old

theorem inline_ready (a b : Nat) : inlineValue a b true true true true false = b := by
  simp [inlineValue, inlineAccept]
theorem inline_preserve (a b : Nat) (t p u v busy : Bool)
    (h : t = false ∨ p = false ∨ u = false ∨ v = false ∨ busy = true) :
    inlineValue a b t p u v busy = a := by
  rcases h with h | h | h | h | h <;> simp [inlineValue, inlineAccept, h]
end ReaMier

namespace ReaMier
-- Preview-only time in microseconds. Speed is in thousandths. An offset
-- in milliseconds therefore shifts project time by offset * speed ticks.
def syncValid (ms : Int) : Bool := decide (-500 ≤ ms ∧ ms ≤ 500)

def syncSetting (old ms : Int) (parsed : Bool) :=
  if parsed && syncValid ms then ms else old

theorem sync_setting_exact (old ms : Int) (parsed : Bool) :
    syncSetting old ms parsed =
      if parsed = true ∧ -500 ≤ ms ∧ ms ≤ 500 then ms else old := by
  simp [syncSetting, syncValid]

theorem sync_setting_preserved (old ms : Int) (parsed : Bool)
    (bad : parsed = false ∨ ms < -500 ∨ 500 < ms) : syncSetting old ms parsed = old := by
  rw [sync_setting_exact]
  split <;> simp_all <;> omega

def syncPosition (t ms speed left right : Int) (playing offline : Bool) :=
  if playing ∧ ¬offline ∧ syncValid ms ∧ ms ≠ 0 ∧ speed > 0 ∧ t ≥ 0 then
    let shifted := t - ms * speed
    if 0 ≤ left ∧ left ≤ t ∧ t < right then left + (shifted - left) % (right - left)
    else max 0 shifted
  else t

theorem sync_bypass (t ms s l r : Int) (p o : Bool)
    (off : p = false ∨ o = true ∨ syncValid ms = false ∨ ms = 0 ∨ s ≤ 0 ∨ t < 0) :
    syncPosition t ms s l r p o = t := by
  rcases off with h | h | h | h | h | h <;> simp [syncPosition, h, show ¬(0 < s) ↔ s ≤ 0 from by omega] <;> omega

theorem sync_unlooped (t ms s l r : Int) (hp : 0 ≤ t) (hs : 0 < s)
    (h : syncValid ms = true) (out : ¬ (0 ≤ l ∧ l ≤ t ∧ t < r)) :
    syncPosition t ms s l r true false = max 0 (t - ms * s) := by
  by_cases z : ms = 0
  · simp [syncPosition, z]; omega
  · simp [syncPosition, hp, hs, h, out, z]

theorem sync_delay (t ms s : Int) (hp : 0 ≤ t) (hs : 0 < s)
    (h : syncValid ms = true) (delay : 0 ≤ ms) :
    0 ≤ syncPosition t ms s 0 0 true false ∧ syncPosition t ms s 0 0 true false ≤ t := by
  rw [sync_unlooped _ _ _ _ _ hp hs h (by omega)]
  have := Int.mul_nonneg delay (Int.le_of_lt hs)
  omega

theorem sync_advance (t ms s : Int) (hp : 0 ≤ t) (hs : 0 < s)
    (h : syncValid ms = true) (advance : ms ≤ 0) :
    syncPosition t ms s 0 0 true false = t - ms * s ∧ t ≤ syncPosition t ms s 0 0 true false := by
  rw [sync_unlooped _ _ _ _ _ hp hs h (by omega)]
  have := Int.mul_le_mul_of_nonneg_right advance (Int.le_of_lt hs)
  simp only [Int.zero_mul] at this
  omega

theorem sync_loop_bounds (t ms s l r : Int) (p o : Bool) (lo : l ≤ t) (hi : t < r)
    (start : 0 ≤ l) : l ≤ syncPosition t ms s l r p o ∧ syncPosition t ms s l r p o < r := by
  unfold syncPosition
  split
  · simp only [start, lo, hi, and_self, if_true]
    have := Int.emod_nonneg (t - ms * s - l) (show r - l ≠ 0 by omega)
    have := Int.emod_lt_of_pos (t - ms * s - l) (show 0 < r - l by omega)
    omega
  · exact ⟨lo, hi⟩

-- Audio-clock preview admission. The next due time is exclusive. The
-- captured audio heartbeat remains an independent absolute upper bound.
def frameDeadline (sample next : Nat) := min sample (next - 1)
theorem frame_deadline_both (s n t : Nat) (pos : 0 < n) :
    t ≤ frameDeadline s n ↔ t ≤ s ∧ t < n := by unfold frameDeadline; omega
theorem frame_deadline_invalid (s : Nat) : frameDeadline s 0 = 0 := by
  unfold frameDeadline; omega

def playbackFrame (active : Bool) (rounded first after : Int) : Int :=
  if active && decide (0 ≤ first) && decide (first < after)
  then min (max rounded first) (after - 1) else rounded
theorem playback_frame_inside (r l h : Int) (lo : 0 ≤ l) (valid : l < h) :
    l ≤ playbackFrame true r l h ∧ playbackFrame true r l h < h := by
  simp [playbackFrame, lo, valid]; omega
theorem playback_frame_unmapped (r l h : Int) : playbackFrame false r l h = r := rfl

-- One outstanding prediction. 0 = no new work, 1 = request, 2 = next.
def bridgePlan (playing continuous hit allowed ready : Bool) : Nat :=
  if playing && continuous && allowed then (if ready then 0 else 2)
  else if hit then 0 else 1
def bridgeDeliver (playing hit recent : Bool) := hit || (!playing && recent)
theorem bridge_exact_only (h r : Bool) : bridgeDeliver true h r = h := by
  simp [bridgeDeliver]
theorem bridge_prior_stopped (h r : Bool) : bridgeDeliver false h r = (h || r) := by
  simp [bridgeDeliver]
theorem bridge_prediction_requires_motion (p c h a r : Bool) :
    bridgePlan p c h a r = 2 ↔ p ∧ c ∧ a ∧ ¬r := by
  cases p <;> cases c <;> cases h <;> cases a <;> cases r <;> decide
theorem bridge_discontinuity (p h a r : Bool) :
    bridgePlan p false h a r = (if h then 0 else 1) := by simp [bridgePlan]
theorem bridge_ready_no_duplicate (h : Bool) : bridgePlan true true h true true = 0 := rfl

-- A changing shared clock is a miss, never permission to publish a
-- frame from an unconfirmed generation. The writer reserves odd values.
def bridgeStable (before after : Nat) : Bool :=
  decide (before = after) && decide (before % 2 = 0)
theorem bridge_generation_change (b a : Nat) (diff : b ≠ a) :
    bridgeStable b a = false := by simp [bridgeStable,diff]
theorem bridge_busy_rejected (b a : Nat) :
    bridgeStable (2*b+1) a = false := by
  have h : (2*b+1)%2 ≠ 0 := by omega
  simp [bridgeStable,h]

def bridgeHorizon (elapsed : Nat) := min 8 (elapsed + 1)
theorem bridge_horizon_bound (elapsed : Nat) :
    1 ≤ bridgeHorizon elapsed ∧ bridgeHorizon elapsed ≤ 8 := by
  unfold bridgeHorizon
  omega
theorem bridge_horizon_in_time (elapsed : Nat) (short : elapsed < 8) :
    elapsed < bridgeHorizon elapsed := by
  unfold bridgeHorizon
  omega

-- Reuse one private timer while the same slot is still in the future.
-- On wake, admission rechecks the actual clock and epoch independently.
def armSlot (armed target now : Nat) := if now < target ∧ armed ≠ target then target - now else 0
theorem arm_slot_once (target now : Nat) : armSlot target target now = 0 := by simp [armSlot]
theorem arm_slot_expired (a t n : Nat) (past : t ≤ n) : armSlot a t n = 0 := by
  simp [armSlot, Nat.not_lt_of_ge past]
theorem arm_slot_full (a t n : Nat) (diff : a ≠ t) (future : n < t) :
    n + armSlot a t n = t := by
  simp [armSlot, diff, future]
  omega

def evictBefore (l r : Bool) (a b : Nat) : Bool := if l == r then decide (a < b) else !l
theorem evict_future_last (a b : Nat) :
    evictBefore false true a b = true ∧ evictBefore true false a b = false := by simp [evictBefore]
theorem evict_equal_lru (f : Bool) (a b : Nat) :
    evictBefore f f a b = decide (a < b) := by simp [evictBefore]

-- Only grow the prediction set within the existing Bridge share.
def bridgeSlots (fast : Bool) (pixels limit : Nat) :=
  if pixels = 0 ∨ limit / 8 < pixels then 1
  else if fast ∧ pixels ≤ limit / 16 then 4 else 2
theorem bridge_slots_bounded (f : Bool) (p l : Nat) :
    1 ≤ bridgeSlots f p l ∧ bridgeSlots f p l ≤ 4 := by
  unfold bridgeSlots
  split
  · omega
  · split <;> omega
theorem bridge_slots_history (f : Bool) (p l : Nat) (many : bridgeSlots f p l > 1) :
    0 < p ∧ bridgeSlots f p l * p * 4 ≤ l := by
  unfold bridgeSlots at *
  by_cases small : p = 0 ∨ l / 8 < p
  · simp [small] at many
  simp only [if_neg small] at *
  split <;> omega
theorem bridge_slots_zero (f : Bool) (p : Nat) : bridgeSlots f p 0 = 1 := by
  unfold bridgeSlots
  split
  · omega
  · split <;> omega

-- Rank only already-compatible host-visible, coherent heap types.
def hostHeapOrder (readback localHeap cached : Bool) : Nat :=
  if readback then (if localHeap then 2 else 0) + (if cached then 0 else 1)
  else if localHeap then 1 else 0
theorem host_read_cached_first (l : Bool) :
    hostHeapOrder true l true < hostHeapOrder true l false := by cases l <;> decide
theorem host_heap_preference (r a b : Bool) :
    hostHeapOrder r false a < hostHeapOrder r true b := by
  cases r <;> cases a <;> cases b <;> decide
theorem host_heap_reachable (r l c : Bool) : hostHeapOrder r l c < 4 := by
  cases r <;> cases l <;> cases c <;> decide
theorem host_write_order (l c : Bool) : hostHeapOrder false l c = (if l then 1 else 0) := by rfl

-- The measurement reference is the original midpoint. Only the worker
-- wake may advance. It stays in the same refresh, never before audio
-- on the direct (refresh = 0) path.
def wakeEstimate (prior overshoot : Nat) :=
  (7 * min prior 500000 + min overshoot 500000) / 8
def wakeTarget (slot refresh estimate : Nat) :=
  let margin := min (refresh / 16) (min estimate 500000)
  if margin < slot then slot - margin else slot
theorem wake_estimate_bound (p e : Nat) : wakeEstimate p e ≤ 500000 := by
  unfold wakeEstimate
  omega
theorem wake_preserves_audio_due (s p : Nat) : wakeTarget s 0 p = s := by
  unfold wakeTarget
  dsimp
  split <;> omega
theorem wake_stays_in_grid (s r p : Nat) :
    wakeTarget s r p ≤ s ∧ s ≤ wakeTarget s r p + 500000 ∧
    16 * (s - wakeTarget s r p) ≤ r ∧ (s > 0 → wakeTarget s r p > 0) := by
  unfold wakeTarget
  dsimp
  split <;> omega
theorem wake_rechecks_deadline (s r p n d : Nat) (c a : Bool)
    (accepted : transportCanPresent c a n (wakeTarget s r p) d) :
    c ∧ a ∧ s ≤ n + 500000 ∧ n ≤ d := by
  have ok := (slot_present_exact c a n (wakeTarget s r p) d).mp accepted
  have bound := wake_stays_in_grid s r p
  exact ⟨ok.1, ok.2.1, by omega, ok.2.2.2.2⟩
end ReaMier
