#include "PS1RipSessionWindow.h"
#include "EmuViewport.h"
#include "Manager.h"
#include "PS1CapturedAssets.h"
#include "PS1ExtractedAssetBrowser.h"
#include "PS1GeometryInspectorPanel.h"
#include "PS1RipGamepadBridge.h"
#include "PS1RipLegalityDialog.h"
#include "PS1RipManager.h"
#include "Ps1CoordinateNormalizer.h"
#include "PsxJoypadBindings.h"
#include "SelectionSet.h"
#include "SentryReporter.h"
#include "PsxJoypadState.h"
#include "PsxVramMirrorMode.h"
#include "VramSnapshot.h"
#include "EditorDialogs.h"
#include <QCloseEvent>
#include <QDateTime>
#include <QKeySequence>
#include <QLocale>
#include <QPainter>
#include <QQmlContext>
#include <QSettings>
#include <QTimer>
#include <Ogre.h>

class VramView : public QQuickPaintedItem
{
    Q_OBJECT
public:
    QImage image;
    void paint(QPainter *painter) override
    {
        painter->drawImage(boundingRect(), image);
    }
};

namespace {
constexpr auto kSettingsGroup = "ps1Rip";
constexpr auto kBiosKey = "biosPath";
constexpr auto kRecentIsoKey = "recentIsos";
constexpr auto kDedupeStrictKey = "dedupeStrict";
constexpr auto kTrackedOnlyKey = "trackedGeometryOnly";
constexpr auto kCleanupKey = "cleanupWeldNormals";
constexpr auto kRemoveZeroAreaKey = "cleanupRemoveZeroArea";
constexpr auto kMergeObjectsKey = "mergeSameObjectParts";
constexpr auto kRigidAnimKey = "captureRigidAnimation";
constexpr auto kViewportIntegerScaleKey = "viewportIntegerScale";
constexpr auto kViewportSmoothFilterKey = "viewportSmoothFilter";
constexpr auto kViewportAspect43Key = "viewportAspect43";
constexpr auto kNormalizePrefix = "ps1Rip/normalize";
/** Persisted spinbox value for `Capture Scene` (#425). Default 5 s per the
 *  issue spec. */
constexpr auto kSceneCaptureSecondsKey = "sceneCaptureSeconds";
constexpr int kSceneCaptureSecondsDefault = 5;
constexpr int kSceneCaptureSecondsMin = 1;
constexpr int kSceneCaptureSecondsMax = 60;

QString ps1SettingsKey(const char *name)
{
    return QString::fromLatin1(kSettingsGroup) + QLatin1Char('/') + QString::fromLatin1(name);
}

/** Render a byte count compactly (#425 status footer). Uses 1024-based units
 *  because that's what every engine / inspector / Qt tool in the codebase
 *  shows for in-memory sizes. */
QString humaniseBytes(qint64 bytes)
{
    if (bytes < 1024)
        return PS1RipSessionWindow::tr("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return PS1RipSessionWindow::tr("%1 KiB").arg(QLocale().toString(double(bytes) / 1024.0, 'f', 1));
    if (bytes < 1024LL * 1024 * 1024)
        return PS1RipSessionWindow::tr("%1 MiB").arg(QLocale().toString(double(bytes) / 1024.0 / 1024.0, 'f', 2));
    return PS1RipSessionWindow::tr("%1 GiB")
        .arg(QLocale().toString(double(bytes) / 1024.0 / 1024.0 / 1024.0, 'f', 2));
}
} // namespace


PS1RipSessionWindow::PS1RipSessionWindow()
    : m_manager(PS1RipManager::getSingleton())
{
    static const int emu = qmlRegisterType<EmuViewport>("PS1Runtime", 1, 0, "EmuViewport");
    static const int vram = qmlRegisterType<VramView>("PS1Runtime", 1, 0, "VramView");
    Q_UNUSED(emu)
    Q_UNUSED(vram)
    s_lastInstance = this;
    PsxJoypadBindings::load();
    setTitle(tr("PS1 Runtime Ripper"));
    setResizeMode(SizeRootObjectToView);
    setMinimumSize(QSize(800, 570));
    resize(1120, 790);
    auto *gamepad = new PS1RipGamepadBridge(this);
    auto *store = PS1CapturedAssets::getSingleton();
    m_geometry = new PS1GeometryInspectorFilter(this);
    m_geometry->setSourceModel(new PS1GeometryInspectorModel(store, this));
    rootContext()->setContextProperty("geometryModel", m_geometry);
    QVariantList assets;
    for (auto kind : {ExtractedAssetKind::Mesh, ExtractedAssetKind::Texture, ExtractedAssetKind::Material}) {
        auto *source = new PS1ExtractedAssetModel(kind, this);
        auto *filter = new PS1ExtractedAssetFilter(this);
        filter->setSourceModel(source);
        auto refresh = [source, store, kind] {
            source->setTiles(PS1ExtractedAssetBrowser::buildTilesForKind(store->captureSet(), kind));
        };
        connect(store, &PS1CapturedAssets::captureSetChanged, source, refresh);
        refresh();
        assets.append(QVariant::fromValue(filter));
    }
    rootContext()->setContextProperty("assetModels", assets);
    rootContext()->setContextProperty("session", this);
    QSettings settings;
    const auto norm = Ps1CoordinateNormalizer::load(settings, QString::fromLatin1(kNormalizePrefix));
    QVariantMap options{{"scale", norm.userScale}, {"flipX", norm.flipX}, {"flipY", norm.flipY},
                        {"flipZ", norm.flipZ}, {"perspective", norm.perspectiveCorrectUVs}};
    for (auto key : {kViewportIntegerScaleKey, kViewportSmoothFilterKey, kViewportAspect43Key,
                     kDedupeStrictKey, kTrackedOnlyKey, kCleanupKey, kRemoveZeroAreaKey,
                     kMergeObjectsKey, kRigidAnimKey}) {
        const bool enabled = key == kViewportIntegerScaleKey || key == kViewportAspect43Key || key == kMergeObjectsKey;
        options.insert(key, settings.value(ps1SettingsKey(key), enabled).toBool());
    }
    rootContext()->setContextProperty("savedOptions", options);
    rootContext()->setContextProperty("savedSeconds",
        settings.value(ps1SettingsKey(kSceneCaptureSecondsKey), kSceneCaptureSecondsDefault).toInt());
    rootContext()->setContextProperty("recentDiscs", settings.value(ps1SettingsKey(kRecentIsoKey)).toStringList());
    setSource(QUrl("qrc:/ModeBar/PS1Session.qml"));
    if (!rootObject()) return;
    m_viewport = rootObject()->findChild<EmuViewport*>("emulator");
    m_vramViewer = rootObject()->findChild<VramView*>("vram");
    if (!m_viewport || !m_vramViewer) {
        qCritical() << "The PS1 session is missing a render surface";
        setSource(QUrl());
        return;
    }
    configure(options);
    connect(m_manager, &PS1RipManager::sessionStarted, this, [this, gamepad](const QString &core) {
        m_viewport->forceActiveFocus();
        setStatus(gamepad->isActive() ? tr("%1 · Gamepad connected").arg(core) : tr("Running %1").arg(core));
    });
    connect(m_manager, &PS1RipManager::sessionStopped, this, [this] {
        m_captureStats = {};
        rootObject()->setProperty("armed", false);
        rootObject()->setProperty("capturing", false);
        refreshCaptureStatusFooter();
        setStatus(tr("Stopped"));
    });
    connect(m_manager, &PS1RipManager::inCoreHooksState, this, [this](bool active) {
        rootObject()->setProperty("hooks", active);
    });
    connect(m_manager, &PS1RipManager::framePresented, this, &PS1RipSessionWindow::onFrame);
    connect(m_manager, &PS1RipManager::pausedChanged, this, &PS1RipSessionWindow::onPausedChanged);
    connect(m_manager, &PS1RipManager::captureProgress, this, &PS1RipSessionWindow::onCaptureProgress);
    connect(m_manager, &PS1RipManager::sceneCaptureStarted, this, &PS1RipSessionWindow::onSceneCaptureStarted);
    connect(m_manager, &PS1RipManager::sceneCaptureProgress, this, &PS1RipSessionWindow::onSceneCaptureProgress);
    connect(m_manager, &PS1RipManager::sceneCaptureFinished, this, &PS1RipSessionWindow::onSceneCaptureFinished);
    connect(m_manager, &PS1RipManager::error, this, &PS1RipSessionWindow::onError);
    connect(m_manager, &PS1RipManager::vramDumped, this, &PS1RipSessionWindow::onVramDumped);
    connect(m_manager, &PS1RipManager::meshBuilt, this, &PS1RipSessionWindow::onMeshBuilt);
    connect(m_manager, &PS1RipManager::vramFrameUpdated, this, &PS1RipSessionWindow::setVramData);
    const QString savedBios = QSettings().value(QString::fromLatin1(kSettingsGroup) + QLatin1Char('/')
                                                  + QString::fromLatin1(kBiosKey))
                                    .toString();
    if (!savedBios.isEmpty()) {
        QTimer::singleShot(0, this, [this, savedBios]() {
            if (m_manager->loadBios(savedBios))
                setStatus(tr("BIOS: %1").arg(savedBios));
        });
    }

    SentryReporter::addBreadcrumb(QStringLiteral("ps1.rip.viewport.open"),
                                QStringLiteral("PS1 rip session window opened"));
}

PS1RipSessionWindow::~PS1RipSessionWindow()
{
    if (m_manager && m_manager->isSessionActive())
        m_manager->stop();
    if (s_lastInstance == this)
        s_lastInstance = nullptr;
    SentryReporter::addBreadcrumb(QStringLiteral("ps1.rip.viewport.close"),
                                QStringLiteral("PS1 rip session window closed"));
}

QPointer<PS1RipSessionWindow> PS1RipSessionWindow::s_lastInstance;

bool PS1RipSessionWindow::promoteUniqueMeshById(int meshIndex, const QString &assetId)
{
    if (auto *win = s_lastInstance.data())
        return win->promoteUniqueMesh(meshIndex, assetId);
    return false;
}


void PS1RipSessionWindow::setStatus(const QString &status)
{
    rootObject()->setProperty("statusText", status);
}

void PS1RipSessionWindow::arm(bool enabled)
{
    m_manager->armCapture(enabled);
    rootObject()->setProperty("armed", m_manager->isCaptureArmed());
    refreshCaptureStatusFooter();
}

void PS1RipSessionWindow::configure(const QVariantMap &options)
{
    QSettings settings;
    auto flag = [&](const char *key) {
        const bool value = options.value(key).toBool();
        settings.setValue(ps1SettingsKey(key), value);
        return value;
    };
    m_viewport->setIntegerScale(flag(kViewportIntegerScaleKey));
    m_viewport->setSmoothFiltering(flag(kViewportSmoothFilterKey));
    m_viewport->setAspectMode(flag(kViewportAspect43Key) ? EmuViewport::AspectMode::Display43
                                                       : EmuViewport::AspectMode::Native);
    m_manager->setDedupeStrict(flag(kDedupeStrictKey));
    auto norm = m_manager->normalizerSettings();
    norm.userScale = options.value("scale").toFloat();
    norm.flipX = options.value("flipX").toBool();
    norm.flipY = options.value("flipY").toBool();
    norm.flipZ = options.value("flipZ").toBool();
    norm.perspectiveCorrectUVs = options.value("perspective").toBool();
    norm.trackedGeometryOnly = flag(kTrackedOnlyKey);
    norm.cleanupWeldNormals = flag(kCleanupKey);
    norm.cleanupRemoveZeroArea = flag(kRemoveZeroAreaKey);
    norm.mergeSameObjectParts = flag(kMergeObjectsKey);
    norm.captureRigidAnimation = flag(kRigidAnimKey);
    Ps1CoordinateNormalizer::save(settings, QString::fromLatin1(kNormalizePrefix), norm);
    m_manager->setNormalizerSettings(norm);
}

QVariantList PS1RipSessionWindow::keys() const
{
    QVariantList result;
    for (unsigned i = 0; i < PsxJoypadState::kButtonCount; ++i)
        result.append(QVariantMap{{"name", PsxJoypadBindings::buttonLabel(i)},
                                  {"key", QKeySequence(PsxJoypadBindings::keyForButton(i)).toString()}});
    return result;
}

void PS1RipSessionWindow::bindKey(int button, int key)
{
    if (button >= 0 && unsigned(button) < PsxJoypadState::kButtonCount)
        PsxJoypadBindings::setKeyForButton(button, static_cast<Qt::Key>(key));
}

void PS1RipSessionWindow::resetKeys() { PsxJoypadBindings::resetToDefaults(); }

void PS1RipSessionWindow::finishKeys(bool save)
{
    if (save) PsxJoypadBindings::save();
    else PsxJoypadBindings::load();
}

void PS1RipSessionWindow::setVramData(const QVector<uint16_t> &cells, const QImage &)
{
    m_cells = cells;
    if (m_vramViewer->isVisible()) setVramMode(m_vramMode);
}

void PS1RipSessionWindow::setVramMode(int mode)
{
    m_vramMode = mode;
    if (!m_vramViewer || m_cells.size() != VramSnapshot::kWidth * VramSnapshot::kHeight) return;
    VramSnapshot snapshot;
    snapshot.mutablePixels() = m_cells;
    m_vramViewer->image = snapshot.toImage(static_cast<VramSnapshot::ViewMode>(mode), 0, 0);
    m_vramViewer->update();
}

QString PS1RipSessionWindow::pixelInfo(int x, int y) const
{
    if (m_cells.size() != VramSnapshot::kWidth * VramSnapshot::kHeight ||
        x < 0 || y < 0 || x >= VramSnapshot::kWidth || y >= VramSnapshot::kHeight) return {};
    return tr("VRAM (%1,%2) TPAGE≈(%3,%4) RGB555=0x%5")
        .arg(x).arg(y).arg(x / 64 * 64).arg(y / 256 * 256)
        .arg(m_cells.at(y * VramSnapshot::kWidth + x), 4, 16, QChar('0'));
}

QVariantMap PS1RipSessionWindow::rowInfo(int row) const
{
    const auto index = m_geometry->mapToSource(m_geometry->index(row, 0));
    if (!index.isValid()) return {};
    const auto item = static_cast<PS1GeometryInspectorModel*>(m_geometry->sourceModel())->rowAt(index.row());
    return {{"id", item.rowIndex}, {"hidden", item.hidden}, {"discarded", item.discarded}};
}

namespace {

/** Strip the `PS1Rip_<captureId>_` prefix from a capture-scoped material
 *  resource name to recover the logical name (`PS1Rip_tpage_…` or
 *  `PS1Rip_color`) that keys `CapturedAssetSet::textureImages`. */
QString logicalMaterialFromScopedName(const QString &scopedName, const QString &captureId)
{
    const QString prefix = QStringLiteral("PS1Rip_%1_").arg(captureId);
    if (scopedName.startsWith(prefix))
        return scopedName.mid(prefix.size());
    return scopedName;
}

/** CPU upload for promoted textures — mirrors `PS1RipMeshBuilder`'s
 *  `uploadTextureToOgre` but always lands in the default resource group so
 *  promoted assets survive the next capture's session-group purge. */
bool uploadPromotedTexture(const QString &resourceName, const QImage &image)
{
    if (image.isNull() || image.width() < 1 || image.height() < 1)
        return false;

    QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
    if (rgba.isNull())
        return false;
    const int tightStride = rgba.width() * 4;
    if (rgba.bytesPerLine() != tightStride)
        rgba = rgba.copy();

    Ogre::Image ogreImage;
    try {
        ogreImage.loadDynamicImage(rgba.bits(), static_cast<Ogre::uint32>(rgba.width()),
                                   static_cast<Ogre::uint32>(rgba.height()), 1, Ogre::PF_BYTE_RGBA,
                                   false);
    } catch (const Ogre::Exception &) {
        return false;
    }

    const std::string texName = resourceName.toStdString();
    Ogre::TextureManager &texMgr = Ogre::TextureManager::getSingleton();
    if (texMgr.resourceExists(texName))
        texMgr.remove(texName);

    Ogre::TexturePtr texture = texMgr.createManual(
        texName, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME, Ogre::TEX_TYPE_2D,
        ogreImage.getWidth(), ogreImage.getHeight(), 0, ogreImage.getFormat(),
        Ogre::TU_STATIC_WRITE_ONLY);
    if (!texture)
        return false;

    Ogre::HardwarePixelBufferSharedPtr pixelBuffer = texture->getBuffer(0, 0);
    if (!pixelBuffer)
        return false;
    pixelBuffer->blitFromMemory(ogreImage.getPixelBox());
    texture->load();
    return true;
}

/** Resolve a `CapturedAssetRow` to the live Ogre entity + sub-entity in the
 *  capture preview. Returns null pointers when any link is missing so the
 *  callers can short-circuit instead of crashing on a stale row (#679
 *  review: row actions must be submesh-scoped, not whole-node-scoped). */
struct InspectorRowResolution
{
    Ogre::SceneNode *node = nullptr;
    Ogre::Entity *entity = nullptr;
    Ogre::SubEntity *subEntity = nullptr;
};

InspectorRowResolution resolveInspectorRow(const CapturedAssetRow &row,
                                           const CapturedAssetSet &set)
{
    InspectorRowResolution out;
    if (row.instanceIndex < 0)
        return out;
    Manager *mgr = Manager::getSingletonPtr();
    if (!mgr)
        return out;
    const QString nodeName = set.instanceNodeNames.value(row.instanceIndex);
    if (nodeName.isEmpty())
        return out;
    out.node = mgr->getSceneNode(nodeName);
    if (!out.node)
        return out;
    // A capture node owns exactly one Entity (built by `attachCaptureSetToScene`).
    // Walk the attached-objects vector directly (the iterator helper is
    // deprecated in Ogre 14). Type-check before casting so a ManualObject
    // can't slip through and trigger the same `static_cast` crash that
    // bites `Manager::getEntities` callers.
    for (Ogre::MovableObject *obj : out.node->getAttachedObjects()) {
        if (obj && obj->getMovableType() == "Entity") {
            out.entity = static_cast<Ogre::Entity *>(obj);
            break;
        }
    }
    if (!out.entity)
        return out;
    if (row.subMeshIndex >= 0
        && row.subMeshIndex < static_cast<int>(out.entity->getNumSubEntities()))
        out.subEntity = out.entity->getSubEntity(static_cast<unsigned int>(row.subMeshIndex));
    return out;
}

} // namespace

void PS1RipSessionWindow::highlightInspectorRow(int rowIndex)
{
    if (rowIndex < 1)
        return;
    PS1CapturedAssets *store = PS1CapturedAssets::getSingletonPtr();
    if (!store)
        return;
    const CapturedAssetSet &set = store->captureSet();
    if (rowIndex > set.rows.size())
        return;
    SelectionSet *sel = SelectionSet::getSingleton();
    if (!sel)
        return;
    const CapturedAssetRow &row = set.rows.at(rowIndex - 1);
    const InspectorRowResolution res = resolveInspectorRow(row, set);
    if (res.subEntity)
        // Sub-entity selection so the highlight is scoped to the row's
        // specific submesh — without this, two rows that share an instance
        // but use different materials both select the whole node and the
        // viewport outline can't tell them apart (#679 review feedback).
        sel->selectOne(res.subEntity);
    else if (res.node)
        sel->selectOne(res.node);
}

void PS1RipSessionWindow::setInspectorRowVisible(int rowIndex, bool visible)
{
    PS1CapturedAssets *store = PS1CapturedAssets::getSingletonPtr();
    if (!store)
        return;
    const CapturedAssetSet &set = store->captureSet();
    if (rowIndex < 1 || rowIndex > set.rows.size())
        return;
    const CapturedAssetRow &row = set.rows.at(rowIndex - 1);
    const InspectorRowResolution res = resolveInspectorRow(row, set);
    if (res.subEntity) {
        // Per-submesh hide: each draw call gets its own SubEntity, so this
        // hides the row's specific triangle list and leaves the other
        // submeshes of the same node visible (#679 review feedback).
        res.subEntity->setVisible(visible);
    } else if (res.node) {
        // Fall back to whole-node visibility when the row didn't resolve to
        // a specific submesh (e.g. legacy capture sets without provenance).
        res.node->setVisible(visible, /*cascade=*/true);
    }
    store->setRowHidden(rowIndex, !visible);
}

void PS1RipSessionWindow::discardInspectorRow(int rowIndex, bool discarded)
{
    setInspectorRowVisible(rowIndex, !discarded);
    if (PS1CapturedAssets *store = PS1CapturedAssets::getSingletonPtr())
        store->setRowDiscarded(rowIndex, discarded);
}

void PS1RipSessionWindow::promoteInspectorRow(int rowIndex)
{
    PS1CapturedAssets *store = PS1CapturedAssets::getSingletonPtr();
    if (!store)
        return;
    const CapturedAssetSet &set = store->captureSet();
    if (rowIndex < 1 || rowIndex > set.rows.size())
        return;
    const CapturedAssetRow &row = set.rows.at(rowIndex - 1);
    if (row.uniqueMeshIndex < 0)
        return;
    const QString meshAssetId =
        set.uniqueMeshes.at(row.uniqueMeshIndex).meshName + QLatin1Char('_') + set.captureId;
    // Forward the row's specific instance so the promoted entity drops at
    // that row's matrix transform — promoting row N after the user clicks
    // row N in the inspector previously copied the FIRST instance's
    // transform, producing a duplicate at the wrong spot for any mesh
    // used by more than one matrix (#679 review feedback).
    promoteUniqueMesh(row.uniqueMeshIndex, meshAssetId, row.instanceIndex);
}

namespace {

/** Walk the cloned mesh's submeshes and replace every `PS1Rip_*` capture
 *  material reference with a freshly-named clone that mirrors the source
 *  pass and re-uploads textures from `textureImages` (CPU path — the
 *  previous GPU `HardwarePixelBuffer::blit` between session-group
 *  textures crashed on double-click promote). The next `beginCaptureAttach`
 *  purges everything matching the `PS1Rip_*` / `ps1rip_*` patterns, so
 *  without this the promoted entity would lose its binding on the next
 *  capture (#679 review feedback). */
void rebindPromotedMaterials(Ogre::Mesh *clone, const QString &captureId, int promoId,
                             const QHash<QString, QImage> &textureImages)
{
    if (!clone)
        return;
    Ogre::MaterialManager &matMgr = Ogre::MaterialManager::getSingleton();

    QHash<QString, QString> textureRenames;
    QHash<QString, QString> materialRenames;

    auto promotedTextureName = [&](const QString &logicalName) -> QString {
        return QStringLiteral("ps1imported_%1_p%2_%3")
            .arg(captureId)
            .arg(promoId)
            .arg(logicalName);
    };

    auto ensurePromotedTexture = [&](const QString &logicalName) -> QString {
        if (textureRenames.contains(logicalName))
            return textureRenames.value(logicalName);
        const auto imgIt = textureImages.constFind(logicalName);
        if (imgIt == textureImages.constEnd())
            return {};
        const QString dstName = promotedTextureName(logicalName);
        if (uploadPromotedTexture(dstName, imgIt.value()))
            textureRenames.insert(logicalName, dstName);
        return textureRenames.value(logicalName, {});
    };

    auto cloneMaterial = [&](const QString &srcName) -> QString {
        if (!srcName.startsWith(QStringLiteral("PS1Rip_")))
            return srcName;
        if (materialRenames.contains(srcName))
            return materialRenames.value(srcName);
        const std::string srcStd = srcName.toStdString();
        if (!matMgr.resourceExists(srcStd))
            return srcName;
        Ogre::MaterialPtr src = matMgr.getByName(srcStd);
        if (!src)
            return srcName;
        const QString dstName = QStringLiteral("PS1Imported_%1_p%2_%3")
                                    .arg(captureId)
                                    .arg(promoId)
                                    .arg(srcName);
        const std::string dstStd = dstName.toStdString();
        Ogre::MaterialPtr dst =
            matMgr.resourceExists(dstStd) ? matMgr.getByName(dstStd) : src->clone(dstStd);
        if (dst) {
            const QString logicalName = logicalMaterialFromScopedName(srcName, captureId);
            const QString promotedTex = ensurePromotedTexture(logicalName);
            for (unsigned short t = 0; t < dst->getNumTechniques(); ++t) {
                Ogre::Technique *tech = dst->getTechnique(t);
                if (!tech)
                    continue;
                for (unsigned short p = 0; p < tech->getNumPasses(); ++p) {
                    Ogre::Pass *pass = tech->getPass(p);
                    if (!pass)
                        continue;
                    if (!promotedTex.isEmpty()) {
                        pass->removeAllTextureUnitStates();
                        Ogre::TextureUnitState *tus = pass->createTextureUnitState(promotedTex.toStdString());
                        tus->setTextureFiltering(Ogre::TFO_NONE);
                        tus->setTextureAddressingMode(Ogre::TextureUnitState::TAM_CLAMP);
                        pass->setVertexColourTracking(Ogre::TVC_AMBIENT | Ogre::TVC_DIFFUSE);
                    }
                }
            }
            dst->compile();
            dst->load();
        }
        materialRenames.insert(srcName, dstName);
        return dstName;
    };

    try {
        for (unsigned short i = 0; i < clone->getNumSubMeshes(); ++i) {
            Ogre::SubMesh *sm = clone->getSubMesh(i);
            if (!sm)
                continue;
            const QString currentMat = QString::fromStdString(sm->getMaterialName());
            const QString newMat = cloneMaterial(currentMat);
            if (newMat != currentMat)
                sm->setMaterialName(newMat.toStdString());
        }
    } catch (const Ogre::Exception &e) {
        SentryReporter::addBreadcrumb(QStringLiteral("ps1.rip.inspector.promote"),
                                      QString::fromStdString(e.getFullDescription()),
                                      QStringLiteral("error"));
    }
}

} // namespace

bool PS1RipSessionWindow::promoteUniqueMesh(int meshIndex, const QString &assetId, int instanceIndex)
{
    PS1CapturedAssets *store = PS1CapturedAssets::getSingletonPtr();
    if (!store || meshIndex < 0)
        return false;
    const CapturedAssetSet &set = store->captureSet();
    if (meshIndex >= set.uniqueMeshes.size())
        return false;
    Manager *mgr = Manager::getSingletonPtr();
    if (!mgr || !mgr->getSceneMgr())
        return false;

    // Find an existing capture node so we can copy its current world
    // transform — that way the promoted entity drops where the user
    // already sees the live preview, even after normalizer tweaks.
    // Prefer the explicit instance the caller asked for; only fall back
    // to the "first instance with this uniqueMesh" walk when none was
    // supplied (asset-browser drag-and-drop case).
    Ogre::Vector3 worldPos(0, 0, 0);
    Ogre::Vector3 worldScale(1, 1, 1);
    Ogre::Quaternion worldOri = Ogre::Quaternion::IDENTITY;
    QString sourceNodeName;
    auto tryAdoptInstance = [&](int instIdx) {
        if (instIdx < 0 || instIdx >= set.instances.size())
            return false;
        if (set.instances.at(instIdx).uniqueMeshIndex != meshIndex)
            return false;
        const QString nodeName = set.instanceNodeNames.value(instIdx);
        if (nodeName.isEmpty())
            return false;
        if (Ogre::SceneNode *src = mgr->getSceneNode(nodeName)) {
            worldPos = src->_getDerivedPosition();
            worldScale = src->_getDerivedScale();
            worldOri = src->_getDerivedOrientation();
            sourceNodeName = nodeName;
            return true;
        }
        return false;
    };
    if (instanceIndex >= 0) {
        if (!tryAdoptInstance(instanceIndex))
            return false;
    } else {
        for (auto it = set.instanceNodeNames.constBegin();
             it != set.instanceNodeNames.constEnd(); ++it) {
            if (tryAdoptInstance(it.key()))
                break;
        }
    }

    const std::string ogreMeshName = assetId.toStdString();
    if (!Ogre::MeshManager::getSingleton().resourceExists(ogreMeshName)) {
        SentryReporter::addBreadcrumb(
            QStringLiteral("ps1.rip.inspector.promote"),
            QStringLiteral("error mesh=%1 reason=missing-ogre-mesh").arg(assetId),
            QStringLiteral("error"));
        return false;
    }
    Ogre::MeshPtr srcMesh = Ogre::MeshManager::getSingleton().getByName(ogreMeshName);
    if (!srcMesh)
        return false;

    // Clone the mesh under a permanent name so destroying the live capture
    // (next Capture Frame / Stop) doesn't yank the underlying buffers.
    const int promoId = ++m_promotionCounter;
    const QString cloneName =
        QStringLiteral("PS1Imported_%1_mesh%2_p%3").arg(set.captureId).arg(meshIndex).arg(promoId);
    if (Ogre::MeshManager::getSingleton().resourceExists(cloneName.toStdString()))
        Ogre::MeshManager::getSingleton().remove(cloneName.toStdString());
    Ogre::MeshPtr clone = srcMesh->clone(cloneName.toStdString());

    // Rebind to permanent-named material + texture clones so the next
    // capture's purge of `PS1Rip_*` / `ps1rip_*` doesn't strip them
    // (#679 review feedback — Codex: "Preserve promoted materials").
    rebindPromotedMaterials(clone.get(), set.captureId, promoId, set.textureImages);

    const QString nodeName =
        QStringLiteral("PS1Imported_%1_mesh%2_n%3").arg(set.captureId).arg(meshIndex).arg(promoId);
    Ogre::SceneNode *node = mgr->addSceneNode(nodeName);
    if (!node)
        return false;
    node->setPosition(worldPos);
    node->setScale(worldScale);
    node->setOrientation(worldOri);
    Ogre::Entity *entity = mgr->createEntity(node, clone);
    if (!entity) {
        mgr->destroySceneNode(node);
        return false;
    }

    SentryReporter::addBreadcrumb(
        QStringLiteral("ps1.rip.inspector.promote"),
        QStringLiteral("ok mesh=%1 instance=%2 source=%3 node=%4")
            .arg(meshIndex)
            .arg(instanceIndex)
            .arg(sourceNodeName.isEmpty() ? QStringLiteral("(none)") : sourceNodeName, nodeName));
    return true;
}


void PS1RipSessionWindow::showSession(QWindow *parent)
{
    if (s_lastInstance) {
        s_lastInstance->raise();
        s_lastInstance->requestActivate();
        return;
    }
    if (!PS1RipLegalityDialog::isAcknowledged()) {
        const int answer = EditorDialogs::choose(nullptr, tr("PS1 Runtime Ripper"),
            tr("QtMesh Editor's PS1 Runtime Ripper is intended for use with games and a BIOS "
               "you legally own. Provide your own BIOS file. No game data is bundled.\n\n"
               "Use only for personal preservation, modding, or educational purposes."),
            {tr("I understand"), tr("Cancel")});
        if (answer != 0) return;
        PS1RipLegalityDialog::setAcknowledged(true);
    }
    auto *window = new PS1RipSessionWindow;
    if (!window->rootObject()) {
        delete window;
        return;
    }
    window->setTransientParent(parent);
    connect(window, &QWindow::visibleChanged, window, [window](bool visible) {
        if (!visible) window->deleteLater();
    });
    window->show();
}

void PS1RipSessionWindow::closeEvent(QCloseEvent *event)
{
    if (m_manager) m_manager->stop();
    QQuickView::closeEvent(event);
}

void PS1RipSessionWindow::pickBios()
{
    const QString path = EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Select PS1 BIOS"), QString(),
        tr("BIOS images (*.bin *.rom);;All files (*)"));
    if (path.isEmpty())
        return;

