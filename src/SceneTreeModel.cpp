#include "SceneTreeModel.h"
#include "Manager.h"
#include "SelectionSet.h"
#include "GlobalDefinitions.h"
#include "LightManager.h"
#include "UndoManager.h"
#include "commands/TransformCommands.h"
#include "SentryReporter.h"
#include "SceneOps.h"
#include "EditModeController.h"
#include "commands/SubMeshCommands.h"
#include <QTimer>
#include <Ogre.h>

// ---- SceneTreeItem ----

namespace {
// The tree keeps raw SubEntity pointers until its debounced rebuild runs, and a
// structural edit (join/split/remove/move) destroys the Entity first. Find the
// owner by comparing against the LIVE scene — never dereference a stale pointer.
Ogre::Entity* liveOwnerOf(Ogre::SubEntity* sub)
{
    Manager* mgr = Manager::getSingletonPtr();
    if (!mgr || !sub) return nullptr;
    for (Ogre::Entity* e : mgr->getEntities()) {
        if (!e || e->getMovableType() != "Entity") continue;
        for (unsigned i = 0; i < e->getNumSubEntities(); ++i)
            if (e->getSubEntity(i) == sub) return e;
    }
    return nullptr;
}
} // namespace

SceneTreeItem::SceneTreeItem(const QString& name, ItemType type, void* ogrePtr, SceneTreeItem* parent)
    : mName(name), mType(type), mOgrePtr(ogrePtr), mParent(parent)
{
}

SceneTreeItem::~SceneTreeItem()
{
    qDeleteAll(mChildren);
}

void SceneTreeItem::appendChild(SceneTreeItem* child)
{
    mChildren.append(child);
}

SceneTreeItem* SceneTreeItem::child(int row) const
{
    if (row < 0 || row >= mChildren.size()) return nullptr;
    return mChildren.at(row);
}

int SceneTreeItem::childCount() const { return mChildren.size(); }

int SceneTreeItem::row() const
{
    if (mParent)
        return mParent->mChildren.indexOf(const_cast<SceneTreeItem*>(this));
    return 0;
}

SceneTreeItem* SceneTreeItem::parentItem() const { return mParent; }

QString SceneTreeItem::typeLabel() const
{
    switch (mType) {
    case Root:      return "Scene";
    case Node: {
        // Show "Group" for empty scene nodes that have children (groups)
        auto* sn = static_cast<Ogre::SceneNode*>(mOgrePtr);
        if (sn && sn->numAttachedObjects() == 0 && sn->numChildren() > 0)
            return "Group";
        return "Node";
    }
    case Light:     return "Light";
    case Entity:    return "Mesh";
    case SubEntity: return "Submesh";
    }
    return "";
}

// ---- SceneTreeModel ----

SceneTreeModel::SceneTreeModel(QObject* parent)
    : QAbstractItemModel(parent)
{
    mRebuildTimer = new QTimer(this);
    mRebuildTimer->setSingleShot(true);
    mRebuildTimer->setInterval(50); // Debounce: coalesce rapid signals
    connect(mRebuildTimer, &QTimer::timeout, this, &SceneTreeModel::rebuild);

    rebuild();

    mVisibilityListener = SceneOps::addVisibilityListener([this]() {
        emit dataChanged(QModelIndex(), QModelIndex(), {VisibleRole});
    });

    auto scheduleRebuild = [this]() { mRebuildTimer->start(); };
    connect(Manager::getSingleton(), &Manager::sceneNodeCreated, this, scheduleRebuild);
    connect(Manager::getSingleton(), &Manager::sceneNodeDestroyed, this, scheduleRebuild);
    connect(Manager::getSingleton(), &Manager::entityCreated, this, scheduleRebuild);
    if (auto* lights = LightManager::getSingletonPtr())
    {
        connect(lights, &LightManager::lightCreated, this, scheduleRebuild);
        connect(lights, &LightManager::lightDeleted, this, scheduleRebuild);
        connect(lights, &LightManager::lightChanged, this, scheduleRebuild);
    }
    connect(SelectionSet::getSingleton(), &SelectionSet::selectionChanged, this, &SceneTreeModel::updateSelection);
    // The user wants the material picker to refresh on selection change too, so
    // a freshly-selected entity's materials are immediately offered.
    connect(SelectionSet::getSingleton(), &SelectionSet::selectionChanged,
            this, &SceneTreeModel::materialsChanged);
}

