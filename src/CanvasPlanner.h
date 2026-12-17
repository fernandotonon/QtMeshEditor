#pragma once
#include <QHash>
#include <QJsonArray>
#include <QString>

class QWidget;
class CanvasWorkflow;

struct CanvasPlannerSession {
    QHash<QString, QJsonArray> conversations;
    QString endpoint;
    QString model;
    QString localModel;
    bool customEndpoint = false;
    bool structured = true;
};

void showCanvasPlanner(QWidget *parent, CanvasWorkflow *workflow, CanvasPlannerSession *session = nullptr);