    if (m_manager->loadBios(path)) {
        QSettings().setValue(QString::fromLatin1(kSettingsGroup) + QLatin1Char('/') + QString::fromLatin1(kBiosKey),
                           path);
        setStatus(tr("BIOS: %1").arg(path));
    }
}

void PS1RipSessionWindow::pickIso()
{
    const QString path = EditorDialogs::pick(this, EditorDialogs::Selection::Open, tr("Select PS1 disc image"), QString(),
        tr("Disc images (*.cue *.chd *.pbp *.iso *.img *.bin *.exe);;All files (*)"));
    if (!path.isEmpty())
        applyIsoPath(path);
}

void PS1RipSessionWindow::applyIsoPath(const QString &path)
{
    if (m_manager->loadIso(path)) {
        addRecentIso(path);
        rootContext()->setContextProperty("recentDiscs", QSettings().value(ps1SettingsKey(kRecentIsoKey)).toStringList());
        setStatus(tr("ISO: %1").arg(path));
    }
}

void PS1RipSessionWindow::onReloadIso()
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"), QStringLiteral("ps1_rip_reload_iso"));
    if (m_manager->reloadIso())
        setStatus(tr("ISO reloaded: %1").arg(m_manager->isoPath()));
}

void PS1RipSessionWindow::onPausedChanged(bool paused)
{
    if (paused)
        setStatus(tr("Paused — FPS frozen"));
}

