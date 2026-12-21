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
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QVariantMap>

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
    Q_PROPERTY(QStringList curveNames READ curveNames NOTIFY statusChanged)

public:
    static DccToolsController* instance();
    static DccToolsController* qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine);
    static void kill();

    /// The in-process tool dispatcher (MainWindow owns it).
    void setServer(MCPServer* server) { m_server = server; }

    QString status() const { return m_status; }
    bool statusIsError() const { return m_statusIsError; }
    bool busy() const { return m_busy; }
    QStringList selectedEntities() const;
    QStringList cameraNames() const;
    QStringList curveNames() const;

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

private:
    explicit DccToolsController(QObject* parent = nullptr);
    void setStatus(const QString& s, bool error);

    static DccToolsController* s_instance;
    QPointer<MCPServer> m_server;
    QString m_status;
    bool m_statusIsError = false;
    bool m_busy = false;
};

#endif