SceneTreeModel::~SceneTreeModel()
{
    SceneOps::removeVisibilityListener(mVisibilityListener);
    delete mRootItem;
}

void SceneTreeModel::rebuild()
{
    beginResetModel();
    delete mRootItem;

    auto* sceneMgr = Manager::getSingleton()->getSceneMgr();
    auto* rootNode = sceneMgr->getRootSceneNode();

    mRootItem = new SceneTreeItem("Scene", SceneTreeItem::Root, rootNode, nullptr);
    buildChildren(rootNode, mRootItem);

    endResetModel();
    // A rebuild follows model loads / node + entity creation, any of which can
    // introduce new materials — tell QML pickers to refresh their lists.
    emit materialsChanged();
}

void SceneTreeModel::buildChildren(Ogre::SceneNode* sceneNode, SceneTreeItem* parentItem)
{
    const auto& children = sceneNode->getChildren();
    for (const auto& child : children)
    {
        auto* childNode = static_cast<Ogre::SceneNode*>(child);
        QString name = QString::fromStdString(childNode->getName());

        if (name.isEmpty() || Manager::getSingleton()->isForbiddenNodeName(name))
            continue;

        // Hide transient gizmo scaffolding that editor code creates as
        // children of the root scene node (currently: BevelGizmo's handle
        // rig). Matched on the exact names the gizmo creates — see
        // BevelGizmo.cpp — so a user mesh sharing the suffix doesn't
        // vanish from the tree. A future gizmo with different names
        // needs to add its own entries here.
        if (name == "BevelGizmo_Node"
         || name == "BevelGizmo_Shaft"
         || name == "BevelGizmo_Handle")
            continue;

        auto* nodeItem = new SceneTreeItem(
            name,
            LightManager::sceneNodeIsUserLight(childNode) ? SceneTreeItem::Light : SceneTreeItem::Node,
            childNode,
            parentItem);
        parentItem->appendChild(nodeItem);

        // Add entities
        for (int i = 0; i < childNode->numAttachedObjects(); ++i)
        {
            Ogre::MovableObject* obj = childNode->getAttachedObject(i);
            if (!obj || obj->getMovableType() != "Entity") continue;

            auto* entity = static_cast<Ogre::Entity*>(obj);
            QString entName = QString::fromStdString(entity->getName());
            auto* entItem = new SceneTreeItem(entName, SceneTreeItem::Entity, entity, nodeItem);
            nodeItem->appendChild(entItem);

            // Add sub-entities. Prefer the mesh's registered submesh name
            // (Mesh::nameSubMesh — e.g. PartOps "head"/"torso") over the bare
            // positional index, so split part names show in the tree.
            const Ogre::Mesh::SubMeshNameMap* nameMap = nullptr;
            if (entity->getMesh())
                nameMap = &entity->getMesh()->getSubMeshNameMap();
            for (unsigned int s = 0; s < entity->getNumSubEntities(); ++s)
            {
                Ogre::SubEntity* sub = entity->getSubEntity(s);
                QString subName = QString::number(s);
                if (nameMap) {
                    for (const auto& kv : *nameMap) {
                        if (kv.second == s && !kv.first.empty()) {
                            subName = QString::fromStdString(kv.first);
                            break;
                        }
                    }
                }
                auto* subItem = new SceneTreeItem(subName, SceneTreeItem::SubEntity, sub, entItem);
                entItem->appendChild(subItem);
            }
        }

        // Recurse child nodes
        if (childNode->numChildren() > 0)
            buildChildren(childNode, nodeItem);
    }
}

