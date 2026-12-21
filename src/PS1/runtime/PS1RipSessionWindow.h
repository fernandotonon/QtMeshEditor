#ifndef PS1RIPSESSIONWINDOW_H
#define PS1RIPSESSIONWINDOW_H

#include "Gp0CaptureStats.h"

#include <QImage>
#include <QQuickView>
#include <QPointer>
#include <QVector>

class EmuViewport;
class VramView;
class PS1GeometryInspectorFilter;
class PS1RipGamepadBridge;
class PS1RipManager;
enum class PsxVramMirrorMode;

class PS1RipSessionWindow : public QQuickView
{
    Q_OBJECT
public:
    PS1RipSessionWindow();
    ~PS1RipSessionWindow() override;
    static void showSession(QWindow *parent);
    static bool promoteUniqueMeshById(int meshIndex, const QString &assetId);

    Q_INVOKABLE void applyIsoPath(const QString &path);
    Q_INVOKABLE void arm(bool enabled);
    Q_INVOKABLE void configure(const QVariantMap &options);
    Q_INVOKABLE QVariantList keys() const;
    Q_INVOKABLE void bindKey(int button, int key);
    Q_INVOKABLE void resetKeys();
    Q_INVOKABLE void finishKeys(bool save);
    Q_INVOKABLE void setVramMode(int mode);
    Q_INVOKABLE QString pixelInfo(int x, int y) const;
    Q_INVOKABLE QVariantMap rowInfo(int row) const;
    Q_INVOKABLE void highlightInspectorRow(int rowIndex);
    Q_INVOKABLE void setInspectorRowVisible(int rowIndex, bool visible);
    Q_INVOKABLE void promoteInspectorRow(int rowIndex);
    Q_INVOKABLE void discardInspectorRow(int rowIndex, bool discarded);
    Q_INVOKABLE bool promoteUniqueMesh(int meshIndex, const QString &assetId, int instanceIndex = -1);

protected:
    void closeEvent(QCloseEvent *event) override;

public slots:
    void pickBios();
    void pickIso();
    void onReloadIso();
    void onStart();
    void onStop();
    void onPause();
    void onStep();
    void onReset();
    void onFrame(const QImage &frame, quint64 frameIndex);
    void onError(const QString &message);
    void onDumpVram();
    void onCaptureFrame();
    /** Remove every captured mesh from the scene — the live preview plus all
     *  promoted (`PS1Imported_*`) meshes accumulated across captures. */
    void onClearCapturedMeshes();
    /** Pull the duration spinbox value, ask the manager to start a scene
     *  capture, persist the duration to QSettings (#425). */
    void onCaptureScene();
    /** Cancel an in-flight scene capture without disarming the regular
     *  Capture button (#425). */
    void onStopCapture();
    void onSceneCaptureStarted(int totalSeconds);
    void onSceneCaptureProgress(int remainingSeconds, int totalSeconds);
    void onSceneCaptureFinished(bool cancelled, const QString &captureId);
    /** Live capture-buffer stats forwarded from the worker (#425). */
    void onCaptureProgress(qint64 primitives, qint64 triangles, int texturePages,
                           qint64 bytesEstimate);
    void onVramDumped(const QString &captureId, const QString &pngPath, const QVector<uint16_t> &cells,
                      const QImage &nativePreview);
    void onMeshBuilt(const QString &captureId, int capturedParts, int uniqueMeshes, int instanceCount,
                     int vertexCount, int triangleCount, int matrixCount, uint32_t cameraMatrixId,
                     bool hasCameraMatrix, int gteInversePercent, int gteTrackedPercent,
                     int depthOnlyPercent, bool slabLike,
                     int primsWithMatrixId, int primsTotal, PsxVramMirrorMode vramMirrorMode,
                     Gp0CaptureStats captureStats);
    void onPausedChanged(bool paused);

private:
    void updateFps(quint64 frameIndex);
    void addRecentIso(const QString &path);
    void refreshCaptureStatusFooter();
    void setStatus(const QString &status);
    void setVramData(const QVector<uint16_t> &cells, const QImage &preview);
    struct CaptureLiveStats {
        qint64 triangles = 0;
        int texPages = 0;
        qint64 bytes = 0;
        int sceneRemaining = 0;
        int sceneTotal = 0;
    } m_captureStats;

    EmuViewport *m_viewport = nullptr;
    VramView *m_vramViewer = nullptr;
    PS1GeometryInspectorFilter *m_geometry = nullptr;
    PS1RipManager *m_manager = nullptr;
    QVector<uint16_t> m_cells;
    int m_vramMode = 0;
    int m_promotionCounter = 0;
    qint64 m_lastFrameMs = 0;
    quint64 m_lastFrameIndex = 0;
    double m_smoothedFps = 0.0;
    static QPointer<PS1RipSessionWindow> s_lastInstance;
};

#endif