void PS1RipSessionWindow::onStart()
{
    m_manager->start();
}

void PS1RipSessionWindow::onStop()
{
    m_manager->stop();
}

void PS1RipSessionWindow::onPause()
{
    m_manager->pause();
}

void PS1RipSessionWindow::onStep()
{
    m_manager->step();
}

void PS1RipSessionWindow::onReset()
{
    if (!m_manager->isSessionActive() && !m_manager->isStartPending()) {
        m_manager->start();
        return;
    }

    connect(m_manager, &PS1RipManager::sessionStopped, this,
            [this]() { m_manager->start(); }, Qt::SingleShotConnection);
    m_manager->stop();
}

void PS1RipSessionWindow::onFrame(const QImage &frame, quint64 frameIndex)
{
    m_viewport->setFrame(frame);
    updateFps(frameIndex);
    m_viewport->setFps(m_smoothedFps);
}

void PS1RipSessionWindow::onError(const QString &message)
{
    EditorDialogs::notify(this, tr("PS1 Runtime Ripper"), message);
}

void PS1RipSessionWindow::onDumpVram()
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"), QStringLiteral("ps1_rip_dump_vram"));
    m_manager->dumpVRAM();
}

void PS1RipSessionWindow::onClearCapturedMeshes()
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"),
                                  QStringLiteral("ps1_rip_clear_meshes"));
    Manager *mgr = Manager::getSingletonPtr();
    if (!mgr)
        return;

    // Each new capture already purges its own live preview (PS1Capture_*), but
    // promoted meshes (PS1Imported_*) are deliberately kept so they survive the
    // next capture — which means they pile up across a session with no way to
    // clear them. This removes BOTH families so the user can reset the scene.
    int removed = 0;
    QStringList toRemove;
    for (Ogre::SceneNode *node : mgr->getSceneNodes()) {
        const QString name = QString::fromStdString(node->getName());
        if (name.startsWith(QStringLiteral("PS1Capture_"))
            || name.startsWith(QStringLiteral("PS1Imported_")))
            toRemove.append(name);
    }
    for (const QString &name : toRemove) {
        mgr->destroySceneNode(name);
        ++removed;
    }

    // Drop the inspector/browser rows for the live preview too, so the tables
    // don't point at nodes that no longer exist.
    if (PS1CapturedAssets *store = PS1CapturedAssets::getSingletonPtr())
        store->clear();

    setStatus(removed == 0
                               ? tr("No captured meshes to clear")
                               : tr("Cleared %n captured mesh(es)", nullptr, removed));
}