QModelIndex SceneTreeModel::index(int row, int column, const QModelIndex& parent) const
{
    if (!hasIndex(row, column, parent))
        return QModelIndex();

    SceneTreeItem* parentItem = parent.isValid()
        ? static_cast<SceneTreeItem*>(parent.internalPointer())
        : mRootItem;

    SceneTreeItem* childItem = parentItem->child(row);
    if (childItem)
        return createIndex(row, column, childItem);
    return QModelIndex();
}

QModelIndex SceneTreeModel::parent(const QModelIndex& child) const
{
    if (!child.isValid())
        return QModelIndex();

    auto* childItem = static_cast<SceneTreeItem*>(child.internalPointer());
    SceneTreeItem* parentItem = childItem->parentItem();

    if (!parentItem || parentItem == mRootItem)
        return QModelIndex();

    return createIndex(parentItem->row(), 0, parentItem);
}

int SceneTreeModel::rowCount(const QModelIndex& parent) const
{
    if (!mRootItem) return 0;

    SceneTreeItem* parentItem = parent.isValid()
        ? static_cast<SceneTreeItem*>(parent.internalPointer())
        : mRootItem;

    return parentItem->childCount();
}

int SceneTreeModel::columnCount(const QModelIndex&) const { return 1; }

QVariant SceneTreeModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid()) return QVariant();

    auto* item = static_cast<SceneTreeItem*>(index.internalPointer());

    switch (role) {
    case Qt::DisplayRole:
    case NameRole:
        return item->name();
    case TypeRole:
        return static_cast<int>(item->type());
    case TypeLabelRole:
        return item->typeLabel();
    case SelectedRole: {
        auto* sel = SelectionSet::getSingleton();
        switch (item->type()) {
        case SceneTreeItem::Node:
        case SceneTreeItem::Light:
            return sel->contains(static_cast<Ogre::SceneNode*>(item->ogrePtr()));
        case SceneTreeItem::Entity:
            return sel->contains(static_cast<Ogre::Entity*>(item->ogrePtr()));
        case SceneTreeItem::SubEntity:
            return sel->contains(static_cast<Ogre::SubEntity*>(item->ogrePtr()));
        default:
            return false;
        }
    }
    case MaterialNameRole: {
        if (item->type() == SceneTreeItem::SubEntity) {
            auto* sub = static_cast<Ogre::SubEntity*>(item->ogrePtr());
            return QString::fromStdString(sub->getMaterialName());
        }
        if (item->type() == SceneTreeItem::Entity) {
            auto* ent = static_cast<Ogre::Entity*>(item->ogrePtr());
            if (ent->getNumSubEntities() > 0)
                return QString::fromStdString(ent->getSubEntity(0)->getMaterialName());
        }
        return QVariant();
    }
    case VisibleRole:
        if (item->type() == SceneTreeItem::SubEntity) {
            auto* sub = static_cast<Ogre::SubEntity*>(item->ogrePtr());
            return liveOwnerOf(sub) ? sub->isVisible() : true;
        }
        return true;
    default:
        return QVariant();
    }
}

QHash<int, QByteArray> SceneTreeModel::roleNames() const
{
    QHash<int, QByteArray> roles;
    roles[NameRole] = "name";
    roles[TypeRole] = "itemType";
    roles[TypeLabelRole] = "typeLabel";
    roles[SelectedRole] = "isItemSelected";
    roles[MaterialNameRole] = "materialName";
    roles[VisibleRole] = "subVisible";
    return roles;
}

SceneTreeItem* SceneTreeModel::itemFromIndex(const QModelIndex& index) const
{
    if (!index.isValid()) return nullptr;
    return static_cast<SceneTreeItem*>(index.internalPointer());
}

QModelIndex SceneTreeModel::rootIndex() const
{
    return QModelIndex();
}

