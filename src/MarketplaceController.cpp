#include "MarketplaceController.h"

#include "CloudCredentialStore.h"
#include "SentryReporter.h"

#include <QDesktopServices>
#include <QPointer>
#include <QThread>
#include <QUrl>

MarketplaceController* MarketplaceController::m_pSingleton = nullptr;

MarketplaceController* MarketplaceController::instance()
{
    if (!m_pSingleton)
        m_pSingleton = new MarketplaceController();
    return m_pSingleton;
}

MarketplaceController* MarketplaceController::qmlInstance(QQmlEngine*, QJSEngine*)
{
    auto* inst = instance();
    QQmlEngine::setObjectOwnership(inst, QQmlEngine::CppOwnership);
    return inst;
}

void MarketplaceController::kill()
{
    delete m_pSingleton;
    m_pSingleton = nullptr;
}

MarketplaceController::MarketplaceController(QObject* parent)
    : QObject(parent)
{
}

MarketplaceController::~MarketplaceController()
{
    if (m_cancel)
        m_cancel->store(true);
}

bool MarketplaceController::signedIn() const
{
    return CloudCredentialStore::hasSession()
        && !CloudCredentialStore::loadSession().token.isEmpty();
}

QVariantMap MarketplaceController::listingToMap(const MarketplaceClient::Listing& l)
{
    QVariantMap m;
    m.insert(QStringLiteral("id"), l.id);
    m.insert(QStringLiteral("slug"), l.slug);
    m.insert(QStringLiteral("title"), l.title);
    m.insert(QStringLiteral("description"), l.description);
    m.insert(QStringLiteral("category"), l.category);
    m.insert(QStringLiteral("tags"), l.tags);
    m.insert(QStringLiteral("license"), l.license);
    m.insert(QStringLiteral("licenseLabel"), l.licenseLabel);
    m.insert(QStringLiteral("ownerSlug"), l.ownerSlug);
    m.insert(QStringLiteral("ownerName"), l.ownerName.isEmpty() ? l.ownerSlug : l.ownerName);
    m.insert(QStringLiteral("formats"), l.formats);
    m.insert(QStringLiteral("sizeText"), MarketplaceClient::formatSize(l.totalSizeBytes));
    m.insert(QStringLiteral("fileCount"), l.fileCount);
    m.insert(QStringLiteral("downloadCount"), l.downloadCount);
    m.insert(QStringLiteral("curated"), l.curated);
    m.insert(QStringLiteral("hasThumbnail"), l.hasThumbnail);
    m.insert(QStringLiteral("qualityGrade"), l.qualityGrade);
    m.insert(QStringLiteral("qualityScore"), l.qualityScore);
    m.insert(QStringLiteral("thumbnail"),
             l.hasThumbnail ? MarketplaceClient::thumbnailUrl(l.ownerSlug, l.slug) : QString());
    m.insert(QStringLiteral("notice"), MarketplaceClient::attributionNotice(l));
    return m;
}

QVariantMap MarketplaceController::fileToMap(const MarketplaceClient::File& f)
{
    QVariantMap m;
    m.insert(QStringLiteral("id"), f.id);
    m.insert(QStringLiteral("name"), f.name);
    m.insert(QStringLiteral("role"), f.role);
    m.insert(QStringLiteral("sizeText"), MarketplaceClient::formatSize(f.sizeBytes));
    QString stats;
    if (f.triangles >= 0)
        stats = QStringLiteral("%L1 tris").arg(f.triangles);
    m.insert(QStringLiteral("stats"), stats);
    return m;
}

void MarketplaceController::setCategory(const QString& category)
{
    if (m_category == category)
        return;
    m_category = category;
    emit filterChanged();
    refresh();
}

void MarketplaceController::setQuery(const QString& query)
{
    if (m_query == query)
        return;
    m_query = query;
    emit filterChanged();
    refresh();
}

void MarketplaceController::refresh()
{
    fetchPage(1, false);
}

void MarketplaceController::loadMore()
{
    if (m_loading || !m_hasMore)
        return;
    fetchPage(m_page + 1, true);
}

