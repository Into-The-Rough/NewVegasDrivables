# Who owns an actor's position in FNV

Reverse engineered while chasing parked vehicles that drifted to a fixed spot,
resisted every correction, and snapped when mounted. All addresses are 1.4.0.525.

The short version: writing `TESObjectREFR::position` does not move an actor. The engine
recomputes it from the character proxy every frame, after the plugin has run.

## The frame

`kMessage_MainGameLoop` is dispatched from the NVSE hook at `0x86B386`, which sits in
`main()` **before** `Main::OnIdle` (`0x86E650`). So a plugin's main-loop callback runs
ahead of the whole frame: ahead of the player's `Actor::Move`, ahead of the Havok step,
ahead of the scenegraph pass that publishes Havok transforms onto NiNodes.

Anything written to an actor's position from `kMessage_MainGameLoop` is therefore written
before every engine mover, and is overwritten by them in the same frame.

`Main::OnIdle` in order:

| Address | Call |
|---|---|
| 0x86E760 | `Main::OnIdle_UpdatePlayer` 0x86F940, the player's whole move chain |
| 0x86E987 | `TES::TestAllCells` |
| 0x86E9CA | `sub_867A40` update time globals |
| 0x86E9F0..0x86EABB | ProcessManager passes under lock `dword_11F11A0` |
| 0x86EC78 | `SetMainRendering(true)` |
| **0x86EC87** | **`AILinearTaskThreadManager::StartThreads` 0x8C78C0** |
| 0x86EC9B | `sub_86FC60` scenegraph publish, reaches `NiAVObject::Update` 0xA59C60 |
| 0x86EDE8 | `sub_86FF70` render, ends `SetMainRendering(false)` |
| 0x86EE4E | `WaitForThreads` 0x8C7990 |
| 0x86EE62 | `sub_86F6A0` deferred 3D flush |

**0x86EC87 is the one main-thread instant that is after every mover, before the AI worker
threads launch, and before the world downward pass.** That is where a follower belongs if
it must impose a transform that nothing later in the frame will undo.

NPC actors move on the AI worker half (`sub_8C7BD0` -> `sub_96DB30` -> `Actor::UpdateMovement`),
concurrently with the render, so anything hooked in the actor move path can run off the
main thread.

## The position the engine actually believes

`bhkCharacterController::Move` never touches the actor. `MobileObject::Move` (0x92F260) does:

1. seeds its working position from `refr+0x30`
2. at **0x930080** overwrites that with `bhkCharacterController::GetPosition()`
3. pushes the result back through `TESObjectREFR::SetLocationOnReference` (0x575830) at 0x930475

`GetPosition` reads the character proxy's caching shape phantom transform at **`phantom+0xE0`**,
reachable as `charCtrl+0x594` -> `+0x08`, or `proxy+0x30` (`m_shapePhantom`).

So the phantom is the authority and `refr+0x30` is a mirror of it. A stale phantom does not
fight a ref write, it wins outright, every frame, and because the phantom does not move the
restored coordinate is constant. That is what a "mystery writer with a fixed per-vehicle
destination" looks like from the outside.

`memset(charCtrl + 0x4F0, 0, 12)` is likewise a no-op: `bhkCharacterController::Move` re-reads
that field from the proxy at the top of every call. The velocity authority is `proxy+0x10`.

`TeleportActor`'s set (SetLocationOnReference, charctrl warp, NiNode local translate, ResetSim,
UpdateSceneObject) is a faithful clone of the console SetPos worker `sub_5C0740`, but the
engine's own authoritative move is `MobileObject::SetPosition`, vtbl+0x2A8 = `sub_931620`.

## The supported switch: charCtrl+0x414 bit 0x800

Set through the MobileObject helper `0x931FB0` (`__thiscall(Actor*, char)`, resolves the
controller itself through BaseProcess vtbl+0x28C).

With 0x800 set, `MobileObject::Move` inverts: it builds the delta as
`(refPos + requested) - proxyPos` so the proxy chases the ref, and skips the read-back at
0x930080 entirely. The final `SetLocationOnReference` writes `refPos + requested`.

Native `Move` still runs in full, so the support search, the simplex solver and the state
machine keep running and the controller is not starved.

The engine uses this flag itself for `Actor::Kill` and `MoveHavok`, and clears it in
`SitOrSleep` / `ProcessGetUp`.

Caveats: it is save baked (`sub_926690` / `sub_928A50` reapply it on load, so clear it
deliberately at unpark and re-assert at PostLoadGame); it is shared with the ragdoll flag and
two pick helpers (`sub_620BC0`, `sub_6214D0`) treat flagged actors specially; and the proxy
still collides while chasing the ref, so anything solid sharing that space must be group
isolated from it.

## hkpSurfaceInfo::supportedState

`0 UNSUPPORTED, 1 SLIDING, 2 SUPPORTED`. Confirmed three ways: the Xbox PDB carries the enum
members adjacent in declaration order inside `hkpSurfaceInfo`; the constructor `sub_C741E0`
writes 2 at `0xC742E2`; and `bhkCharacterController::Move` at `0xC73905` sets its own on-ground
boolean from `cmp dword ptr [esi], 2` (and `byte [ebx+0x478] == 0`).

Written by `hkpCharacterProxy::checkSupportDeprecated` (0xCAE900, bounds 0xCAE900..0xCAEFCA)
through an unbranched chain from `Move`: `lea esi,[ebx+480h]` -> `sub_C6CEF0` -> `checkSupport
sub_CAFD00` -> the deprecated writer, with no intermediate struct and no copy. `1` and `2` are
written at 0xCAED83 / 0xCAED8B; `0` when the supporting contact count is zero.