void SceneTreeModel::selectItem(int row, const QModelIndex& parentIndex, bool multiSelect)
{
    QModelIndex idx = index(row, 0, parentIndex);
    auto* item = itemFromIndex(idx);
    if (!item) return;

    auto* sel = SelectionSet::getSingleton();

    if (!multiSelect)
        sel->clear();

    switch (item->type()) {
    case SceneTreeItem::Node:
    case SceneTreeItem::Light: {
        auto* node = static_cast<Ogre::SceneNode*>(item->ogrePtr());
        if (multiSelect && sel->contains(node))
            sel->removeOne(node);
        else
            sel->append(node);
        break;
    }
    case SceneTreeItem::Entity: {
        auto* entity = static_cast<Ogre::Entity*>(item->ogrePtr());
        if (multiSelect && sel->contains(entity))
            sel->removeOne(entity);
        else
            sel->append(entity);
        break;
    }
    case SceneTreeItem::SubEntity: {
        auto* sub = static_cast<Ogre::SubEntity*>(item->ogrePtr());
        if (multiSelect && sel->contains(sub))
            sel->removeOne(sub);
        else
            sel->append(sub);
        break;
    }
    default:
        break;
    }
}

bool SceneTreeModel::isSelected(int row, const QModelIndex& parentIndex) const
{
    QModelIndex idx = index(row, 0, parentIndex);
    return data(idx, SelectedRole).toBool();
}

QString SceneTreeModel::materialName(int row, const QModelIndex& parentIndex) const
{
    QModelIndex idx = index(row, 0, parentIndex);
    return data(idx, MaterialNameRole).toString();
}

void SceneTreeModel::setMaterial(int row, const QModelIndex& parentIndex, const QString& matName)
{
    QModelIndex idx = index(row, 0, parentIndex);
    auto* item = itemFromIndex(idx);
    if (!item) return;

    std::string stdName = matName.toStdString();

    if (item->type() == SceneTreeItem::SubEntity) {
        auto* sub = static_cast<Ogre::SubEntity*>(item->ogrePtr());
        sub->setMaterialName(stdName);
        emit dataChanged(idx, idx, {MaterialNameRole});
    }
    else if (item->type() == SceneTreeItem::Entity) {
        auto* ent = static_cast<Ogre::Entity*>(item->ogrePtr());
        ent->setMaterialName(stdName);
        emit dataChanged(idx, idx, {MaterialNameRole});
    }
}