void PS1RipSessionWindow::onCaptureFrame()
{
    SentryReporter::addBreadcrumb(QStringLiteral("ui.action"), QStringLiteral("ps1_rip_capture_frame"));
    m_manager->captureFrame();
}


void PS1RipSessionWindow::onCaptureScene()
{
    if (m_manager->isSceneCaptureActive()) return;
    const int seconds = qBound(kSceneCaptureSecondsMin, rootObject()->property("duration").toInt(),
                               kSceneCaptureSecondsMax);
    QSettings().setValue(ps1SettingsKey(kSceneCaptureSecondsKey), seconds);
    m_manager->captureScene(seconds);
}

void PS1RipSessionWindow::onStopCapture()
{
    m_manager->stopSceneCapture();
    arm(false);
}

void PS1RipSessionWindow::onSceneCaptureStarted(int totalSeconds)
{
    m_captureStats.sceneTotal = totalSeconds;
    m_captureStats.sceneRemaining = totalSeconds;
    rootObject()->setProperty("capturing", true);
    refreshCaptureStatusFooter();
}

void PS1RipSessionWindow::onSceneCaptureProgress(int remainingSeconds, int totalSeconds)
{
    m_captureStats.sceneRemaining = remainingSeconds;
    m_captureStats.sceneTotal = totalSeconds;
    refreshCaptureStatusFooter();
}

