#ifndef SCENE_TREE_MODEL_H
#define SCENE_TREE_MODEL_H

#include <QAbstractItemModel>
#include <QList>
#include <QString>

class QTimer;

namespace Ogre {
    class SceneNode;
    class Entity;
    class SubEntity;
}

class SceneTreeItem
{
public:
    enum ItemType { Root, Node, Light, Entity, SubEntity };

    SceneTreeItem(const QString& name, ItemType type, void* ogrePtr, SceneTreeItem* parent = nullptr);
    ~SceneTreeItem();
    SceneTreeItem(const SceneTreeItem&) = delete;
    SceneTreeItem& operator=(const SceneTreeItem&) = delete;

    void appendChild(SceneTreeItem* child);
    SceneTreeItem* child(int row) const;
    int childCount() const;
    int row() const;
    SceneTreeItem* parentItem() const;

    QString name() const { return mName; }
    ItemType type() const { return mType; }
    void* ogrePtr() const { return mOgrePtr; }
    QString typeLabel() const;

private:
    QString mName;
    ItemType mType;
    void* mOgrePtr;
    SceneTreeItem* mParent;
    QList<SceneTreeItem*> mChildren;
};

class SceneTreeModel : public QAbstractItemModel
{
    Q_OBJECT

public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        TypeRole,
        TypeLabelRole,
        SelectedRole,
        MaterialNameRole,
        VisibleRole,   ///< SubEntity::isVisible (submesh rows only)
    };

    explicit SceneTreeModel(QObject* parent = nullptr);
    ~SceneTreeModel() override;

    // QAbstractItemModel interface
    QModelIndex index(int row, int column, const QModelIndex& parent = QModelIndex()) const override;
    using QAbstractItemModel::parent;
    QModelIndex parent(const QModelIndex& child) const override;
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

    Q_INVOKABLE void selectItem(int row, const QModelIndex& parentIndex, bool multiSelect);
    Q_INVOKABLE QModelIndex rootIndex() const;
    Q_INVOKABLE bool isSelected(int row, const QModelIndex& parentIndex) const;
    Q_INVOKABLE QString materialName(int row, const QModelIndex& parentIndex) const;
    Q_INVOKABLE void setMaterial(int row, const QModelIndex& parentIndex, const QString& materialName);
    Q_INVOKABLE QStringList availableMaterials() const;
    Q_INVOKABLE bool canReparent(const QString& nodeName, const QString& newParentName) const;
    Q_INVOKABLE bool reparentNode(const QString& nodeName, const QString& newParentName);

    // --- SceneOps (epic #623): submesh / entity hierarchy operations ---------
    // Rows address submesh items as (row, parentIndex) like setMaterial.
    // Failures return false and set lastError() / emit operationFailed().
    Q_INVOKABLE bool setSubMeshVisible(int row, const QModelIndex& parentIndex, bool visible);
    Q_INVOKABLE bool isSubMeshVisible(int row, const QModelIndex& parentIndex) const;
    /** Names of every mesh entity except the one owning this submesh row. */
    Q_INVOKABLE QStringList otherMeshNames(int row, const QModelIndex& parentIndex) const;
    Q_INVOKABLE bool canMoveSubMesh(int row, const QModelIndex& parentIndex,
                                    const QString& targetEntityName) const;
    Q_INVOKABLE bool moveSubMesh(int row, const QModelIndex& parentIndex,
                                 const QString& targetEntityName);
    /** Drag-and-drop variant: addresses the source by entity name + submesh index. */
    Q_INVOKABLE bool moveSubMeshByEntity(const QString& entityName, int subIndex,
                                         const QString& targetEntityName);
    /** Number of selected submeshes that all belong to ONE mesh (0 otherwise). */
    Q_INVOKABLE int joinableSelectedSubMeshCount() const;
    /** Join the selected submeshes of one mesh; `material` empty = first wins. */
    Q_INVOKABLE bool joinSelectedSubMeshes(const QString& material = QString());
    /** mode: "component" | "material" | "selection" (edit-mode face selection). */
    Q_INVOKABLE bool splitSubMesh(int row, const QModelIndex& parentIndex, const QString& mode);
    Q_INVOKABLE bool removeSubMesh(int row, const QModelIndex& parentIndex);
    /** Scene node names an entity can be moved onto (excluding its own). */
    Q_INVOKABLE QStringList moveTargetNodeNames(const QString& entityName) const;
    Q_INVOKABLE bool moveEntity(const QString& entityName, const QString& targetNodeName,
                                bool keepWorld);
    Q_INVOKABLE QString lastError() const { return mLastError; }

public slots:
    void rebuild();
    void updateSelection();

signals:
    void selectionUpdated();
    // Emitted whenever the set of available materials may have changed — on
    // scene rebuild (model load / node or entity created) and on selection
    // change — so QML material pickers (the scene-tree submesh dropdown) can
    // re-fetch availableMaterials() instead of caching a stale list.
    void materialsChanged();
    void operationFailed(const QString& message);

private:
    int mVisibilityListener = 0;
    void buildChildren(Ogre::SceneNode* sceneNode, SceneTreeItem* parentItem);
    SceneTreeItem* itemFromIndex(const QModelIndex& index) const;

    bool fail(const QString& message);
    bool subMeshAt(int row, const QModelIndex& parentIndex, QString* entityName, int* index) const;

    QString mLastError;
    SceneTreeItem* mRootItem = nullptr;
    QTimer* mRebuildTimer = nullptr;
};

#endif // SCENE_TREE_MODEL_H
