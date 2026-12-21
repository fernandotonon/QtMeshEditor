# QtMesh Platform • Architecture assessment and decisions

## Phase 0 • Baseline at 6e9e8f55

* Startup and lifetime — src/main.cpp selects CLI or QGuiApplication with Qt Quick Controls Basic. MainWindow owns the QQuickView, editor context, MCP and Ogre scene. EditorViewport embeds native Ogre windows. Keyboard, drop and render timer routing depend on the active workspace. macOS close uses _exit after ML teardown. Workers must stop before that point.
* UI — EditorWindow.qml contains the resizable Editor and a retained lazy WorkflowCanvas.qml. CanvasWorkspace.cpp hardcodes two exclusive actions and bridges the shell. Generalize that seam. Keep native rendering inside Editor and preserve the current scene and graph across switches.
* Canvas — CanvasWorkflow owns a typed operation table, validation, revisions, QUndoStack, QSaveFile serialization and asynchronous CLI processes. CanvasPlanner adds local and remote planning with explicit approval. The engine is separate from QML but operations and artifact types assume asset pipelines. Reuse its actual image artifacts and CLI boundary first. Extract a common node executor incrementally before promising video graph editing.
* Assets and rendering — AssetBrowserController, MeshImporterExporter and ProjectPackager address editor assets and scene GLB interchange. They are not episode stores. ModelIsometricRenderer, ModelTurntableRenderer, MeshDepthRenderer and AnimationControlController offer camera and animation primitives. Reuse the isometric CLI in a child for stills without touching the live scene. More render passes need explicit contracts.
* Inference — AIModelCatalog, model download helpers, LLMManager and SDManager handle specific models and workers. Optional local and cloud paths exist. There is no general cross-model scheduler. Keep their initialization and credentials out of Studio. The existing Canvas image generator can supply an approved reference.
* Accounts — QtMeshCloudSession, CloudCredentialStore and QtMesh ID belong to the authenticated host. Studio needs no account. No tokens, endpoints from project documents or private backend code cross the boundary.
* Delivery — CMake builds the application, qrc, GoogleTest UnitTests and split suites. GitHub deploy and Docker workflows have optional backend combinations. Keep media tools runtime-only, add deterministic tests and a separate explicit media smoke run. No package ID or release workflow changes.

## Decisions • accepted for the first milestone

1. **Monorepo** — keep first-party Core, workspaces and source-level SDK interfaces in this MIT repository. Leave game and cloud code, assets and release cycles separate.
2. **Workspaces** — register IDs, labels and QML entry points at startup. Keep Editor as the host-owned initial surface. Lazily load and retain additional views. Pause hidden previews. The shell owns activation, focus and shutdown.
3. **Plugins** — prefer explicit static registration and capability lookup. Trusted application code supplies factories and executors. Documents carry data and IDs only. No plugin ABI, library scanning or executable paths from projects.
4. **Shared services** — extract only surfaces with a consumer. Core provides registration, artifact paths and execution contracts. Adapters connect Canvas output and the renderer. Studio owns versioned production data, approvals, progress and undo. Leave credentials, downloads and scene editing with current owners until another caller needs them.
5. **Runtime isolation** — run local tools as cancellable processes with one job at a time per project. AI workers can later negotiate device, memory and cancellation over a versioned protocol. Never install weights as a side effect of opening a project.
6. **Build** — separate static Core and Studio targets. Reuse the same production code in a small headless target. A future independent shell can supply its own host adapters. Root configuration still has Editor dependencies.
7. **Licensing** — no redistribution of tools, weights or campaign IP in this change. Review each [Qt module and license](https://doc.qt.io/qt-6/licensing.html), [FFmpeg build configuration](https://ffmpeg.org/legal.html) including GPL-enabled libx264, codec rights and [eSpeak NG](https://github.com/espeak-ng/espeak-ng) GPL terms before packaging. Require model-specific provenance, commercial permissions and redistribution review before enabling a model package.
8. **Cloud** — future providers receive a host credential handle with explicit consent per submission. Offline editing and export stay independent. No new cloud dependency.
9. **Compatibility** — retain existing Editor and Canvas commands, documents and app identifiers. Studio uses a versioned JSON file with atomic replacement and separately retained artifacts. Reject unknown versions. No migration of existing scenes.

```mermaid
graph TD
  Shell[QtMesh Platform shell] --> Editor[Editor + Ogre]
  Shell --> Canvas[Canvas QML]
  Canvas --> Graph[CanvasWorkflow]
  Shell --> View[Studio QML]
  View --> Studio[Studio library]
  CLI[Studio render CLI] --> Studio
  Studio --> Core[QtMesh Core]
  Shell --> Core
  Graph --> Tools[QtMesh CLI]
  Studio --> Media[Local media providers]
  Media --> Video[Isolated qtmesh_sdcli video worker]
  View --> Surface[Qt Multimedia sink and software preview]
  Shell --> Downloads[Shared ModelDownloader]
  Media --> Tools
  Media --> External[FFmpeg and eSpeak NG]
```

## Incremental plan and risks

1. Register Studio. Test switching, document validation, stable references, editable story and storyboard and atomic reopen.
2. Generate short local takes, select explicitly, preview and compose one master with independent speech and subtitle tracks. Verify interop with real decoders, failed runs, cancellation and retry. Guard against stale approvals, overlapping writes and absent optional tools.
3. Extend stills to animated camera passes, depth and normals after measuring process startup and GPU pressure. Keep deterministic footage distinct from stochastic results.
4. Add episode libraries, approved translation proposals, per-speaker voices and per-language shot overrides without duplicating visuals.
5. Extend the graph engine with a versioned media type registry, isolated AI runtimes, benchmarked memory budgets and model licenses. Then add lip sync, richer timeline operations and separate distributions.
