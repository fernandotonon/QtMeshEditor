#include "PS1ExtractedAssetBrowser.h"

#include "SentryReporter.h"

#include <QLocale>
#include <QColor>
#include <QPixmap>
#include <QMimeData>
#include <QPainter>
#include <QBuffer>
#include <QUrl>

namespace {

constexpr int kThumbnailSize = 96;

QString mimeTypeForKindImpl(ExtractedAssetKind kind)
{
    switch (kind) {
    case ExtractedAssetKind::Mesh:
        return QStringLiteral("application/x-ps1rip-mesh");
    case ExtractedAssetKind::Texture:
        return QStringLiteral("application/x-ps1rip-texture");
    case ExtractedAssetKind::Material:
        return QStringLiteral("application/x-ps1rip-material");
    }
    return QStringLiteral("application/x-ps1rip-unknown");
}

QColor accentForMaterial(const QString &materialName)
{
    // Stable hue per material so the same mesh always shows the same
    // swatch across captures — handy for visual diffing when re-capturing
    // the same scene with different normalizer settings.
    uint h = 0;
    for (QChar ch : materialName)
        h = h * 31 + ch.unicode();
    const int hue = static_cast<int>(h % 360);
    return QColor::fromHsv(hue, 160, 200);
}

} // namespace

// --- Model ----------------------------------------------------------------

PS1ExtractedAssetModel::PS1ExtractedAssetModel(ExtractedAssetKind kind, QObject *parent)
    : QAbstractListModel(parent)
    , m_kind(kind)
{
}

void PS1ExtractedAssetModel::setTiles(QVector<ExtractedAssetTile> tiles)
{
    beginResetModel();
    m_tiles = std::move(tiles);
    endResetModel();
}

int PS1ExtractedAssetModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_tiles.size();
}

QVariant PS1ExtractedAssetModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tiles.size())
        return {};
    const ExtractedAssetTile &tile = m_tiles.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return tile.displayName;
    case Qt::DecorationRole:
        return tile.thumbnail.isNull()
                   ? QVariant{}
                   : QVariant(QPixmap::fromImage(tile.thumbnail));
    case Qt::ToolTipRole: {
        QString tt = tile.displayName;
        if (tile.triangleCount > 0)
            tt += QStringLiteral("\nTriangles: %1").arg(tile.triangleCount);
        if (tile.instanceCount > 0)
            tt += QStringLiteral("\nInstances: %1").arg(tile.instanceCount);
        if (tile.textured)
            tt += QStringLiteral("\nTextured");
        else if (tile.coloredOnly)
            tt += QStringLiteral("\nColored only");
        if (tile.instanced)
            tt += QStringLiteral("\nInstanced (drag to scene to add another copy)");
        return tt;
    }
    case Qt::UserRole + 2: {
        QByteArray data;
        QBuffer buffer(&data);
        buffer.open(QIODevice::WriteOnly);
        tile.thumbnail.save(&buffer, "PNG");
        return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(data.toBase64());
    }
    case Qt::UserRole:
        return tile.assetId;
    case Qt::UserRole + 1:
        return tile.meshIndex;
    default:
        return {};
    }
}

Qt::ItemFlags PS1ExtractedAssetModel::flags(const QModelIndex &index) const
{
    Qt::ItemFlags f = QAbstractListModel::flags(index);
    if (index.isValid() && m_kind == ExtractedAssetKind::Mesh)
        f |= Qt::ItemIsDragEnabled;
    return f;
}

QStringList PS1ExtractedAssetModel::mimeTypes() const
{
    return {mimeTypeForKindImpl(m_kind)};
}

QMimeData *PS1ExtractedAssetModel::mimeData(const QModelIndexList &indexes) const
{
    if (indexes.isEmpty())
        return nullptr;
    auto *md = new QMimeData();
    QStringList ids;
    QStringList meshIndexes;
    for (const QModelIndex &idx : indexes) {
        if (!idx.isValid() || idx.row() < 0 || idx.row() >= m_tiles.size())
            continue;
        const ExtractedAssetTile &tile = m_tiles.at(idx.row());
        ids << tile.assetId;
        meshIndexes << QString::number(tile.meshIndex);
    }
    md->setData(mimeTypeForKindImpl(m_kind), ids.join(QLatin1Char(';')).toUtf8());
    md->setData(QStringLiteral("application/x-ps1rip-meshindex"),
                meshIndexes.join(QLatin1Char(';')).toUtf8());
    // Also set a text/plain payload so non-Ogre drop targets (system
    // file managers, code editors) see a human-readable label rather
    // than an opaque blob.
    md->setText(ids.join(QLatin1Char(' ')));
    return md;
}

QString PS1ExtractedAssetModel::mimeTypeForKind(ExtractedAssetKind kind)
{
    return mimeTypeForKindImpl(kind);
}

// --- Filter ---------------------------------------------------------------

PS1ExtractedAssetFilter::PS1ExtractedAssetFilter(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
}

void PS1ExtractedAssetFilter::setShowTextured(bool show)
{
    if (m_showTextured == show)
        return;
    m_showTextured = show;
    invalidateFilter();
}

void PS1ExtractedAssetFilter::setShowColoredOnly(bool show)
{
    if (m_showColoredOnly == show)
        return;
    m_showColoredOnly = show;
    invalidateFilter();
}

void PS1ExtractedAssetFilter::setShowInstanced(bool show)
{
    if (m_showInstanced == show)
        return;
    m_showInstanced = show;
    invalidateFilter();
}

void PS1ExtractedAssetFilter::setSearchText(const QString &text)
{
    if (m_searchText == text)
        return;
    m_searchText = text;
    invalidateFilter();
}

