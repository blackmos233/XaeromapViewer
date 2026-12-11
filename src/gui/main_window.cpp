#include "main_window.hpp"

#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <set>

namespace xaero_viewer {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("Xaero 离线地图浏览器");
    resize(1280, 820);
    setupUi();

    if (std::filesystem::exists("xaero/world-map")) {
        openDirectory("xaero/world-map");
    }
}

MainWindow::~MainWindow() {
    cancelExport_.store(true);
    if (exportWatcher_ && exportWatcher_->isRunning()) {
        exportWatcher_->waitForFinished();
    }
}

void MainWindow::setupUi() {
    auto* toolbar = addToolBar("主工具栏");
    toolbar->setMovable(false);

    auto* btnOpen = new QPushButton("打开地图目录...", this);
    connect(btnOpen, &QPushButton::clicked, this, &MainWindow::onOpenFolder);
    toolbar->addWidget(btnOpen);

    toolbar->addSeparator();
    toolbar->addWidget(new QLabel(" 服务器/世界: ", this));
    serverCombo_ = new QComboBox(this);
    serverCombo_->setMinimumWidth(190);
    connect(serverCombo_, &QComboBox::currentIndexChanged, this, &MainWindow::onServerChanged);
    toolbar->addWidget(serverCombo_);

    toolbar->addWidget(new QLabel(" 维度/图层: ", this));
    layerCombo_ = new QComboBox(this);
    layerCombo_->setMinimumWidth(220);
    connect(layerCombo_, &QComboBox::currentIndexChanged, this, &MainWindow::onLayerChanged);
    toolbar->addWidget(layerCombo_);

    toolbar->addSeparator();
    chkHeight_ = new QCheckBox("高度阴影", this);
    chkHeight_->setChecked(true);
    chkLight_ = new QCheckBox("光照效果", this);
    chkLight_->setChecked(true);
    chkOverlay_ = new QCheckBox("水体覆盖层", this);
    chkOverlay_->setChecked(true);
    connect(chkHeight_, &QCheckBox::toggled, this, &MainWindow::onRenderOptionsChanged);
    connect(chkLight_, &QCheckBox::toggled, this, &MainWindow::onRenderOptionsChanged);
    connect(chkOverlay_, &QCheckBox::toggled, this, &MainWindow::onRenderOptionsChanged);
    toolbar->addWidget(chkHeight_);
    toolbar->addWidget(chkLight_);
    toolbar->addWidget(chkOverlay_);

    toolbar->addSeparator();
    auto* btnReset = new QPushButton("重置视角", this);
    toolbar->addWidget(btnReset);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    setCentralWidget(splitter);

    auto* sideWidget = new QWidget(this);
    sideWidget->setMinimumWidth(290);
    sideWidget->setMaximumWidth(360);
    auto* sideLayout = new QVBoxLayout(sideWidget);
    sideLayout->setContentsMargins(10, 10, 10, 10);
    sideLayout->setSpacing(10);

    // 地图统计
    auto* statsGroup = new QGroupBox("地图统计信息", sideWidget);
    auto* statsLay = new QVBoxLayout(statsGroup);
    lblStats_ = new QLabel("尚未加载地图。", statsGroup);
    lblStats_->setWordWrap(true);
    statsLay->addWidget(lblStats_);
    sideLayout->addWidget(statsGroup);

    // 选区坐标
    auto* selGroup = new QGroupBox("导出区域 (按住 Shift+左键框选)", sideWidget);
    auto* selForm = new QFormLayout(selGroup);
    auto makeSpin = [selGroup]() {
        auto* s = new QSpinBox(selGroup);
        s->setRange(-30000000, 30000000);
        return s;
    };
    spinMinX_ = makeSpin();
    spinMinZ_ = makeSpin();
    spinMaxX_ = makeSpin();
    spinMaxZ_ = makeSpin();
    connect(spinMinX_, &QSpinBox::valueChanged, this, &MainWindow::onSelectionSpinChanged);
    connect(spinMinZ_, &QSpinBox::valueChanged, this, &MainWindow::onSelectionSpinChanged);
    connect(spinMaxX_, &QSpinBox::valueChanged, this, &MainWindow::onSelectionSpinChanged);
    connect(spinMaxZ_, &QSpinBox::valueChanged, this, &MainWindow::onSelectionSpinChanged);

    selForm->addRow("最小 X:", spinMinX_);
    selForm->addRow("最小 Z:", spinMinZ_);
    selForm->addRow("最大 X:", spinMaxX_);
    selForm->addRow("最大 Z:", spinMaxZ_);
    auto* btnFullSel = new QPushButton("全选当前地图", selGroup);
    connect(btnFullSel, &QPushButton::clicked, this, &MainWindow::onSelectFullMap);
    selForm->addRow(btnFullSel);
    sideLayout->addWidget(selGroup);

    // PNG 导出设置
    auto* expGroup = new QGroupBox("PNG 导出设置", sideWidget);
    auto* expForm = new QFormLayout(expGroup);

    exportModeCombo_ = new QComboBox(expGroup);
    exportModeCombo_->addItem("单张完整 PNG", "single");
    exportModeCombo_->addItem("多张分块 PNG (超大地图)", "tiled");

    exportScaleCombo_ = new QComboBox(expGroup);
    exportScaleCombo_->addItem("1x (1 方块 = 1 像素)", 1);
    exportScaleCombo_->addItem("4x (4x4 像素/方块)", 4);
    exportScaleCombo_->addItem("8x (8x8 像素/方块)", 8);
    exportScaleCombo_->addItem("16x (1:1 原版方块贴图)", 16);

    tileSizeCombo_ = new QComboBox(expGroup);
    tileSizeCombo_->addItem("1024 x 1024", 1024);
    tileSizeCombo_->addItem("2048 x 2048", 2048);
    tileSizeCombo_->addItem("4096 x 4096", 4096);
    tileSizeCombo_->setCurrentIndex(1);

    chkPreview_ = new QCheckBox("分块模式同时生成 preview.png", expGroup);
    chkPreview_->setChecked(true);
    chkAutoStitch_ = new QCheckBox("分块导出后自动流式拼接为整图", expGroup);
    chkAutoStitch_->setChecked(false);

    btnExport_ = new QPushButton("导出 PNG...", expGroup);
    btnStitch_ = new QPushButton("拼接已有分块...", expGroup);
    btnCancel_ = new QPushButton("取消操作", expGroup);
    btnCancel_->setEnabled(false);
    connect(btnExport_, &QPushButton::clicked, this, &MainWindow::onExportClicked);
    connect(btnStitch_, &QPushButton::clicked, this, &MainWindow::onStitchClicked);
    connect(btnCancel_, &QPushButton::clicked, this, &MainWindow::onCancelExport);

    progressBar_ = new QProgressBar(expGroup);
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);

    expForm->addRow("导出模式:", exportModeCombo_);
    expForm->addRow("绘制精度:", exportScaleCombo_);
    expForm->addRow("分块尺寸:", tileSizeCombo_);
    expForm->addRow(chkPreview_);
    expForm->addRow(chkAutoStitch_);

    auto* btnRow = new QHBoxLayout();
    btnRow->addWidget(btnExport_);
    btnRow->addWidget(btnStitch_);
    btnRow->addWidget(btnCancel_);
    expForm->addRow(btnRow);
    expForm->addRow(progressBar_);
    sideLayout->addWidget(expGroup);

    // 日志面板
    auto* logGroup = new QGroupBox("运行与错误日志", sideWidget);
    auto* logLay = new QVBoxLayout(logGroup);
    logEdit_ = new QPlainTextEdit(logGroup);
    logEdit_->setReadOnly(true);
    logEdit_->setMaximumBlockCount(500);
    logLay->addWidget(logEdit_);
    sideLayout->addWidget(logGroup, 1);

    // 地图画布
    canvas_ = new MapCanvasWidget(&cache_, this);
    connect(btnReset, &QPushButton::clicked, canvas_, &MapCanvasWidget::resetView);
    connect(canvas_, &MapCanvasWidget::logMessage, this, &MainWindow::appendLog);
    connect(canvas_, &MapCanvasWidget::cursorMoved, this, [this](int32_t bx, int32_t bz, int32_t rx, int32_t rz, double zoom) {
        lblCursor_->setText(QString("方块坐标: %1, %2  |  区域: %3, %4  |  缩放: %5%")
                                .arg(bx).arg(bz).arg(rx).arg(rz).arg(static_cast<int>(zoom * 100.0)));
    });
    connect(canvas_, &MapCanvasWidget::selectionChanged, this, [this](const ExportBounds& b) {
        spinMinX_->blockSignals(true);
        spinMinZ_->blockSignals(true);
        spinMaxX_->blockSignals(true);
        spinMaxZ_->blockSignals(true);
        spinMinX_->setValue(b.minBlockX);
        spinMinZ_->setValue(b.minBlockZ);
        spinMaxX_->setValue(b.maxBlockX);
        spinMaxZ_->setValue(b.maxBlockZ);
        spinMinX_->blockSignals(false);
        spinMinZ_->blockSignals(false);
        spinMaxX_->blockSignals(false);
        spinMaxZ_->blockSignals(false);
    });

    splitter->addWidget(sideWidget);
    splitter->addWidget(canvas_);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);

    lblCursor_ = new QLabel("就绪", this);
    statusBar()->addPermanentWidget(lblCursor_, 1);
}

