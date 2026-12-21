/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "Ragdoll.h"

#include <algorithm>
#include <cmath>

namespace Ragdoll {

using Ogre::Quaternion;
using Ogre::Vector3;

QString roleId(Role r)
{
    static const char* n[] = {"root", "spine", "neck", "head", "shoulder", "upper_arm", "elbow", "hand", "hip", "knee", "foot", "other"};
    return QString::fromLatin1(n[int(r)]);
}

Role roleOfBone(const QString& name)
{
    // Strip namespaces ("mixamorig:LeftArm") and separators, lowercase.
    QString k = name.section(':', -1).toLower();
    k.remove('_').remove('.').remove(' ').remove('-');
    auto has = [&](const char* s) { return k.contains(QLatin1String(s)); };
    if (has("forearm") || has("lowerarm") || has("lowarm") || has("elbow")) return Role::Elbow;
    if (has("upleg") || has("upperleg") || has("thigh") || (has("hip") && !has("hips"))) return Role::Hip;
    if (has("knee") || has("shin") || has("calf") || has("lowleg") || has("lowerleg")) return Role::Knee;
    if (has("leg")) return Role::Knee; // Mixamo "LeftLeg" is the shin
    if (has("foot") || has("ankle") || has("toe")) return Role::Foot;
    if (has("hand") || has("wrist") || has("finger") || has("thumb")) return Role::Hand;
    if (has("clavicle") || has("shoulder") || has("collar")) return Role::Shoulder;
    if (has("arm")) return Role::UpperArm;
    if (has("head")) return Role::Head;
    if (has("neck")) return Role::Neck;
    if (has("spine") || has("chest") || has("torso") || has("abdomen")) return Role::Spine;
    if (has("hips") || has("pelvis") || has("root")) return Role::Root;
    return Role::Other;
}

namespace {

struct Limits { float swing1, swing2, twist; bool hinge; };
Limits limitsFor(Role r)
{
    switch (r) {
    case Role::Spine:    return {0.35f, 0.35f, 0.3f, false};
    case Role::Neck:     return {0.45f, 0.45f, 0.4f, false};
    case Role::Head:     return {0.6f, 0.6f, 0.5f, false};
    case Role::Shoulder: return {0.35f, 0.35f, 0.2f, false};
    case Role::UpperArm: return {1.2f, 1.2f, 0.7f, false};
    case Role::Elbow:    return {0.0f, 0.0f, 0.0f, true};
    case Role::Hand:     return {0.7f, 0.7f, 0.5f, false};
    case Role::Hip:      return {1.0f, 1.0f, 0.5f, false};
    case Role::Knee:     return {0.0f, 0.0f, 0.0f, true};
    case Role::Foot:     return {0.5f, 0.5f, 0.3f, false};
    default:             return {0.6f, 0.6f, 0.4f, false};
    }
}

Quaternion arc(const Vector3& from, const Vector3& to) { return from.getRotationTo(to); }

} // namespace

Rig build(const std::vector<Bone>& bones, const Config& cfg)
{
    Rig rig;
    const int n = int(bones.size());
    if (n < 2) { rig.error = QStringLiteral("the skeleton needs at least 2 bones"); return rig; }
    for (int i = 0; i < n; ++i)
        if (bones[size_t(i)].parent >= i) { rig.error = QStringLiteral("bones must be ordered parents-first (bone %1)").arg(i); return rig; }

    std::vector<std::vector<int>> kids(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) if (bones[size_t(i)].parent >= 0) kids[size_t(bones[size_t(i)].parent)].push_back(i);

    Vector3 lo = bones[0].position, hi = lo;
    for (const Bone& b : bones) { lo.makeFloor(b.position); hi.makeCeil(b.position); }
    const float height = std::max((hi - lo).length(), 1e-6f);

    rig.bodyOfBone.assign(size_t(n), -1);
    rig.relPosition.assign(size_t(n), Vector3::ZERO);
    rig.relOrientation.assign(size_t(n), Quaternion::IDENTITY);

    // Which bones get a body, and along which segment.
    std::vector<Vector3> segEnd(static_cast<size_t>(n));
    std::vector<float> volume;
    for (int i = 0; i < n; ++i) {
        const auto& ks = kids[size_t(i)];
        if (ks.empty()) continue;
        // Aim at the child that continues the chain (the longest one).
        int best = ks[0];
        for (int k : ks) if ((bones[size_t(k)].position - bones[size_t(i)].position).length() > (bones[size_t(best)].position - bones[size_t(i)].position).length()) best = k;
        const Vector3 end = bones[size_t(best)].position;
        const float len = (end - bones[size_t(i)].position).length();
        if (len < cfg.minBoneLength * height) continue;

        PhysicsSim::Body body;
        body.name = bones[size_t(i)].name;
        body.shape = PhysicsSim::ShapeType::Capsule;
        body.radius = std::clamp(len * cfg.radiusRatio, 0.01f * height, 0.06f * height);
        body.height = std::max(len - 2.0f * body.radius, 0.001f);
        const Vector3 mid = (bones[size_t(i)].position + end) * 0.5f;
        body.position = mid;
        body.orientation = arc(Vector3(0, 1, 0), (end - bones[size_t(i)].position).normalisedCopy());
        volume.push_back(body.radius * body.radius * (body.height + 4.0f / 3.0f * body.radius));
        rig.bodyOfBone[size_t(i)] = int(rig.bodies.size());
        rig.boneOfBody.push_back(i);
        rig.bodies.push_back(std::move(body));
        segEnd[size_t(i)] = end;
    }
    if (rig.bodies.empty()) { rig.error = QStringLiteral("no bone is long enough to get a body"); return rig; }
    float totalVol = 0; for (float v : volume) totalVol += v;
    for (size_t b = 0; b < rig.bodies.size(); ++b) rig.bodies[b].mass = std::max(0.1f, cfg.totalMass * volume[b] / totalVol);

    // Bones without a body follow their nearest bodied ancestor.
    for (int i = 0; i < n; ++i) {
        int driver = rig.bodyOfBone[size_t(i)];
        if (driver < 0) { int p = bones[size_t(i)].parent; while (p >= 0 && rig.bodyOfBone[size_t(p)] < 0) p = bones[size_t(p)].parent; if (p >= 0) driver = rig.bodyOfBone[size_t(p)]; }
        rig.bodyOfBone[size_t(i)] = driver;
        if (driver < 0) continue;
        const PhysicsSim::Body& body = rig.bodies[size_t(driver)];
        const Quaternion inv = body.orientation.Inverse();
        rig.relPosition[size_t(i)] = inv * (bones[size_t(i)].position - body.position);
        rig.relOrientation[size_t(i)] = inv * bones[size_t(i)].orientation;
    }
    // A bone with a body of its own is driven by it even if an ancestor also has one (done above).

    // Joints: each bodied bone to the body of its nearest bodied ancestor.
    for (size_t b = 0; b < rig.bodies.size(); ++b) {
        const int bone = rig.boneOfBody[b];
        int p = bones[size_t(bone)].parent;
        while (p >= 0 && !(rig.bodyOfBone[size_t(p)] >= 0 && rig.boneOfBody[size_t(rig.bodyOfBone[size_t(p)])] == p)) p = bones[size_t(p)].parent;
        if (p < 0) continue; // the root body has no joint
        const int parentBody = rig.bodyOfBone[size_t(p)];
        PhysicsSim::Joint j;
        j.name = bones[size_t(bone)].name;
        j.a = parentBody;
        j.b = int(b);
        j.anchor = bones[size_t(bone)].position;
        const Vector3 dir = (segEnd[size_t(bone)] - bones[size_t(bone)].position).normalisedCopy();
        const Role role = roleOfBone(bones[size_t(bone)].name);
        Limits lim = limitsFor(role);
        const float observed = size_t(bone) < cfg.observedAngle.size() ? cfg.observedAngle[size_t(bone)] * 1.2f : 0.0f;
        if (!lim.hinge && observed > 0.0f) {
            lim.swing1 = std::max(lim.swing1, std::min(observed, 3.0f));
            lim.swing2 = std::max(lim.swing2, std::min(observed, 3.0f));
            lim.twist = std::max(lim.twist, std::min(observed * 0.6f, 3.0f));
        }
        if (lim.hinge) {
            // Bend axis = perpendicular to the plane of the parent and child segments.
            const Vector3 parentDir = (bones[size_t(bone)].position - bones[size_t(p)].position).normalisedCopy();
            Vector3 axis = parentDir.crossProduct(dir);
            if (axis.squaredLength() < 1e-6f) axis = parentDir.crossProduct(Vector3(0, 0, 1));
            if (axis.squaredLength() < 1e-6f) axis = Vector3(1, 0, 0);
            axis.normalise();
            j.type = PhysicsSim::JointType::Hinge;
            j.axis = axis;
            j.low = -0.05f; j.high = std::max(2.4f, std::min(observed, 2.9f)) * std::clamp(cfg.limitScale, 0.1f, 2.0f);
        } else {
            j.type = PhysicsSim::JointType::ConeTwist;
            j.axis = dir;
            j.swing1 = lim.swing1 * cfg.limitScale; j.swing2 = lim.swing2 * cfg.limitScale; j.twist = lim.twist * cfg.limitScale;
        }
        rig.joints.push_back(j);
    }
    return rig;
}

std::vector<LocalPose> worldPoses(const Rig& rig, const std::vector<Bone>& bones, const PhysicsSim::Frame& frame)
{
    std::vector<LocalPose> w(bones.size());
    for (size_t i = 0; i < bones.size(); ++i) {
        const int d = rig.bodyOfBone[i];
        if (d < 0) { w[i] = {bones[i].position, bones[i].orientation}; continue; }
        const Vector3& bp = frame.position[size_t(d)];
        const Quaternion& bq = frame.orientation[size_t(d)];
        w[i].position = bp + bq * rig.relPosition[i];
        w[i].orientation = bq * rig.relOrientation[i];
    }
    return w;
}

std::vector<LocalPose> toLocal(const std::vector<Bone>& bones, const std::vector<LocalPose>& world)
{
    std::vector<LocalPose> l(bones.size());
    for (size_t i = 0; i < bones.size(); ++i) {
        const int p = bones[i].parent;
        if (p < 0) { l[i] = world[i]; continue; }
        const Quaternion pinv = world[size_t(p)].orientation.Inverse();
        l[i].position = pinv * (world[i].position - world[size_t(p)].position);
        l[i].orientation = pinv * world[i].orientation;
    }
    return l;
}

} // namespace Ragdoll
