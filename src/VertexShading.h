/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef VERTEX_SHADING_H
#define VERTEX_SHADING_H

#include "EditableMesh.h"

#include <QString>

#include <string>
#include <vector>

namespace Ogre { class Mesh; }

/**
 * Per-face shading modes for vertex paint (epic #631, Slice A #632).
 *
 * Pure data over `EditableSubMesh` (no GPU buffers, no singletons), so the whole
 * split / merge machinery is unit-testable headlessly.
 *
 * THE INVARIANT: a *flat-like* face (Flat or Textured) owns its corner vertices
 * exclusively. The per-vertex diffuse stream stays the single source of truth
 * for rendering; flatness is achieved structurally — a face whose corners are
 * nobody else's can carry one solid colour without bleeding into a neighbour,
 * and a neighbour can be painted without disturbing it.
 *
 *  - Smooth -> Flat: every corner shared with another face is duplicated and
 *    rebound to the copy (the duplicate is recorded in `splitOrigin`).
 *  - Flat -> Smooth: a corner that is a recorded duplicate, that nobody else
 *    uses, whose attributes still equal its source's, and whose source is not
 *    claimed by another flat-like face, is merged back and the duplicate
 *    removed. Because only recorded duplicates merge, an unwelded import with
 *    legitimate identical twins is never welded behind the user's back.
 *
 * Vertices are appended on split and compacted on merge, so Smooth -> Flat ->
 * Smooth with nothing in between reproduces the original arrays exactly.
 *
 * Face index space: `faces[f]` when `faces` is non-empty, else `triangles[f]`.
 */
namespace VertexShading {

/// Number of faces in the submesh's face index space.
size_t faceCount(const EditableSubMesh& sub);

/// Corner vertex indices of face `f` (empty when out of range).
std::vector<unsigned int> faceCorners(const EditableSubMesh& sub, size_t f);

FaceShadingMode modeOf(const EditableSubMesh& sub, size_t f);

/// Flat and Textured faces carry one tint and own their corners.
bool isFlatLike(FaceShadingMode m);

/// "smooth" / "flat" / "textured" / "textured-smooth".
const char* modeId(FaceShadingMode m);
/// Parse a mode id (also accepts the PS1 letters G/F/H/D and "textured_smooth").
bool modeFromId(const std::string& id, FaceShadingMode* out);

struct SetResult {
    bool ok = true;
    bool changed = false;
    int verticesSplit = 0;
    int verticesMerged = 0;
    std::string error;
};

/// Change one face's mode, splitting / merging as described above. Colours are
/// NOT touched (use setFaceColour / flattenFace for that).
SetResult setMode(EditableSubMesh& sub, size_t f, FaceShadingMode mode);

/// Bulk variant: one pass, one compaction. Out-of-range indices fail the whole
/// call before anything is modified.
SetResult setModes(EditableSubMesh& sub, const std::vector<size_t>& faces, FaceShadingMode mode);

/// Bulk isolate: one reference-count pass for many faces.
int isolateFaces(EditableSubMesh& sub, const std::vector<size_t>& faces);

/// Give the faces of `group` vertices they SHARE AMONG THEMSELVES but not with
/// any face outside the group (one duplicate per shared vertex, however many
/// group faces use it). This is what a smooth region fill needs: the region
/// stays welded and the surroundings keep their colours.
int separateFromRest(EditableSubMesh& sub, const std::vector<size_t>& group);

/// Give face `f` vertices of its own (duplicating every corner that another
/// face also uses). Returns the number of vertices created.
int isolateFace(EditableSubMesh& sub, size_t f);

/// Mean corner colour (white for corners without colour).
Ogre::ColourValue faceColour(const EditableSubMesh& sub, size_t f);

/// Write one colour to every corner of `f`. With `isolate` (default) the face
/// first gets private vertices so the neighbours keep their colours.
void setFaceColour(EditableSubMesh& sub, size_t f, const Ogre::ColourValue& c, bool isolate = true);

/// Replace the corner colours of `f` by their mean (what "make it flat" means
/// visually). Needs the face to own its corners, so it isolates first.
void flattenFace(EditableSubMesh& sub, size_t f);

struct Summary {
    int smooth = 0;
    int flat = 0;
    int textured = 0;
    int texturedSmooth = 0;
    int total = 0;
};
Summary summarize(const EditableSubMesh& sub);
Summary summarize(const std::vector<EditableSubMesh>& subs);

/// Make `faceShading` exactly `faceCount` long (pad Smooth / truncate). Called
/// when a topology op changed the face count behind our back.
void normalizeSize(EditableSubMesh& sub);

/// Drop recorded duplicates that no longer exist and compact orphans.
/// Removes only vertices recorded in `splitOrigin` that no face references.
int removeOrphanDuplicates(EditableSubMesh& sub);

/// Run-length + base64 codec for the mode array (project persistence).
QString encodeModes(const std::vector<uint8_t>& modes);
bool decodeModes(const QString& text, std::vector<uint8_t>* out);

/// Read just the mode array bound to submesh `subMeshIndex` (what the PS1 exporter
/// needs without building an EditableMesh). False when none is stored.
bool readModesFromMesh(const Ogre::Mesh* mesh, size_t subMeshIndex, std::vector<uint8_t>* out);

/// PS1 MAT vocabulary <-> modes. C (flat colour) -> Flat, G (Gouraud) -> Smooth,
/// D (textured + flat tint) -> Textured, H (textured + smooth tint) -> TexturedSmooth,
/// T (textured, no colour) -> Textured (a flat white tint renders the same).
/// False for an unknown letter.
bool modeFromMatType(char typeChar, FaceShadingMode* out);
/// The MAT type letter for a face: `textured` says whether the face is bound to a texture.
char matTypeFor(FaceShadingMode mode, bool textured);

/// Mirror the shading metadata onto / from `Ogre::Mesh` user bindings
/// (`qtme.shading.<i>`, `qtme.splitsrc.<i>`). Called from UvSeamData's
/// read/write so EVERY site that persists seams persists shading too.
void writeBindings(Ogre::Mesh* mesh, const std::vector<EditableSubMesh>& subs);
void readBindings(const Ogre::Mesh* mesh, std::vector<EditableSubMesh>& subs);

} // namespace VertexShading

#endif // VERTEX_SHADING_H