void MarketplaceController::fetchPage(int page, bool append)
{
    const quint64 generation = ++m_listGeneration;
    m_loading = true;
    m_listError.clear();
    emit loadingChanged();
    emit listErrorChanged();

    const QString category = m_category;
    const QString query = m_query;
    QPointer<MarketplaceController> self(this);
    QThread* worker = QThread::create([self, category, query, page, append, generation]() {
        const auto result = MarketplaceClient::fetchListings(category, query, page);
        if (!self)
            return;
        QMetaObject::invokeMethod(self.data(), [self, result, page, append, generation]() {
            if (!self || generation != self->m_listGeneration)
                return; // a newer search superseded this one
            self->m_loading = false;
            if (!result.ok) {
                self->m_listError = result.errorString;
                emit self->loadingChanged();
                emit self->listErrorChanged();
                return;
            }
            if (!append)
                self->m_listings.clear();
            for (const auto& l : result.listings)
                self->m_listings.append(listingToMap(l));
            self->m_page = page;
            self->m_hasMore = result.hasMore;
            if (!result.categories.isEmpty() && result.categories != self->m_categories) {
                self->m_categories = result.categories;
                emit self->categoriesChanged();
            }
            emit self->loadingChanged();
            emit self->listingsChanged();
        }, Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void MarketplaceController::openDetail(const QString& ownerSlug, const QString& slug)
{
    SentryReporter::addBreadcrumb(QStringLiteral("cloud.marketplace.detail"),
                                  QStringLiteral("%1/%2").arg(ownerSlug, slug));
    const quint64 generation = ++m_detailGeneration;
    m_viewingDetail = true;
    m_detailLoading = true;
    m_detailError.clear();
    m_detail.clear();
    m_detailFiles.clear();
    m_detailData.reset();
    emit detailChanged();

    QPointer<MarketplaceController> self(this);
    QThread* worker = QThread::create([self, ownerSlug, slug, generation]() {
        const auto result = std::make_shared<MarketplaceClient::DetailResult>(
            MarketplaceClient::fetchListing(ownerSlug, slug));
        if (!self)
            return;
        QMetaObject::invokeMethod(self.data(), [self, result, generation]() {
            if (!self || generation != self->m_detailGeneration)
                return;
            self->m_detailLoading = false;
            if (!result->ok) {
                self->m_detailError = result->errorString;
            } else {
                self->m_detailData = result;
                self->m_detail = listingToMap(result->listing);
                // Importable files only: README/PNG rows are not actionable.
                for (const auto& f : MarketplaceClient::importableFiles(result->files))
                    self->m_detailFiles.append(fileToMap(f));
                if (self->m_detailFiles.isEmpty())
                    self->m_detailError = MarketplaceController::tr("This listing has no file the editor can import.");
            }
            emit self->detailChanged();
        }, Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void MarketplaceController::closeDetail()
{
    ++m_detailGeneration;
    m_viewingDetail = false;
    m_detailLoading = false;
    m_detail.clear();
    m_detailFiles.clear();
    m_detailError.clear();
    m_detailData.reset();
    emit detailChanged();
}

void MarketplaceController::download(const QString& fileId)
{
    if (m_downloading || !m_detailData)
        return;
    const QString token = CloudCredentialStore::loadSession().token;
    if (token.isEmpty()) {
        emit signInRequired();
        return;
    }

    m_downloading = true;
    m_downloadStatus = tr("Starting download…");
    m_cancel = std::make_shared<std::atomic_bool>(false);
    emit downloadingChanged();

    const auto detail = m_detailData;
    const auto cancel = m_cancel;
    QPointer<MarketplaceController> self(this);
    QThread* worker = QThread::create([self, token, detail, fileId, cancel]() {
        const auto result = MarketplaceClient::downloadAsset(
            token, *detail, fileId, QString(),
            [self](int current, int total, const QString& name) {
                if (!self)
                    return;
                QMetaObject::invokeMethod(self.data(), [self, current, total, name]() {
                    if (!self)
                        return;
                    self->m_downloadStatus = MarketplaceController::tr("Downloading %1 (%2/%3)").arg(name).arg(current).arg(total);
                    emit self->downloadingChanged();
                    emit self->downloadProgress(current, total, name);
                }, Qt::QueuedConnection);
            },
            cancel.get());
        if (!self)
            return;
        QMetaObject::invokeMethod(self.data(), [self, result]() {
            if (!self)
                return;
            self->m_downloading = false;
            self->m_downloadStatus.clear();
            emit self->downloadingChanged();
            if (result.ok) {
                emit self->assetReady(result.localMainFile);
            } else if (result.needsSignIn) {
                emit self->signInRequired();
            } else {
                emit self->downloadFailed(result.errorString);
            }
        }, Qt::QueuedConnection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    worker->start();
}

void MarketplaceController::cancelDownload() const
{
    if (m_cancel)
        m_cancel->store(true);
}

void MarketplaceController::openInBrowser() const
{
    const QString owner = m_detail.value(QStringLiteral("ownerSlug")).toString();
    const QString slug = m_detail.value(QStringLiteral("slug")).toString();
    if (owner.isEmpty() || slug.isEmpty())
        return;
    QDesktopServices::openUrl(QUrl(MarketplaceClient::listingUrl(owner, slug)));
}

void MarketplaceController::requestSignIn()
{
    emit signInRequired();
}

QString MarketplaceController::thumbnailUrl(const QString& ownerSlug, const QString& slug) const
{
    return MarketplaceClient::thumbnailUrl(ownerSlug, slug);
}

QString MarketplaceController::formatSize(qint64 bytes) const
{
    return MarketplaceClient::formatSize(bytes);
}
