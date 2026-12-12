/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef CURVEOBJECTS_H
#define CURVEOBJECTS_H

// Curve objects (epic #821, Track 6c): a Catmull-Rom curve that lives in the scene as an editable object.
//
// A curve object is a scene node tagged `scene_curve` whose control points (node-local) are kept in its
// user bindings. A line + control-point overlay is drawn on a dedicated child node (never attached to the
// curve node itself: `ObjectItemModel` static_casts attachments to Entity*). Because it is a normal node,
// moving/rotating/scaling it moves the curve; `sampleWorld` returns the sampled points in world space,
// which sweep / scatter use as their path.

#include <OgreVector3.h>
#include <QString>
#include <QStringList>
#include <vector>

namespace Ogre { class SceneNode; }

namespace CurveObjects {

struct Curve {
    std::vector<Ogre::Vector3> points;  ///< control points, node-local
    bool closed = false;
    bool smooth = true;                 ///< Catmull-Rom through the points (false = straight segments)
    int samplesPerSpan = 8;
};
bool validate(const Curve& curve, QString* error);

/// Points along the curve (node-local): the control points themselves when !smooth.
std::vector<Ogre::Vector3> sample(const Curve& curve);

Ogre::SceneNode* create(const QString& name, const Ogre::Vector3& position, const Curve& curve, QString* error);
bool isCurve(const Ogre::SceneNode* node);
bool get(const Ogre::SceneNode* node, Curve* out);
/// Replace the curve and redraw the overlay.
bool set(Ogre::SceneNode* node, const Curve& curve, QString* error);
/// Destroy the curve node and its overlay (used by undo).
void remove(const QString& name);
QStringList names();
/// Sampled points transformed by the node's world transform.
std::vector<Ogre::Vector3> sampleWorld(const Ogre::SceneNode* node);
/// Show/hide every curve overlay (renderers hide them for captures).
void setOverlaysVisible(bool visible);

} // namespace CurveObjects

#endif
