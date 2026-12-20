# Studio developer guide

## Build and exercise

The application links Studio, Core and the Qt Quick preview adapter. See [video providers](video.md) for runtime, model storage, frame counts and native playback checks. To build just the command-line renderer with Qt 6 Core and Gui, from the repository root run the following. Use a Qt installation available to CMake or provide CMAKE_PREFIX_PATH.

```sh
cmake -S src/Studio -B build-studio
cmake --build build-studio --target qtmesh-studio-render
build-studio/qtmesh-studio-render --help
python3 tests/studio_smoke.py build-studio/qtmesh-studio-render
```

The optional smoke test needs FFmpeg, ffprobe, eSpeak NG and Python 3. It synthesizes two disposable test sources, trims one, renders both languages twice, decodes the exports and compares picture and audio hashes. Only the optional Kokoro speech worker requires Python at runtime. In a full BUILD_TESTS build, run UnitTests with `--gtest_filter='Studio*.*:MainWindowTest.*Workspace*:MainWindowTest.Studio*'`. Mock generation requires no media tools.

With Blender installed, run `python3 tests/studio_blender_smoke.py build_local/bin/qtmesh-studio-render`. Set QTMESH_BLENDER if the executable is outside PATH. This renders a keyed scene and an imported OBJ, decodes the results and checks retained frames. For an opt-in local writer test, set QTMESH_TEST_GGUF to an installed language model and QTMESH_TEST_HOST to the application executable, then run UnitTests with `--gtest_also_run_disabled_tests --gtest_filter=StudioStory.DISABLED_LocalModelDraftAndTranslation`.

Close a project in the GUI before using its CLI. Run `qtmesh-studio-render example.qtstudio` to export the approved timeline. Explicitly pass `--approve-missing` only for a reviewed batch that should generate and approve missing shots. Add `--renderer /path/to/QtMeshEditor` for model inputs. Output paths are printed on success. A failed run returns nonzero.

## Extension contracts

* **Workspace** — register a unique stable ID, translated name, hint and qrc entry in src/PlatformShell.cpp through QtMesh::Workspaces. The host creates an exclusive QAction. Editor is the initial inline surface. EditorWindow.qml lazy-loads and retains each other view on first activation. A workspace can expose a QML Component named headerTools. The shared toolbar loads it while that workspace is visible. Keep context adapters in the host. Pause playback while hidden and shut workers down before macOS early exit. No shared-library ABI is implied.
* **Core** — src/Core/Platform.h defines project-relative reference helpers, static registration, typed media capabilities and execution callbacks. The host supplies a trusted process runner and progress and cancellation hooks. All process arguments are separate strings. Never take commands or shell templates from a project.
* **Provider** — register an ID, title, input and output media types, dependencies, hardware, license and parameter metadata with a QtMesh::Operation. Return an empty QString on success and a diagnostic on failure. Write only to the supplied new artifact paths. Validate before invoking a runtime. Providers::select matches the requested media pair and optional ID. A requested incompatible ID fails. For multiple implementations set shot.generation.provider or tracks.speechProvider explicitly. Default lookup iterates stable IDs in key order. Studio supplies the registry to produce, so tests can replace providers.
* **Operations** — Image → Clip and Clip → Clip receive source, settings, motion, seconds, trim, video and optional thumbnail. Write a silent H.264 MP4 at the requested dimensions, constant frame rate and duration. Model → Image receives a source and camera angles and produces PNG. Model → Clip renders an Ogre turntable or calls an installed Blender through a bundled worker script. Blender handles its own Python runtime. Text → Clip and conditional Image → Clip run a separately installed video model through the shared helper. The CLI and GUI use the same registry. Text → Speech receives text and language and returns WAV. The compositor normalizes speech to 48 kHz mono, rejects overlong lines and pads with silence. Per-language mux uses stream copy for the picture. Composition currently uses FFmpeg directly.
* **Canvas** — the host stages editable Generate image nodes and exposes completed images and supported mesh artifacts, including exported GLBs. Studio stores a relative path and optional node, operation and version. Canvas owns node editing, model execution and caching. The Studio pipeline is a fixed sequence of typed operations. Arbitrary Studio graph round-trips are future work.
* **Scheduling** — Session holds a writer lock and runs a snapshot on one QThread. Child processes run in order. A cancellation flag is checked between steps and during process waits. UI updates arrive through queued calls. The CLI executes the same synchronous produce function with its own lock. Generating another take never changes the previous approval in the GUI.

## Project format v1

UTF-8 JSON. See Project.cpp for constructors and validation. Top-level id and version identify a production. Settings contain width, height and fps. The ordered shots array is the picture track. Shot UUIDs remain stable through reorder. Each shot has source, characterIds, locationId, motion, camera, seconds, trim, prompt, lines keyed by locale, takes and selected take ID. The language list controls batch exports. Tracks store speech and subtitle switches and volume. Story and character data are editable. Locations, scenes, episodes and additional asset metadata can be carried through the document but have no dedicated editors yet.

QSaveFile replaces the document at checkpoints. Retained media lives under PROJECT.qtstudio.media/JOB-UUID. Job records contain times, request, status and artifact folder. Take records capture input reference and modification time, settings, provider, camera and shot parameters. Export records snapshot ordered take IDs, localized lines, track settings, master and movies. Inputs are linked and may change externally. This records production history without guaranteeing bit-exact regeneration across different tools or changed sources.