The field is only refreshed inside `Move`, which skips the call on several paths, and the
constructor seeds it to 2. A controller whose `Move` has never run reads SUPPORTED.

## Motion type round trip

`hkpMotion::savedMotion` at `motion+0x118` = `entity+0x1F8`. Going dynamic -> non-dynamic
heap allocates a 288 byte `hkpMaxSizeMotion` snapshot and parks the pointer there; going back
blits those 288 bytes over the live motion (covering `inertiaAndMassInv` at `motion+0xC0`) and
frees the copy. The shape lives on the collidable at `entity+0x10`, outside the blitted range,
so it is never touched. Alloc and free are balanced across unlimited round trips.

`hkpWorldOperationUtil::setRigidBodyMotionType` (0xCB6F70) **silently returns** if asked for a
dynamic type while currently non-dynamic with `savedMotion == NULL`. A mass 0 NIF body never
gets one and can never be made dynamic. `bhkRigidBody::SetMotionType` (vtbl+0xE4, 0xC8DD10)
has a second mass gate.

Keyframed(4) <-> dynamic does not cross the fixed boundary, so it is an in place swap.
Fixed(5) <-> dynamic does, and pays a broadphase migration plus a discrete collide pass on
every transition. **Park keyframed, not fixed.**

Use `bhkCollisionObject::SetMotionType` (vtbl+0xB0, 0xC65F40) rather than the raw 0xE4 call: it
maintains `kFlag_SetLocal` (0x8) on the bhkNiCollisionObject flags according to whether the
resulting type is dynamic, and optionally activates the body.

## Publication direction

`bhkNiCollisionObject::UpdateWorldData` (0xC6B670) picks the direction from
`bhkCollisionObject::QKeyframe` (0xC659A0), which returns true for motion types 4 and 5:

- dynamic body -> `hktoNiTransform` (0xC65A80) -> `SetTransform` (0xC6BBB0) -> and if
  `kFlag_Notify` (4) is set, `TESObjectREFR::TransChangeCallback` (0x577450), which calls
  `SetLocationOnReference` / `SetAngleOnReference`. The engine publishes body -> node -> ref
  for free.
- keyframed or fixed body -> `NitohkTransform`, node drives body.

No collision-object flag combination reverses that. The Xbox PDB identifies
`bhkWorldObject::bodyFlags+0x10` bit 0x40 as `bhkWorldObject::DISABLED`. The PC engine sets it
through `bhkWorld::SetDisabled` at 0xC6A200, whose signature is
`bool SetDisabled(NiAVObject*, bool disabled, bool recurse, bool force)`. Its callback at
0xC68990 sets or clears only this bit. With `recurse=false`, the callback visits the supplied
root collision object but not collision-bearing children.

`bhkCollisionObject::UpdateWorldData` checks this bit before calling
`bhkNiCollisionObject::UpdateWorldData`. When set, it runs the ordinary node local-to-world
update instead, so a dynamic body no longer publishes over that node. Constructors initialise
the bit clear, and `bhkRigidBody::CreateClone` masks it out, so parked ownership must reassert it
after a 3D/body reconstruction and clear it on unpark. Whether a particular actor root owns the
unwanted publisher still has to be established from its live collision chain before applying
the flag there.

## Suspension equilibrium

`HkApplySuspension` is a gravity preloaded linear spring set, so static equilibrium is closed
form: `k = mCorner * omega^2` and preload `mCorner * 9.81`, giving `u = 0` at every corner and
a sag of `g/omega^2` = 5.37 game units at the default 1.8 Hz, independent of mass and of the
axle split. `dynamicsCGHeight` does not appear in the model.

The catch is that `u = (groundZ - cornerZ)/70` has no rest length and no wheel radius term, so
the analytic zero puts the shell's own origin **on** the terrain, while the parked stance is
about 6 units above it. A per corner rest offset has to be introduced before an analytic seed
means anything.

## What this implies for DrivablesNVSE

The research produced the following candidate architecture:

1. Parked authority through bit 0x800, set at park, cleared at unpark, re-asserted at
   PostLoadGame. Then delete the hold versus writer fight rather than tuning it.
2. Park keyframed instead of fixed.
3. One shell per vehicle, mode switched, using the savedMotion round trip. The proxy assets
   already qualify: `build_phys_proxy.py` authors non zero mass with `MO_SYS_BOX_INERTIA`.
4. Driven follower: rely on the engine's own publish for dynamic shells, and if a manual
   impose is ever needed, hook 0x86EC87.
5. A preparing-dynamic mount state hidden inside the existing 0.74s camera fade, with
   authority switching only once the body verifies stable.

The current implementation adopted reference authority through bit `0x800` and stages parked
roots at the pre-publication task branches. The one-shell conversion is shelved because the
dedicated parked forms removed shared motion state and the corrected two-proxy lifecycle passed
the visible acceptance run without rocking, push, kick or clang.

`TESObjectREFR::Disable` plus a hand-set `0x20` does not delete a ref. Disable calls
`TESForm::AddChange(1)`, which inserts it into the save's changes map; removal lives in virtual
`SetDelete` (vtbl+0xC4, `0x564930`). Proxy disposal now mirrors NVSE's
`TESObjectREFR::DeleteReference` sequence, and the next load permanently removed seven restored
orphans.
