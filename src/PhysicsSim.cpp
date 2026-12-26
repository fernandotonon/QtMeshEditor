/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#include "PhysicsSim.h"

#include <cmath>
#include <memory>

#ifdef ENABLE_BULLET
#include <btBulletDynamicsCommon.h>
#endif

namespace PhysicsSim {

QString shapeId(ShapeType t)
{
    switch (t) {
    case ShapeType::Box: return QStringLiteral("box");
    case ShapeType::Sphere: return QStringLiteral("sphere");
    case ShapeType::Capsule: return QStringLiteral("capsule");
    case ShapeType::ConvexHull: return QStringLiteral("hull");
    case ShapeType::TriMesh: return QStringLiteral("mesh");
    }
    return {};
}
bool shapeFromId(const QString& id, ShapeType* out)
{
    const QString k = id.trimmed().toLower();
    for (ShapeType t : {ShapeType::Box, ShapeType::Sphere, ShapeType::Capsule, ShapeType::ConvexHull, ShapeType::TriMesh})
        if (k == shapeId(t)) { if (out) *out = t; return true; }
    return false;
}
QString bodyTypeId(BodyType t)
{
    switch (t) {
    case BodyType::Static: return QStringLiteral("static");
    case BodyType::Dynamic: return QStringLiteral("dynamic");
    case BodyType::Kinematic: return QStringLiteral("kinematic");
    }
    return {};
}
bool bodyTypeFromId(const QString& id, BodyType* out)
{
    const QString k = id.trimmed().toLower();
    for (BodyType t : {BodyType::Static, BodyType::Dynamic, BodyType::Kinematic})
        if (k == bodyTypeId(t)) { if (out) *out = t; return true; }
    return false;
}

#ifndef ENABLE_BULLET

bool available() { return false; }
Result simulate(const std::vector<Body>&, const std::vector<Joint>&, const Settings&)
{
    Result r;
    r.error = QStringLiteral("physics needs a build with -DENABLE_BULLET=ON");
    return r;
}

#else

bool available() { return true; }

namespace {

btVector3 bt(const Ogre::Vector3& v) { return btVector3(v.x, v.y, v.z); }
btQuaternion bt(const Ogre::Quaternion& q) { return btQuaternion(q.x, q.y, q.z, q.w); }
Ogre::Vector3 ogre(const btVector3& v) { return Ogre::Vector3(v.x(), v.y(), v.z()); }
Ogre::Quaternion ogre(const btQuaternion& q) { return Ogre::Quaternion(q.w(), q.x(), q.y(), q.z()); }

bool finite(const Ogre::Vector3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

QString validate(const std::vector<Body>& bodies, const std::vector<Joint>& joints, const Settings& s)
{
    if (bodies.empty()) return QStringLiteral("no bodies to simulate");
    if (s.frames < 1 || s.frames > 100000) return QStringLiteral("frames must be between 1 and 100000");
    if (!(s.fps > 0.0f && s.fps <= 240.0f)) return QStringLiteral("fps must be in (0, 240]");
    if (s.substeps < 1 || s.substeps > 64) return QStringLiteral("substeps must be between 1 and 64");
    if (!finite(s.gravity)) return QStringLiteral("gravity must be finite");
    for (const Body& b : bodies) {
        if (!finite(b.position) || !finite(b.halfExtents)) return QStringLiteral("body '%1' has non-finite values").arg(b.name);
        if (b.type == BodyType::Dynamic && !(b.mass > 0.0f)) return QStringLiteral("dynamic body '%1' needs a positive mass").arg(b.name);
        switch (b.shape) {
        case ShapeType::Box:
            if (!(b.halfExtents.x > 0 && b.halfExtents.y > 0 && b.halfExtents.z > 0)) return QStringLiteral("box '%1' needs positive half extents").arg(b.name);
            break;
        case ShapeType::Sphere:
        case ShapeType::Capsule:
            if (!(b.radius > 0.0f)) return QStringLiteral("'%1' needs a positive radius").arg(b.name);
            break;
        case ShapeType::ConvexHull:
            if (b.points.size() < 4) return QStringLiteral("hull '%1' needs at least 4 points").arg(b.name);
            break;
        case ShapeType::TriMesh:
            if (b.type != BodyType::Static) return QStringLiteral("'%1': triangle-mesh bodies must be static (use a convex hull for moving bodies)").arg(b.name);
            if (b.indices.size() < 3 || b.indices.size() % 3 != 0 || b.points.empty()) return QStringLiteral("mesh '%1' has no triangles").arg(b.name);
            for (uint32_t i : b.indices) if (i >= b.points.size()) return QStringLiteral("mesh '%1' has an out-of-range index").arg(b.name);
            break;
        }
    }
    for (const Joint& j : joints)
        if (j.a < 0 || j.b < 0 || size_t(j.a) >= bodies.size() || size_t(j.b) >= bodies.size() || j.a == j.b)
            return QStringLiteral("joint '%1' references invalid bodies").arg(j.name);
    return {};
}

// Frame whose X axis is `axis` (Bullet's cone-twist / hinge convention).
btTransform frameAlong(const btVector3& anchor, const Ogre::Vector3& axisW)
{
    btVector3 ax = bt(axisW);
    if (ax.length2() < 1e-12f) ax = btVector3(0, 1, 0);
    ax.normalize();
    btQuaternion q = shortestArcQuat(btVector3(1, 0, 0), ax);
    return btTransform(q, anchor);
}

struct World {
    btDefaultCollisionConfiguration cfg;
    btCollisionDispatcher dispatcher{&cfg};
    btDbvtBroadphase broadphase;
    btSequentialImpulseConstraintSolver solver;
    btDiscreteDynamicsWorld world{&dispatcher, &broadphase, &solver, &cfg};
    std::vector<std::unique_ptr<btCollisionShape>> shapes;
    std::vector<std::unique_ptr<btTriangleMesh>> meshes;
    std::vector<std::unique_ptr<btMotionState>> states;
    std::vector<std::unique_ptr<btRigidBody>> bodies;
    std::vector<std::unique_ptr<btTypedConstraint>> joints;
    ~World()
    {
        for (auto& j : joints) world.removeConstraint(j.get());
        for (auto& b : bodies) world.removeRigidBody(b.get());
    }
};

btCollisionShape* makeShape(World& w, const Body& b)
{
    std::unique_ptr<btCollisionShape> s;
    switch (b.shape) {
    case ShapeType::Box: s = std::make_unique<btBoxShape>(bt(b.halfExtents)); break;
    case ShapeType::Sphere: s = std::make_unique<btSphereShape>(b.radius); break;
    case ShapeType::Capsule: s = std::make_unique<btCapsuleShape>(b.radius, b.height); break;
    case ShapeType::ConvexHull: {
        auto h = std::make_unique<btConvexHullShape>();
        for (const auto& p : b.points) h->addPoint(bt(p), false);
        h->recalcLocalAabb();
        s = std::move(h);
        break;
    }
    case ShapeType::TriMesh: {
        auto m = std::make_unique<btTriangleMesh>();
        for (size_t i = 0; i + 2 < b.indices.size(); i += 3)
            m->addTriangle(bt(b.points[b.indices[i]]), bt(b.points[b.indices[i + 1]]), bt(b.points[b.indices[i + 2]]));
        s = std::make_unique<btBvhTriangleMeshShape>(m.get(), true);
        w.meshes.push_back(std::move(m));
        break;
    }
    }
    s->setMargin(0.002f);
    if (b.shapeOffset.squaredLength() > 0.0f) {
        auto c = std::make_unique<btCompoundShape>();
        c->addChildShape(btTransform(btQuaternion::getIdentity(), bt(b.shapeOffset)), s.get());
        w.shapes.push_back(std::move(s));
        s = std::move(c);
    }
    w.shapes.push_back(std::move(s));
    return w.shapes.back().get();
}

} // namespace

Result simulate(const std::vector<Body>& bodies, const std::vector<Joint>& joints, const Settings& settings)
{
    Result r;
    r.error = validate(bodies, joints, settings);
    if (!r.ok()) return r;

    World w;
    w.world.setGravity(bt(settings.gravity));
    for (const Body& b : bodies) {
        btCollisionShape* shape = makeShape(w, b);
        const bool dyn = b.type == BodyType::Dynamic;
        btVector3 inertia(0, 0, 0);
        if (dyn) shape->calculateLocalInertia(b.mass, inertia);
        auto ms = std::make_unique<btDefaultMotionState>(btTransform(bt(b.orientation), bt(b.position)));
        btRigidBody::btRigidBodyConstructionInfo ci(dyn ? b.mass : 0.0f, ms.get(), shape, inertia);
        ci.m_friction = b.friction;
        ci.m_restitution = b.restitution;
        ci.m_linearDamping = b.linearDamping;
        ci.m_angularDamping = b.angularDamping;
        auto rb = std::make_unique<btRigidBody>(ci);
        if (b.type == BodyType::Kinematic) {
            rb->setCollisionFlags(rb->getCollisionFlags() | btCollisionObject::CF_KINEMATIC_OBJECT);
            rb->setActivationState(DISABLE_DEACTIVATION);
        } else if (dyn) {
            rb->setActivationState(DISABLE_DEACTIVATION); // a baked clip must never freeze mid-air
        }
        w.world.addRigidBody(rb.get());
        w.states.push_back(std::move(ms));
        w.bodies.push_back(std::move(rb));
    }

    for (const Joint& j : joints) {
        btRigidBody& A = *w.bodies[size_t(j.a)];
        btRigidBody& B = *w.bodies[size_t(j.b)];
        const btVector3 anchor = bt(j.anchor);
        const btTransform fw = frameAlong(anchor, j.axis);
        const btTransform fa = A.getWorldTransform().inverse() * fw;
        const btTransform fb = B.getWorldTransform().inverse() * fw;
        std::unique_ptr<btTypedConstraint> c;
        switch (j.type) {
        case JointType::Point:
            c = std::make_unique<btPoint2PointConstraint>(A, B, A.getWorldTransform().inverse() * anchor,
                                                          B.getWorldTransform().inverse() * anchor);
            break;
        case JointType::Hinge: {
            // Hinge axis is the frame's Z in Bullet's frame constructor; rotate X->axis frame so Z = axis.
            btTransform hw(shortestArcQuat(btVector3(0, 0, 1), btVector3(bt(j.axis)).normalized()), anchor);
            auto h = std::make_unique<btHingeConstraint>(A, B, A.getWorldTransform().inverse() * hw,
                                                         B.getWorldTransform().inverse() * hw);
            h->setLimit(j.low, j.high);
            c = std::move(h);
            break;
        }
        case JointType::ConeTwist: {
            auto t = std::make_unique<btConeTwistConstraint>(A, B, fa, fb);
            t->setLimit(j.swing1, j.swing2, j.twist);
            c = std::move(t);
            break;
        }
        case JointType::Fixed: {
            auto f = std::make_unique<btGeneric6DofConstraint>(A, B, fa, fb, true);
            f->setLinearLowerLimit(btVector3(0, 0, 0)); f->setLinearUpperLimit(btVector3(0, 0, 0));
            f->setAngularLowerLimit(btVector3(0, 0, 0)); f->setAngularUpperLimit(btVector3(0, 0, 0));
            c = std::move(f);
            break;
        }
        }
        w.world.addConstraint(c.get(), /*disableCollisionsBetweenLinkedBodies=*/true);
        w.joints.push_back(std::move(c));
    }

    auto capture = [&]() {
        Frame f;
        f.position.reserve(bodies.size());
        f.orientation.reserve(bodies.size());
        for (auto& rb : w.bodies) {
            btTransform t;
            rb->getMotionState()->getWorldTransform(t);
            f.position.push_back(ogre(t.getOrigin()));
            f.orientation.push_back(ogre(t.getRotation()));
        }
        r.frames.push_back(std::move(f));
    };
    capture();
    const float dt = 1.0f / settings.fps;
    const float fixed = dt / float(settings.substeps);
    for (int i = 1; i < settings.frames; ++i) {
        for (int s = 0; s < settings.substeps; ++s) w.world.stepSimulation(fixed, 0, fixed);
        capture();
    }
    for (const Frame& f : r.frames)
        for (const Ogre::Vector3& p : f.position)
            if (!finite(p)) { r.error = QStringLiteral("the simulation diverged (non-finite transforms) — try more substeps or smaller masses ratios"); return r; }
    return r;
}

#endif // ENABLE_BULLET

} // namespace PhysicsSim