void PS1RipSessionWindow::onSceneCaptureFinished(bool cancelled, const QString &captureId)
{
    Q_UNUSED(captureId)
    m_captureStats.sceneRemaining = 0;
    m_captureStats.sceneTotal = 0;
    rootObject()->setProperty("capturing", false);
    if (cancelled)
        setStatus(tr("Scene capture cancelled"));
    refreshCaptureStatusFooter();
}

void PS1RipSessionWindow::onCaptureProgress(qint64 primitives, qint64 triangles, int texturePages,
                                            qint64 bytesEstimate)
{
    Q_UNUSED(primitives)
    m_captureStats.triangles = triangles;
    m_captureStats.texPages = texturePages;
    m_captureStats.bytes = bytesEstimate;
    refreshCaptureStatusFooter();
}

void PS1RipSessionWindow::refreshCaptureStatusFooter()
{
    if (!m_manager) {
        rootObject()->setProperty("footer", QString());
        return;
    }
    QString text;
    if (m_captureStats.sceneRemaining > 0) {
        text = tr("Scene capture %1/%2 s · ")
                   .arg(m_captureStats.sceneTotal - m_captureStats.sceneRemaining)
                   .arg(m_captureStats.sceneTotal);
    } else if (m_manager->isCaptureArmed()) {
        text = tr("Armed · ");
    } else {
        rootObject()->setProperty("footer", QString());
        return;
    }
    text += tr("%1 tris · %2 tex pages · %3")
                .arg(QLocale().toString(m_captureStats.triangles))
                .arg(m_captureStats.texPages)
                .arg(humaniseBytes(m_captureStats.bytes));
    rootObject()->setProperty("footer", text);
}