bool PS1ExtractedAssetFilter::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    auto *src = qobject_cast<PS1ExtractedAssetModel *>(sourceModel());
    if (!src)
        return true;
    Q_UNUSED(sourceParent)
    if (sourceRow < 0 || sourceRow >= src->tiles().size())
        return false;
    const ExtractedAssetTile &tile = src->tiles().at(sourceRow);
    if (tile.textured && !m_showTextured)
        return false;
    if (tile.coloredOnly && !m_showColoredOnly)
        return false;
    if (tile.instanced && !m_showInstanced)
        return false;
    if (!m_searchText.isEmpty() && !tile.displayName.contains(m_searchText, Qt::CaseInsensitive))
        return false;
    return true;
}

QHash<int, QByteArray> PS1ExtractedAssetModel::roleNames() const
{
    return {{Qt::DisplayRole, "display"}, {Qt::ToolTipRole, "details"}, {Qt::UserRole, "assetId"},
            {Qt::UserRole + 1, "meshIndex"}, {Qt::UserRole + 2, "thumbnail"}};
}

QVector<ExtractedAssetTile>
PS1ExtractedAssetBrowser::buildTilesForKind(const CapturedAssetSet &set, ExtractedAssetKind kind)
{
    QVector<ExtractedAssetTile> tiles;
    switch (kind) {
    case ExtractedAssetKind::Mesh: {
        QHash<int, int> instancesPerMesh;
        for (const ReconstructedInstance &inst : set.instances)
            instancesPerMesh[inst.uniqueMeshIndex]++;
        for (int i = 0; i < set.uniqueMeshes.size(); ++i) {
            const ReconstructedMesh &mesh = set.uniqueMeshes[i];
            ExtractedAssetTile tile;
            tile.kind = kind;
            tile.meshIndex = i;
            tile.assetId = mesh.meshName + QLatin1Char('_') + set.captureId;
            tile.triangleCount = mesh.triangleCount;
            tile.instanceCount = instancesPerMesh.value(i, 0);
            tile.instanced = tile.instanceCount > 1;
            bool anyTextured = false;
            QString firstMaterial;
            for (const ReconstructedSubMesh &sub : mesh.subMeshes) {
                if (firstMaterial.isEmpty())
                    firstMaterial = sub.materialName;
                if (sub.materialName.startsWith(QStringLiteral("PS1Rip_tpage_")))
                    anyTextured = true;
            }
            tile.textured = anyTextured;
            tile.coloredOnly = !anyTextured;
            tile.displayName = QObject::tr("Mesh %1 · %2 tris · %3 inst")
                                   .arg(i)
                                   .arg(mesh.triangleCount)
                                   .arg(tile.instanceCount);
            tile.thumbnail = placeholderThumbnail(QString::number(i),
                                                  accentForMaterial(firstMaterial));
            tiles.push_back(tile);
        }
        break;
    }
    case ExtractedAssetKind::Texture: {
        for (auto it = set.textureImages.constBegin(); it != set.textureImages.constEnd(); ++it) {
            ExtractedAssetTile tile;
            tile.kind = kind;
            tile.assetId = it.key();
            tile.displayName = it.key();
            tile.textured = true;
            tile.thumbnail = it.value().scaled(kThumbnailSize, kThumbnailSize,
                                               Qt::KeepAspectRatio, Qt::SmoothTransformation);
            tiles.push_back(tile);
        }
        break;
    }
    case ExtractedAssetKind::Material: {
        // Materials are the union of texture-bearing material names and
        // the synthetic "PS1Rip_color" name used for solid-color prims.
        QSet<QString> seen;
        for (const ReconstructedMesh &mesh : set.uniqueMeshes) {
            for (const ReconstructedSubMesh &sub : mesh.subMeshes) {
                if (seen.contains(sub.materialName))
                    continue;
                seen.insert(sub.materialName);
                ExtractedAssetTile tile;
                tile.kind = kind;
                tile.assetId = sub.materialName;
                tile.displayName = sub.materialName;
                tile.textured = sub.materialName.startsWith(QStringLiteral("PS1Rip_tpage_"));
                tile.coloredOnly = !tile.textured;
                if (tile.textured && set.textureImages.contains(sub.materialName)) {
                    tile.thumbnail = set.textureImages.value(sub.materialName).scaled(
                        kThumbnailSize, kThumbnailSize, Qt::KeepAspectRatio,
                        Qt::SmoothTransformation);
                } else {
                    tile.thumbnail = placeholderThumbnail(
                        tile.textured ? QStringLiteral("T") : QStringLiteral("◆"),
                        accentForMaterial(sub.materialName));
                }
                tiles.push_back(tile);
            }
        }
        break;
    }
    }
    return tiles;
}

QImage PS1ExtractedAssetBrowser::placeholderThumbnail(const QString &caption, const QColor &accent)
{
    QImage img(kThumbnailSize, kThumbnailSize, QImage::Format_ARGB32);
    img.fill(QColor(40, 40, 40));
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient grad(0, 0, 0, kThumbnailSize);
    grad.setColorAt(0.0, accent);
    grad.setColorAt(1.0, accent.darker(180));
    p.setBrush(grad);
    p.setPen(QPen(accent.lighter(150), 2));
    p.drawRoundedRect(QRect(6, 6, kThumbnailSize - 12, kThumbnailSize - 12), 8, 8);
    p.setPen(Qt::white);
    QFont f = p.font();
    f.setPointSize(18);
    f.setBold(true);
    p.setFont(f);
    p.drawText(img.rect(), Qt::AlignCenter, caption);
    return img;
}
