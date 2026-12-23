#include "MeshDepthRenderer.h"

#include "Manager.h"
#include "OgreRenderTargetUtil.h"
#include "GlobalDefinitions.h"

#include <OgreCamera.h>
#include <OgreEntity.h>
#include <OgreMovableObject.h>
#include <OgreHardwarePixelBuffer.h>
#include <OgreMaterialManager.h>
#include <OgreRoot.h>
#include <OgreSceneManager.h>
#include <OgreSceneNode.h>
#include <OgreTechnique.h>
#include <OgreTextureManager.h>
#include <OgreViewport.h>

#include <cmath>
#include <functional>
#include <utility>

namespace {

Ogre::SceneManager* sceneMgr()
{
    return Manager::getSingletonPtr() ? Manager::getSingleton()->getSceneMgr() : nullptr;
}

struct DepthState {
    Ogre::Camera*       camera = nullptr;
    Ogre::SceneNode*    cameraNode = nullptr;
    Ogre::TexturePtr    rttTexture;
    Ogre::RenderTarget* renderTarget = nullptr;
    int                 size = 0;
};

DepthState& state()
{
    static DepthState s;
    return s;
}

// A flat self-illuminated white material. Combined with linear fog
// (fog colour = black), white geometry fades to black with distance
// — a depth gradient with no custom shaders. Created once, reused.
const char* kDepthMaterialName = "QtMesh/DepthControlNet";

Ogre::MaterialPtr ensureDepthMaterial()
{
    auto& mm = Ogre::MaterialManager::getSingleton();
    Ogre::MaterialPtr mat = mm.getByName(kDepthMaterialName);
    if (mat) return mat;

    mat = mm.create(kDepthMaterialName,
                    Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
    Ogre::Pass* pass = mat->getTechnique(0)->getPass(0);
    pass->setLightingEnabled(true);
    // Pure white self-illumination so the surface colour is depth-
    // independent before fog is applied.
    pass->setSelfIllumination(1.0f, 1.0f, 1.0f);
    pass->setDiffuse(0, 0, 0, 1);
    pass->setSpecular(0, 0, 0, 1);
    pass->setAmbient(0, 0, 0);
    // Fog must affect this pass.
    pass->setFog(false);  // false => inherit scene fog
    // Double-sided: assets with inconsistent triangle winding (LH round-trips,
    // raw scans) would otherwise render half their faces as culled holes and
    // the depth map degrades to speckle noise. The depth buffer still keeps
    // the nearest surface, so a correctly-wound mesh is unaffected.
    pass->setCullingMode(Ogre::CULL_NONE);
    pass->setManualCullingMode(Ogre::MANUAL_CULL_NONE);
    return mat;
}

bool ensureRenderTarget(int size, QString* errorOut)
{
    auto* sm = sceneMgr();
    auto* root = Ogre::Root::getSingletonPtr();
    if (!sm || !root || !root->getRenderSystem()) {
        if (errorOut) *errorOut = QStringLiteral("Ogre is not initialized");
        return false;
    }

    DepthState& st = state();
    if (st.renderTarget && st.size == size)
        return true;

    MeshDepthRenderer::shutdown();

    st.rttTexture = Ogre::TextureManager::getSingleton().createManual(
        "QtMeshDepthRTT", Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME,
        Ogre::TEX_TYPE_2D,
        static_cast<Ogre::uint32>(size), static_cast<Ogre::uint32>(size), 0,
        Ogre::PF_BYTE_RGBA, Ogre::TU_RENDERTARGET);
    st.renderTarget = st.rttTexture->getBuffer()->getRenderTarget();
    OgreRenderTargetUtil::configureOffscreenRenderTarget(st.renderTarget);
    st.size = size;

    if (!st.camera) {
        st.camera = sm->createCamera("QtMeshDepthCamera");
        st.camera->setNearClipDistance(0.01f);
        st.camera->setFarClipDistance(100000.0f);
        st.camera->setFOVy(Ogre::Degree(45.0f));
        st.cameraNode = sm->getRootSceneNode()->createChildSceneNode("QtMeshDepthCameraNode");
        st.cameraNode->attachObject(st.camera);
    }

    if (st.renderTarget->getNumViewports() == 0) {
        Ogre::Viewport* vp = st.renderTarget->addViewport(st.camera);
        vp->setClearEveryFrame(true);
        vp->setBackgroundColour(Ogre::ColourValue::Black);
        vp->setOverlaysEnabled(false);
        vp->setShadowsEnabled(false);
        vp->setSkiesEnabled(false);
        // Render only scene geometry — exclude the editor grid,
        // bounding boxes, gizmos, and other GUI overlays (which live
        // on GUI_VISIBILITY_FLAGS). Without this the depth map picks
        // up the grid + selection bbox and the ControlNet conditions
        // on those lines.
        vp->setVisibilityMask(SCENE_VISIBILITY_FLAGS);
    }
    return true;
}

QImage readRenderTarget(int size)
{
    DepthState& st = state();
    QImage img(size, size, QImage::Format_RGBA8888);
    Ogre::PixelBox pb(static_cast<Ogre::uint32>(size),
                      static_cast<Ogre::uint32>(size), 1,
                      Ogre::PF_BYTE_RGBA, img.bits());
    st.renderTarget->copyContentsToMemory(
        Ogre::Box(0, 0, st.renderTarget->getWidth(), st.renderTarget->getHeight()),
        pb, Ogre::RenderTarget::FB_AUTO);
    return img;
}

} // namespace

QImage MeshDepthRenderer::renderDepthMap(Ogre::Entity* entity, int size,
                                         QString* errorOut)
{
    // Back-compat: front view, image only.
    return renderDepthMapView(entity, size, front(), errorOut).depth;
}

MeshDepthRenderer::RenderResult MeshDepthRenderer::renderDepthMapView(
    Ogre::Entity* entity, int size, const View& view, QString* errorOut,
    const Ogre::AxisAlignedBox* focusAabb)
{
    RenderResult result;
    if (!entity) {
        if (errorOut) *errorOut = QStringLiteral("null entity");
        return result;
    }
    size = std::clamp(size, 64, 2048);
    if (!ensureRenderTarget(size, errorOut))
        return result;

    auto* sm = sceneMgr();
    DepthState& st = state();

    // Frame the camera on the entity's bounding sphere so the whole
    // mesh fills the view (matches how the generated texture is
    // projection-baked back). A focus box (e.g. the head of a full-body
    // character) overrides the framing when given.
    const Ogre::AxisAlignedBox aabb =
        (focusAabb && !focusAabb->isNull()) ? *focusAabb
                                            : entity->getWorldBoundingBox(true);
    const Ogre::Vector3 center = aabb.getCenter();
    const Ogre::Real radius = aabb.getHalfSize().length();
    if (radius <= 0.0f) {
        if (errorOut) *errorOut = QStringLiteral("entity has zero-size bounding box");
        return result;
    }
    // Distance so the sphere fits in the 45° vertical FOV.
    const Ogre::Real fovY = st.camera->getFOVy().valueRadians();
    const Ogre::Real dist = radius / std::sin(fovY * 0.5f) * 1.15f;  // 15% margin
    // `view.dir` is the direction the camera looks ALONG (toward the centre),
    // so the camera is placed at center - dir*dist. front = (0,0,1) → camera on
    // -Z (center - (0,0,1)*dist) looking toward +Z; imported characters face -Z
    // so this captures the FRONT, matching the pre-multiview placement
    // (camPos was center + (0,0,-dist)).
    Ogre::Vector3 dir = view.dir;
    if (dir.isZeroLength()) dir = Ogre::Vector3(0, 0, 1);
    dir.normalise();
    const Ogre::Vector3 camPos = center - dir * dist;
    st.cameraNode->setPosition(camPos);
    // Orient via the view's up hint. Node::lookAt takes the up from the
    // fixed-yaw axis, so set that to `up` first. Top/bottom views look parallel
    // to the default +Y, which is degenerate, so those views supply a Z-up hint.
    const Ogre::Vector3 up = view.up.isZeroLength() ? Ogre::Vector3::UNIT_Y : view.up;
    st.cameraNode->setFixedYawAxis(true, up);
    st.cameraNode->lookAt(center, Ogre::Node::TS_WORLD,
                          Ogre::Vector3::NEGATIVE_UNIT_Z);

    // Linear fog spanning the near/far faces of the bounding sphere
    // gives a depth gradient: surfaces at (dist - radius) → white,
    // (dist + radius) → black.
    const Ogre::ColourValue savedFogColour = sm->getFogColour();
    const Ogre::FogMode savedFogMode = sm->getFogMode();
    const Ogre::Real savedFogStart = sm->getFogStart();
    const Ogre::Real savedFogEnd = sm->getFogEnd();
    const Ogre::ColourValue savedAmbient = sm->getAmbientLight();

    sm->setFog(Ogre::FOG_LINEAR, Ogre::ColourValue::Black,
               0.0f, dist - radius, dist + radius);
    sm->setAmbientLight(Ogre::ColourValue::White);

    // Expose the linear world-distance range the grayscale spans so a consumer
    // can reconstruct surface distance per pixel (#549 occlusion test).
    result.depthNear = static_cast<float>(dist - radius);
    result.depthFar  = static_cast<float>(dist + radius);

    // Hide everything that isn't the target mesh, so the depth map is
    // a clean silhouette. The viewport visibility mask does NOT cover
    // these:
    //   - The editor grid ("GridLine_node") renders at the default
    //     mask, and
    //   - showBoundingBox() is a scene-manager debug-draw pass that
    //     ignores viewport masks entirely.
    // So we hide them explicitly and restore afterwards.
    //
    // We also hide every OTHER entity's parent node and turn its
    // bounding box off, then re-show on restore — the depth map
    // should contain only the target.
    Ogre::SceneNode* gridNode = nullptr;
    bool gridWasVisible = false;
    if (Manager::getSingletonPtr()
        && Manager::getSingleton()->hasSceneNode("GridLine_node")) {
        gridNode = Manager::getSingleton()->getSceneNode("GridLine_node");
        if (gridNode) {
            gridWasVisible = gridNode->getAttachedObject(0)
                ? gridNode->getAttachedObject(0)->getVisible() : true;
            gridNode->setVisible(false);
        }
    }

    // Turn off the target entity's bounding box for the capture
    // (it's on when selected). Save the PRIOR state — restoring an
    // unconditional `true` used to leave stray debug boxes on (and they
    // draw into later captures: the box render ignores visibility).
    Ogre::SceneNode* targetNode = entity->getParentSceneNode();
    const bool targetBoxWasShown = targetNode && targetNode->getShowBoundingBox();
    if (targetNode) targetNode->showBoundingBox(false);

    // Hide other entities entirely, remembering each node's prior
    // visibility so we restore exactly what we changed (a node that
    // was already hidden must stay hidden on restore). Their bounding
    // boxes must be turned off too — showBoundingBox draws via the
    // scene manager's debug pass even when the node's objects are hidden.
    std::vector<std::pair<Ogre::SceneNode*, bool>> hiddenNodes;
    std::vector<Ogre::SceneNode*> hiddenBoxes;
    if (Manager::getSingletonPtr()) {
        for (Ogre::Entity* other : Manager::getSingleton()->getEntities()) {
            if (!other || other == entity) continue;
            if (other->getMovableType() != "Entity") continue;
            Ogre::SceneNode* n = other->getParentSceneNode();
            if (!n) continue;
            if (n->getShowBoundingBox()) {
                hiddenBoxes.push_back(n);
                n->showBoundingBox(false);
            }
            if (n->getAttachedObject(0) && n->getAttachedObject(0)->getVisible()) {
                hiddenNodes.emplace_back(n, true);
                n->setVisible(false);
            }
        }
    }

    // Swap the entity's materials to the flat white depth material,
    // remembering the originals so we can restore them.
    Ogre::MaterialPtr depthMat = ensureDepthMaterial();
    std::vector<Ogre::String> savedMaterials;
    savedMaterials.reserve(entity->getNumSubEntities());
    for (unsigned int i = 0; i < entity->getNumSubEntities(); ++i) {
        Ogre::SubEntity* se = entity->getSubEntity(i);
        savedMaterials.push_back(se->getMaterialName());
        se->setMaterial(depthMat);
    }

    // Restore all live-scene state we mutated. Run via RAII so a throw
    // (or early return) in update()/readRenderTarget() can't leak the
    // depth material / fog / hidden nodes into the on-screen scene.
    auto restore = [&]() {
        for (unsigned int i = 0; i < entity->getNumSubEntities(); ++i)
            entity->getSubEntity(i)->setMaterialName(savedMaterials[i]);
        sm->setFog(savedFogMode, savedFogColour, 0.0f, savedFogStart, savedFogEnd);
        sm->setAmbientLight(savedAmbient);
        if (gridNode) gridNode->setVisible(gridWasVisible);
        if (targetNode) targetNode->showBoundingBox(targetBoxWasShown);
        for (auto* n : hiddenBoxes) n->showBoundingBox(true);
        for (auto& [n, wasVisible] : hiddenNodes) n->setVisible(wasVisible);
    };
    struct Restorer {
        std::function<void()> fn;
        explicit Restorer(std::function<void()> f) : fn(std::move(f)) {}
        Restorer(const Restorer&) = delete;
        Restorer& operator=(const Restorer&) = delete;
        ~Restorer() { fn(); }
    } restorer{restore};

    // Render a single frame.
    st.renderTarget->update();
    QImage rgba = readRenderTarget(size);
    OgreRenderTargetUtil::restoreEditorRenderTarget();

    // Capture the EXACT view/projection the frame was rendered with, so the
    // multi-view baker re-projects mesh triangles through the identical camera.
    // Read after update() so Ogre has finalised the auto-aspect projection.
    result.viewMatrix = st.camera->getViewMatrix();
    result.projMatrix = st.camera->getProjectionMatrix();
    result.camPosition = camPos;
    result.camDirection = dir;

    // Collapse to grayscale (the channels are equal already, but be
    // explicit so downstream code can rely on it). Restore runs as the
    // Restorer goes out of scope.
    result.depth = rgba.convertToFormat(QImage::Format_Grayscale8)
        .convertToFormat(QImage::Format_RGB888);
    return result;
}

MeshDepthRenderer::RenderResult MeshDepthRenderer::renderShadedView(
    Ogre::Entity* entity, int size, const View& view, QString* errorOut,
    const Ogre::AxisAlignedBox* focusAabb)
{
    RenderResult result;
    if (!entity) {
        if (errorOut) *errorOut = QStringLiteral("null entity");
        return result;
    }
    size = std::clamp(size, 64, 2048);
    if (!ensureRenderTarget(size, errorOut))
        return result;

    auto* sm = sceneMgr();
    DepthState& st = state();

    // Frame on the focus box (head) when given, else the whole entity.
    const Ogre::AxisAlignedBox aabb =
        (focusAabb && !focusAabb->isNull()) ? *focusAabb
                                            : entity->getWorldBoundingBox(true);
    const Ogre::Vector3 center = aabb.getCenter();
    const Ogre::Real radius = aabb.getHalfSize().length();
    if (radius <= 0.0f) {
        if (errorOut) *errorOut = QStringLiteral("entity has zero-size bounding box");
        return result;
    }
    const Ogre::Real fovY = st.camera->getFOVy().valueRadians();
    const Ogre::Real dist = radius / std::sin(fovY * 0.5f) * 1.15f;
    Ogre::Vector3 dir = view.dir;
    if (dir.isZeroLength()) dir = Ogre::Vector3(0, 0, 1);
    dir.normalise();
    const Ogre::Vector3 camPos = center - dir * dist;
    st.cameraNode->setPosition(camPos);
    const Ogre::Vector3 up = view.up.isZeroLength() ? Ogre::Vector3::UNIT_Y : view.up;
    st.cameraNode->setFixedYawAxis(true, up);
    st.cameraNode->lookAt(center, Ogre::Node::TS_WORLD,
                          Ogre::Vector3::NEGATIVE_UNIT_Z);

    // Neutral, DETERMINISTIC lighting so MediaPipe sees an evenly-lit,
    // photo-like face (no fog, materials intact): moderate ambient + one
    // head-on directional. All EXISTING scene lights are disabled for the
    // capture — in the live editor the user/default lights stack on top and
    // saturate the render to a pure-white silhouette, which the detector
    // false-positives on (and the resulting garbage landmarks correlate
    // between template and user render, slipping through the constellation
    // gate). Headless and GUI captures must produce the same image.
    const Ogre::ColourValue savedAmbient = sm->getAmbientLight();
    const Ogre::FogMode savedFogMode = sm->getFogMode();
    const Ogre::ColourValue savedFogColour = sm->getFogColour();
    const Ogre::Real savedFogStart = sm->getFogStart();
    const Ogre::Real savedFogEnd = sm->getFogEnd();
    sm->setFog(Ogre::FOG_NONE);
    sm->setAmbientLight(Ogre::ColourValue(0.35f, 0.35f, 0.35f));

    std::vector<Ogre::Light*> disabledLights;
    {
        for (const auto& lightEntry : sm->getMovableObjects("Light")) {
            auto* l = static_cast<Ogre::Light*>(lightEntry.second);
            if (l && l->getVisible()) {
                disabledLights.push_back(l);
                l->setVisible(false);
            }
        }
    }

    Ogre::Light* light = nullptr;
    Ogre::SceneNode* lightNode = nullptr;
    try {
        light = sm->createLight("QtMeshFaceRigLight");
        light->setType(Ogre::Light::LT_DIRECTIONAL);
        light->setDiffuseColour(Ogre::ColourValue(0.65f, 0.65f, 0.65f));
        light->setSpecularColour(Ogre::ColourValue::Black);
        lightNode = sm->getRootSceneNode()->createChildSceneNode();
        lightNode->attachObject(light);
        lightNode->setDirection(dir, Ogre::Node::TS_WORLD);
    } catch (...) { /* lighting is best-effort */ }

    Ogre::SceneNode* gridNode = nullptr;
    bool gridWasVisible = false;
    if (Manager::getSingletonPtr()
        && Manager::getSingleton()->hasSceneNode("GridLine_node")) {
        gridNode = Manager::getSingleton()->getSceneNode("GridLine_node");
        if (gridNode) {
            gridWasVisible = gridNode->getAttachedObject(0)
                ? gridNode->getAttachedObject(0)->getVisible() : true;
            gridNode->setVisible(false);
        }
    }
    Ogre::SceneNode* targetNode = entity->getParentSceneNode();
    const bool targetBoxWasShown = targetNode && targetNode->getShowBoundingBox();
    if (targetNode) targetNode->showBoundingBox(false);
    std::vector<std::pair<Ogre::SceneNode*, bool>> hiddenNodes;
    std::vector<Ogre::SceneNode*> hiddenBoxes;
    if (Manager::getSingletonPtr()) {
        for (Ogre::Entity* other : Manager::getSingleton()->getEntities()) {
            if (!other || other == entity) continue;
            if (other->getMovableType() != "Entity") continue;
            Ogre::SceneNode* n = other->getParentSceneNode();
            if (!n) continue;
            if (n->getShowBoundingBox()) {
                hiddenBoxes.push_back(n);
                n->showBoundingBox(false);
            }
            if (n->getAttachedObject(0) && n->getAttachedObject(0)->getVisible()) {
                hiddenNodes.emplace_back(n, true);
                n->setVisible(false);
            }
        }
    }

    auto restore = [&]() {
        sm->setAmbientLight(savedAmbient);
        sm->setFog(savedFogMode, savedFogColour, 0.0f, savedFogStart, savedFogEnd);
        if (lightNode) { lightNode->detachAllObjects();
                         sm->getRootSceneNode()->removeAndDestroyChild(lightNode); }
        if (light) sm->destroyLight(light);
        for (auto* l : disabledLights) l->setVisible(true);
        if (gridNode) gridNode->setVisible(gridWasVisible);
        if (targetNode) targetNode->showBoundingBox(targetBoxWasShown);
        for (auto* n : hiddenBoxes) n->showBoundingBox(true);
        for (auto& [n, wasVisible] : hiddenNodes) n->setVisible(wasVisible);
    };
    struct Restorer {
        std::function<void()> fn;
        explicit Restorer(std::function<void()> f) : fn(std::move(f)) {}
        Restorer(const Restorer&) = delete;
        Restorer& operator=(const Restorer&) = delete;
        ~Restorer() { fn(); }
    } restorer{restore};

    st.renderTarget->update();
    QImage rgba = readRenderTarget(size);
    OgreRenderTargetUtil::restoreEditorRenderTarget();

    result.viewMatrix = st.camera->getViewMatrix();
    result.projMatrix = st.camera->getProjectionMatrix();
    result.camPosition = camPos;
    result.camDirection = dir;
    result.depth = rgba.convertToFormat(QImage::Format_RGB888);   // RGB, not gray
    return result;
}

void MeshDepthRenderer::shutdown()
{
    DepthState& st = state();
    auto* sm = sceneMgr();
    if (st.renderTarget) {
        st.renderTarget->removeAllViewports();
        st.renderTarget = nullptr;
    }
    if (st.rttTexture) {
        Ogre::TextureManager::getSingleton().remove(st.rttTexture);
        st.rttTexture.reset();
    }
    // Always null the cached pointers, even when the SceneManager is
    // already gone (e.g. shutdown ordering): leaving them dangling would
    // let a later renderDepthMap() skip camera recreation and deref a
    // destroyed camera. When the SceneManager still exists, destroy the
    // owned objects first; otherwise it tore them down with itself.
    if (st.cameraNode) {
        if (sm) {
            st.cameraNode->detachAllObjects();
            sm->getRootSceneNode()->removeAndDestroyChild(st.cameraNode->getName());
        }
        st.cameraNode = nullptr;
    }
    if (st.camera) {
        if (sm) sm->destroyCamera(st.camera);
        st.camera = nullptr;
    }
    st.size = 0;
}