void PS1RipSessionWindow::onMeshBuilt(const QString &captureId, int capturedParts, int uniqueMeshes,
                                    int instanceCount, int vertexCount, int triangleCount,
                                    int matrixCount, uint32_t cameraMatrixId, bool hasCameraMatrix,
                                    int gteInversePercent, int gteTrackedPercent,
                                    int depthOnlyPercent, bool slabLike,
                                    int primsWithMatrixId, int primsTotal,
                                    PsxVramMirrorMode vramMirrorMode, Gp0CaptureStats captureStats)
{
    QString cameraText = hasCameraMatrix
                             ? tr("camera matrix #%1").arg(cameraMatrixId)
                             : tr("camera matrix unknown");
    QString matrixStats = tr("GTE inverse %1%").arg(gteInversePercent);
    // #816: tiered-reconstruction share — tracked = exact object-space verts
    // from in-core GTE records, depth = PGXP subpixel inversion. Together
    // with the inverse % this tells users which capture path fed the mesh.
    matrixStats += tr(" · tracked %1% · depth %2%").arg(gteTrackedPercent).arg(depthOnlyPercent);
    // #675: surface the prim → matrix association ratio so users can tell at a glance
    // whether the bottleneck is the inverse math (`tag X/X` with low %) or the matrix
    // association (`tag 0/N`). Without this you'd have to read the Sentry breadcrumb
    // to know which subsystem to debug.
    if (primsTotal > 0)
        matrixStats += tr(" (matrix tag %1/%2)").arg(primsWithMatrixId).arg(primsTotal);
    if (slabLike)
        matrixStats += tr(" — slab-like bounds (check matrix association)");
    QString vramText = psxVramMirrorModeLabel(vramMirrorMode);
    if (vramMirrorMode != PsxVramMirrorMode::FullVram)
        vramText += tr(" — textures may be wrong");
    // GP0 capture-source breakdown surfaces the #662 FIFO bridge attribution
    // alongside the merged-RAM scan paths so users can see at a glance which
    // path produced the geometry (gp0_hook vs ram_*).
    // #674: append TMD / HMD counts so users see the model-space scanner contribution.
    // On TMD-using games this is what flips the source label to `ram_model_mesh` and the
    // GTE inverse % to non-zero. `hmd` is emitted-meshes (zero until v2 walker lands);
    // `hmd_cand` is the v1 diagnostics count of plausible HMD magic-byte candidates so
    // testers can confirm magic detection without the walker (#674 review).
    const QString gp0Text =
        tr("GP0 %1 (hook %2 / ot %3 / chain %4 / linear %5 / tmd %6 / hmd %7 / hmd_cand %8)")
            .arg(captureStats.primarySourceLabel())
            .arg(captureStats.directHookPrims)
            .arg(captureStats.ramOtPrims)
            .arg(captureStats.ramChainRootPrims)
            .arg(captureStats.ramLinearPrims)
            .arg(captureStats.ramTmdMeshes)
            .arg(captureStats.ramHmdMeshes)
            .arg(captureStats.ramHmdCandidates);
    setStatus(
        tr("Mesh %1 — captured %2 / unique %3 / instances %4 (%5 verts, %6 tris, %7 GTE matrices, "
           "%8, %9, VRAM: %10, %11)")
            .arg(captureId)
            .arg(capturedParts)
            .arg(uniqueMeshes)
            .arg(instanceCount)
            .arg(vertexCount)
            .arg(triangleCount)
            .arg(matrixCount)
            .arg(cameraText)
            .arg(matrixStats)
            .arg(vramText)
            .arg(gp0Text));
}

