#pragma once

#include "MapBaker.h"

#include <QString>
#include <QStringList>
#include <vector>

class QString;
namespace Ogre { class Entity; }

/// Headless `qtmesh bake` (epic #821, Track 1 slice C): high-poly -> low-poly map transfer.
namespace MapBakerCLI
{
/// `qtmesh bake --low a.fbx --high b.fbx --maps normal,ao -o out/ [...]`. Returns the exit code.
int run(int argc, char* argv[]);

/// Flatten every submesh of an entity into the baker's mesh, in WORLD space
/// (the scene node's transform is baked in, so a low and a high mesh imported
/// into the same scene line up even when one node was auto-scaled).
/// Import `path` into the headless scene and return the entity it created (null + error on failure).
Ogre::Entity* loadNewEntity(const QString& path, QString* error);

/// Import `path` and return EVERY entity it created.
std::vector<Ogre::Entity*> loadNewEntities(const QString& path, QString* error);

enum class Format { Png, Exr };
bool formatFromId(const QString& id, Format* out);

/// Write each map as `<dir>/<stem>_<map>.png|exr`. EXR is RGBA32F and uses the
/// un-quantised floats (`Options::keepFloat` must have been set; falls back to
/// the 8-bit image otherwise). Normal maps are stored encoded (n*0.5+0.5), the
/// same values the PNG holds. Creates `dir`.
bool writeMaps(const MapBaker::Result& result, const QString& dir, const QString& stem, Format format,
               QStringList* written, QString* error);

struct GroupBake {
    QString base;
    QStringList written;
    int texelsCovered = 0, texelsHit = 0;
    int lowObjects = 0, highObjects = 0;
    QString error;
    bool ok() const { return error.isEmpty(); }
};
struct GroupBakeResult {
    std::vector<GroupBake> groups;
    QStringList unpaired;
    QString error; ///< set when no `_low`/`_high` pair exists at all
};
/// Bake every `<name>_low` / `<name>_high` pair found among `entities`. Matching tries, in order: the
/// entity names, the scene node names, then the SUBMESH names (importers fold a DCC file's objects into
/// the submeshes of one mesh). Each group's files are
/// written as `<dir>/<base>_<map>.<ext>`.
GroupBakeResult bakeGroups(const std::vector<Ogre::Entity*>& entities, const std::vector<MapBaker::MapType>& maps,
                           const MapBaker::Options& options, const QString& dir, Format format);

/// `onlySubmesh` >= 0 flattens just that submesh (a `<name>_low` object imported as one submesh of a shared mesh).
bool meshFromEntity(Ogre::Entity* entity, MapBaker::Mesh* out, QString* error, int onlySubmesh = -1);
} // namespace MapBakerCLI
