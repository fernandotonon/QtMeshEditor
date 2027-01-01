#pragma once
// Skeletal animation diagnostics: which bones a clip drives, which channels
// never move, suspicious transforms and whether the upper body is frozen while
// the legs walk (a weapon-carry or masked clip played as a locomotion cycle).
// The analysis is pure data; describe() fills it from an Ogre skeleton.
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <array>

namespace Ogre { class Skeleton; }

namespace AnimDiagnostics {
struct Sample {
    std::array<float, 4> rotation{1, 0, 0, 0}; // w x y z, relative to the bind pose
    std::array<float, 3> translation{0, 0, 0};
    std::array<float, 3> scale{1, 1, 1};
};

struct BoneTrack {
    QString bone;
    bool tracked = false;
    QVector<Sample> samples; // uniformly sampled over the clip
};

struct Clip {
    QString name;
    double length = 0;
    QVector<BoneTrack> bones; // every skeleton bone, tracked or not
};

enum class Region { Root, Spine, Head, Arm, Hand, Leg, Other };
Region regionOf(const QString &bone);

struct Report {
    QString clip;
    double length = 0;
    QStringList untracked, constant, nonUnit, scaled, translated;
    double upperMotion = 0, lowerMotion = 0; // degrees of rotation range, region maxima
    double rootTravel = 0;                    // root translation range, scene units
    bool rigidUpperBody = false;
    QStringList warnings;
    QJsonObject toJson() const;
};

Report analyze(const Clip &clip);
// Samples every animation of the skeleton at `samplesPerSecond`.
QVector<Clip> describe(Ogre::Skeleton *skeleton, double samplesPerSecond = 30);
// CLI: qtmesh anim <file> --diagnose [--animation NAME] [--json]
int runCli(int argc, char **argv);
}
