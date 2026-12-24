# Agentic Canvas

Select **Canvas** in the main toolbar. Switch to **Editor** to inspect a model or **Studio** to assemble a video. Switching keeps the scene and workflow open for the session.

## Build and run

Choose **Templates → Prop from image**, click **Choose file…** on the **Image** card, and run the workflow. **Generate model** uses the editor CLI’s backend selection by default. You can also choose TRELLIS.2, Pixal3D, TripoSR, TripoSG or TripoSplat on the card. Model installation, hardware requirements and download behavior follow the corresponding CLI command.

The library groups common tasks by stage. **More tools** reveals specialist operations such as lip sync, texture baking and report comparison. Search includes these tools and individual modes. Searching for “FBX” adds **Export model** with FBX selected. Only tools available in the current build appear in the picker.

| Stage | Cards |
| --- | --- |
| Start | Image, Import model, Generate model |
| Mesh | Repair mesh (with **Fix normals**), Simplify mesh, Retopology, Segment mesh, Unwrap UV |
| Materials & motion | Generate texture, PBR material, Rigging, Generate motion |
| Output | Model report, Export model |

**Image** starts in **From file** mode. Choose **Generate** to use a prompt or **Edit** to change a connected image with a prompt. Switching away from Edit disconnects its reference. Undo restores the connection and previous settings. **Export model** defaults to GLB and also offers FBX, OBJ, STL, Ogre mesh and PlayStation TMD. Run it, then use **Save artifact** to copy the result.

Click an output port to see compatible next steps. Pick one to add and connect it in a single undoable edit, or click an existing input port. Click the background to cancel. Edit parameters directly on each card and use its actions menu to disconnect an input. Collection, lip-sync and comparison nodes have a second input. Shift-click to select multiple nodes, then choose **Group selection** from a card’s actions menu. Drag the background to pan, scroll to zoom, and click the minimap to navigate. Auto layout places each node after both of its inputs and can be undone in one step. A node’s Run button explicitly creates a new revision. Run workflow reuses cached results and schedules shared prerequisites once. Use **Cancel** on the active node or **Cancel workflow** in the library to stop the active operation and clear queued work.

**Assets** lists finished outputs and previous revisions. Click a card thumbnail or choose **Expand preview** in Assets to see the full image. **Save image** saves the displayed image, including a rendered preview for a mesh. Open the artifact folder to inspect a report or reveal its supporting files. **Save artifact** exports a single file or copies a multi-file revision as a bundle. **Open in editor** creates a working copy of a mesh. To continue a branch with a manually edited mesh, insert a **Manual edit checkpoint**, open the upstream result in the editor, save the edited file, and choose it in the checkpoint inspector.

**Batch inputs** on an import node duplicates its downstream branch for each selected source. External prerequisites shared with another branch remain connected. Undo removes the batch as one edit. Run the workflow to process the new branches sequentially.

## Plan with a model

Choose **Plan with agent…** and select a model from the same catalog as editor chat. If chat already has a model loaded, Canvas selects it on the first open. Use **AI Model Settings** to download or add a model once for both. **Use a custom endpoint** reveals the optional OpenAI-compatible settings for Ollama or another provider. The environment variables `QTMESH_CANVAS_ENDPOINT` and `QTMESH_CANVAS_MODEL` can supply defaults.

The send button submits the request, recent turns, registered operations, opaque node IDs, connections and output availability. File paths and artifact contents are omitted. Remote HTTP providers require HTTPS. The optional bearer key remains in the dialog. Local inference uses the chat model settings in a dedicated child process and releases its model when finished. Canvas proposals use the workflow operation registry and require review.

Compatible HTTP providers can discover operations, inspect graph and artifact availability, and validate edits through read-only tool calls before submitting a structured proposal. Turn off **Use structured tool calls** for servers that only support text replies. Both response formats open as an editable JSON proposal. **Validate and apply edits** commits it as one undoable graph change. **Approve edits and run workflow** also schedules execution if all inputs are ready. Select missing source files locally. A later request receives the current graph and up to four recent turns from the same endpoint and model. Conversation stays in memory for the current workflow and can be cleared from the planner. Neither provider receives a shell, file selection tool, cloud upload action or direct execution tool.

Example proposal for an empty graph:

```json
{"edits":[
  {"action":"add","id":"source","op":"Import mesh"},
  {"action":"add","id":"repair","op":"Repair mesh"},
  {"action":"connect","from":"source","to":"repair"}
]}
```

The planner also accepts `set` with an ID and string value, `remove` with an ID, and `secondary:true` on a connection. New IDs are aliases resolved within the proposal. The graph rejects unknown operations, invalid references, incompatible ports, cycles and agent-supplied source paths before approval.

