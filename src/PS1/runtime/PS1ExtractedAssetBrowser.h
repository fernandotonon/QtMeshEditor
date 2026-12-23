#ifndef PS1EXTRACTEDASSETBROWSER_H
#define PS1EXTRACTEDASSETBROWSER_H

#include <QAbstractListModel>
#include <QImage>
#include <QSortFilterProxyModel>
#include <QString>

#include "PS1CapturedAssets.h"


/**
 * Asset browser kinds (#426). The browser uses one model per kind so
 * tab switches don't have to invalidate a single filter — each tab keeps
 * its own selection/scroll state, just like Finder / Explorer.
 */
enum class ExtractedAssetKind {
    Mesh = 0,
    Texture,
    Material,
};

/**
 * One thumbnail tile shown in the Extracted Asset Browser (#426). Pure
 * data — no Ogre handles — so the model can be exercised from unit tests
 * without an Ogre/Qt-OpenGL session.
 */
struct ExtractedAssetTile
{
    ExtractedAssetKind kind = ExtractedAssetKind::Mesh;
    QString displayName;
    /** Stable identifier used for drag-and-drop MIME payloads. For
     *  meshes this is the Ogre mesh resource name (e.g. `ps1_unique_0_<captureId>`),
     *  for textures and materials it is the logical material name. */
    QString assetId;
    /** Original mesh / instance / material indexes into
     *  `CapturedAssetSet`. -1 when not applicable to the kind. */
    int meshIndex = -1;
    int instanceCount = 0;
    int triangleCount = 0;
    /** Whether the mesh is "textured" (at least one submesh has a texture
     *  page). Drives the filter chip. */
    bool textured = false;
    /** Whether the mesh / material has only vertex colors (no texture). */
    bool coloredOnly = false;
    /** Whether the mesh has more than one placed instance — used for the
     *  `instanced` filter chip. */
    bool instanced = false;
    /** Preview pixmap (texture image for Texture/Material tabs, generated
     *  thumbnail for Mesh tab). The Mesh tab uses a software-rendered
     *  schematic until we wire up offscreen Ogre rendering. */
    QImage thumbnail;
};

/**
 * Generic list model backing one tab of the Extracted Asset Browser.
 *
 * Rather than maintain three separate widget hierarchies, we share a
 * single `QListView` template per tab and swap the model + filter.
 * Drag-and-drop is implemented at the model level (`mimeData()`) so
 * `application/x-ps1rip-mesh` (etc.) payloads survive across re-parents.
 */
class PS1ExtractedAssetModel : public QAbstractListModel
{
    Q_OBJECT

public:
    explicit PS1ExtractedAssetModel(ExtractedAssetKind kind, QObject *parent = nullptr);

    QHash<int, QByteArray> roleNames() const override;
    void setTiles(QVector<ExtractedAssetTile> tiles);
    const QVector<ExtractedAssetTile> &tiles() const { return m_tiles; }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex &index) const override;
    Qt::DropActions supportedDragActions() const override { return Qt::CopyAction; }
    QStringList mimeTypes() const override;
    QMimeData *mimeData(const QModelIndexList &indexes) const override;

    /** Stable MIME type identifiers shared with `PS1RipSessionWindow`'s
     *  drop handler. Mesh has its own type so we can validate drops only
     *  fire on the editor viewport. */
    static QString mimeTypeForKind(ExtractedAssetKind kind);

private:
    ExtractedAssetKind m_kind;
    QVector<ExtractedAssetTile> m_tiles;
};

/**
 * Filter proxy driving the per-tab search box + chip toggles
 * (textured / colored-only / instanced).
 */
class PS1ExtractedAssetFilter : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit PS1ExtractedAssetFilter(QObject *parent = nullptr);

    Q_INVOKABLE void setShowTextured(bool show);
    Q_INVOKABLE void setShowColoredOnly(bool show);
    Q_INVOKABLE void setShowInstanced(bool show);
    Q_INVOKABLE void setSearchText(const QString &text);

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    bool m_showTextured = true;
    bool m_showColoredOnly = true;
    bool m_showInstanced = true;
    QString m_searchText;
};


namespace PS1ExtractedAssetBrowser {
QVector<ExtractedAssetTile> buildTilesForKind(const CapturedAssetSet &set, ExtractedAssetKind kind);
QImage placeholderThumbnail(const QString &caption, const QColor &accent);
}

#endif
