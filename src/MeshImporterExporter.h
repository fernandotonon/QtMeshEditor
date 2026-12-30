/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
-----------------------------------------------------------------------------------
*/

#ifndef MESHIMPORTEREXPORTER_H
#define MESHIMPORTEREXPORTER_H

#include <Ogre.h>
#include <QStringList>
#include <QFileInfo>
#include <functional>

#include "mainwindow.h"
#include "FBX/FBXExporter.h"

using ProgressCallback = std::function<void(int progress, const QString& status)>;

class MeshImporterExporter
{
private:
    static void configureCamera(const Ogre::Entity *en);
    static void exportMaterial(const Ogre::Entity *e, const QFileInfo &file);
    static void exportTextures(const Ogre::MaterialPtr &material, const QFileInfo &file);
    static const QMap<QString, QString> exportFormats;

public:
    static void configureCameraForTesting(const Ogre::Entity *en) { configureCamera(en); }
    static void exportTexturesForTesting(const Ogre::MaterialPtr &m, const QFileInfo &f) { exportTextures(m, f); }
    static QString exportTextureName(const QString& originalName);
    /// Per-model export memory (kept on the scene node, so it is per model and per
    /// session): the file a model was imported from, and the last file it was exported to.
    static void rememberSourcePath(Ogre::SceneNode* node, const QString& path);
    static void rememberExportPath(const Ogre::SceneNode* node, const QString& path,
                                   const QString& filter = QString());
    /// The dialog filter to preselect: the exact filter of the last export when that is the
    /// suggested file, else derived from the extension.
    static QString suggestedExportFilter(const Ogre::SceneNode* node);
    /// Where the export dialog should start for `node`: its last export, else the file it
    /// was imported from. Empty when neither is known or the folder no longer exists.
    static QString suggestedExportPath(const Ogre::SceneNode* node);
    /// The export-dialog filter label for a file path's extension ("glTF 2.0 Binary (*.glb)"
    /// for "x.glb"), or empty when the format cannot be exported.
    static QString exportFilterForPath(const QString& path);
    /// Last import failure reason set by an importer that produces an actionable
    /// message (currently .dna). MCP/CLI read it because the Ogre log is
    /// suppressed outside --verbose. Empty when the last import succeeded.
    static QString lastImportError();
    static void clearLastImportError();
    static void importer(const QStringList &_uriList, unsigned int additionalFlags = 0,
                         QList<Ogre::SkeletonPtr>* outAnimOnlySkeletons = nullptr,
                         int* outUpAxis = nullptr);
    // `parent` is the QWidget to anchor the file dialog to. macOS Qt
    // crashes the GL context when a modal QFileDialog is opened with
    // `parent=nullptr` from inside an active Ogre render loop —
    // passing the MainWindow keeps the modal cycle deterministic.
    static QString exporter(const Ogre::SceneNode *_sn, QObject* parent = nullptr);
    static int exporter(const Ogre::SceneNode *_sn, const QString &_uri, const QString &_format,
                        bool stripAnimations = false);
    static QString formatFileURI(const QString &_uri, const QString &_format);
    static QString exportFileDialogFilter();
    /// Multi-pattern filter for File → Import (includes PlayStation group + All files).
    static QString importFileDialogFilter();

    /// Same filter layout as `importFileDialogFilter()` using a space-separated `".ext"` list (no Manager required).
    static QString importFileDialogFilterFromExtensionList(const QString& spaceSeparatedDotExtensions);

    /// Export the current animated pose of an entity as a static mesh (no skeleton/animation).
    /// Reads software-skinned vertex positions, builds a new mesh, and exports it.
    /// Returns 0 on success, non-zero on error.
    static int exportCurrentPose(Ogre::Entity* entity, const QString& outputPath,
                                 const QString& format = QString());

    static int sceneExporter(const QString &_uri, const ProgressCallback& progress = nullptr);
    static bool sceneImporter(const QString &_uri);

    /// @brief (Re-)attach RTSS normal-map sub-render-states to every
    /// material referenced by `entity`, building tangent vectors first
    /// if missing. Idempotent — safe to call after a topology change
    /// when materials were invalidated and the bump-map state needs to
    /// be re-applied. (Chunk 4b: Edit Mode topology ops use this to
    /// preserve bump mapping after subdivide / extrude / etc.)
    static void applyNormalMapsToEntity(const Ogre::Entity* entity);
    // Overwrites the mesh's VES_TANGENT (float4) values with robust tangents
    // (MeshGenBaker::computeTangents). Returns how many vertices had a zero
    // tangent before — what Ogre's buildTangentVectors leaves on vertices
    // whose faces are all tiny in UV space, rendered as black spots.
    static int recomputeTangentsRobust(Ogre::Mesh* mesh);

    // True when an image bound to the `metallic` slot is a plain greyscale
    // METALLIC map (R == G == B everywhere sampled, e.g. an FBX Stingray
    // import) rather than the packed metallic-roughness map (.r=AO,
    // .g=roughness, .b=metallic) the slot normally holds. A null image is not
    // scalar (the packed contract applies). Exposed for tests.
    static bool metallicMapLooksScalar(const QImage& image);

    /// Register a directory for mesh sidecars and Assimp texture lookup.
    static void registerImportResourceDirectory(const QString& absoluteDir);

    /// Register cloud cache paths before importing a downloaded project file.
    static void prepareCloudCachedImport(const QString& localMainFile);

    /// Directories to search for sidecar textures after import (file dir + cloud cache root).
    static QStringList textureSearchRootsForImportFile(const QString& localPath);

    /// Texture search roots for an entity from its mesh `qtme.source_path` binding.
    static QStringList textureSearchRootsForEntity(const Ogre::Entity* entity);

    /// Recompile RTSS materials and force SubEntity technique refresh (post-import).
    static void rebindEntityMaterials(Ogre::Entity* entity,
                                      const QStringList& textureSearchRoots = {});

    /// Load on-disk textures into each material's resource group (RTSS lookup).
    static void hydrateEntityTexturesFromSearchPaths(Ogre::Entity* entity,
                                                       const QStringList& searchRoots);
};

#endif // MESHIMPORTEREXPORTER_H