void MainWindow::openDirectory(const std::filesystem::path& dir) {
    auto res = scanXaeroDirectory(dir);
    if (!res.ok) {
        appendLog(QString::fromStdString("扫描失败: " + res.error));
        QMessageBox::warning(this, "扫描失败", QString::fromStdString(res.error));
        return;
    }

    for (const auto& w : res.warnings) {
        appendLog(QString::fromStdString("警告: " + w));
    }

    allLayers_ = std::move(res.layers);
    appendLog(QString("已扫描 %1：发现 %2 个地图图层。")
                  .arg(QString::fromStdString(dir.string()))
                  .arg(allLayers_.size()));
    populateServers();
}

void MainWindow::populateServers() {
    serverCombo_->blockSignals(true);
    serverCombo_->clear();
    std::set<std::string> servers;
    for (const auto& l : allLayers_) {
        servers.insert(l.serverName);
    }
    for (const auto& s : servers) {
        serverCombo_->addItem(QString::fromStdString(s));
    }
    serverCombo_->blockSignals(false);
    if (serverCombo_->count() > 0) {
        onServerChanged(0);
    }
}

void MainWindow::populateLayersForServer(const QString& serverName) {
    layerCombo_->blockSignals(true);
    layerCombo_->clear();
    filteredLayerIndices_.clear();

    const std::string target = serverName.toStdString();
    int defaultIdx = 0;
    for (size_t i = 0; i < allLayers_.size(); ++i) {
        if (allLayers_[i].serverName == target) {
            filteredLayerIndices_.push_back(static_cast<int>(i));
            const QString label = QString("%1 / %2 (%3 个区域)")
                                      .arg(QString::fromStdString(allLayers_[i].dimensionName))
                                      .arg(QString::fromStdString(allLayers_[i].layerName))
                                      .arg(allLayers_[i].regions.size());
            layerCombo_->addItem(label);
            if (allLayers_[i].layerName == "mw$default" && defaultIdx == 0) {
                defaultIdx = layerCombo_->count() - 1;
            }
        }
    }
    layerCombo_->blockSignals(false);
    if (layerCombo_->count() > 0) {
        layerCombo_->setCurrentIndex(defaultIdx);
        onLayerChanged(defaultIdx);
    }
}

