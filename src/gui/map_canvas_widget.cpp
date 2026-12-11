#include "map_canvas_widget.hpp"
#include "xaero_viewer/coord_math.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <cmath>

namespace xaero_viewer {

MapCanvasWidget::MapCanvasWidget(RegionTileCache* cache, QWidget* parent)
    : QWidget(parent), cache_(cache) {
    setMouseTracking(true);
    setMinimumSize(400, 300);
}

void MapCanvasWidget::setLayer(const MapLayerInfo* layer) {
    layer_ = layer;
    layerGeneration_++;
    regionLookup_.clear();
    imageCache_.clear();
    inFlight_.clear();

    if (layer_) {
        for (const auto& r : layer_->regions) {
            regionLookup_[{r.regionX, r.regionZ}] = &r;
        }
        selection_ = boundsFromLayer(*layer_);
        hasSelection_ = !layer_->regions.empty();
        resetView();
    } else {
        hasSelection_ = false;
        update();
    }
}

void MapCanvasWidget::setRenderOptions(const RenderOptions& opts) {
    renderOpts_ = opts;
    layerGeneration_++;
    imageCache_.clear();
    inFlight_.clear();
    update();
}

void MapCanvasWidget::setSelectionBounds(const ExportBounds& bounds) {
    selection_ = bounds;
    hasSelection_ = (bounds.width() > 0 && bounds.height() > 0);
    update();
}

void MapCanvasWidget::setEnglish(bool english) {
    isEnglish_ = english;
    update();
}

void MapCanvasWidget::resetView() {
    if (!layer_ || layer_->regions.empty()) {
        centerX_ = 256.0;
        centerZ_ = 256.0;
        zoom_ = 1.0;
        update();
        return;
    }
    const auto b = boundsFromLayer(*layer_);
    centerX_ = (static_cast<double>(b.minBlockX) + b.maxBlockX) * 0.5;
    centerZ_ = (static_cast<double>(b.minBlockZ) + b.maxBlockZ) * 0.5;
    const double zx = static_cast<double>(std::max(100, width() - 40)) / static_cast<double>(b.width());
    const double zz = static_cast<double>(std::max(100, height() - 40)) / static_cast<double>(b.height());
    zoom_ = std::clamp(std::min(zx, zz), 0.04, 4.0);
    update();
}

QPointF MapCanvasWidget::screenToWorld(const QPointF& screen) const {
    double wx = centerX_ + (screen.x() - width() * 0.5) / zoom_;
    double wz = centerZ_ + (screen.y() - height() * 0.5) / zoom_;
    return {wx, wz};
}

QPointF MapCanvasWidget::worldToScreen(double wx, double wz) const {
    double sx = width() * 0.5 + (wx - centerX_) * zoom_;
    double sy = height() * 0.5 + (wz - centerZ_) * zoom_;
    return {sx, sy};
}

void MapCanvasWidget::requestRegionAsync(int32_t rx, int32_t rz, const std::filesystem::path& zipPath) {
    const std::pair<int32_t, int32_t> key{rx, rz};
    if (inFlight_.contains(key)) return;
    inFlight_.insert(key);

    const uint64_t gen = layerGeneration_;
    const RenderOptions opts = renderOpts_;
    RegionTileCache* cachePtr = cache_;

    auto* watcher = new QFutureWatcher<CachedRegionTile>(this);
    connect(watcher, &QFutureWatcher<CachedRegionTile>::finished, this, [this, watcher, key, gen]() {
        watcher->deleteLater();
        if (gen != layerGeneration_) {
            return;
        }
        inFlight_.erase(key);
        CachedRegionTile tile = watcher->result();
        if (tile.ok && tile.rgba && tile.rgba->size() == 512ULL * 512ULL * 4ULL) {
            QImage img(tile.rgba->data(), 512, 512, 512 * 4, QImage::Format_RGBA8888);
            imageCache_[key] = img.copy(); // own QImage copy for fast QPainter blitting
            // Cap GUI QImage cache to 96 regions (~96 MB)
            if (imageCache_.size() > 96) {
                imageCache_.erase(imageCache_.begin());
            }
            update();
        } else if (!tile.ok) {
            emit logMessage(QString::fromStdString(tile.error));
        }
    });

    watcher->setFuture(QtConcurrent::run([cachePtr, zipPath, rx, rz, opts]() {
        return cachePtr->getOrRenderRegion(zipPath, rx, rz, opts);
    }));
}

void MapCanvasWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), QColor(24, 26, 30));

    if (!layer_ || layer_->regions.empty()) {
        p.setPen(QColor(160, 165, 175));
        p.drawText(
            rect(),
            Qt::AlignCenter,
            isEnglish_
                ? "Click 'Open Map Folder...' to select a Xaero's World Map directory."
                : "请点击左上角「打开地图目录」选择 Xaero 世界地图文件夹"
        );
        return;
    }

    p.setRenderHint(QPainter::SmoothPixmapTransform, zoom_ < 1.0);

    const QPointF topLeftW = screenToWorld(QPointF(0, 0));
    const QPointF botRightW = screenToWorld(QPointF(width(), height()));

    const int32_t minRx = static_cast<int32_t>(floorDiv(static_cast<int64_t>(std::floor(topLeftW.x())), 512));
    const int32_t maxRx = static_cast<int32_t>(floorDiv(static_cast<int64_t>(std::floor(botRightW.x())), 512));
    const int32_t minRz = static_cast<int32_t>(floorDiv(static_cast<int64_t>(std::floor(topLeftW.y())), 512));
    const int32_t maxRz = static_cast<int32_t>(floorDiv(static_cast<int64_t>(std::floor(botRightW.y())), 512));

    for (int32_t rz = minRz; rz <= maxRz; ++rz) {
        for (int32_t rx = minRx; rx <= maxRx; ++rx) {
            auto itInfo = regionLookup_.find({rx, rz});
            if (itInfo == regionLookup_.end()) continue;

            const QPointF s0 = worldToScreen(static_cast<double>(rx) * 512.0, static_cast<double>(rz) * 512.0);
            const QPointF s1 = worldToScreen(static_cast<double>(rx + 1) * 512.0, static_cast<double>(rz + 1) * 512.0);
            const QRectF dstRect(s0, s1);

            auto itImg = imageCache_.find({rx, rz});
            if (itImg != imageCache_.end()) {
                p.drawImage(dstRect, itImg->second);
            } else {
                p.fillRect(dstRect, QColor(36, 40, 48));
                p.setPen(QColor(70, 76, 88));
                p.drawRect(dstRect);
                requestRegionAsync(rx, rz, itInfo->second->zipPath);
            }
        }
    }

    // Draw selection rectangle
    if (hasSelection_) {
        const QPointF s0 = worldToScreen(selection_.minBlockX, selection_.minBlockZ);
        const QPointF s1 = worldToScreen(selection_.maxBlockX + 1, selection_.maxBlockZ + 1);
        const QRectF selRect(s0, s1);
        p.fillRect(selRect, QColor(59, 130, 246, 32));
        QPen pen(QColor(96, 165, 250), 1.5, Qt::DashLine);
        p.setPen(pen);
        p.drawRect(selRect);
    }
}

void MapCanvasWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (event->modifiers() & Qt::ShiftModifier) {
            selecting_ = true;
            selectStartWorld_ = screenToWorld(event->position());
            int32_t wx = static_cast<int32_t>(std::floor(selectStartWorld_.x()));
            int32_t wz = static_cast<int32_t>(std::floor(selectStartWorld_.y()));
            selection_ = {wx, wz, wx, wz};
            hasSelection_ = true;
            emit selectionChanged(selection_);
            update();
        } else {
            panning_ = true;
            lastMousePos_ = event->pos();
            setCursor(Qt::ClosedHandCursor);
        }
    }
}

void MapCanvasWidget::mouseMoveEvent(QMouseEvent* event) {
    const QPointF wPos = screenToWorld(event->position());
    const int32_t bx = static_cast<int32_t>(std::floor(wPos.x()));
    const int32_t bz = static_cast<int32_t>(std::floor(wPos.y()));
    const auto [rx, rz] = worldToRegion(bx, bz);
    emit cursorMoved(bx, bz, rx, rz, zoom_);

    if (selecting_) {
        int32_t x0 = static_cast<int32_t>(std::floor(selectStartWorld_.x()));
        int32_t z0 = static_cast<int32_t>(std::floor(selectStartWorld_.y()));
        selection_ = {
            std::min(x0, bx),
            std::min(z0, bz),
            std::max(x0, bx),
            std::max(z0, bz)
        };
        hasSelection_ = true;
        emit selectionChanged(selection_);
        update();
    } else if (panning_) {
        const QPoint delta = event->pos() - lastMousePos_;
        lastMousePos_ = event->pos();
        centerX_ -= delta.x() / zoom_;
        centerZ_ -= delta.y() / zoom_;
        update();
    }
}

void MapCanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        panning_ = false;
        selecting_ = false;
        setCursor(Qt::ArrowCursor);
    }
}

void MapCanvasWidget::wheelEvent(QWheelEvent* event) {
    const double factor = (event->angleDelta().y() > 0) ? 1.18 : (1.0 / 1.18);
    const QPointF beforeW = screenToWorld(event->position());
    zoom_ = std::clamp(zoom_ * factor, 0.03, 16.0);
    const QPointF afterW = screenToWorld(event->position());
    centerX_ += (beforeW.x() - afterW.x());
    centerZ_ += (beforeW.y() - afterW.y());

    const int32_t bx = static_cast<int32_t>(std::floor(afterW.x()));
    const int32_t bz = static_cast<int32_t>(std::floor(afterW.y()));
    const auto [rx, rz] = worldToRegion(bx, bz);
    emit cursorMoved(bx, bz, rx, rz, zoom_);
    update();
}

} // namespace xaero_viewer
