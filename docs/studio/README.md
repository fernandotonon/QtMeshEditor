# QtMesh Studio

[Stage and render an animated 3D scene with QtMesh Cinematic](cinematic.md)

Studio creates a narrated video from a storyboard. It shares the application with Editor and Canvas. Use the main toolbar to select **Studio → New**. You can also pass an existing project path directly to the QtMeshEditor executable. Use a new filename ending in `.qtstudio` in a writable folder.

Choose [local video models and 3D camera options](video.md) for Wan text-to-video, image-to-video or an Ogre turntable. FFmpeg is still the default. If Blender is installed, choose **Blender Cycles** to render an animated scene or model directly into a take.

## Local writer

Enter a brief under Project and optionally add character biographies. Open **Local writer** on the left. Select a GGUF language model from the configured AI models directory, choose the shot count, and draft a storyboard in the current language. The writer reuses the local Canvas planner process. Select **Append shots** only after review. Appending preserves existing cards, including the starting blank card. Delete that card if unused. New shots contain editable descriptions, durations, visual prompts and narration. Choose your renderer and generate takes separately.

To translate a storyboard of up to 12 shots, choose the source under Language, pick a different target in Local writer and select **Propose translation**. Check dialogue, lengths and names. Applying updates target text and preserves the chosen video. Undo reverts the whole edit. Audio recordings are separate files and cannot be translated by this action. Large briefs or an invalid JSON response can require a shorter request. No cloud endpoint is used.

## Reopen a project

Choose **Recent** beside **Open** in the Studio header. It remembers up to ten projects
you successfully created or opened on this machine. Reopening a project moves it to the
top. Missing files are skipped. This list is separate from Editor’s recent models.

## Your first cut

1. Enter the project title and story on the left. Use **+** by Characters to create a character, write a biography and link a portrait or mesh. Check the character on a shot to keep a cast list.
2. Select a card. Fill in its description, choose **Image, clip or mesh** and select a local file. To use a character portrait or mesh as the picture, choose the same source file here. A link in the cast library does not generate a shot by itself.
3. Choose **Fit** to show the complete frame. **Push in** and **Pull out** animate a centered 12% zoom that can crop edges. Clips support a start trim in seconds and hold their last frame if short. Source audio is discarded. Choose 1–60 seconds per shot.
4. Press **Generate take**. A local worker makes a new MP4 and thumbnail. Inspect the result in the center, use **Play** and tap the video to pause. Select a take and **Approve take**. A regeneration preserves earlier takes and the existing approval. Verify the checkmark before exporting.
5. Use **+ Shot**, **Copy**, the arrows and **Delete** to edit the cut. A copy starts as an unapproved draft. The three timeline rows follow the storyboard. Click a segment to select the corresponding shot. Use the side panel scrollbars to reach all settings.
6. On the right, choose a language and enter narration for each shot. Optionally enter a separate subtitle. Blank subtitles fall back to narration. Blank narration gives silence. Start with short sentences. If speech overruns a shot, shorten the line or extend and regenerate that shot.
7. On the left, set resolution, frame rate, narration volume and track switches. **Export MP4** produces the current language. **Export all** produces English and Brazilian Portuguese by default and includes Spanish or Italian once selected. Enter translations manually or review a local writer proposal. Check every language first. The picture is shared.
8. Play the resulting files from the language buttons beside **Jobs**. With a take or export selected, **Folder** opens its directory. The job includes a silent master, localized H.264/AAC movies, optional selectable text subtitles and matching SRT sidecars. Turn on captions in your player. Jobs shows previous attempts and errors.

### Narration and music

Under **Language** in the right panel, select a **Narrator**, enter a line and press **Preview voice**. Adjust speed from 70% to 140%. Preview uses the current text and runs locally without making or approving a take. The narrator and speed apply to every shot for the selected language. A new export uses the saved preferences. Earlier exports retain their original audio.

Existing projects default to eSpeak NG at 100% speed. On macOS the list also includes voices reported by the system. Restart Studio after installing voices. If a project's voice is unavailable, choose a replacement before exporting. Check pronunciation and usage rights before sharing a recording. [Optional Kokoro setup](speech.md) adds a separate neural speech worker.

Under **Dialogue**, choose a character and a voice. Their voice is shared across their shots in this language. A line of dialogue follows narration with a quarter-second gap. Use **Speech delay** for an opening pause or choose **Use recorded speech** to replace both synthesized lines in this shot and language. Select a different subtitle if needed. An overrun of up to 15 % is tempo-fitted to the shot; longer audio stops export and identifies the affected shot. Use **Delivery** and `[pause N]` markers to direct a line ([details](speech.md#directing-a-line)).

Under **Output**, enable **Speech** and set **Voice %** for the export. Link separate music and sound effects files, adjust each volume and optionally lower music automatically while people speak. Both tracks start at the beginning of the movie and stop at their own duration or the end of the movie. Keep the linked audio with the project. Resynchronize timed effects after picture edits.

### Editing cuts

Split an approved shot at a whole second under **Edit cut**. Both parts refer to the original video. The first keeps the speech and full source take, the second starts without lines. Review speech timing after splitting. The original shot can be restored with Undo. Fades to and from black are applied on export. Output presets set the delivery resolution and frame rate without cropping approved takes. Portrait outputs may have letterboxing.

### Canvas images and animated models

On builds with local image generation, enter an image prompt and press **Stage in Canvas**. This adds a node to your current Canvas graph. Check the node and the installed model, then run it in Canvas. Return to Studio and choose **Use Canvas asset** to link a completed image. You can also start with an existing Canvas image. Keep the source on disk.

For an animated character, run **Canvas → Templates → Animated character - TRELLIS** through **Export GLB**. Switch to Studio, choose **Blender Cycles**, then **Use Canvas model** and the **Export GLB** result. Select one of the named clips, set a duration and generate a take. Repeat with the same model to reuse the rig. Studio links the completed asset in the Canvas cache. Save a copy and relink it before clearing that cache.

FFmpeg motion applies a camera move to a still. Pick Wan in the shot generator to synthesize new frames. Video weights are optional and live outside the repository. Manage Canvas image models through the existing AI model settings. Check model and asset rights for your intended use.

## Requirements and recovery

* Project editing works offline without media tools. Local generation requires an FFmpeg executable with libx264, AAC, zoompan and mov_text. Install eSpeak NG with its voice data for the default narrator, or choose another installed voice. These are external programs. Make them available on PATH or under the application data folder in `studio/tools/bin`. The macOS lookup also checks common Homebrew locations. Restart the app after changing the launch environment.
* Qt Multimedia provides inline playback when installed. Use **Folder** to play the MP4 externally if the backend is missing. GLB, glTF, OBJ and mesh inputs use a separate QtMesh Ogre renderer for stills and orbit sequences. The result depends on available materials, resources and camera framing.
* Field edits save when editing finishes. Leave the field to commit the edit. Undo and redo cover recent project edits in the current session and reset at a production checkpoint. One writer can edit the project at a time. Finish or cancel a job before switching projects.
* Back up the document, adjacent `.qtstudio.media` directory and linked source files together. Moving only the document breaks relative references. Jobs use fresh directories, so retries preserve previous files. Disk usage grows with each attempt. Cancel stops the active process. Retry by generating the shot or exporting again. A crash may leave a Running record and partial files. Use trusted local projects and media only.

See the [developer guide](development.md), [architecture assessment and decisions](architecture.md) and [milestone report](milestone.md).
