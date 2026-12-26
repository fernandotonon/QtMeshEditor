/*
-----------------------------------------------------------------------------------
A QtMeshEditor file

Copyright (c) Fernando Tonon (https://github.com/fernandotonon)

The MIT License
-----------------------------------------------------------------------------------
*/
#ifndef DCCTOOLSCONTROLLER_H
#define DCCTOOLSCONTROLLER_H

// Inspector "DCC Tools" panel backend (epic #821): one thin QML-facing controller over the
// MCP tool dispatcher, so the panel, the MCP tools and the CLI cannot drift - every button is
// exactly one tool call (boolean_meshes, bake_maps, simulate_physics, create_camera,
// render_camera_sequence, create_curve, create_sweep, create_text, edit_mesh_op).

#include <QJsonObject>
#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QJSValue>

class MCPServer;

class DccToolsController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(bool statusIsError READ statusIsError NOTIFY statusChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QStringList selectedEntities READ selectedEntities NOTIFY selectionChanged)
    Q_PROPERTY(QStringList cameraNames READ cameraNames NOTIFY statusChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)        ///< 0..1, -1 = idle
    Q_PROPERTY(QString progressLabel READ progressLabel NOTIFY progressChanged)
    Q_PROPERTY(QStringList bakedFiles READ bakedFiles NOTIFY bakedFilesChanged) ///< images written by the last bake
    Q_PROPERTY(QStringList curveNames READ curveNames NOTIFY statusChanged)

public:
    Q_INVOKABLE QString checkDirection(const QJsonObject& scene) const;
    Q_INVOKABLE void proposeDirection(const QUrl& model, const QString& brief, const QJsonObject& context,
                                      QJSValue callback);
    Q_INVOKABLE QVariantMap cinematicLights() const;
    Q_INVOKABLE QStringList sceneClips(const QUrl& file, const QString& asset) const;
    Q_INVOKABLE void editScene(const QUrl& file);
    Q_INVOKABLE QVariantMap loadLatticeGrid(const QUrl& file) const;
    Q_INVOKABLE QVariantMap loadScene(const QUrl& file);
    Q_INVOKABLE QString storeScene(const QUrl& file, const QJsonObject& doc);
    Q_INVOKABLE void previewScene(const QUrl& file, const QJsonObject& doc, int frame, int fps, QJSValue callback);
    /// Stop the preview workers started with this `_previewSession` immediately
    /// (a traced frame may not return for a long time); other sessions are untouched.
    Q_INVOKABLE void stopPreview(const QString& session);
    static DccToolsController* instance();
    static DccToolsController* qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine);
    static void kill();

    /// The in-process tool dispatcher (MainWindow owns it).
    void setServer(MCPServer* server);

    QString status() const { return m_status; }
    bool statusIsError() const { return m_statusIsError; }
    bool busy() const { return m_busy; }
    QStringList selectedEntities() const;
    QStringList cameraNames() const;
    QStringList curveNames() const;
    double progress() const { return m_progress; }
    QString progressLabel() const { return m_progressLabel; }
    QStringList bakedFiles() const { return m_bakedFiles; }

    /// Folder chooser (the editor's QML dialog); returns the chosen folder, or `initial` when cancelled.
    Q_INVOKABLE QString pickFolder(const QString& title, const QString& initial) const;
    /// Stop a running long tool (bake).
    Q_INVOKABLE void cancelRunning();
    /// Import a baked image as a new Paint v2 layer on the active texture-paint session.
    Q_INVOKABLE bool importBakedAsPaintLayer(const QString& path);

    /// Run an MCP tool with `args`. Returns true on success; `status` carries the result text or the error.
    Q_INVOKABLE bool run(const QString& tool, const QVariantMap& args);

    /// Camera position/target that frames the first selected mesh from the front-right, for the
    /// Camera tab's "Frame selection". Empty map when nothing is selected.
    Q_INVOKABLE QVariantMap frameSelection() const;

    /// Add > Camera: a camera object with a unique name that frames the first selected mesh
    /// (or a default front view of the origin when nothing is selected).
    Q_INVOKABLE bool createCameraFramingSelection();

    /// Add > Curve: an editable curve with a unique name and four starter control points.
    Q_INVOKABLE bool createDefaultCurve();

    /// Curve editing helpers for the Curves section (undoable): extend the curve past its last point, drop the last point.
    Q_INVOKABLE bool appendCurvePoint(const QString& curveName);
    Q_INVOKABLE bool removeLastCurvePoint(const QString& curveName);

    /// A closed circular profile [[x,y],...] for sweeping a pipe along a curve.
    Q_INVOKABLE QVariantList circleProfile(double radius, int segments) const;

    /// Parse "x,y,z; x,y,z; ..." into [[x,y,z],...]; empty on a malformed string.
    Q_INVOKABLE QVariantList parsePoints(const QString& text) const;

    /// Comma separated tokens -> trimmed non-empty list.
    Q_INVOKABLE QStringList splitList(const QString& text) const;

    /// Default output directory for bakes / sequences (the user's Documents folder).
    Q_INVOKABLE QString defaultOutputDir(const QString& leaf) const;

    void notifySelectionChanged() { emit selectionChanged(); }

signals:
    void statusChanged();
    void busyChanged();
    void selectionChanged();
    void progressChanged();
    void bakedFilesChanged();

private:
    explicit DccToolsController(QObject* parent = nullptr);
    void setStatus(const QString& s, bool error);

    static DccToolsController* s_instance;
    QPointer<MCPServer> m_server;
    QString m_status;
    bool m_statusIsError = false;
    bool m_busy = false;
    double m_progress = -1.0;
    QString m_progressLabel;
    QStringList m_bakedFiles;
    QMetaObject::Connection m_progressConn;
};

#endif
