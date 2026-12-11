#pragma once

#include "MapBaker.h"

#include <QString>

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

bool meshFromEntity(Ogre::Entity* entity, MapBaker::Mesh* out, QString* error);
} // namespace MapBakerCLI
