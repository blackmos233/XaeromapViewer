#pragma once

#include "map_canvas_widget.hpp"
#include "xaero_viewer/map_exporter.hpp"
#include "xaero_viewer/map_scanner.hpp"
#include "xaero_viewer/tile_cache.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFutureWatcher>
#include <QLabel>
#include <QMainWindow>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSpinBox>

#include <atomic>
#include <vector>

namespace xaero_viewer {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void openDirectory(const std::filesystem::path& dir);

private slots:
    void onOpenFolder();
    void onServerChanged(int idx);
    void onLayerChanged(int idx);
    void onRenderOptionsChanged();
    void onSelectionSpinChanged();
    void onSelectFullMap();
    void onExportClicked();
    void onStitchClicked();
    void onCancelExport();

private:
    void setupUi();
    void populateServers();
    void populateLayersForServer(const QString& serverName);
    void updateStats(const MapLayerInfo* layer);
    void appendLog(const QString& msg);
    ExportBounds currentSelectionBounds() const;

    RegionTileCache cache_{"cache", 64};
    std::vector<MapLayerInfo> allLayers_;
    std::vector<int> filteredLayerIndices_;
    const MapLayerInfo* activeLayer_ = nullptr;

    MapCanvasWidget* canvas_ = nullptr;
    QComboBox* serverCombo_ = nullptr;
    QComboBox* layerCombo_ = nullptr;
    QCheckBox* chkHeight_ = nullptr;
    QCheckBox* chkLight_ = nullptr;
    QCheckBox* chkOverlay_ = nullptr;

    QLabel* lblStats_ = nullptr;
    QSpinBox* spinMinX_ = nullptr;
    QSpinBox* spinMinZ_ = nullptr;
    QSpinBox* spinMaxX_ = nullptr;
    QSpinBox* spinMaxZ_ = nullptr;
    QComboBox* exportModeCombo_ = nullptr;
    QComboBox* exportScaleCombo_ = nullptr;
    QComboBox* tileSizeCombo_ = nullptr;
    QCheckBox* chkPreview_ = nullptr;
    QCheckBox* chkAutoStitch_ = nullptr;

    QPushButton* btnExport_ = nullptr;
    QPushButton* btnStitch_ = nullptr;
    QPushButton* btnCancel_ = nullptr;
    QProgressBar* progressBar_ = nullptr;
    QLabel* lblCursor_ = nullptr;
    QPlainTextEdit* logEdit_ = nullptr;

    std::atomic<bool> cancelExport_{false};
    QFutureWatcher<ExportResult>* exportWatcher_ = nullptr;
};

} // namespace xaero_viewer
