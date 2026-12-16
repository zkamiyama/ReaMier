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
