/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef CAMERAOBJECTS_H
#define CAMERAOBJECTS_H

// Camera objects + sequence render (epic #821, Track 6d).
//
// A camera object is a plain scene node tagged `scene_camera` that carries a lens
// (fov / near / far). Because it is an ordinary node, the existing node-animation
// clips (set_node_keyframe, the dope sheet) animate it; the sequence renderer steps
// every node clip + an optional skeletal animation frame by frame and renders what
// the camera sees. A second, scene-free source of shots - a keyed look-at `Path` -
// drives the headless `qtmesh sequence` command.
//
// The top half (Lens, Path, frameTimes, parsePath, lookAt) is pure data and unit-tested
// without Ogre's render system; the bottom half touches the scene.

#include <OgreQuaternion.h>
#include <OgreVector3.h>
#include <QImage>
#include <QList>
#include <QString>
#include <QStringList>
#include <functional>
#include <vector>

namespace Ogre { class Entity; class SceneNode; }
class OgreWidget;

namespace CameraObjects {

struct Lens {
    float fovYDeg = 45.0f;
    float nearClip = 0.05f;
    float farClip = 10000.0f;
};
bool validateLens(const Lens& lens, QString* error);

/// Orientation of a camera at `position` looking at `target` (camera looks down -Z, no roll).
Ogre::Quaternion lookAt(const Ogre::Vector3& position, const Ogre::Vector3& target,
                        const Ogre::Vector3& up = Ogre::Vector3::UNIT_Y);

struct Key {
    float time = 0.0f;
    Ogre::Vector3 position;
    Ogre::Vector3 target;
};
enum class Interp { Linear, Smooth, Spline }; ///< Smooth = ease in/out between keys (zero velocity at each key)

struct Path {
    std::vector<Key> keys;
    Interp interp = Interp::Smooth;
};
bool validatePath(const Path& path, QString* error);
/// Position + look-at target at time `t` (clamped to the first/last key).
void evaluate(const Path& path, float t, Ogre::Vector3* position, Ogre::Vector3* target);

/// "0:0,2,6>0,1,0;2:6,2,0>0,1,0" = time:px,py,pz>tx,ty,tz keys separated by ';'.
bool parsePath(const QString& spec, Path* out, QString* error);

/// Frame times start, start+1/fps, ... up to and including `end` (at least one frame; capped at `maxFrames`).
std::vector<float> frameTimes(float start, float end, float fps, int maxFrames = 10000);

struct Shot {
    Ogre::Vector3 position;
    Ogre::Quaternion orientation = Ogre::Quaternion::IDENTITY;
    Lens lens;
};

// ---- scene side -------------------------------------------------------------

/// Create a camera object (a node tagged `scene_camera`) looking at `target`. Null + error on a bad
/// lens or a name that already exists.
Ogre::SceneNode* createCamera(const QString& name, const Ogre::Vector3& position, const Ogre::Vector3& target,
                              const Lens& lens, QString* error);
bool isCamera(const Ogre::SceneNode* node);
bool lensOf(const Ogre::SceneNode* node, Lens* out);
bool setLens(Ogre::SceneNode* node, const Lens& lens, QString* error);
QStringList cameraNames();
/// The shot a camera node currently sees (its derived transform, so parents and animation count).
Shot shotOf(const Ogre::SceneNode* node);

/// Viewport gizmo: a frustum pyramid (+ up marker) drawn on a child node of every camera object, hidden for renders.
void refreshGizmo(Ogre::SceneNode* node);
/// Destroy the camera node and its gizmo (undo of a creation). The gizmo objects are named, so a plain node destroy would leak them.
void remove(const QString& name);
void setGizmosVisible(bool visible);

/// "Look through camera": point the widget's viewport camera at the camera object's shot (position, direction, lens).
/// The first call remembers the previous view; `exitLookThrough` restores it. Roll is not carried (the orbit rig has none).
bool lookThrough(OgreWidget* widget, const QString& cameraName, QString* error);
bool exitLookThrough(OgreWidget* widget);
QString lookThroughName();

struct SequenceOptions {
    int width = 640;
    int height = 360;
    float start = 0.0f;
    float end = -1.0f;        ///< < 0: the longest driven clip
    float fps = 24.0f;
    bool studio = false;      ///< three-point studio lighting
    QString nodeClip;         ///< node-animation clip to drive (empty = every node clip)
    QString animation;        ///< skeletal animation to drive on the entities that have it (empty = none)
};

/// Render the entities over time. `shotAt(t, &shot)` is called AFTER the clips were applied for time `t`.
/// Every animation flag/time it touched is restored afterwards.
bool renderSequence(const QList<Ogre::Entity*>& entities, const std::function<bool(float, Shot*)>& shotAt,
                    const SequenceOptions& options, QList<QImage>* frames, QString* error);

} // namespace CameraObjects

#endif
