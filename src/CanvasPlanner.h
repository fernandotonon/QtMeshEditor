#pragma once
#include <QHash>
#include <QJsonArray>
#include <QString>

class QQuickView;
class CanvasWorkflow;

struct CanvasPlannerSession {
    QHash<QString, QJsonArray> conversations;
    QString endpoint;
    QString model;
    QString localModel;
    bool customEndpoint = false;
    bool structured = true;
};

void showCanvasPlanner(QQuickView *parent, CanvasWorkflow *workflow, CanvasPlannerSession *session = nullptr);
