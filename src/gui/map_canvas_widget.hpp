#pragma once

#include "xaero_viewer/map_exporter.hpp"
#include "xaero_viewer/map_scanner.hpp"
#include "xaero_viewer/region_renderer.hpp"
#include "xaero_viewer/tile_cache.hpp"

#include <QFutureWatcher>
#include <QImage>
#include <QPoint>
#include <QWidget>

#include <cstdint>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace xaero_viewer {

class MapCanvasWidget : public QWidget {
    Q_OBJECT

public:
    explicit MapCanvasWidget(RegionTileCache* cache, QWidget* parent = nullptr);

    void setLayer(const MapLayerInfo* layer);
    void setRenderOptions(const RenderOptions& opts);
    void setSelectionBounds(const ExportBounds& bounds);
    void setEnglish(bool english);
    void resetView();

signals:
    void cursorMoved(int32_t blockX, int32_t blockZ, int32_t regionX, int32_t regionZ, double zoom);
    void selectionChanged(const xaero_viewer::ExportBounds& bounds);
    void logMessage(const QString& msg);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    struct PairHash {
        size_t operator()(const std::pair<int32_t, int32_t>& p) const noexcept {
            uint64_t k = (static_cast<uint64_t>(static_cast<uint32_t>(p.first)) << 32) |
                         static_cast<uint32_t>(p.second);
            return std::hash<uint64_t>{}(k);
        }
    };

    void requestRegionAsync(int32_t rx, int32_t rz, const std::filesystem::path& zipPath);
    QPointF screenToWorld(const QPointF& screen) const;
    QPointF worldToScreen(double wx, double wz) const;

    RegionTileCache* cache_;
    const MapLayerInfo* layer_ = nullptr;
    RenderOptions renderOpts_{};
    uint64_t layerGeneration_ = 0;

    std::unordered_map<std::pair<int32_t, int32_t>, const RegionFileInfo*, PairHash> regionLookup_;
    std::unordered_map<std::pair<int32_t, int32_t>, QImage, PairHash> imageCache_;
    std::unordered_set<std::pair<int32_t, int32_t>, PairHash> inFlight_;

    // Camera state: world coordinate at widget center
    double centerX_ = 256.0;
    double centerZ_ = 256.0;
    double zoom_ = 1.0;

    // Interaction state
    bool panning_ = false;
    bool selecting_ = false;
    QPoint lastMousePos_;
    QPointF selectStartWorld_;
    bool hasSelection_ = false;
    bool isEnglish_ = false;
    ExportBounds selection_{};
};

} // namespace xaero_viewer