void MainWindow::onOpenFolder() {
    QString dir = QFileDialog::getExistingDirectory(this, "选择 Xaero's World Map 目录");
    if (!dir.isEmpty()) {
        openDirectory(std::filesystem::path(dir.toStdWString()));
    }
}

void MainWindow::onServerChanged(int idx) {
    if (idx < 0 || idx >= serverCombo_->count()) return;
    populateLayersForServer(serverCombo_->itemText(idx));
}

void MainWindow::onLayerChanged(int idx) {
    if (idx < 0 || idx >= static_cast<int>(filteredLayerIndices_.size())) {
        activeLayer_ = nullptr;
        canvas_->setLayer(nullptr);
        updateStats(nullptr);
        return;
    }
    activeLayer_ = &allLayers_[filteredLayerIndices_[static_cast<size_t>(idx)]];
    canvas_->setLayer(activeLayer_);
    updateStats(activeLayer_);
    onSelectFullMap();
}

void MainWindow::onRenderOptionsChanged() {
    RenderOptions opts;
    opts.enableHeightShading = chkHeight_->isChecked();
    opts.enableLighting = chkLight_->isChecked();
    opts.enableOverlays = chkOverlay_->isChecked();
    canvas_->setRenderOptions(opts);
}

void MainWindow::onSelectionSpinChanged() {
    ExportBounds b = currentSelectionBounds();
    canvas_->setSelectionBounds(b);
}