QStringList SceneTreeModel::availableMaterials() const
{
    QStringList names;
    auto it = Ogre::MaterialManager::getSingleton().getResourceIterator();
    while (it.hasMoreElements())
    {
        auto res = it.getNext();
        QString name = QString::fromStdString(res->getName());
        // Skip Ogre's built-in materials.
        if (name.startsWith("Ogre/") || name.startsWith("BaseWhite") || name == "GUI_Material")
            continue;
        // Skip runtime paint-pipeline materials. These are created by
        // TexturePaintController (paint session, mask overlay, hover
        // ring) and aren't user-authored — they'd just clutter the
        // submesh material dropdown.
        if (name.startsWith("QMEPaintMaskOverlay_")
         || name.startsWith("QMEPaint_")
         || name.startsWith("TexturePaint/"))
            continue;
        names.append(name);
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

bool SceneTreeModel::canReparent(const QString& nodeName, const QString& newParentName) const
{
    auto* mgr = Manager::getSingletonPtr();
    if (!mgr) return false;

    auto* sceneMgr = mgr->getSceneMgr();
    if (!sceneMgr) return false;

    // Node must exist
    if (!sceneMgr->hasSceneNode(nodeName.toStdString())) return false;

    Ogre::SceneNode* node = sceneMgr->getSceneNode(nodeName.toStdString());

    // Resolve target parent (empty or "root" means root scene node)
    Ogre::SceneNode* newParent = nullptr;
    if (newParentName.isEmpty() || newParentName == "root") {
        newParent = sceneMgr->getRootSceneNode();
    } else {
        if (!sceneMgr->hasSceneNode(newParentName.toStdString())) return false;
        newParent = sceneMgr->getSceneNode(newParentName.toStdString());
    }

    // Cannot reparent to self
    if (node == newParent) return false;

    // Already a child of the target — no-op
    if (node->getParent() == newParent) return false;

    // Cannot reparent into own subtree
    if (Manager::isDescendantOf(newParent, node)) return false;

    return true;
}

bool SceneTreeModel::reparentNode(const QString& nodeName, const QString& newParentName)
{
    auto* mgr = Manager::getSingletonPtr();
    if (!mgr) return false;

    auto* sceneMgr = mgr->getSceneMgr();
    if (!sceneMgr) return false;

    if (!canReparent(nodeName, newParentName)) return false;

    Ogre::SceneNode* node = sceneMgr->getSceneNode(nodeName.toStdString());

    // Resolve target parent
    Ogre::SceneNode* newParent = nullptr;
    if (newParentName.isEmpty() || newParentName == "root") {
        newParent = sceneMgr->getRootSceneNode();
    } else {
        newParent = sceneMgr->getSceneNode(newParentName.toStdString());
    }

    // Capture old state for undo
    Ogre::SceneNode* oldParent = static_cast<Ogre::SceneNode*>(node->getParent());
    QString oldParentName = (oldParent && oldParent != sceneMgr->getRootSceneNode())
        ? QString::fromStdString(oldParent->getName()) : QString();
    Ogre::Vector3 oldLocalPos = node->getPosition();
    Ogre::Quaternion oldLocalOrient = node->getOrientation();
    Ogre::Vector3 oldLocalScale = node->getScale();

    // Perform the reparent (preserves world transform)
    if (!mgr->reparentNode(node, newParent))
        return false;

    // Capture new local transform (set by reparentNode)
    Ogre::Vector3 newLocalPos = node->getPosition();
    Ogre::Quaternion newLocalOrient = node->getOrientation();
    Ogre::Vector3 newLocalScale = node->getScale();

    // Resolve new parent name for undo storage
    QString resolvedNewParentName = (newParent != sceneMgr->getRootSceneNode())
        ? QString::fromStdString(newParent->getName()) : QString();

    // Push undo command
    UndoManager::getSingleton()->push(new ReparentCommand(
        nodeName, oldParentName, resolvedNewParentName,
        oldLocalPos, oldLocalOrient, oldLocalScale,
        newLocalPos, newLocalOrient, newLocalScale));

    SentryReporter::addBreadcrumb("ui.action",
        QString("Reparent node '%1' under '%2'").arg(nodeName, newParentName.isEmpty() ? "root" : newParentName));

    return true;
}

void SceneTreeModel::updateSelection()
{
    emit dataChanged(QModelIndex(), QModelIndex(), {SelectedRole});
    emit selectionUpdated();
}

// ============================================================================
// SceneOps (epic #623)
// ============================================================================

bool SceneTreeModel::fail(const QString& message)
{
    mLastError = message;
    emit operationFailed(message);
    return false;
}


bool SceneTreeModel::subMeshAt(int row, const QModelIndex& parentIndex,
                               QString* entityName, int* index) const
{
    auto* item = itemFromIndex(this->index(row, 0, parentIndex));
    if (!item || item->type() != SceneTreeItem::SubEntity) return false;
    auto* sub = static_cast<Ogre::SubEntity*>(item->ogrePtr());
    auto* ent = liveOwnerOf(sub);
    if (!ent) return false;
    if (entityName) *entityName = QString::fromStdString(ent->getName());
    // Children are appended in submesh order, so the row IS the submesh index.
    if (index) *index = row;
    return true;
}

bool SceneTreeModel::setSubMeshVisible(int row, const QModelIndex& parentIndex, bool visible)
{
    QString ent; int idx = -1;
    if (!subMeshAt(row, parentIndex, &ent, &idx)) return fail(tr("not a submesh row"));
    if (SceneOps::isSubEntityVisible(ent.toStdString(), idx) != visible)
        UndoManager::getSingleton()->push(
            new SetSubMeshVisibleCommand(ent.toStdString(), idx, visible));
    const QModelIndex mi = index(row, 0, parentIndex);
    emit dataChanged(mi, mi, {VisibleRole});
    return true;
}

bool SceneTreeModel::isSubMeshVisible(int row, const QModelIndex& parentIndex) const
{
    QString ent; int idx = -1;
    if (!subMeshAt(row, parentIndex, &ent, &idx)) return true; // stale row: rebuild pending
    return SceneOps::isSubEntityVisible(ent.toStdString(), idx);
}

QStringList SceneTreeModel::otherMeshNames(int row, const QModelIndex& parentIndex) const
{
    QString self;
    subMeshAt(row, parentIndex, &self, nullptr);
    QStringList names;
    if (auto* mgr = Manager::getSingletonPtr())
        for (Ogre::Entity* e : mgr->getEntities())
            if (e && e->getMovableType() == "Entity") {
                const QString n = QString::fromStdString(e->getName());
                if (n != self) names << n;
            }
    return names;
}

bool SceneTreeModel::canMoveSubMesh(int row, const QModelIndex& parentIndex,
                                    const QString& targetEntityName) const
{
    QString src; int idx = -1;
    if (!subMeshAt(row, parentIndex, &src, &idx)) return false;
    if (src == targetEntityName) return false;
    Ogre::Entity* a = SceneOps::findEntity(src.toStdString());
    Ogre::Entity* b = SceneOps::findEntity(targetEntityName.toStdString());
    return a && b && a->getMesh() != b->getMesh() && a->getNumSubEntities() > 1;
}

bool SceneTreeModel::moveSubMesh(int row, const QModelIndex& parentIndex,
                                 const QString& targetEntityName)
{
    QString src; int idx = -1;
    if (!subMeshAt(row, parentIndex, &src, &idx)) return fail(tr("not a submesh row"));
    SceneOps::Plan plan = SceneOps::planMove(SceneOps::findEntity(src.toStdString()), idx,
                                             SceneOps::findEntity(targetEntityName.toStdString()));
    if (!plan.ok) return fail(plan.error);
    UndoManager::getSingleton()->push(new MoveSubMeshCommand(std::move(plan)));
    return true;
}

bool SceneTreeModel::moveSubMeshByEntity(const QString& entityName, int subIndex,
                                         const QString& targetEntityName)
{
    SceneOps::Plan plan = SceneOps::planMove(SceneOps::findEntity(entityName.toStdString()), subIndex,
                                             SceneOps::findEntity(targetEntityName.toStdString()));
    if (!plan.ok) return fail(plan.error);
    UndoManager::getSingleton()->push(new MoveSubMeshCommand(std::move(plan)));
    return true;
}

int SceneTreeModel::joinableSelectedSubMeshCount() const
{
    const auto subs = SelectionSet::getSingleton()->getSubEntitiesSelectionList();
    if (subs.size() < 2) return 0;
    Ogre::Entity* owner = subs.first()->getParent();
    for (auto* s : subs)
        if (s->getParent() != owner) return 0;
    return subs.size();
}

namespace {
int subIndexOf(Ogre::Entity* e, Ogre::SubEntity* s)
{
    for (unsigned i = 0; i < e->getNumSubEntities(); ++i)
        if (e->getSubEntity(i) == s) return static_cast<int>(i);
    return -1;
}
}

bool SceneTreeModel::joinSelectedSubMeshes(const QString& material)
{
    if (joinableSelectedSubMeshCount() < 2)
        return fail(tr("select two or more submeshes of the same mesh"));
    const auto subs = SelectionSet::getSingleton()->getSubEntitiesSelectionList();
    Ogre::Entity* ent = subs.first()->getParent();
    std::vector<int> idx;
    for (auto* s : subs) idx.push_back(subIndexOf(ent, s));
    SceneOps::Plan plan = SceneOps::planJoin(ent, idx, material.toStdString());
    if (!plan.ok) return fail(plan.error);
    UndoManager::getSingleton()->push(new JoinSubMeshesCommand(std::move(plan)));
    return true;
}

bool SceneTreeModel::splitSubMesh(int row, const QModelIndex& parentIndex, const QString& mode)
{
    QString entName; int idx = -1;
    if (!subMeshAt(row, parentIndex, &entName, &idx)) return fail(tr("not a submesh row"));
    Ogre::Entity* ent = SceneOps::findEntity(entName.toStdString());
    SceneOps::Plan plan;
    if (mode == QLatin1String("component")) {
        plan = SceneOps::planSplitByComponent(ent, idx);
    } else if (mode == QLatin1String("material")) {
        plan = SceneOps::planSplitByMaterial(ent, idx);
    } else if (mode == QLatin1String("selection")) {
        auto* edit = EditModeController::instance();
        if (!edit || !edit->isEditModeActive() || edit->editEntity() != ent)
            return fail(tr("enter Edit Mode on this mesh and select the faces to split off"));
        std::vector<uint32_t> faces;
        for (int f : edit->selectedFaces()) faces.push_back(static_cast<uint32_t>(f));
        if (faces.empty()) return fail(tr("no faces selected"));
        edit->exitEditMode(true); // the swap below replaces the mesh edit mode holds
        ent = SceneOps::findEntity(entName.toStdString());
        plan = SceneOps::planSplitByGlobalTriangles(ent, faces);
    } else {
        return fail(tr("unknown split mode '%1'").arg(mode));
    }
    if (!plan.ok) return fail(plan.error);
    UndoManager::getSingleton()->push(new SplitSubMeshCommand(std::move(plan)));
    return true;
}

bool SceneTreeModel::removeSubMesh(int row, const QModelIndex& parentIndex)
{
    QString entName; int idx = -1;
    if (!subMeshAt(row, parentIndex, &entName, &idx)) return fail(tr("not a submesh row"));
    SceneOps::Plan plan = SceneOps::planRemove(SceneOps::findEntity(entName.toStdString()), idx);
    if (!plan.ok) return fail(plan.error);
    UndoManager::getSingleton()->push(new RemoveSubMeshCommand(std::move(plan)));
    return true;
}

QStringList SceneTreeModel::moveTargetNodeNames(const QString& entityName) const
{
    QStringList names;
    Ogre::Entity* ent = SceneOps::findEntity(entityName.toStdString());
    auto* mgr = Manager::getSingletonPtr();
    if (!ent || !mgr) return names;
    for (Ogre::SceneNode* n : mgr->getSceneNodes()) {
        if (!n || n == ent->getParentSceneNode()) continue;
        const QString nm = QString::fromStdString(n->getName());
        if (nm.isEmpty() || mgr->isForbiddenNodeName(nm) || LightManager::sceneNodeIsUserLight(n))
            continue;
        names << nm;
    }
    names.sort(Qt::CaseInsensitive);
    return names;
}

bool SceneTreeModel::moveEntity(const QString& entityName, const QString& targetNodeName,
                                bool keepWorld)
{
    auto* mgr = Manager::getSingletonPtr();
    Ogre::Entity* ent = SceneOps::findEntity(entityName.toStdString());
    if (!mgr || !ent || !ent->getParentSceneNode()) return fail(tr("mesh not found"));
    if (!mgr->getSceneMgr()->hasSceneNode(targetNodeName.toStdString()))
        return fail(tr("target node not found"));
    Ogre::SceneNode* target = mgr->getSceneMgr()->getSceneNode(targetNodeName.toStdString());
    SceneOps::Plan bake = SceneOps::planMoveEntity(ent, target, keepWorld);
    if (!bake.ok) return fail(bake.error);
    UndoManager::getSingleton()->push(new MoveEntityCommand(
        entityName.toStdString(), ent->getParentSceneNode()->getName(),
        targetNodeName.toStdString(), std::move(bake)));
    return true;
}
