#include "PS1GeometryInspectorPanel.h"

#include "SentryReporter.h"

#include <QAction>
#include <QLocale>
#include <QColor>
#include <QPixmap>

PS1GeometryInspectorModel::PS1GeometryInspectorModel(PS1CapturedAssets *store, QObject *parent)
    : QAbstractTableModel(parent)
    , m_store(store)
{
    if (m_store) {
        connect(m_store, &PS1CapturedAssets::captureSetChanged, this,
                &PS1GeometryInspectorModel::onCaptureSetChanged);
        connect(m_store, &PS1CapturedAssets::rowChanged, this,
                &PS1GeometryInspectorModel::onRowChanged);
    }
}

int PS1GeometryInspectorModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid() || !m_store)
        return 0;
    return m_store->captureSet().rows.size();
}

int PS1GeometryInspectorModel::columnCount(const QModelIndex &parent) const
{
    if (parent.isValid())
        return 0;
    return ColCount;
}

CapturedAssetRow PS1GeometryInspectorModel::rowAt(int row) const
{
    if (!m_store)
        return {};
    const auto &rows = m_store->captureSet().rows;
    if (row < 0 || row >= rows.size())
        return {};
    return rows.at(row);
}

QString PS1GeometryInspectorModel::primKindLabel(PrimKind kind)
{
    switch (kind) {
    case PrimKind::MonoTri:
        return QStringLiteral("tri");
    case PrimKind::ShadedTri:
        return QStringLiteral("tri/shaded");
    case PrimKind::TexturedTri:
        return QStringLiteral("tri/tex");
    case PrimKind::MonoQuad:
        return QStringLiteral("quad");
    case PrimKind::ShadedQuad:
        return QStringLiteral("quad/shaded");
    case PrimKind::TexturedQuad:
        return QStringLiteral("quad/tex");
    case PrimKind::Sprite:
        return QStringLiteral("sprite");
    }
    return QStringLiteral("?");
}

QString PS1GeometryInspectorModel::provenanceLabel(CapturedAssetProvenance provenance)
{
    switch (provenance) {
    case CapturedAssetProvenance::Tracked:
        return QStringLiteral("tracked");
    case CapturedAssetProvenance::Depth:
        return QStringLiteral("depth");
    case CapturedAssetProvenance::Screen:
        return QStringLiteral("screen");
    }
    return QStringLiteral("?");
}

QVariant PS1GeometryInspectorModel::data(const QModelIndex &index, int role) const
{
    if (!m_store || !index.isValid())
        return {};
    const auto &rows = m_store->captureSet().rows;
    if (index.row() < 0 || index.row() >= rows.size())
        return {};
    const CapturedAssetRow &row = rows.at(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case ColRow:
            return row.rowIndex;
        case ColFrame:
            return static_cast<qulonglong>(row.frameIndex);
        case ColType:
            return primKindLabel(row.kind);
        case ColVerts:
            return row.vertexCount;
        case ColTpage:
            return QStringLiteral("0x%1").arg(row.tpage, 4, 16, QLatin1Char('0'));
        case ColClut:
            return QStringLiteral("0x%1").arg(row.clut, 4, 16, QLatin1Char('0'));
        case ColMatrix:
            return row.matrixId == 0 ? QStringLiteral("—")
                                     : QStringLiteral("%1").arg(row.matrixId);
        case ColMaterial:
            return row.materialName;
        case ColTriangles:
            return row.triangleCount;
        case ColProvenance:
            return provenanceLabel(row.provenance);
        case ColRemove:
            // Trash glyph the user clicks to discard the row (restore glyph
            // when already discarded). The click is handled in the view.
            return row.discarded ? QStringLiteral("↺") : QStringLiteral("🗑");
        default:
            return {};
        }
    }
    if (role == Qt::TextAlignmentRole && index.column() == ColRemove)
        return static_cast<int>(Qt::AlignCenter);
    if (role == Qt::ToolTipRole && index.column() == ColRemove)
        return row.discarded ? tr("Restore this mesh") : tr("Discard this mesh");
    if (role == Qt::ForegroundRole) {
        if (row.discarded)
            return QColor(Qt::gray);
        if (row.hidden)
            return QColor(120, 120, 120);
    }
    if (role == Qt::ToolTipRole) {
        QString tt = tr("Row #%1 · %2 · %3 verts")
                         .arg(row.rowIndex)
                         .arg(primKindLabel(row.kind))
                         .arg(row.vertexCount);
        if (row.textured)
            tt += tr("\nTextured · tpage=0x%1 clut=0x%2")
                      .arg(row.tpage, 4, 16, QLatin1Char('0'))
                      .arg(row.clut, 4, 16, QLatin1Char('0'));
        if (row.uniqueMeshIndex >= 0)
            tt += tr("\nUnique mesh #%1, instance #%2")
                      .arg(row.uniqueMeshIndex)
                      .arg(row.instanceIndex);
        if (row.hidden)
            tt += tr("\n(hidden in viewport)");
        if (row.discarded)
            tt += tr("\n(discarded)");
        return tt;
    }
    return {};
}

