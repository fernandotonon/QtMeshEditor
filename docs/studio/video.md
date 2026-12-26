# Video generation in Studio

## Blender Cycles

Studio detects an optional local Blender executable on PATH, in the standard macOS application folders and in Blender Foundation folders on Windows. Set `QTMESH_BLENDER` to an absolute executable path before launch to override discovery. No Blender installation or external Python is required for the rest of Studio. On machines without Blender, an existing Blender project remains editable and its completed takes remain playable.

Choose **Video generator → Blender Cycles**. Start with a small output size and a short duration.

* For an authored movie, select a trusted `.blend` file with an active camera. Set the frame offset from its start frame. Studio samples the scene at the output frame rate and renders the requested duration. Camera cuts, character rigs, animation, lights and materials come from the scene. Keep linked assets available. Embedded scripts, compositing, sequencer output and scene audio are disabled. This is not a sandbox. Use trusted scenes only.
* For GLB, glTF and OBJ, choose a static camera, full orbit, arc, dolly in or dolly out. Set elevation, azimuth and a lighting preset. GLB and glTF accept a named imported NLA animation. A missing name produces a diagnostic with available tracks. Framing uses initial mesh bounds. A character travelling far from the origin may leave the frame. Use an authored camera for such shots.
* Adjust Cycles samples or force CPU for compatibility. GPU discovery checks the render devices exposed by Blender. Cancellation stops the subprocess. Completed PNG frames and a render manifest remain beside the take under the job folder. Studio never saves over a source scene. The standard approval, preview and localized MP4 workflow applies.

## Make a take

In the right panel choose **Video generator**. The default FFmpeg option works with stills, local clips and models. Choose **Orbit** on a mesh for an actual Ogre turntable, or set azimuth and elevation to render a single view. Orbit retains the individual PNG frames, supports up to 240 frames and limits frame area to 1920 × 1080 pixels.

For local diffusion choose a model and **Text to video** or **Image to video**. Text mode ignores any linked shot image. Image mode accepts an image, a Canvas image or an Ogre mesh render as the first frame. Choose **Generate take** after reviewing the duration and cost. Generated shots run 1–6 seconds. Start with a one-second shot, especially on a laptop.

### Keeping the subject recognizable

* Start with a sharp, well-lit reference showing the subject at the intended size. In the visual prompt describe one visible action and the camera. Keep plot and dialogue in the script or narration fields. For example, try “Close view of a steel hammer on an anvil. Orange sparks rise and fade. The camera stays still.”
* Wan's optional **Return to first frame** supplies that same image as the final reference. Use this for small changes in a fixed composition. Leave it off for a character crossing the screen or a moving camera. A reference guides the model. It does not guarantee identity or a seamless loop.
* Select the generation resolution directly above **Advanced**. Selecting a preset also sets its sampling steps. Change the steps, seed or negative prompt in **Advanced** afterwards. For unwanted defocus or a moving camera try “out of focus, blurry details, camera shake, warped shapes” as a negative prompt.
* Use **Orbit**, direct animation or imported rendered footage when precise timing and geometry matter. A larger export cannot recover details missing from a generated take.

| Wan preset | Landscape pixels | Default steps | Intended use |
| --- | --- | --- | --- |
| Draft | 384 × 224 | 12 | Testing the runtime. High risk of blur and subject loss |
| Medium | 640 × 352 | 20 | Faster preview on limited hardware |
| Detail | 832 × 480 | 36 | Default for new Wan shots. More time and memory required |

For existing shots, select **Detail** again to apply the new step count. Choose **1280 × 720** or higher for delivery if you want to retain the extra detail. In **Advanced**, Wan uses a default negative prompt to discourage blur, flicker, and malformed anatomy. Enter your own negative prompt to replace it, or leave the field blank and clear **Anti-blur negative prompt** to omit it. The take records the effective negative prompt. More sampling cannot guarantee faithful motion.

Portrait reverses the dimensions. Square uses 288, 480 or 640 pixels per side. The delivery format is independent and fits the picture without cropping. The older explicit `large` flag still selects Medium or Draft. Existing takes stay unchanged.

### Following a job

The Studio header shows the shot, current stage, elapsed minutes and seconds, and a **Cancel** action. Percentages measure the current stage, not total wall time. Loading and other stages without counts use a moving indicator. Sampling counts denoising steps. The full Wan decoder reports the start of each group of frames within a region. The fraction counts finished groups across regions. Some runtimes buffer updates. Decoding can take longer than sampling. FFmpeg reports encoded frames. Review the new take only after Studio has created the preview and saved the project.

