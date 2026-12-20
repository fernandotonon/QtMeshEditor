#pragma once
#include "Project.h"
#include "../Core/Platform.h"

namespace Studio {
// An empty target drafts new shots. A target language translates existing lines.
struct StoryRequest {
    QString language, target;
    int count = 0;
};
QString draftStory(const QString &host, const QString &model, const QJsonObject &doc,
                   const StoryRequest &request, const QtMesh::Execution &exec, QJsonArray &draft);
QString parseStory(const QByteArray &response, const StoryRequest &request, QJsonArray &draft);
QJsonObject withDraft(QJsonObject doc, const StoryRequest &request, const QJsonArray &draft);
}
