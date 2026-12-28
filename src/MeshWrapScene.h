#ifndef MESHWRAPSCENE_H
#define MESHWRAPSCENE_H

// Ogre adapter for MeshWrap (#849): wrap SOURCE entity onto TARGET entity. Both are read in WORLD
// space; the fitted positions are converted back into the source's local space and written through
// EditableMesh (only POSITION/NORMAL change: UVs, skin weights and rig are untouched).

#include "MeshWrap.h"
#include <QImage>
#include <QString>

#include <OgreMatrix4.h>
#include <OgreVector.h>
#include <string>
#include <vector>
namespace Ogre { class Entity; }

namespace MeshWrapScene {

struct Report {
    double meanResidualPct = 0, maxResidualPct = 0;
    int vertices = 0, weldedVertices = 0, divergedVertices = 0;
};

// Three-phase API so a GUI can run the (seconds-long) fit on a worker thread: prepare() and commit()
// touch Ogre and must run on the main thread, compute() is pure.
struct Job {
    std::string sourceName;
    const void* meshIdentity = nullptr;
    std::vector<float> srcV, tgtV;
    std::vector<int> srcF, tgtF;
    std::vector<std::vector<Ogre::Vector3>> rest, restNormals;   // per submesh, source local space
    Ogre::Matrix4 sourceWorld;
};
bool prepare(Ogre::Entity* source, Ogre::Entity* target, Job& job, QString* error);
// Source side only (job.tgtV/tgtF are left for the caller, e.g. a generated variant).
bool prepareSource(Ogre::Entity* source, Job& job, QString* error);
// Put the source's positions/normals back to what prepare*() read (after a non-undoable commit).
bool restore(Ogre::Entity* source, const Job& job, QString* error);
MeshWrap::Result compute(const Job& job, const MeshWrap::Options& opts);
bool commit(Ogre::Entity* source, const Job& job, const MeshWrap::Result& r, bool undoable,
            Report* report, QString* error);

// undoable=true pushes ONE command on the UndoManager (the Lattice bake command).
bool wrapEntity(Ogre::Entity* source, Ogre::Entity* target, const MeshWrap::Options& opts,
                bool undoable, Report* report, QString* error);

// A reference image for DetailGen3D when no photo is supplied: the entity rendered from the editor's
// front (-Z, the side the decoder frame calls +Z) on a white background. Needs a render context.
QImage renderFrontView(Ogre::Entity* entity, int size, QString* error, bool facesPlusZ = false);

}  // namespace MeshWrapScene
#endif