The worker runs locally and exits between jobs. Use **Cancel** to stop a running process. The selected take stays approved when another take is generated. Review the new take with **Play**, pause by tapping the video, scrub using the slider and use **Approve take** when ready. Changing a shot's duration requires a matching take. Export uses the approved takes. Press the language buttons to play a completed export with its narration.

## Local model storage

Open **AI Model Settings → QtMesh Models → Video generation** to download a package in advance. **Download All** and **Remove All** apply only to the editor section. To download on first use, choose a video generator in Studio, complete the shot and press **Generate take**. Confirm the size, license and folder. Once installed, Studio starts the take if the same unchanged shot is still open. If you switch away or edit the shot, start generation again when ready.

Only missing files are requested. Cancel discards the current partial file. Already completed files are kept. An interrupted connection can resume when supported. If a file with the final name has an unexpected size, move it out of the folder before retrying. Downloads come from pinned Hugging Face revisions and are verified against SHA-256 before installation. Opening a project never initiates a download.

Studio discovers the bundled qtmesh_sdcli or a compatible sd-cli. Set QTMESH_SDCLI_HELPER to a trusted executable for another build. The implementation targets [stable-diffusion.cpp at b13a482](https://github.com/leejet/stable-diffusion.cpp/tree/b13a48219d5cdf408edcb93da6cd69b612ed03d3). The helper is isolated from the editor's in-process image backend. Studio uses FFmpeg with libx264 to encode the result and make a thumbnail.

**Model folder** opens a subdirectory under the QtMesh application data directory in studio/models. To put all video weights on another disk, set QTMESH_STUDIO_MODELS to a folder before starting the app. Create one subdirectory per model as listed below. Close running jobs before moving files. Use **Refresh** after copying or removing weights. Studio checks local filenames and sizes. Third-party files must come from a trusted source.

* **wan2.2-5b** has an explicit 8.5 GB installer. It uses the existing QtMesh download manager with pinned revisions and SHA-256 verification for the [Wan 2.2 5B Q4_K_M transformer](https://huggingface.co/QuantStack/Wan2.2-TI2V-5B-GGUF), [UMT5 Q4_K_M encoder](https://huggingface.co/city96/umt5-xxl-encoder-gguf) and [Wan 2.2 VAE](https://huggingface.co/Comfy-Org/Wan_2.2_ComfyUI_Repackaged). See the [Wan model card](https://huggingface.co/Wan-AI/Wan2.2-TI2V-5B) for the upstream license.
* **ltx-2.3** downloads 28.1 GB for [LTX 2.3 Dev](https://huggingface.co/unsloth/LTX-2.3-GGUF) with the video and audio VAEs, connectors and [Gemma 3 12B](https://huggingface.co/unsloth/gemma-3-12b-it-GGUF). Review the LTX-2 community license and Gemma terms. The files require roughly 28 GB before working space.
* **minimax-h3** downloads 42.8 GB using the [FL2VA transformer and H3-specific Qwen3-VL encoder](https://huggingface.co/leejet/MiniMax-H3-GGUF) and [H3 VAEs](https://huggingface.co/Comfy-Org/MiniMax-H3). Review the MiniMax-H3 community license. These files require roughly 43 GB before working space. The cloud Hailuo API is separate and is not used.

The last two profiles are unverified on the target hardware. The interface lists their expected filenames. No weights ship in this repository. A model's license is independent of the platform source license. Check rights for the intended deployment, including use of the outputs.

## Implementation

Studio/VideoModels.cpp registers distinct text and image operations for each profile. A shot's generation.provider chooses a registered ID such as wan2.2-5b.t2v or wan2.2-5b.i2v. Other generation fields include steps, seed, size, anchor, avoidArtifacts, lowMemory and cpuVae. The default Wan configuration reads parameters from the installed files on demand and decodes one latent frame group at a time. Medium and Detail also process overlapping image regions with `--vae-tiling` to reduce peak memory use. Tiling may introduce seams. Disable **Load weights on demand** to use CPU weight storage. The helper must support `--params-backend`, `--temporal-tiling` and `--extra-tiling-args` for the default Wan path. The delivery preset controls aspect ratio and final frame rate. Inference produces 24 fps footage on model-specific frame grids. The raw AVI is retained in the job folder. The normalized MP4 is silent so narration remains independent of the visual track.

A shared lock under the video model root serializes heavy Studio inference across documents. The worker checks free space on the home and output volumes before inference and about once per second during generation. It stops inference below 2 GiB to leave room for swap and project saves. This cutoff cannot guarantee against memory exhaustion. The worker never installs models during generation. The source helper and model storage location are host configuration. Project files contain neither executable paths nor remote commands.

The window uses Qt Quick software rendering. StudioPlayer.qml sends decoded frames to PreviewSurface, which paints the frame with its original aspect ratio. On a build without Qt Multimedia, the folder button provides an external playback path. The desktop regression requires FFmpeg and Qt Multimedia. It uses a moving test pattern and compares the actual painted surface before and after playback, pause and language switching.

```sh
./UnitTests --gtest_filter='MainWindowTest.StudioPlayback*'
```

## Validation on the development Mac

The instrumented Qt Quick test found that the old player advanced its clock while the displayed picture stayed unchanged. The replacement was exercised with real mouse clicks, timed pixel comparisons, pause and switching to a localized export. The selected regression run passed 640 tests in 45 suites, including the optional painted-frame test. A separate headless media test generated, trimmed, localized and decoded clips twice. An Ogre orbit run produced 48 distinct frames in a two-second MP4.

One Wan text-to-video run on an Apple M5 with 24 GiB unified memory used the Q4 package, 384 × 224, 12 steps, seed 437, a 49-frame generation grid and the default Metal backend. Studio exported 48 distinct frames at 24 fps in a 768 × 448 MP4. The run took 1,388 seconds end to end, with sampling complete at roughly 110 seconds. Most of the remaining time was spent converting the latent representation to pixels. A macOS process sample during decoding reported a peak footprint of 10.0 GiB. The resulting motion was visible but the shot lacked detail and did not clearly follow the action prompt. This run was unsuitable for production. Increasing delivery resolution cannot restore detail.

The **CPU VAE (Wan)** option moves the conversion between pixels and latent frames to the CPU while allowing diffusion to run on Metal. This is enabled by default on macOS. Other platforms use their runtime default unless selected. Retain disk headroom for the model, intermediate data and swap. Neither these observations nor the presence of model files establishes real-time performance or hardware compatibility on another machine.

A separate image-to-video test ran the same helper directly on a local reference with CPU VAE, Metal diffusion, seed 25, 12 steps and 25 frames at 384 × 224. The helper took 346.87 seconds, including 54.49 seconds of sampling and 275.27 seconds of decoding. The process reported a peak footprint of about 12.4 GiB. Studio exported the imported result as 24 distinct frames at 24 fps. Visual details changed substantially during generation. The different durations and conditioning inputs prevent a controlled speed comparison with the text-only run.

A later Apple Silicon test with one second at 832 × 480, 24 steps, on-demand weights and temporal groups alone reached a sampled peak of 4.6 GiB during sampling. The full-width decoder subsequently reached a peak of 20.3 GiB. The run was stopped for disk pressure before it produced a take. This led to spatial tiling, the free-space check and the lower default. This was an earlier configuration without spatial tiling.

A follow-up image-to-video run on the same machine completed with Medium, 640 × 352, 20 steps, seed 73, a fixed-camera prompt and Return to first frame. It decoded 14 groups across two overlapping 352 × 352 regions. Studio completed generation and export in 759.54 seconds. A macOS sample at group 9 reported a 7.2 GiB peak so far. FFmpeg decoded 24 distinct frames in the one-second H.264 export. A metal hammer and anvil stayed identifiable, with little motion and a brightness shift at the end. The different inputs, resolutions and conditioning prevent a controlled comparison. This result does not establish text-only or longer-shot quality.

A one-second image-to-video comparison on the development Mac used the same ranger still, prompt, Q4 package, seed 73, 25 generated frames, CPU VAE and on-demand weights. Medium used 640 × 352, 20 steps and no negative prompt. Detail used 832 × 480, 36 steps and the default anti-blur prompt. The local helper took 1,363 seconds for Medium and 4,561 seconds for Detail. The reported peak footprints were about 7.3 GiB each. Detail preserved some extra clothing detail and animated the lights more visibly. Neither take showed the requested head turn clearly. The tests changed multiple settings at once and do not isolate their individual effects. Use Medium for prompt iteration and try a short Detail take before committing to a longer shot.

The selected desktop regression run passed 643 tests in 45 suites. It includes the optional playback test with a real FFmpeg take, progress visibility and removal. Parser tests cover fragmented sampling updates, independent frame counts and progress across multiple regions. The separate CLI smoke test passed bilingual export and take reuse.

Next priorities are improving motion and testing more efficient decoding before increasing clip length. LTX and MiniMax H3 require independent end-to-end validation on hardware with adequate storage and memory. Advanced timeline editing, episodic localization, general video graph execution and standalone GUI distribution remain open.
