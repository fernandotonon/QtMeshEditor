#ifndef PS1GEOMETRYINSPECTORPANEL_H
#define PS1GEOMETRYINSPECTORPANEL_H

#include <QAbstractTableModel>
#include <QSortFilterProxyModel>

#include "PS1CapturedAssets.h"


/**
 * Qt table model exposing `PS1CapturedAssets` rows to the inspector
 * (#426). Columns match the issue spec:
 *
 *   `#`, `frame`, `type` (tri/quad/sprite), `verts`, `tpage`, `clut`,
 *   `matrix#`, `material`, `triangles`.
 *
 * The model holds no draw-call data of its own — it forwards reads
 * to `PS1CapturedAssets::captureSet().rows` so a row change in the
 * store (e.g. `setRowHidden`) only needs a single `dataChanged()`
 * signal rather than a model reset. Resets only fire on
 * `captureSetChanged()`.
 */
class PS1GeometryInspectorModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        ColRow = 0,
        ColFrame,
        ColType,
        ColVerts,
        ColTpage,
        ColClut,
        ColMatrix,
        ColMaterial,
        ColTriangles,
        ColProvenance,
        ColRemove, // per-row discard/restore affordance (trash glyph)
        ColCount
    };

    explicit PS1GeometryInspectorModel(PS1CapturedAssets *store, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation,
                        int role = Qt::DisplayRole) const override;

    /** Convenience for views that want the underlying row data
     *  for a given table row (used by the context menu, drag-drop
     *  source, etc.). Returns an invalid row when the row is out
     *  of range so callers can guard with `rowIndex > 0`. */
    CapturedAssetRow rowAt(int row) const;

    static QString primKindLabel(PrimKind kind);
    /** "tracked" / "depth" / "screen" — the #816 reconstruction-tier chip. */
    static QString provenanceLabel(CapturedAssetProvenance provenance);

private slots:
    void onCaptureSetChanged();
    void onRowChanged(int rowIndex);

private:
    PS1CapturedAssets *m_store = nullptr;
};

/**
 * Filter proxy that drives the inspector's filter chips
 * (Textured / Colored-only / Visible-only) plus a free-text
 * search across the Material column (#426). Filter state is held
 * on the proxy so the view can call `invalidateFilter()` when
 * the user toggles a chip without rebuilding the source model.
 */
class PS1GeometryInspectorFilter : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit PS1GeometryInspectorFilter(QObject *parent = nullptr);

    Q_INVOKABLE void setShowTextured(bool show);
    Q_INVOKABLE void setShowColored(bool show);
    Q_INVOKABLE void setShowInstanced(bool show);
    Q_INVOKABLE void setHideDiscarded(bool hide);
    Q_INVOKABLE void setSearchText(const QString &text);

    bool showTextured() const { return m_showTextured; }
    bool showColored() const { return m_showColored; }
    bool showInstanced() const { return m_showInstanced; }
    bool hideDiscarded() const { return m_hideDiscarded; }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    bool m_showTextured = true;
    bool m_showColored = true;
    bool m_showInstanced = true;
    bool m_hideDiscarded = false;
    QString m_searchText;
};

#endif
