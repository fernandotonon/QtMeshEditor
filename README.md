<div align="center">

# QtMesh Platform

**From idea to animated 3D asset — create, refine, animate and export in one open-source desktop platform.**

[![License: MIT](https://img.shields.io/badge/License-MIT-green.svg)](License)
[![Latest release](https://img.shields.io/github/v/release/fernandotonon/QtMeshEditor)](https://github.com/fernandotonon/QtMeshEditor/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/fernandotonon/QtMeshEditor/total)](https://github.com/fernandotonon/QtMeshEditor/releases)
[![GitHub stars](https://img.shields.io/github/stars/fernandotonon/QtMeshEditor?style=social)](https://github.com/fernandotonon/QtMeshEditor/stargazers)

<a href="https://github.com/fernandotonon/QtMeshEditor/releases/download/4.0.0/QtMesh-Platform-4.mp4"><img src="docs/img/readme/platform-workflow.gif" alt="QtMesh in action: generate a character, rig it, create four motions, inspect the animations and produce a cinematic in Studio" width="800"></a>

**[Download QtMesh](https://github.com/fernandotonon/QtMeshEditor/releases/latest)** · [Website](https://editor.qtmesh.dev/) · [Documentation](https://editor.qtmesh.dev/docs.html) · [Watch the full tour](https://github.com/fernandotonon/QtMeshEditor/releases/download/4.0.0/QtMesh-Platform-4.mp4)

Windows · macOS · Linux

</div>

QtMesh is a free, MIT-licensed, local-first creative platform for game developers, 3D artists and AI creators. Generate a mesh from an image, turn it into a rigged and animated character, refine it in a 3D editor, and export it to your game or video pipeline.

Use AI when you want it and traditional editing tools when you need precise control. Supported local models run on your own hardware; optional cloud services use your own credentials.

## Three workspaces. One creative workflow.

| Workspace | What you can do |
| --- | --- |
| **Editor** | Inspect, edit, texture, rig, animate, optimize and validate 3D assets. |
| **Canvas** | Connect AI models and mesh operations in reusable visual workflows, or ask an AI agent to plan a workflow. |
| **Studio** | Storyboard scenes, review rendered takes, add narration and subtitles, and export videos in multiple languages. |

### Canvas — Generate and automate

![Canvas graph generating a character with TRELLIS.2, rigging it, generating four motions and exporting a GLB](docs/img/readme/canvas.jpg)

- Generate textured meshes from images or prompts with supported models.
- Combine retopology, mesh repair, UV unwrapping, rigging, motion and export in reusable workflows.
- Start with built-in templates, reuse cached results, batch inputs and open generated assets in Editor.

[Explore Canvas workflows →](docs/agentic-canvas.md)

### Editor — Make assets your own

![Editor displaying the ranger character, a 19-bone rig and animation keyframes for four clips](docs/img/readme/editor.jpg)

- Edit meshes, materials, PBR textures, skeletons, skin weights and animation clips.
- Generate motion from text, capture body and facial performance, and drive lip sync from audio.
- Retarget and merge animations, generate LODs, validate geometry, and bake animations for real-time rendering.
- Import and export formats including FBX, glTF/GLB, OBJ, STL and Ogre Mesh (format capabilities vary).

[Explore Editor →](https://editor.qtmesh.dev/docs.html#workspace-editor)

### Studio — Turn assets into stories

![Studio with the Night Watch storyboard, rendered ranger character and shot timeline](docs/img/readme/studio.jpg)

- Build a storyboard, organize characters and assemble shots from images, video clips or 3D assets.
- Generate and review takes using supported renderers, including Blender Cycles when installed.
- Create localized narration and subtitles, then export language-specific MP4 files.

[Explore Studio →](docs/studio/README.md)

## Get started

Download the latest complete release for your operating system from [GitHub Releases](https://github.com/fernandotonon/QtMeshEditor/releases), or install using a package manager:

| Platform | Install |
| --- | --- |
| Windows | `winget install FernandoTonon.QtMeshEditor` |
| macOS | `brew tap fernandotonon/qtmesheditor && brew trust fernandotonon/qtmesheditor && brew install qtmesheditor` |
| Linux | `sudo snap install qtmesheditor` |

ZIP, DMG, Debian, RPM and Flatpak packages are available for supported releases. The CLI is also distributed via Docker.

### Try your first workflow

- **Already have a model?** Open an FBX or GLB in Editor, inspect the mesh, preview animations and export it.
- **Start with an image?** Open Canvas → **Templates → Prop from image**, select a reference image and run the workflow.
- **Create an animated character?** Choose the **Animated character - TRELLIS** template to build a character with walk, run, idle and jump clips.
- **Make a cinematic?** Open Studio, create a project and generate your first shot from an image, clip or mesh.

AI workflows may require separate model downloads and compatible hardware. Check [AI model setup and requirements](docs/AI_MODELS.md) before running a model for the first time.

## AI models and integrations

| Task | Supported options |
| --- | --- |
| Image-to-3D | TRELLIS.2, Pixal3D, TripoSR, TripoSG, TripoSplat; optional Meshy and Rodin cloud services |
| Motion generation | NVIDIA Kimodo |
| Facial rigging and lip sync | ARKit-compatible blendshapes, NVIDIA Audio2Face-3D |
| Workflow planning | Local language models; optional OpenAI-compatible endpoint |
| Video | FFmpeg, local Wan models, Ogre turntables and optional Blender Cycles |

Model availability depends on the platform, build, hardware and installed files. Local generation remains the default. Meshy uploads the selected image and requires an account, API key and credits. Rodin uploads one image after confirmation and offers a limited public trial or a personal API key with separate credit approval.

[Model reference](docs/AI_MODELS.md) · [Meshy setup](TECHNICAL_REFERENCE.md#optional-meshy-image-to-3d) · [Rodin setup](TECHNICAL_REFERENCE.md#optional-rodin-image-to-3d) · [Studio video backends](docs/studio/video.md)

## Built for asset pipelines

QtMesh also works outside the desktop UI. Automate tasks with the `qtmesh` CLI, MCP tools, REST API, Docker or GitHub Actions.

```bash
# Inspect and validate a model
qtmesh info character.fbx --json
qtmesh validate character.fbx

# Convert an existing asset
qtmesh convert character.fbx -o character.glb

# Generate motion on a rigged character (requires Kimodo models)
qtmesh anim rigged.glb --generate "walk forward and wave" --backend kimodo --download -o walking.glb

# Check an asset directory before it goes into a game build
qtmesh scan ./assets --fail-on warning
```

For teams, [QtMesh Cloud](https://qtmesh.dev) offers asset-quality reports and project badges. Cloud is an optional companion service, separate from the open-source desktop platform.

[CLI, Docker and CI/CD reference](TECHNICAL_REFERENCE.md) · [GitHub Actions Marketplace](https://github.com/marketplace/actions/qtmesheditor) · [Build from source](https://github.com/fernandotonon/QtMeshEditor/wiki/How-to-build)

### QtMesh Cloud — asset quality

Live asset validation metrics for the QtMesh project.

[![qtmesh status](https://api.qtmesh.dev/v1/u/u-28680b9c/p/qtmesheditor/badges/qtmesh-status.svg)](https://qtmesh.dev) [![qtmesh score](https://api.qtmesh.dev/v1/u/u-28680b9c/p/qtmesheditor/badges/qtmesh-score.svg)](https://qtmesh.dev) [![qtmesh errors](https://api.qtmesh.dev/v1/u/u-28680b9c/p/qtmesheditor/badges/qtmesh-errors.svg)](https://qtmesh.dev) [![qtmesh warnings](https://api.qtmesh.dev/v1/u/u-28680b9c/p/qtmesheditor/badges/qtmesh-warnings.svg)](https://qtmesh.dev)

[![qtmesh models](https://api.qtmesh.dev/v1/u/u-28680b9c/p/qtmesheditor/badges/qtmesh-models.svg)](https://qtmesh.dev) [![qtmesh animations](https://api.qtmesh.dev/v1/u/u-28680b9c/p/qtmesheditor/badges/qtmesh-animations.svg)](https://qtmesh.dev) [![qtmesh skeletons](https://api.qtmesh.dev/v1/u/u-28680b9c/p/qtmesheditor/badges/qtmesh-skeletons.svg)](https://qtmesh.dev) [![qtmesh materials](https://api.qtmesh.dev/v1/u/u-28680b9c/p/qtmesheditor/badges/qtmesh-materials.svg)](https://qtmesh.dev)

[![qtmesh certified](https://api.qtmesh.dev/v1/u/fernandotonon/p/qtmesheditor/badges/qtmesh-certified.svg)](https://api.qtmesh.dev/fernandotonon/qtmesheditor/verify)

[Explore QtMesh Cloud](https://qtmesh.dev) · [Set up project badges](TECHNICAL_REFERENCE.md#-qtmesh-cloud-badges)

### Project health & distribution

[![Coverage](https://sonarcloud.io/api/project_badges/measure?project=fernandotonon_QtMeshEditor&metric=coverage)](https://sonarcloud.io/summary/new_code?id=fernandotonon_QtMeshEditor)
[![Maintainability Rating](https://sonarcloud.io/api/project_badges/measure?project=fernandotonon_QtMeshEditor&metric=sqale_rating)](https://sonarcloud.io/summary/new_code?id=fernandotonon_QtMeshEditor)
[![Vulnerabilities](https://sonarcloud.io/api/project_badges/measure?project=fernandotonon_QtMeshEditor&metric=vulnerabilities)](https://sonarcloud.io/summary/new_code?id=fernandotonon_QtMeshEditor)
[![Duplicated Lines (%)](https://sonarcloud.io/api/project_badges/measure?project=fernandotonon_QtMeshEditor&metric=duplicated_lines_density)](https://sonarcloud.io/summary/new_code?id=fernandotonon_QtMeshEditor)

[![qtmesheditor](https://snapcraft.io/qtmesheditor/badge.svg)](https://snapcraft.io/qtmesheditor)
[![Latest action release](https://img.shields.io/github/v/release/fernandotonon/QtMeshEditor?label=latest%20action)](https://github.com/fernandotonon/QtMeshEditor/releases/latest)

## Community & contributing

QtMesh is built in the open. Help shape the project:

- [Share your assets, workflows and feedback](https://github.com/fernandotonon/QtMeshEditor/discussions).
- [Report problems or suggest features](https://github.com/fernandotonon/QtMeshEditor/issues).
- [Contribute code, model integrations, templates, examples or documentation](CONTRIBUTING.md).
- If QtMesh helps you make something, give the repository a star and share what you created.

## License

QtMesh Platform is released under the [MIT License](License). Third-party libraries, AI model weights and external services have their own licenses and terms.

---

<div align="center">

[QtMesh Platform](https://editor.qtmesh.dev/) · [QtMesh Cloud](https://qtmesh.dev) · [QtMesh Games](https://games.qtmesh.dev)

</div>
