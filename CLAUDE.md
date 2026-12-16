# CLAUDE.md

Rigs of Rods is a soft-body physics sandbox written in C++ on OGRE 1.11.
The project rules, codebase map, history and direction of travel are in the development guidelines, imported here:

@doc/doxygen/DevelopmentGuidelines.md

Also binding: @AI_POLICY.md

The rest of this file is practical detail for working in this repository.

## Working rules

- **A human reviews and submits.** Never open issues or pull requests, push, or comment on GitHub on your own. Commit only when asked.
- **Stay in scope.** No drive-by refactors, renames, reformatting or "while I'm here" fixes. Mention them instead.
- **Don't trust existing code as a model.** Treat it as likely sub-optimal, or as a workaround for a deeper bug or architectural problem. Before copying a pattern or building on it, ask why it is there (`git log -S`, `git blame`, the commit message). If it looks like a workaround, say so and look for the root cause; don't add another workaround on top. See "Workarounds pile up" and "Reading existing code" in the guidelines.
- **Base changes on observed cases**, not on scenarios you imagined. If you can't point to a mod, log or repro, say the case is hypothetical.
- **Check before you claim.** Forum posts, the wiki and older docs use outdated names (see "Renames happened" in the guidelines). Confirm every symbol in the current source and cite the file and line.
- **Content parsers and the spawner are compatibility-critical.** Before changing `resources/*_fileformat/`, `physics/ActorSpawner*` or `terrain/TerrainObjectManager*`, list the quirks of the existing code and say how you keep each one.
- **Ask when the intent is unclear.** Especially about which branch or design is current; the guidelines' "Direction of travel" table is the reference.

## Building

- Dependencies come from Conan (`conanfile.py`) through the CMake provider. This is the CI configuration (`.github/workflows/build-game.yml`):
  ```
  conan remote add rigs-of-rods-deps https://nexus.anotherfoxguy.com/repository/rigs-of-rods/ -f
  cmake . -GNinja -DCMAKE_BUILD_TYPE=Release -Bbuild -DCMAKE_PROJECT_TOP_LEVEL_INCLUDES=cmake/conan_provider.cmake -DCMAKE_INSTALL_PREFIX=redist -DCREATE_CONTENT_FOLDER=ON
  ```
  Developers often build out of tree; put your local build directory and commands in `CLAUDE.local.md` (not committed).
- Source files are listed explicitly in `SOURCE_FILES` in `source/main/CMakeLists.txt`. Add new files there; files that need an optional feature go inside its `if (ROR_USE_...)` block. Guard the code with the same `#ifdef USE_...` pattern the neighbouring files use.
- Code must build on Windows (MSVC) and Linux (GCC). Avoid compiler- or platform-specific code.
- There is no unit-test suite (`source/microbenchmarks/` holds one benchmark). Verify by building and, for behaviour changes, by running the game. For truck-format or spawner changes, compare `diag_actor_dump` output before and after.
- Doxygen docs: configure with `-DROR_BUILD_DOC_DOXYGEN=ON` and build the `doc-doxygen` target.

## Conventions

- New source files start with the project's GPLv3 header (copy it from a neighbour such as `GameContext.cpp`, add your own copyright line). Vendored third-party code keeps its own license header.
- Match the style of the surrounding code: 4-space indentation, `m_` member prefix, `RoR::` namespace. The full style guide is on the wiki: https://github.com/RigsOfRods/rigs-of-rods/wiki/Coding-style
- Commit subjects use the gitmoji prefixes from https://github.com/RigsOfRods/rigs-of-rods/wiki/Commit-style (for example `:bug:`, `:wrench:`, `:broom:`, `:books:`, `:angel:Script:`). One logical change per commit.
- When drafting a commit message, add a `MERGE NOTES:` paragraph for anything content creators will notice but can't see in their files: magic constants and thresholds, heuristics, new limits, changed defaults. Example: `MERGE NOTES: introduces a magic flarelight-merge threshold distance '0.6' to avoid clogging shader params`. When you report your work, list these too, so the human can write them into the commit.
- The working tree uses CRLF line endings (`core.autocrlf`). Don't rewrite line endings of files you edit.

## Where things are documented

| Topic | Location |
|---|---|
| Class-level codebase overview | `doc/doxygen/CodebaseOverview.md` |
| Script API (game, server, script-to-script) | `doc/angelscript/` - update it when you change bindings |
| Example and gadget scripts | `resources/scripts/` |
| Content file formats (user-facing) | https://docs.rigsofrods.org/ |
| Dependencies and CMake options | `BUILDING.md`, `DEPENDENCIES.md`, `conanfile.py` |