void MainWindow::onSelectFullMap() {
    if (!activeLayer_) return;
    ExportBounds b = boundsFromLayer(*activeLayer_);
    spinMinX_->blockSignals(true);
    spinMinZ_->blockSignals(true);
    spinMaxX_->blockSignals(true);
    spinMaxZ_->blockSignals(true);
    spinMinX_->setValue(b.minBlockX);
    spinMinZ_->setValue(b.minBlockZ);
    spinMaxX_->setValue(b.maxBlockX);
    spinMaxZ_->setValue(b.maxBlockZ);
    spinMinX_->blockSignals(false);
    spinMinZ_->blockSignals(false);
    spinMaxX_->blockSignals(false);
    spinMaxZ_->blockSignals(false);
    canvas_->setSelectionBounds(b);
}

ExportBounds MainWindow::currentSelectionBounds() const {
    int32_t x1 = spinMinX_->value();
    int32_t z1 = spinMinZ_->value();
    int32_t x2 = spinMaxX_->value();
    int32_t z2 = spinMaxZ_->value();
    return {
        std::min(x1, x2),
        std::min(z1, z2),
        std::max(x1, x2),
        std::max(z1, z2)
    };
}

void MainWindow::updateStats(const MapLayerInfo* layer) {
    if (!layer) {
        lblStats_->setText("尚未加载地图。");
        return;
    }
    const auto b = boundsFromLayer(*layer);
    lblStats_->setText(
        QString("区域数量: %1\n区域范围: X [%2..%3], Z [%4..%5]\n方块范围: X [%6..%7], Z [%8..%9]\n原始分辨率 (1x): %10 x %11 像素")
            .arg(layer->regions.size())
            .arg(layer->minRegionX)
            .arg(layer->maxRegionX)
            .arg(layer->minRegionZ)
            .arg(layer->maxRegionZ)
            .arg(b.minBlockX)
            .arg(b.maxBlockX)
            .arg(b.minBlockZ)
            .arg(b.maxBlockZ)
            .arg(b.width())
            .arg(b.height())
    );
}

void MainWindow::appendLog(const QString& msg) {
    logEdit_->appendPlainText(msg);
}

