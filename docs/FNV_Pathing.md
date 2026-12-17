# FNV pathing pipeline (PC 1.4.0.525)

Reverse engineered from the PC decompilation, Xbox PDB names and IDA
vtable reads. Purpose: give AI rides the engine's navmesh planner instead of ray
feelers.

## Vocabulary

- `ActorMover` (Actor +0x190): owns the request, the solution and the path handler.
  Fields: +0x1C `NiPointer<PathingRequest>`, +0x20 `NiPointer<PathingSolution>`,
  +0x24 `DetailedActorPathHandler*`, +0x28 actor, +0x30 `NiPointer<ActorPathingMessageQueue>`,
  +0x34 movementFlags1 (preference, speed bits 0xFF00 | direction 0xF),
  +0x38 forced flags, +0x3C published move mode, +0x6C state, +0x70 bPathingFailed,
  +0x71 forced-mode on, +0x72 stop requested, +0x74 bWaitingOnPath, +0x78 just stopped.
  Actor offset rechecked in PC `0x8B39F0`; +0x1B0 is the
  immobile-creature field, not the mover pointer.
- `PathManager` singleton via 0x47D0B0, `BuildPath(NiPointer<PathingRequest>, NiPointer<ActorPathingMessageQueue>, bool)`
  = 0x6EB9D0. The deferred branch submits through 0x6EAC70. The inline
  branch runs 0x6D0900 and invokes the recipient's virtual method at +0x04
  on success or failure before returning. A caller must allow for synchronous
  delivery even when the actor consumes its queue later.
- `PathingRequest` (0xB0 bytes, ctor 0x6E2420, dtor 0x6E2620): +0x0C start PathingLocation,
  +0x34 dest PathingLocation, +0x5C ActorData, +0x68 actorRadius, +0x74 targetRadius,
  +0x9D bCanSwim, +0x9E bCanFly, +0x9B bAllowIncompletePath, +0xA2 bCurvedPath.
  `ActorData(Actor*)` ctor 0x502670. Typed copies are NiNew'd by request type in SetGoal.
- `PathingLocation` (0x28 bytes): +0x04 NiPoint3 pos. From a ref 0x6DCD70(loc, refr),
  from point + cell + worldspace 0x6DCEE0(loc, point, cell, worldspace).
- `DetailedActorPathHandler` vtable 0x10923EC: +0x20 `GetNextNodeLocation(NiPoint3* out)`,
  +0x24 `GetNodeLocation(uint idx, NiPoint3& out)`, +0x70 `ClearMovement()`.
  Direct addresses 0x9E3A70, 0x9E3B60, 0x9E39C0. The handler reads nodes from
  the solution at handler +0x0C (node count 0x8B6800, node i pos through 0x5C3420).
- `ActorPathingMessageQueue` ctor 0x8DF900 (28 bytes), `Pop` = vtbl +0x10. Message
  type 1 = solution ready, the mover then replaces +0x20 and builds the handler.

## Mover API (PC)

- `SetGoal(NiPoint3 const&, TESObjectCELL*, TESWorldSpace*, float radius, PathingAvoidNodeArray*)` 0x9DBA50
- `SetGoal(TESObjectREFR*, float radius, avoid)` 0x9DBB10
- `SetGoalAndAngle(point, cell, worldspace, float angle, float radius, avoid)` 0x9DBB60
- `SetGoal(PathingRequest const*)` 0x9DBA30 -> body 0x9DB090: creates the queue if
  missing, submits through PathManager::BuildPath, sets +0x74 on success.
- `BuildRequest(Actor*, PathingRequest*, point, cell, worldspace, radius, avoid)` 0x9DBC90 cdecl,
  fills swim/fly from the creature base and the actor radius from base data.
- `ForceMoveMode(flags)` 0x9DE060 sets +0x38 and +0x71, `ClearForcedMoveMode` 0x9DE080,
  `SetMoveModePreference` 0x9DDF60 and `ClearMoveModePreference(mask)` 0x9DE040 on +0x34,
  `GetMoveMode` 0x9DDB70 returns flags1 & 0xFF00 when +0x70 is set, else +0x3C.
- `ActorMover::Update` 0x9DC120 skips the whole body when Actor::IsDead (vtbl +0x22C),
  Actor::IsKnockedOut (+0x230), HighProcess GetFadeState (+0x610) == 4, the process
  sit/sleep state (+0x4BC, byte HighProcess +0x13D) is nonzero, or
  GetCurrentlyReanimating (+0x6FC). A restrained mount passes, a seated driver
  (sit state) does not. The published mode 0x9DDC00 runs on every path, forced wins.

## Synchronous pathing distance

JIP's `Actor::GetPathingDistance` calls the five-argument cdecl wrapper
0x6D4EB0. It creates a result and calls
`bool 0x6D4D20(PathingLocation* from, PathingLocation* to, PathResult* out, int flags, float param, ActorData*, int)`
with flags zero. PC IDA shows 0x6F33B0 constructs `TeleportDoorSearch`
over `AStarSearch<ParentSpaceNode, TeleportLink>` (base constructor 0x6F3BD0).
0x6F34E0 runs the search and 0x6F3460 destroys the object on both exits.
This pair supplies no evidence of locking or worker-thread safety.

The wrapper measures a successful result with 0x6F49C0, which can use direct
endpoint distance when the link array is empty. The distance therefore cannot
establish a clear path around an obstacle within one space.

`PathResult` is 56 bytes on the stack, ctor 0x6F48B0, dtor 0x6F4930.
It contains +0x00 BSSimpleArray (empty on failure), +0x10
BSSimpleArray of 16 byte nodes { void* obj, NiPoint3 pos } (pos at node +4, count at
+0x18, data at +0x14), +0x20 start point, +0x2C end point. Length 0x6F49C0 walks
the nodes. The Pathfind.cpp line marker is 1410.

## Hazards

- `ActorMover::Update` runs on the AI linear task thread. Any main-thread call that
  frees mover or handler state (path handler `ClearMovement`, request or solution
  pointer writes) races the follow update and crashes at 0x9DCA99 reading a null
  solution. Request a stop by setting mover +0x72, the update performs the stop on
  its own thread. Plain flag stores (+0x34, +0x38, +0x71) are safe.
- The follow/path warp 0x9DF010 (callers 0x8E1E09, 0x9DEFAF, 0x9E8AEE
  WarpToNextNode) teleports a stuck pathing actor to the next node. The plugin
  blocks it only for registry vehicle bases (`IsWorkerVehicleBase`), living mount
  bases are not in that registry.
- The handler forces its own move mode while following, the mover's forced mode
  still wins for the published flags.
- A restrained mount keeps its path and preference from before the restrain,
  see the stale walk fix in Drivables.cpp `StopLivingMountMovement`.