QVariant PS1GeometryInspectorModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole || orientation != Qt::Horizontal)
        return QAbstractTableModel::headerData(section, orientation, role);
    switch (section) {
    case ColRow:
        return tr("#");
    case ColFrame:
        return tr("frame");
    case ColType:
        return tr("type");
    case ColVerts:
        return tr("verts");
    case ColTpage:
        return tr("tpage");
    case ColClut:
        return tr("clut");
    case ColMatrix:
        return tr("matrix#");
    case ColMaterial:
        return tr("material");
    case ColTriangles:
        return tr("triangles");
    case ColProvenance:
        return tr("src");
    case ColRemove:
        return QString();
    default:
        return {};
    }
}

void PS1GeometryInspectorModel::onCaptureSetChanged()
{
    beginResetModel();
    endResetModel();
}

void PS1GeometryInspectorModel::onRowChanged(int rowIndex)
{
    if (rowIndex < 1)
        return;
    const int row = rowIndex - 1;
    emit dataChanged(index(row, 0), index(row, ColCount - 1));
}

// --- Filter proxy ----------------------------------------------------------

PS1GeometryInspectorFilter::PS1GeometryInspectorFilter(QObject *parent)
    : QSortFilterProxyModel(parent)
{
    setFilterCaseSensitivity(Qt::CaseInsensitive);
}

void PS1GeometryInspectorFilter::setShowTextured(bool show)
{
    if (m_showTextured == show)
        return;
    m_showTextured = show;
    invalidateFilter();
}

void PS1GeometryInspectorFilter::setShowColored(bool show)
{
    if (m_showColored == show)
        return;
    m_showColored = show;
    invalidateFilter();
}

void PS1GeometryInspectorFilter::setShowInstanced(bool show)
{
    if (m_showInstanced == show)
        return;
    m_showInstanced = show;
    invalidateFilter();
}

void PS1GeometryInspectorFilter::setHideDiscarded(bool hide)
{
    if (m_hideDiscarded == hide)
        return;
    m_hideDiscarded = hide;
    invalidateFilter();
}

void PS1GeometryInspectorFilter::setSearchText(const QString &text)
{
    if (m_searchText == text)
        return;
    m_searchText = text;
    invalidateFilter();
}

bool PS1GeometryInspectorFilter::filterAcceptsRow(int sourceRow,
                                                  const QModelIndex &sourceParent) const
{
    auto *src = qobject_cast<PS1GeometryInspectorModel *>(sourceModel());
    if (!src)
        return true;
    Q_UNUSED(sourceParent)
    const CapturedAssetRow row = src->rowAt(sourceRow);
    if (row.rowIndex == 0)
        return false;
    if (row.discarded && m_hideDiscarded)
        return false;
    if (row.textured && !m_showTextured)
        return false;
    if (!row.textured && row.colored && !m_showColored)
        return false;
    if (row.instanceIndex >= 0 && !m_showInstanced) {
        // "Instanced" chip is a positive filter: when it's off, hide every
        // prim that resolved to a non-zero matrix instance, regardless of
        // textured / colored state. The earlier `!row.textured && !row.colored`
        // qualifier neutered the chip because virtually every PS1 prim is
        // either textured or colored (#679 review feedback).
        return false;
    }
    if (!m_searchText.isEmpty()) {
        if (!row.materialName.contains(m_searchText, Qt::CaseInsensitive))
            return false;
    }
    return true;
}
