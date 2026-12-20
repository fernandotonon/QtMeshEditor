# Studio milestone • initial local production slice

This report describes the first milestone. See [subsequent neural video and playback changes](video.md) for the current capabilities.

## Phase 0 • Discovery

The [assessment](architecture.md) records the baseline, dependencies, nine architectural decisions and incremental plan. Repository and build inspection found a viable CLI render path, an existing Canvas image engine and separate model-specific workers. A local Ogre isometric test produced a still from a game mesh. No GPU inference benchmark was run. The first priority was a separate Studio target with a host registration seam.

## Phase 1 • Workspace and project

* Added src/Core/Platform, src/PlatformShell.cpp, Studio Project and Session, qml/Studio, shell integration, launch routing, qrc and CMake wiring. The editor retains its native scene and Canvas retains its graph. Direct launch with a .qtstudio path opens the production.
* Project v1 supports manual story and cast editing, linked images and meshes, shot editing, take approval, per-language lines and atomic persistence. A single-writer lock protects against concurrent GUI and CLI edits. Local drafts work without accounts or media binaries.
* Tests exercise round trips, failed validation, locking, reorder, duplication, undo, project launch, switching, retained views and staging a prompt before Canvas is loaded for the first time. Manual harness checks covered 800 and 1280 pixel widths and in-app preview playback. No separate UI memory benchmark was taken.
* Scope stops at one editable ordered storyboard. The next priority was to verify real production with optional external tools.

## Phase 2 • Production

* Added Studio Production, renderer CLI, typed provider dispatch, Canvas handoff, background cancellation and completion reporting, three linked timeline rows, Jobs history and StudioPlayer. Local media includes still motion, clip trimming, Ogre-rendered stills and eSpeak NG narration. Explicit approvals gate export. FFmpeg makes a master and muxes audio and subtitles per language. No model distribution or backend service changes.
* Built the unified application and UnitTests, the standalone Qt-only renderer and the renderer target inside the main build. The opt-in tests/studio_smoke.py passed for both renderer builds. The test runs real FFmpeg and eSpeak NG with disposable sources and verifies decoded output, two language tracks, repeated exports and reused takes. Studio_test.cpp includes an injected mock with a distinct provider ID. The final selected regression run passed 623 tests across 43 suites in 56.7 seconds. It covered Studio, launch handling, workspace switching, Canvas, Editor and related UI and asset regressions. Full release CI was not run.
* A private sample outside this repository used six original Blender stills staged from game GLBs. The editable 36-second project has two recurring proxy characters, one location, six six-second takes and manually adapted English and Brazilian Portuguese lines. Each MP4 decoded to 864 frames at 960 × 540 and 24 fps, with AAC audio, six timed subtitle cues and a matching SRT. SHA-256 stream hashes matched across decoded picture tracks and differed for audio. No proprietary script, asset or sample media is distributed here.
* A separate three-second GLB smoke run exercised the actual Ogre subprocess, generated 72 frames and produced two localized MP4s. The project and output files live outside the repository. This tests a static camera reference.

### Measurements

One local run on Apple M5 with 24 GiB unified memory, FFmpeg 9.0.2 and eSpeak NG 1.52.0. The 36-second two-language CLI job including all six motion takes took 8.24 seconds wall time. macOS time -l reported 181,387,264 bytes maximum resident set size. Those figures exclude Blender source preparation. The three-second Ogre test took 1.75 seconds and reported 176,144,384 bytes. Process accounting does not measure aggregate concurrent memory or GPU residency. These observations are specific to these files, software and system load. No RTX, MLX, CUDA or neural video measurements were made.

### Limitations at the end of phase 2

1. Extend the fixed production pipeline to typed Canvas video nodes with caching, retry and isolated worker negotiation. The current bridge stages AI image prompts for manual review and links image outputs. FFmpeg creates motion from a still. The initial slice did not include neural video or speech providers. Benchmark memory, review exact model licenses and add explicit install controls before shipping any such provider.
2. Add animated Ogre camera sequences, conditioning passes and richer editing. The current timeline has ordered pictures, voice and captions. Remaining work includes independent music and effects, splitting, transitions, burned-in captions and named social presets.
3. Add episodic editors, validated AI screenplay proposals, translation review, multiple character voices and localized picture overrides. Today the languages share one picture cut. eSpeak is a basic synthetic voice. Narration, subtitle wording and proper names need human review.
4. Add interrupted-job recovery and retention controls. The current one-at-a-time worker preserves intermediate files and permits manual retry. It does not resume a crashed run or enforce an inference memory budget. A standalone GUI, dynamic plugin ABI and cross-platform distribution checks are deferred.


## QtMesh Platform 4.0 local production milestone

### Phase 3 • Assets and rendering

* Studio registers an optional local Blender Cycles provider. Blender.cpp launches the bundled blender_worker.py using the installed executable. Scene input uses its camera and animation. Model input provides staging, lighting and camera motion. The provider retains its intermediate frames. Studio can link Canvas images, models and completed GLB exports with origin metadata. The host loads Studio project commands in the same header as Editor and Canvas.
* On an M5 Mac with 24 GiB of unified memory, a private 48-frame animated hammer scene took about 132 seconds for generation and export at 1280 × 720. A rigged character rendered 24 frames at 640 × 360 in about 18 seconds. Both ran through the Studio CLI. These are elapsed times for specific scenes and exclude asset preparation. Aggregate CPU and GPU memory was not measured.
* The Blender smoke test renders a disposable keyed scene and OBJ, verifies missing-runtime diagnostics, checks retained frames and decodes both clips. A separate local Kimodo run on a rig without clips produced one skinned GLB with Walk, Run, Idle and Jump, each with 105 animation channels. The public template contains only the graph and prompts. Private source files, weights and renders stay outside the repository.
* The end-to-end character test also ran the template's CLI steps with the supplied ranger prompt. Local FLUX.2 produced the input image. TRELLIS.2 reconstructed a textured mesh with 299,988 triangles. Pinocchio fitted a 19-bone skeleton. The exported GLB contained one skin and four clips with 57 channels each. This specific rig showed arm distortion during retargeting. Inspect deformations before using the clips in a production. The promo uses a separately posed scene with keyed movement and three Blender shots exported by Studio.
* Next work includes additional conditioning passes and direct workflow editing for media nodes. The existing handoff links completed files and requires the caller to keep them on disk.

### Phase 4 • Writing, localization and editing

* Story.cpp runs a locally selected GGUF model in the host's existing Canvas planner process. Session validates drafts, requests explicit review and stores approved edits as a single undoable change. A local Qwen3.5 9B Q4 test drafted and translated two shots to Brazilian Portuguese in about 17 seconds. Review narration and translations before production.
* Production.cpp and Speech.cpp add character dialogue, linked recordings, timing offsets, effects and music mixing. Studio supports non-destructive splits, fades and delivery presets. The media smoke test covers bilingual export, reusing visuals and mixing recorded and synthesized speech. The timeline still follows storyboard order.
* Next priorities are episodic and location editing, per-language picture overrides, lip sync and independent track editing. Automatic retention and recovery, resource budgets and standalone GUI packaging remain open. Local tools and installed models are optional. No cloud API is needed.
