#ifndef MODELTURNTABLERENDERER_H
#define MODELTURNTABLERENDERER_H

#include <QImage>
#include <QString>
#include <QList>

#include <Ogre.h>
#include <functional>

/**
 * Headless Ogre render-to-texture turntable for mesh previews (#294).
 *
 * Orbits a camera around the combined world bounding box of one or more
 * entities and returns RGBA frames suitable for PNG export (CLI / batch).
 */
enum class TurntableAxis {
  Y, ///< Orbit in the XZ plane (default product-shot turntable).
  X, ///< Orbit in the YZ plane (spin around model X).
  Z  ///< Orbit in the XY plane (spin around model Z).
};

struct TurntableOptions {
  int width = 512;
  int height = 512;
  int frameCount = 12;
  TurntableAxis axis = TurntableAxis::Y;
  /// Camera angle above the orbit plane, in degrees (see axis).
  float elevationDegrees = 20.0f;
  Ogre::ColourValue background{0.12f, 0.12f, 0.13f, 1.0f};
  /// #936: sample this skeletal animation across its duration instead of
  /// rotating the pose — frame i at time `length * i/(frameCount-1)`, camera
  /// FIXED at the front unless `orbitWithAnimation` combines both.
  QString animationName;
  bool orbitWithAnimation = false;
  /// #936: pose the model at this time (seconds) for every frame — a normal
  /// orbit of a single posed frame (thumbnail of a specific pose). Ignored
  /// when < 0 or when `animationName` is set.
  float atSeconds = -1.0f;
  /// #933: three-point studio preset (warm key / cool fill / rim) for
  /// thumbnail-quality output. Default = shaded key+fill.
  bool studio = false;
};

class ModelTurntableRenderer
{
public:
  /// Render `frameCount` views around the chosen axis. Returns false on failure.
  static bool renderToImages(const QList<Ogre::Entity *> &entities, const TurntableOptions &options,
                             QList<QImage> *outFrames, QString *errorOut = nullptr);

  /// A free camera for `renderShots` (world space; the camera looks down its own -Z).
  struct CameraShot {
    Ogre::Vector3 position = Ogre::Vector3::ZERO;
    Ogre::Quaternion orientation = Ogre::Quaternion::IDENTITY;
    float fovYDegrees = 45.0f;
    float nearClip = 0.05f;
    float farClip = 10000.0f;
  };
  /// Render `frameCount` frames through arbitrary cameras (epic #821 T6d). `setup(i, &shot)` poses the scene
  /// for frame i and fills the camera; returning false aborts. Same RTT, studio/default lighting and RTSS
  /// material preparation as `renderToImages`, but nothing is re-centred or re-framed.
  static bool renderShots(const QList<Ogre::Entity *> &entities, int width, int height, bool studio, int frameCount,
                          const std::function<bool(int, CameraShot *)> &setup, QList<QImage> *outFrames,
                          QString *errorOut = nullptr,
                          const std::function<bool(int, const QImage&)>& consume = {}, bool useSceneLights = false, bool floatingPoint = false);

  /// Destroy turntable camera / RTT resources (safe to call repeatedly).
  static void shutdown();

  /// Lay out equal-sized frames in a single horizontal strip (columns=0 → one row).
  static QImage composeSpriteSheet(const QList<QImage> &frames, int columns = 0);

  /// Parse `--axis` value (`y`, `x`, `z`). Returns false if invalid.
  static bool parseAxis(const QString &text, TurntableAxis *outAxis);
};

#endif // MODELTURNTABLERENDERER_H
