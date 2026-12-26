#ifndef MARKETPLACE_CONTROLLER_H
#define MARKETPLACE_CONTROLLER_H

#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>

#include "MarketplaceClient.h"

/// QML-facing controller of the in-app Asset Library (marketplace epic #934,
/// Track A). Browsing is anonymous; downloading needs a QtMesh Cloud session.
class MarketplaceController : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    Q_PROPERTY(QVariantList listings READ listings NOTIFY listingsChanged)
    Q_PROPERTY(QStringList categories READ categories NOTIFY categoriesChanged)
    Q_PROPERTY(QString category READ category WRITE setCategory NOTIFY filterChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY filterChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(bool hasMore READ hasMore NOTIFY listingsChanged)
    Q_PROPERTY(QString listError READ listError NOTIFY listErrorChanged)
    Q_PROPERTY(bool signedIn READ signedIn NOTIFY signedInChanged)

    Q_PROPERTY(bool viewingDetail READ viewingDetail NOTIFY detailChanged)
    Q_PROPERTY(bool detailLoading READ detailLoading NOTIFY detailChanged)
    Q_PROPERTY(QVariantMap detail READ detail NOTIFY detailChanged)
    Q_PROPERTY(QVariantList detailFiles READ detailFiles NOTIFY detailChanged)
    Q_PROPERTY(QString detailError READ detailError NOTIFY detailChanged)

    Q_PROPERTY(bool downloading READ downloading NOTIFY downloadingChanged)
    Q_PROPERTY(QString downloadStatus READ downloadStatus NOTIFY downloadingChanged)

public:
    static MarketplaceController* instance();
    static MarketplaceController* qmlInstance(QQmlEngine* engine, QJSEngine* scriptEngine);
    static void kill();
    ~MarketplaceController() override;

    QVariantList listings() const { return m_listings; }
    QStringList categories() const { return m_categories; }
    QString category() const { return m_category; }
    QString query() const { return m_query; }
    bool loading() const { return m_loading; }
    bool hasMore() const { return m_hasMore; }
    QString listError() const { return m_listError; }
    bool signedIn() const;
    bool viewingDetail() const { return m_viewingDetail; }
    bool detailLoading() const { return m_detailLoading; }
    QVariantMap detail() const { return m_detail; }
    QVariantList detailFiles() const { return m_detailFiles; }
    QString detailError() const { return m_detailError; }
    bool downloading() const { return m_downloading; }
    QString downloadStatus() const { return m_downloadStatus; }

    void setCategory(const QString& category);
    void setQuery(const QString& query);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void loadMore();
    Q_INVOKABLE void openDetail(const QString& ownerSlug, const QString& slug);
    Q_INVOKABLE void closeDetail();
    /// Downloads @p fileId (plus the textures/materials it needs) and, on
    /// success, emits assetReady() so the main window imports it.
    Q_INVOKABLE void download(const QString& fileId);
    Q_INVOKABLE void cancelDownload() const;
    Q_INVOKABLE void openInBrowser() const;
    Q_INVOKABLE void requestSignIn();
    Q_INVOKABLE QString thumbnailUrl(const QString& ownerSlug, const QString& slug) const;
    Q_INVOKABLE QString formatSize(qint64 bytes) const;

    /// Pure: listing -> QML map (also used by tests).
    static QVariantMap listingToMap(const MarketplaceClient::Listing& listing);
    static QVariantMap fileToMap(const MarketplaceClient::File& file);

signals:
    void listingsChanged();
    void categoriesChanged();
    void filterChanged();
    void loadingChanged();
    void listErrorChanged();
    void signedInChanged();
    void detailChanged();
    void downloadingChanged();
    void downloadProgress(int current, int total, const QString& fileName);
    void assetReady(const QString& localMainFile);
    void downloadFailed(const QString& error);
    void signInRequired();

private:
    explicit MarketplaceController(QObject* parent = nullptr);
    void fetchPage(int page, bool append);

    static MarketplaceController* m_pSingleton;

    QVariantList m_listings;
    QStringList m_categories;
    QString m_category;
    QString m_query;
    bool m_loading = false;
    bool m_hasMore = false;
    int m_page = 0;
    quint64 m_listGeneration = 0; ///< discards replies of superseded searches
    QString m_listError;

    bool m_viewingDetail = false;
    bool m_detailLoading = false;
    QVariantMap m_detail;
    QVariantList m_detailFiles;
    QString m_detailError;
    quint64 m_detailGeneration = 0;
    std::shared_ptr<MarketplaceClient::DetailResult> m_detailData;

    bool m_downloading = false;
    QString m_downloadStatus;
    std::shared_ptr<std::atomic_bool> m_cancel;
};

#endif // MARKETPLACE_CONTROLLER_H