void PS1RipSessionWindow::onVramDumped(const QString &captureId, const QString &pngPath,
                                       const QVector<uint16_t> &cells, const QImage &nativePreview)
{
    if (m_vramViewer)
        setVramData(cells, nativePreview);
    setStatus(tr("VRAM dumped: %1 → %2").arg(captureId, pngPath));
}

void PS1RipSessionWindow::updateFps(quint64 frameIndex)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (m_lastFrameMs > 0 && frameIndex > m_lastFrameIndex) {
        const double dt = static_cast<double>(now - m_lastFrameMs) / 1000.0;
        if (dt > 0.0) {
            const double instant = static_cast<double>(frameIndex - m_lastFrameIndex) / dt;
            m_smoothedFps = (m_smoothedFps <= 0.0) ? instant : (m_smoothedFps * 0.85 + instant * 0.15);
        }
    }
    m_lastFrameMs = now;
    m_lastFrameIndex = frameIndex;
}

void PS1RipSessionWindow::addRecentIso(const QString &path)
{
    const QString key = QString::fromLatin1(kSettingsGroup) + QLatin1Char('/') + QString::fromLatin1(kRecentIsoKey);
    QStringList recent = QSettings().value(key).toStringList();
    recent.removeAll(path);
    recent.prepend(path);
    while (recent.size() > 5)
        recent.removeLast();
    QSettings().setValue(key, recent);
}

#include "PS1RipSessionWindow.moc"
