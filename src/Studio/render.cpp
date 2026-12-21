#include "Production.h"
#include "Project.h"
#include <QCoreApplication>
#include <QFileInfo>
#include <QLockFile>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("QtMeshEditor");
    QCoreApplication::setApplicationName("QtMeshEditor");
    const auto args = app.arguments();
    QTextStream out(stdout), err(stderr);
    if (args.size() < 2 || args.contains("--help")) {
        out << "qtmesh-studio-render PROJECT.qtstudio [--approve-missing] [--renderer PATH]\n";
        return args.contains("--help") ? 0 : 2;
    }
    Studio::Request request;
    request.document = QFileInfo(args[1]).absoluteFilePath();
    for (int i = 2; i < args.size(); ++i) {
        if (args[i] == "--approve-missing") request.approveMissing = true;
        else if (args[i] == "--renderer" && i + 1 < args.size())
            request.renderer = QFileInfo(args[++i]).absoluteFilePath();
        else return 2;
    }
    QLockFile lock(request.document + ".lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock()) { err << "Project in use or not writable\n"; return 1; }
    QJsonObject project;
    auto error = Studio::read(request.document, project);
    if (error.isEmpty()) {
        for (const auto &v : project["languages"].toArray()) request.languages.append(v.toString());
        auto exec = Studio::worker([] { return false; }, [&](const QString &message, double) { out << message << Qt::endl; });
        error = Studio::produce(request, project, exec, Studio::localProviders(request.renderer));
    }
    if (!error.isEmpty()) { err << error << Qt::endl; return 1; }
    for (const auto &movie : project["exports"].toArray().last().toObject()["movies"].toArray())
        out << QtMesh::resolve(request.document, movie.toObject()["file"].toString()) << Qt::endl;
    return 0;
}