**Generate motion** takes a rigged mesh and a text prompt. Choose Kimodo with automatic, grip, open-hand or pointing poses, or the QtMesh motion backend when available. **Rigging** offers full rigging and skinning, skin weights or a facial rig.

Cards group existing operation names. Projects and planner proposals still use the individual operation IDs, such as `Import mesh`, `Generate image`, `Edit image` and `Export FBX`.

## Production workflows

**Templates → Animated character - TRELLIS** starts with an editable full-body character prompt. It runs local image generation, TRELLIS.2 reconstruction and rigging with skin weights. Four Kimodo branches use that same rig to create Walk, Run, Idle and Jump. Three Collect animations nodes combine them into a single GLB. On the final **Export model** card, keep **GLB** selected and run the workflow. Review anatomy and skin weights before relying on the result. This template needs the local image, TRELLIS.2, rigging and Kimodo backends and their model files. Loading it does not install weights.

The bundled templates cover game characters, image-based props, animation baking and asset factories. **Save reusable template** strips local source paths and result references. Opening a template uses the same validated loader as opening a project. Saving over an existing project archives the previous file in its adjacent `.revisions` directory. **Open saved revision** restores a prior graph.

Use **Model report** to check quality, skin weights, mesh statistics or the GPU memory budget. Use **Compare statistics** to inspect two JSON reports. Use **Compare meshes** (under More tools) to measure how far two models differ: connect the reference mesh to the first input and the revised mesh to the second. The report lists vertex, triangle, boundary-edge and degenerate-triangle counts for each, plus the two-way surface distance. The directional mean, RMS and maximum are distances in scene units; `meanPercent` and `maxPercent` express the symmetric mean and the largest deviation as a percentage of the combined bounding diagonal. An extra or missing part appears on the side that carries it. Both meshes are compared in world space, so a sub-unit model that the editor auto-scales on import is compared at its scaled size. For a remote gate, select an artifact in Assets and choose **Run QtMesh Cloud quality gate**. After confirmation the existing scan CLI fetches rules, scans the revision directory and uploads its findings. It uses the configured QtMesh Cloud endpoint and ingest token from `QTMESH_CLOUD_TOKEN` or `QTMESH_TOKEN`. The planner cannot trigger this action.

**Fix normals** recomputes shading normals on every submesh with area-and-angle weighting, leaving positions, UVs and materials unchanged. It needs a static mesh; a rigged model, or one with blend shapes, is refused with a clear message, so run it before **Rigging**. The same operation is available as `qtmesh modeling <file> --op weighted_normals --submesh all -o out.glb`, and the CLI comparison as `qtmesh mesh-compare <a> <b> [-o report.json] [--samples N]`.

## Engine and extension API

`CanvasWorkflow` owns graph edits, scheduling, validation, observer signals, immutable file revisions and undo history independently of Qt Quick and Ogre. The registry declares the display name, category, input types, output type, fixed CLI command and flags, suffix and parameter schema. Add an entry for an existing CLI operation, map any parameters to individual argv entries, and define the output contract. Operations producing multiple files write into their own revision directory. Commands, executable paths and arbitrary argument lists cannot be supplied by a graph.

Graph files are version 1 JSON. Each node has an ID, operation, position and value. Primary and secondary inputs store the parent ID and stable edge ID. Optional group IDs, cached output path, revision history and cache signature survive Save/Open. Projects reference local artifact files. Moving a project to another machine may require choosing the inputs again.

Edits invalidate only affected descendants. The scheduler walks both input edges in dependency order. Cache signatures incorporate operation parameters, upstream revision paths and executable metadata. For generation operations the signature also records local model file metadata and the default seed. Set `QTMESH_CANVAS_MODEL_VERSION` to identify externally managed model revisions. Source imports intentionally retain the selected snapshot until explicitly rerun.

CLI workers own their Ogre contexts. One runs at a time per workflow, including thumbnail rendering. Generation progress uses the existing predictor callback. Cancellation clears the queue and gives generation backends time to stop sidecars before a watchdog terminates a blocked worker. Unix workers use separate process groups. GUI-side scene import/export stays on the editor thread. Prior successful revisions remain available in Assets after invalidation or failure.

## Verification and limits

The Canvas tests cover graph edits, types, cycles, persistence, caching, cancellation, backend errors, template portability, batch undo, and approval of a proposal returned by a local HTTP test server. CLI integration tests exercise real mesh import, optimization, repair, report comparison and export. Run the focused suites with `UnitTests --gtest_filter='CanvasWorkflow.*:CanvasWorkspace.*'`.

Model-dependent operations require the corresponding editor build features and models. QNM has no registered production backend. Local artifact revisions and project save history currently require manual cleanup. The Cloud gate requires a configured account. A provider protocol test does not verify the quality of plans from a particular model.