void MainWindow::onExportClicked() {
    if (!activeLayer_) {
        QMessageBox::information(this, "导出", "请先加载地图图层。");
        return;
    }

    const ExportBounds bounds = currentSelectionBounds();
    const QString mode = exportModeCombo_->currentData().toString();
    const int scale = exportScaleCombo_->currentData().toInt();
    const int64_t outW = bounds.width() * scale;
    const int64_t outH = bounds.height() * scale;

    std::filesystem::path targetPath;
    if (mode == "single") {
        if (outW > 32768 || outH > 32768) {
            QMessageBox::warning(
                this,
                "单张导出尺寸超出安全限制",
                QString("当前选区在 %1x 倍率下输出分辨率为 %2 x %3 像素，已超过单张 PNG 安全上限（32768 像素）。\n请切换为「多张分块 PNG」模式，或缩小选区范围。")
                    .arg(scale)
                    .arg(outW)
                    .arg(outH)
            );
            return;
        }
        QString file = QFileDialog::getSaveFileName(this, "保存无损 PNG", "output/map.png", "PNG 图片 (*.png)");
        if (file.isEmpty()) return;
        targetPath = std::filesystem::path(file.toStdWString());
    } else {
        QString dir = QFileDialog::getExistingDirectory(this, "选择分块 PNG 输出目录", "output");
        if (dir.isEmpty()) return;
        targetPath = std::filesystem::path(dir.toStdWString());
    }

    ExportOptions opts;
    opts.renderOptions.enableHeightShading = chkHeight_->isChecked();
    opts.renderOptions.enableLighting = chkLight_->isChecked();
    opts.renderOptions.enableOverlays = chkOverlay_->isChecked();
    opts.renderOptions.pixelsPerBlock = scale;
    opts.tileSize = tileSizeCombo_->currentData().toInt();
    opts.writePreview = chkPreview_->isChecked();

    const bool autoStitch = (mode == "tiled" && chkAutoStitch_->isChecked());
    std::filesystem::path autoStitchOut;
    if (autoStitch) {
        autoStitchOut = targetPath / "stitched_full.png";
    }

    cancelExport_.store(false);
    btnExport_->setEnabled(false);
    btnStitch_->setEnabled(false);
    btnCancel_->setEnabled(true);
    progressBar_->setValue(0);

    const MapLayerInfo layerCopy = *activeLayer_;
    exportWatcher_ = new QFutureWatcher<ExportResult>(this);
    connect(exportWatcher_, &QFutureWatcher<ExportResult>::finished, this, [this]() {
        ExportResult res = exportWatcher_->result();
        exportWatcher_->deleteLater();
        exportWatcher_ = nullptr;

        btnExport_->setEnabled(true);
        btnStitch_->setEnabled(true);
        btnCancel_->setEnabled(false);

        for (const auto& w : res.warnings) {
            appendLog(QString::fromStdString("警告: " + w));
        }
        if (res.ok) {
            progressBar_->setValue(100);
            appendLog(QString("导出完成：共写入 %1 个文件，处理 %2 个区域。")
                          .arg(res.tilesWritten)
                          .arg(res.regionsProcessed));
            QMessageBox::information(this, "导出完成", "PNG 导出已成功完成。");
        } else {
            appendLog(QString::fromStdString("导出失败: " + res.error));
            QMessageBox::warning(this, "导出失败", QString::fromStdString(res.error));
        }
    });

    auto progressCb = [this](int done, int total, const std::string& msg) {
        int pct = (total > 0) ? (done * 100 / total) : 0;
        QString qmsg = QString::fromStdString(msg);
        QMetaObject::invokeMethod(this, [this, pct, qmsg]() {
            progressBar_->setValue(pct);
            statusBar()->showMessage(qmsg, 3000);
        }, Qt::QueuedConnection);
    };

    exportWatcher_->setFuture(QtConcurrent::run([this, layerCopy, bounds, targetPath, mode, opts, autoStitch, autoStitchOut, progressCb]() {
        if (mode == "single") {
            return exportSinglePng(layerCopy, bounds, targetPath, cache_, opts, progressCb, &cancelExport_);
        }
        auto res = exportTiledPng(layerCopy, bounds, targetPath, cache_, opts, progressCb, &cancelExport_);
        if (res.ok && autoStitch) {
            auto sres = stitchTiledPng(targetPath, autoStitchOut, progressCb, &cancelExport_);
            res.warnings.insert(res.warnings.end(), sres.warnings.begin(), sres.warnings.end());
            if (!sres.ok) {
                res.ok = false;
                res.error = sres.error;
            } else {
                res.tilesWritten += 1;
            }
        }
        return res;
    }));
}

