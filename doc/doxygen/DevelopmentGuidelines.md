Development guidelines {#DevelopmentGuidelinesPage}
======================

[TOC]

Rules of the road for everyone changing the Rigs of Rods source code, humans and AI agents alike.
Read this before your first pull request. It assumes you have played the game.

Related: [CONTRIBUTING.md](https://github.com/RigsOfRods/rigs-of-rods/blob/master/CONTRIBUTING.md) (workflow, bug reports),
[AI_POLICY.md](https://github.com/RigsOfRods/rigs-of-rods/blob/master/AI_POLICY.md) (rules for AI-assisted work),
[BUILDING.md](https://github.com/RigsOfRods/rigs-of-rods/blob/master/BUILDING.md),
[Codebase overview](@ref CodebaseOverviewPage) (class-level detail).

# Priorities

When rules conflict, the higher one wins.

1. **Old mods are always right.** Keep bug-for-bug backwards compatibility with content: terrains, actors, scripts. Players keep big offline archives of old mods and we must keep them working. Internals may change freely; the *contracts* may not.
2. **Every commit builds and runs.** Prefer small steps over big leaps. Manage technical debt deliberately. Before replacing code, study it for quirks and edge cases that content may depend on.
3. **Short, robust, data-driven code.** Code should provide generic mechanisms that let content creators define behaviour, rather than hard-coding the behaviour itself.

## What counts as a contract

- Content file formats: truck (`.truck/.load/.boat/.airplane/...`, parsed as `RigDef`), `.terrn2`, `.otc`, `.tobj`, `.odef`, `.soundscript`, `.skin`, `.dashboard`, `.addonpart`, `.tuneup`, and mod ZIP layout.
- The AngelScript API seen by terrain, actor and console scripts.
- RoRnet, the multiplayer protocol shared with `ror-server`.
- User configuration: `RoR.cfg` cvars and `*.map` input files.

# Codebase map

Validated against `master` at f7dc5b8 (2026-12-14). Everything lives under `source/main/`.

| Place | What it does |
|---|---|
| `main.cpp` | Startup, the main loop, and processing of the message queue. |
| `Application.h` | `App::` global accessors and the `MsgType` message list. |
| `AppContext` | Window, OGRE rendering setup, OIS input dispatch. |
| `GameContext` | Simulation state; owns the message queue (`PushMessage()`), terrain, actors, characters; spawns actors. |
| `physics/` | `Actor`, `ActorManager` (runs physics on its own thread, `SyncWithSimThread()`), `ActorSpawner`, node/beam data, `collision/`, `flex/`, `air/`, `water/`. |
| `resources/` | `CacheSystem` (the mod cache) and one `*_fileformat/` folder per content format. |
| `gfx/` | `GfxScene`, `GfxActor`: graphics fed from per-frame *sim buffers*. Also bundled Hydrax (water), SkyX, particles. |
| `gui/` | DearIMGUI panels (`GUI::` namespace), with vendored imgui in `gui/imgui/`. MyGUI is still used in a few places (dashboards, RTT). |
| `terrain/` | `Terrain`, `TerrainGeometryManager` (OgreTerrain), `TerrainObjectManager` (TOBJ/ODEF), procedural roads, PagedGeometry. |
| `scripting/` | `ScriptEngine`, `GameScript`; `bindings/` split into `native/`, `generic/`, `common/`, `wrappers/`; `server/` is a trimmed copy of ror-server's scripting, for running server scripts locally. |
| `network/` | `RoRnet.h` (protocol) and `Network` (SocketW TCP with send/receive threads). |
| `system/` | `Console`, console commands, cvars, `RoR.cfg` loading. |
| `utils/` | `InputEngine`, `GenericFileFormat` (`GenericDocument`), misc helpers. |

Key flows:
- **Any change to simulation state** is a message: `App::GetGameContext()->PushMessage(Message(MSG_...))`, processed one at a time on the main thread in `main.cpp`.
- **Spawning an actor:** `ActorSpawnRequest`, then `MSG_SIM_SPAWN_ACTOR_REQUESTED`, then `GameContext::SpawnActor()`. That runs `RigDef::Parser` to build a `RigDef::Document`, then `ActorSpawner::ProcessNewActor()`. The order in which truck-file elements are processed is defined in `physics/ActorSpawnerFlow.cpp`.
- **A frame:** physics steps on the sim thread while graphics update from sim buffers copied by `GfxScene::BufferSimulationData()`.

# Why things are the way they are

- **The original codebase (2005–2013),** by Pierre-Michel Ricordel and Thomas Fischer, ended at v0.4.0.7. It was monolithic. One file (`SerializedRig.cpp`, 267 KB) parsed the truck file and built the vehicle in a single sequential pass, and `RoRFrameListener.cpp` ran most of the game. Old content was made and tested against that behaviour, quirks included. The `retro-0407` branch keeps that version buildable on modern dependencies as a reference (see below).
- **No unloading, originally.** Until v0.4.5 there was no main menu: players configured the game in a separate tool, picked one map and quit to switch. Subsystems couldn't shut down, so unloading was added later. Leftover "is this initialized yet?" pointer checks still appear in old code.
- **Vehicles were built while the file was read,** line by line, until v0.4.5. That made truck files heavily, and mostly undocumentedly, order-dependent. Terrain loading worked the same way and largely still did as of 2018.
- **TruckParser2013 (2014)** split parsing (`RigDef`) from spawning and grouped elements by type, aiming at a Blender-like in-game editor. That broke order-dependent semantics old mods relied on. For example, `sectionconfig` sections that inject named `nodes2` mid-file were lost by accident during cleanup (issue #2881). `RigDef_SequentialImporter` was added later to patch this up. The lead developer, who wrote it, now considers the grouping a mistake. It is the main reason the truck pipeline is complex.
- **Why "actor".** A softbody isn't always a vehicle: there are monorail tracks, warehouse gates, traffic cones. Later, vegetation, fences and signs should become breakable softbodies too, and the character may get a softbody of its own. C++ uses only `Actor` and `ActorInstanceID_t`; scripts still see `BeamClass` for compatibility.
- **Physics** use Euler integration at a fixed 2 kHz step (`PHYSICS_DT`, constant since v0.4.6). The game was single-threaded until v0.4. Physics now run on a background thread. Data the GUI and scene need is captured in sim buffers (`gfx/SimBuffers.h`), and the scene updates in parallel with the next physics batch.
- **Renames happened.** Old docs and forum posts use old names: `Beam` → `Actor`, `RigSpawner` → `ActorSpawner`, `TerrainManager` → `Terrain`, `App::GetSimTerrain()` → `App::GetGameContext()->GetTerrain()`.
- **The message queue (2020)** unified several older ad-hoc queues and event systems. Code that bypasses it is usually older.
- **The sim/graphics split is partial.** `GfxActor` and sim buffers exist, but `ActorSpawner` still builds graphics together with physics, and some old code still touches OGRE scene nodes directly.
- **The dependencies are old.** OGRE 1.11.6 (2019), OIS input, SocketW networking and MyGUI are long outdated. Upgrades are large and live in long-running branches (see below). An OGRE 14 port works, but the Community Map performs badly there because we have no geometry batching.
- **OGRE is a rendering library, not a game engine.** RoR implements input, audio, networking, scripting, terrain and physics itself. Switching renderers is possible but would gain nothing: the visual bottleneck is assets (materials, shaders, textures), not technology, and OGRE offers far more than we use.
- **Files go through OGRE's resource system** because it is Unicode-safe on Windows, unlike `fopen()`/`fstream`. A few old spots still use `fopen()` (Hydrax and SkyX config, flexbody cache, `Wavefield`). OGRE 1.11's zziplib still breaks ZIP access on Unicode paths; OGRE 1.13+ (MiniZ) fixes that.
- **Terrain collision covers only one terrain page.** Around 2015 the height query was copied from OGRE into `TerrainGeometryManager::getHeightAtTerrainPosition()` for speed, and the copy reads a single height array.
- **Each format has its own parser.** TOBJ and ODEF use `sscanf`, truck uses regexes, terrn2 and OTC use `Ogre::ConfigFile`. Only newer formats such as addonpart use `GenericDocument`.
- **Script bindings come in two flavours.** `bindings/native/` uses AngelScript's native calling convention, which works only on platforms AngelScript supports natively. `bindings/generic/` holds copies built with AngelScript's official wrapper macros (`scripting/autowrapper/`) for `AS_MAX_PORTABILITY` builds. Basic interfaces were ported first; the rest is open for anyone to port (issue #3438).
- **Workarounds pile up.** Twenty years of fixes often treated the symptom, not the cause, and later code then built on the workaround. Example: `PointColDetector` kept its own copy of the actor list. In 2023 a crash showed it was a hack around a multithreading hazard: hooks were toggled from physics worker threads, touching actor reference counts and the global linkage table unprotected. The real fix routed linking through a new message, `MSG_SIM_ACTOR_LINKING_REQUESTED` (commit d36c4ec).

# DO

**Reading existing code**
- Read existing code critically. Assume it is likely sub-optimal, or a workaround for a deeper bug or architectural problem, rather than a design to copy. Red flags: arbitrary constants, special cases, defensive copies, rules like "never do X when there are fewer than N of Y".
- When you find such a workaround, look for the root cause, fix it there, and comment in the code what you found. The content-facing result stays the same (priority 1): the contract is what content sees, not the code behind it.
- Before writing new code for one element, look for an existing mechanism to reuse or generalize. Example from the PR #3509 review: a detached aero engine should reuse the existing `failed` flag and the detacher logic, not get its own custom check.

**Compatibility**
- Treat every item under *What counts as a contract* as frozen. Extend it with new optional keywords, flags or cvars whose defaults keep the old behaviour.
- Reproduce quirks faithfully and comment them in the code. Examples: a `forset` with a trailing comma adds node 0, and `soundsources2` doesn't accept named nodes.
- Test format changes with old content as well as new. For truck changes, compare `diag_actor_dump` output before and after (and against `retro-0407` where relevant).
- When you change RoRnet, bump the protocol version and keep the old path working. The `enet` branch shows how: the server keeps TCP and negotiates the upgrade.

**Stability**
- Keep each commit building, including with optional features off: `ROR_USE_OPENAL`, `ROR_USE_SOCKETW`, `ROR_USE_ANGELSCRIPT`, `ROR_USE_CURL`, `ROR_USE_CAELUM`.
- Keep refactors separate from behaviour changes, in separate commits and ideally separate PRs.
- Read the code you replace, plus its history (`git log -S`, `git blame`), before you change it.

**Commit messages**
- Message should be self-contained, not relying on external context such as working branch/pul request/author's previous work.
- Add a `MERGE NOTES:` paragraph to the commit message whenever the change adds or alters behaviour that content creators will notice but can't see in their files: magic constants and thresholds, heuristics, new limits, changed defaults.
  Example: `MERGE NOTES: 'flares[2/3]': introduces a magic lightsource-merge threshold distance '0.6' to avoid clogging shader params`.
  These notes are how we find what to document for modders, or what to amend later (`git log --grep="MERGE NOTES"`). Without them, modders end up reverse-engineering what the game does.
- Whenever changing controls or settings used by players or modders (UI, cvars, fileformats, log entries), add a `User-facing changes:` section to the commit message.
  Example: https://github.com/RigsOfRods/rigs-of-rods/pull/3466/changes/094aa6ef59867438ec0a18d04b214385f70dc0fc
- Whenever doing any change to AngelScript bindings or includes (breaking or not), add a `AngelScript changes:` section.
  Example: https://github.com/RigsOfRods/rigs-of-rods/pull/3466/changes/8ea5e5fad1482a2f36aea1706944d759f3287afb

**Architecture**
- Change simulation state through the message queue. Never mutate it directly from GUI, script callbacks or network threads.
- Keep simulation code free of OGRE scene objects. Graphics read from sim buffers.
- Use `GenericDocument` (`utils/GenericFileFormat.h`) for any new text format. Migrate TOBJ, ODEF and truck parsing to it when you rework them, keeping their output identical.
- Prefer exposing a mechanism to content or scripts over hard-coding a behaviour. PR #2942 (moddable characters) is the model.
- Read and write files through OGRE's resource system (`Ogre::ResourceGroupManager`), not `fopen()` or `fstream`.
- Use cvars for settings and `Console::putMessage()` (thread-safe) for user-visible messages and logging.
- Register new script API in `scripting/bindings/native/`. If the class already has generic bindings, add the generic variant in `bindings/generic/` too, using only the official wrapper macros.
- Build new UI with DearIMGUI. MyGUI code is allowed, but the goal is to replace it with an AngelScript-based UI that keeps existing `.dashboard` mods working and lets mods extend it.

# DON'T

- Don't "fix" content-facing behaviour because it looks wrong. If it must change, make the new behaviour opt-in.
- Don't stack a workaround on a workaround, and don't add magic thresholds. If the existing logic (for example beam breaking) doesn't handle a case, find out why. If a magic number is truly unavoidable, record it in `MERGE NOTES:`.
- Don't justify a change with a hypothetical scenario. Point to an observed case: a mod, a log, steps to reproduce.
- Don't remove a feature you don't fully understand. That is how `sectionconfig`/`nodes2` got lost for nine years.
- Don't write new ad-hoc parsers with `sscanf`, regexes or hand-rolled tokenizers.
- Don't propose replacing OGRE. The renderer isn't what limits the visuals; assets are.
- Don't add dependencies, global singletons or new threads without agreeing it with the maintainers first.
- Don't mix reformatting, renames or "cleanup" with functional changes.
- Don't submit sweeping or speculative refactors, from people or AI. See AI_POLICY.md.

# Direction of travel

These branches hold the intended direction. They are stale, so don't merge them as-is. Port their ideas in small steps onto current `master`. Ahead/behind counts are against master on 2026-12-15.

| Branch | Last commit | Topic | Status and guidance |
|---|---|---|---|
| [retro-0407](https://github.com/ohlidalp/rigs-of-rods/tree/retro-0407) | 2022-10 | v0.4.0.7 (2013) source, built with OGRE 1.11.6 and MyGUI 3.4.0, plus diagnostics (`diag_actor_dump`, `diag_trace_node_forces`, `stable_physics_tick`) | A reference, not for merging. Use it to see the original behaviour, and diff actor dumps against master. |
| [parser-revert](https://github.com/ohlidalp/rigs-of-rods/tree/parser-revert) | 2023-03 | Makes parser and spawner fully sequential again: removes `SequentialImporter` and adds `ActorSpawnContext`, modelled on 0.4.0.7's variables | Overzealous: it makes *every* element order-dependent. Target: process sequentially only the elements that create or consume nodes and beams, and keep the fixed order in `ActorSpawnerFlow.cpp` for the rest. Ideally build on `GenericDocument`. Conflicts in 18 files. |
| `3431_philocalyst_SDLnow` | 2026-10 | OIS → SDL input via OgreBites, backported from the 2023 OGRE 13 work onto the current OGRE 1.11.6 | Keyboard and mouse work. Joysticks, controllers and force feedback are disabled for now. Applies to master without conflicts. |
| [vido-rorbot-anims](https://github.com/ohlidalp/rigs-of-rods/tree/vido-rorbot-anims) (PR #2942) | 2025-03 | Character as a mod type (`.character` files), animation blending and bone masks, skins, multiplayer character selection | Open. To do: unresolved review points, splitting multiplayer support into its own PR, the sim/visual split of animation logic. Conflicts in 12 files. |
| [enet](https://github.com/ohlidalp/rigs-of-rods/tree/enet) | 2026-07 | SocketW (TCP) → ENet (reliable UDP) with version negotiation; network I/O on the physics thread; multiplayer actor–character collisions | Prototype, the future of networking. Conflicts in 3 files. |
| [frontend](https://github.com/ohlidalp/rigs-of-rods/tree/frontend) | 2022-07 | Split the game in two. The backend (`RoR.dll`) loads config, input and mods as now and draws GUI with DearIMGUI into command lists, but loads no meshes or textures and doesn't start the renderer. The frontend (`RoR.exe`) loads it, reads sim buffers, loads visual assets and renders the scene and the GUI command lists. This makes the renderer replaceable in theory. | The direction is relevant; the code isn't. Most of the groundwork exists: the simulation already writes sim buffers instead of driving the scene. |

## Known weak spots (no branch yet)

- **Flexbodies** deform on the CPU and re-upload the mesh every frame, even off-screen. Normal mapping is off to save bandwidth. Plan: pack each vertex's node triplet and offset into the mesh, upload node positions as a constant buffer, deform in a vertex shader. There is a 2020 prototype in [hotfix-stats](https://github.com/ohlidalp/rigs-of-rods/tree/hotfix-stats); see also issue #2861.
- **Collisions** have no broadphase and apply forces directly. Plan: buffer collision forces first (keep the maximum, don't average), then apply them, which also allows multiplayer collisions (see `enet`).
- **Terrain height** for collisions: query OGRE directly again, with a small cache, so that multi-page terrains collide properly.
- **Geometry batching** is missing, which blocks the OGRE 14 upgrade.
- **Powertrain** code is clean but rigid. Flexibility should come from scripting (draft PR #3048).
- **Terrain editing** belongs in scripts, like the `road_editor` gadget, not in the old hotkey-based edit mode.
- **macOS** support needs SDL input (issue #2981).

# For AI agents

- Follow [AI_POLICY.md](https://github.com/RigsOfRods/rigs-of-rods/blob/master/AI_POLICY.md): a human reviews and owns every change.
- Verify every claim about the code against the current source and cite the file and line number. Forum posts and older docs may use outdated names.
- Before touching a content parser or spawner, list the quirks of the existing code and keep them.
