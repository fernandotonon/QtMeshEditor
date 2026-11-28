#include "ModelFetch.h"

#include "ModelDownloader.h"

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QThread>

#include <atomic>
#include <memory>
#include <QObject>
#include <QTimer>

namespace {

// Hashing a 1.2 GB decoder on every ensureBlocking() call would cost seconds
// per rig; remember the digest per path with the size+mtime it was computed
// for, so an unchanged file is verified once per process and a re-downloaded
// one (new mtime) is re-hashed.
struct VerifiedDigest { qint64 size = -1; QDateTime mtime; QString digest; };
QHash<QString, VerifiedDigest>& verifiedDigests()
{
    static QHash<QString, VerifiedDigest> cache;
    return cache;
}
// ensureBlocking is called from worker threads too (segmentation, captioning).
QMutex& verifiedDigestsMutex()
{
    static QMutex m;
    return m;
}

bool existingFileMatchesDigest(const QString& path, const QString& expected, QString* why)
{
    const QFileInfo fi(path);
    QString digest;
    {
        QMutexLocker lock(&verifiedDigestsMutex());
        const auto& cache = verifiedDigests();
        const auto it = cache.constFind(path);
        if (it != cache.constEnd() && it->size == fi.size() && it->mtime == fi.lastModified())
            digest = it->digest;
    }
    if (digest.isEmpty()) {
        QString err;
        digest = ModelDownloader::sha256HexOfFile(path, &err);
        if (digest.isEmpty()) { if (why) { *why = err; } return false; }
        QMutexLocker lock(&verifiedDigestsMutex());
        verifiedDigests().insert(path, {fi.size(), fi.lastModified(), digest});
    }
    if (digest.compare(expected.trimmed(), Qt::CaseInsensitive) == 0) return true;
    if (why) *why = QStringLiteral("SHA-256 mismatch: published %1…, on disk %2…")
                        .arg(expected.trimmed().left(12), digest.left(12));
    return false;
}

} // namespace

namespace ModelFetch {

Outcome ensureBlocking(const Request& req)
{
    Outcome out;
    out.path = req.destination;

    if (req.destination.isEmpty()) {
        out.error = QStringLiteral("no destination path for the model");
        return out;
    }
    if (QFileInfo::exists(req.destination)) {
        if (req.expectedSha256.trimmed().isEmpty()) {
            out.ok = true;
            return out;
        }
        QString why;
        if (existingFileMatchesDigest(req.destination, req.expectedSha256, &why)) {
            out.ok = true;
            return out;
        }
        // #1025: the file on disk is NOT the published model. Never hand it to
        // a consumer — the UniRig encoder loaded fine and produced NaN for
        // months. Delete it (and any stale .part that would be resumed from)
        // and fall through to a fresh, digest-verified download.
        qCritical().noquote() << "ModelFetch:" << req.label << "on disk is corrupt —" << why
                              << "— deleting" << req.destination << "and fetching it again";
        if (!QFile::remove(req.destination)) {
            out.error = QStringLiteral("%1 on disk is corrupt (%2) and could not be deleted: %3")
                            .arg(req.label, why, req.destination);
            return out;
        }
        QFile::remove(req.destination + QStringLiteral(".part"));
        out.replacedCorrupt = true;
        if (req.url.isEmpty()) {
            out.error = QStringLiteral("%1 on disk was corrupt (%2) and was deleted, but no "
                                       "download URL is configured to fetch it again")
                            .arg(req.label, why);
            return out;
        }
    }
    if (req.url.isEmpty()) {
        out.error = QStringLiteral("no download URL configured");
        return out;
    }

    auto* dl = ModelDownloader::instance();
    if (!dl) {
        out.error = QStringLiteral("model downloader unavailable");
        return out;
    }

    QDir().mkpath(QFileInfo(req.destination).absolutePath());

    QEventLoop loop;
    bool ok = false;
    // `settled` guards the synchronous-rejection race (see the header): if
    // startDownload emits before we reach exec(), record it and skip exec().
    bool settled = false;

    auto onDone = QObject::connect(dl, &ModelDownloader::downloadCompleted, &loop,
        [&](const QString& name, const QString&) {
            if (name != req.label) return;
            ok = true; settled = true; loop.quit();
        });
    auto onErr = QObject::connect(dl, &ModelDownloader::downloadError, &loop,
        [&](const QString& name, const QString& err) {
            if (name != req.label) return;
            ok = false; settled = true;
            out.error = err;          // the downloader's own words — never discarded
            loop.quit();
        });

    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&timeout, &QTimer::timeout, &loop, [&]() {
        out.timedOut = true; settled = true; loop.quit();
    });
    const int effectiveTimeout = req.timeoutMs > 0 ? req.timeoutMs : 300000;
    timeout.start(effectiveTimeout);
    QTimer cancelPoll;
    if (req.cancelled) {
        QObject::connect(&cancelPoll, &QTimer::timeout, &loop, [&]() {
            if (!req.cancelled()) return;
            out.cancelled = true; settled = true; loop.quit();
        });
        cancelPoll.start(200);
    }

    // ModelDownloader (and its QNetworkAccessManager) lives on the main thread.
    // From a worker thread, start it there with a queued call; its signals then
    // reach this thread's local loop as queued events. Calling it directly from
    // a worker would drive the network manager from the wrong thread.
    //
    // The queued start and the queued cancel below both run on the downloader's
    // thread, in that order. `offThreadState` records what the start did, so a
    // cancel never aborts somebody else's transfer (the start was rejected as
    // busy) and a request the worker already gave up on never starts.
    const bool offThread = QThread::currentThread() != dl->thread();
    struct OffThreadState {
        std::atomic<bool> abandoned{false};  // set by the worker before it queues a cancel
        bool started = false;                // downloader thread only
    };
    const auto offThreadState = std::make_shared<OffThreadState>();
    if (offThread) {
        const QString url = req.url, dest = req.destination, label = req.label,
                      sha = req.expectedSha256;
        QMetaObject::invokeMethod(dl, [dl, url, dest, label, sha, offThreadState]() {
            if (offThreadState->abandoned)
                return;
            // A busy downloader rejects the request; only a transfer this call
            // began (idle before, running our label after) belongs to us.
            const bool busyBefore = dl->isDownloading();
            dl->startDownload(url, dest, label, sha);
            offThreadState->started = !busyBefore && dl->isDownloading()
                                      && dl->currentModelName() == label;
        }, Qt::QueuedConnection);
    } else {
        dl->startDownload(req.url, req.destination, req.label, req.expectedSha256);
    }
    if (!settled)
        loop.exec();

    QObject::disconnect(onDone);
    QObject::disconnect(onErr);

    if (out.timedOut || out.cancelled) {
        // Only OUR timeout / cancel stops the transfer: a synchronous rejection means someone
        // else's download owns the downloader.
        if (offThread) {
            offThreadState->abandoned = true;
            const QString label = req.label;
            QMetaObject::invokeMethod(dl, [dl, label, offThreadState]() {
                if (offThreadState->started && dl->isDownloading()
                    && dl->currentModelName() == label)
                    dl->cancelDownload();
            }, Qt::QueuedConnection);
        } else
            dl->cancelDownload();
        out.error = out.cancelled ? QStringLiteral("cancelled")
                                  : QStringLiteral("download timed out after %1 s").arg(effectiveTimeout / 1000);
    }

    out.ok = ok && !out.timedOut && !out.cancelled && QFileInfo::exists(req.destination);
    if (!out.ok && out.error.isEmpty())
        out.error = QStringLiteral("download did not complete");
    if (out.ok) out.error.clear();
    return out;
}

} // namespace ModelFetch