void MainWindow::onStitchClicked() {
    if (exportWatcher_ && exportWatcher_->isRunning()) {
        QMessageBox::information(this, "提示", "当前有导出或拼接任务正在运行。");
        return;
    }

    QString dir = QFileDialog::getExistingDirectory(this, "选择包含 tiles_meta.json 的分块目录", "output");
    if (dir.isEmpty()) return;
    std::filesystem::path tiledDir(dir.toStdWString());
    if (!std::filesystem::exists(tiledDir / "tiles_meta.json")) {
        QMessageBox::warning(this, "目录无效", "所选目录中未找到 tiles_meta.json。");
        return;
    }

    QString outFile = QFileDialog::getSaveFileName(
        this,
        "保存流式拼接后的整图 PNG",
        QString::fromStdWString((tiledDir / "stitched_full.png").wstring()),
        "PNG 图片 (*.png)"
    );
    if (outFile.isEmpty()) return;
    std::filesystem::path outputPng(outFile.toStdWString());

    cancelExport_.store(false);
    btnExport_->setEnabled(false);
    btnStitch_->setEnabled(false);
    btnCancel_->setEnabled(true);
    progressBar_->setValue(0);
    appendLog(QString("开始流式拼接：%1 -> %2")
                  .arg(QString::fromStdString(tiledDir.string()))
                  .arg(QString::fromStdString(outputPng.string())));

    exportWatcher_ = new QFutureWatcher<ExportResult>(this);
    connect(exportWatcher_, &QFutureWatcher<ExportResult>::finished, this, [this, outputPng]() {
        ExportResult res = exportWatcher_->result();
        exportWatcher_->deleteLater();
        exportWatcher_ = nullptr;

        btnExport_->setEnabled(true);
        btnStitch_->setEnabled(true);
        btnCancel_->setEnabled(false);

        for (const auto& w : res.warnings) {
            appendLog(QString::fromStdString("警告: " + w));
        }
        if (res.ok) {
            progressBar_->setValue(100);
            appendLog(QString("拼接完成：已合并 %1 个分块 -> %2")
                          .arg(res.tilesWritten)
                          .arg(QString::fromStdString(outputPng.string())));
            QMessageBox::information(this, "拼接完成", "分块地图已流式拼接完成。");
        } else {
            appendLog(QString::fromStdString("拼接失败: " + res.error));
            QMessageBox::warning(this, "拼接失败", QString::fromStdString(res.error));
        }
    });

    auto progressCb = [this](int done, int total, const std::string& msg) {
        int pct = (total > 0) ? (done * 100 / total) : 0;
        QString qmsg = QString::fromStdString(msg);
        QMetaObject::invokeMethod(this, [this, pct, qmsg]() {
            progressBar_->setValue(pct);
            statusBar()->showMessage(qmsg, 3000);
        }, Qt::QueuedConnection);
    };

    exportWatcher_->setFuture(QtConcurrent::run([this, tiledDir, outputPng, progressCb]() {
        return stitchTiledPng(tiledDir, outputPng, progressCb, &cancelExport_);
    }));
}

void MainWindow::onCancelExport() {
    cancelExport_.store(true);
    appendLog("正在取消导出...");
}

} // namespace xaero_viewer
