#include "main_window.hpp"

#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QScrollArea>
#include <QSplitter>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <set>

namespace xaero_viewer {

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    setMinimumSize(960, 660);
    resize(1280, 820);
    setupUi();
    retranslateUi();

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

QString MainWindow::trText(const char* zh, const char* en) const {
    return isEnglish_ ? QString::fromUtf8(en) : QString::fromUtf8(zh);
}

void MainWindow::setupUi() {
    // Row 1 toolbar: Folder, World, Dimension/Layer, Language
    auto* navToolbar = addToolBar("Navigation");
    navToolbar->setMovable(false);

    btnOpen_ = new QPushButton(this);
    connect(btnOpen_, &QPushButton::clicked, this, &MainWindow::onOpenFolder);
    navToolbar->addWidget(btnOpen_);

    navToolbar->addSeparator();
    lblWorld_ = new QLabel(this);
    navToolbar->addWidget(lblWorld_);
    serverCombo_ = new QComboBox(this);
    serverCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    serverCombo_->setMinimumContentsLength(16);
    serverCombo_->setMinimumWidth(150);
    connect(serverCombo_, &QComboBox::currentIndexChanged, this, &MainWindow::onServerChanged);
    navToolbar->addWidget(serverCombo_);

    lblLayer_ = new QLabel(this);
    navToolbar->addWidget(lblLayer_);
    layerCombo_ = new QComboBox(this);
    layerCombo_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    layerCombo_->setMinimumContentsLength(20);
    layerCombo_->setMinimumWidth(180);
    connect(layerCombo_, &QComboBox::currentIndexChanged, this, &MainWindow::onLayerChanged);
    navToolbar->addWidget(layerCombo_);

    navToolbar->addSeparator();
    lblLang_ = new QLabel(this);
    navToolbar->addWidget(lblLang_);
    langCombo_ = new QComboBox(this);
    langCombo_->addItem("简体中文", false);
    langCombo_->addItem("English", true);
    connect(langCombo_, &QComboBox::currentIndexChanged, this, &MainWindow::onLanguageChanged);
    navToolbar->addWidget(langCombo_);

    // Row 2 toolbar: Render options & Reset View
    addToolBarBreak(Qt::TopToolBarArea);
    auto* renderToolbar = addToolBar("Render");
    renderToolbar->setMovable(false);

    chkHeight_ = new QCheckBox(this);
    chkHeight_->setChecked(true);
    chkLight_ = new QCheckBox(this);
    chkLight_->setChecked(true);
    chkOverlay_ = new QCheckBox(this);
    chkOverlay_->setChecked(true);
    chkShowCaves_ = new QCheckBox(this);
    chkShowCaves_->setChecked(false);
    connect(chkHeight_, &QCheckBox::toggled, this, &MainWindow::onRenderOptionsChanged);
    connect(chkLight_, &QCheckBox::toggled, this, &MainWindow::onRenderOptionsChanged);
    connect(chkOverlay_, &QCheckBox::toggled, this, &MainWindow::onRenderOptionsChanged);
    connect(chkShowCaves_, &QCheckBox::toggled, this, [this]() {
        if (serverCombo_->count() > 0) {
            populateLayersForServer(serverCombo_->currentText());
        }
    });
    renderToolbar->addWidget(chkHeight_);
    renderToolbar->addWidget(chkLight_);
    renderToolbar->addWidget(chkOverlay_);
    renderToolbar->addWidget(chkShowCaves_);

    renderToolbar->addSeparator();
    btnReset_ = new QPushButton(this);
    renderToolbar->addWidget(btnReset_);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    setCentralWidget(splitter);

    auto* sideScroll = new QScrollArea(this);
    sideScroll->setWidgetResizable(true);
    sideScroll->setFrameShape(QFrame::NoFrame);
    sideScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    sideScroll->setMinimumWidth(330);
    sideScroll->setMaximumWidth(400);

    auto* sideWidget = new QWidget(sideScroll);
    sideWidget->setMinimumWidth(310);
    auto* sideLayout = new QVBoxLayout(sideWidget);
    sideLayout->setContentsMargins(10, 10, 10, 10);
    sideLayout->setSpacing(10);
    sideScroll->setWidget(sideWidget);

    // 地图统计
    statsGroup_ = new QGroupBox(sideWidget);
    auto* statsLay = new QVBoxLayout(statsGroup_);
    lblStats_ = new QLabel(statsGroup_);
    lblStats_->setWordWrap(true);
    statsLay->addWidget(lblStats_);
    sideLayout->addWidget(statsGroup_);

    // 选区坐标
    selGroup_ = new QGroupBox(sideWidget);
    auto* selForm = new QFormLayout(selGroup_);
    auto makeSpin = [this]() {
        auto* s = new QSpinBox(selGroup_);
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

    lblMinX_ = new QLabel(selGroup_);
    lblMinZ_ = new QLabel(selGroup_);
    lblMaxX_ = new QLabel(selGroup_);
    lblMaxZ_ = new QLabel(selGroup_);
    selForm->addRow(lblMinX_, spinMinX_);
    selForm->addRow(lblMinZ_, spinMinZ_);
    selForm->addRow(lblMaxX_, spinMaxX_);
    selForm->addRow(lblMaxZ_, spinMaxZ_);
    btnFullSel_ = new QPushButton(selGroup_);
    connect(btnFullSel_, &QPushButton::clicked, this, &MainWindow::onSelectFullMap);
    selForm->addRow(btnFullSel_);
    sideLayout->addWidget(selGroup_);

    // PNG 导出设置
    expGroup_ = new QGroupBox(sideWidget);
    auto* expForm = new QFormLayout(expGroup_);

    lblMode_ = new QLabel(expGroup_);
    exportModeCombo_ = new QComboBox(expGroup_);
    exportModeCombo_->addItem("", "single");
    exportModeCombo_->addItem("", "tiled");

    lblScale_ = new QLabel(expGroup_);
    exportScaleCombo_ = new QComboBox(expGroup_);
    exportScaleCombo_->addItem("", 1);
    exportScaleCombo_->addItem("", 4);
    exportScaleCombo_->addItem("", 8);
    exportScaleCombo_->addItem("", 16);

    lblTileSize_ = new QLabel(expGroup_);
    tileSizeCombo_ = new QComboBox(expGroup_);
    tileSizeCombo_->addItem("1024 x 1024", 1024);
    tileSizeCombo_->addItem("2048 x 2048", 2048);
    tileSizeCombo_->addItem("4096 x 4096", 4096);
    tileSizeCombo_->setCurrentIndex(1);

    chkPreview_ = new QCheckBox(expGroup_);
    chkPreview_->setChecked(true);
    chkAutoStitch_ = new QCheckBox(expGroup_);
    chkAutoStitch_->setChecked(false);

    btnExport_ = new QPushButton(expGroup_);
    btnStitch_ = new QPushButton(expGroup_);
    btnCancel_ = new QPushButton(expGroup_);
    btnCancel_->setEnabled(false);
    connect(btnExport_, &QPushButton::clicked, this, &MainWindow::onExportClicked);
    connect(btnStitch_, &QPushButton::clicked, this, &MainWindow::onStitchClicked);
    connect(btnCancel_, &QPushButton::clicked, this, &MainWindow::onCancelExport);

    progressBar_ = new QProgressBar(expGroup_);
    progressBar_->setRange(0, 100);
    progressBar_->setValue(0);

    expForm->addRow(lblMode_, exportModeCombo_);
    expForm->addRow(lblScale_, exportScaleCombo_);
    expForm->addRow(lblTileSize_, tileSizeCombo_);
    expForm->addRow(chkPreview_);
    expForm->addRow(chkAutoStitch_);

    auto* btnRow = new QHBoxLayout();
    btnRow->addWidget(btnExport_);
    btnRow->addWidget(btnStitch_);
    expForm->addRow(btnRow);
    expForm->addRow(btnCancel_);
    expForm->addRow(progressBar_);
    sideLayout->addWidget(expGroup_);

    // 日志面板
    logGroup_ = new QGroupBox(sideWidget);
    auto* logLay = new QVBoxLayout(logGroup_);
    logEdit_ = new QPlainTextEdit(logGroup_);
    logEdit_->setReadOnly(true);
    logEdit_->setMaximumBlockCount(500);
    logLay->addWidget(logEdit_);
    sideLayout->addWidget(logGroup_, 1);

    // 地图画布
    canvas_ = new MapCanvasWidget(&cache_, this);
    connect(btnReset_, &QPushButton::clicked, canvas_, &MapCanvasWidget::resetView);
    connect(canvas_, &MapCanvasWidget::logMessage, this, &MainWindow::appendLog);
    connect(canvas_, &MapCanvasWidget::cursorMoved, this, [this](int32_t bx, int32_t bz, int32_t rx, int32_t rz, double zoom) {
        if (isEnglish_) {
            lblCursor_->setText(QString("Block: %1, %2  |  Region: %3, %4  |  Zoom: %5%")
                                    .arg(bx).arg(bz).arg(rx).arg(rz).arg(static_cast<int>(zoom * 100.0)));
        } else {
            lblCursor_->setText(QString("方块坐标: %1, %2  |  区域: %3, %4  |  缩放: %5%")
                                    .arg(bx).arg(bz).arg(rx).arg(rz).arg(static_cast<int>(zoom * 100.0)));
        }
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

    splitter->addWidget(sideScroll);
    splitter->addWidget(canvas_);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);

    lblCursor_ = new QLabel(this);
    statusBar()->addPermanentWidget(lblCursor_, 1);
}

void MainWindow::retranslateUi() {
    setWindowTitle(trText("Xaero 离线地图浏览器", "XaeromapViewer"));
    btnOpen_->setText(trText("打开地图目录...", "Open Map Folder..."));
    lblWorld_->setText(trText(" 服务器/世界: ", " World: "));
    lblLayer_->setText(trText(" 维度/图层: ", " Dimension / Layer: "));
    chkHeight_->setText(trText("高度阴影", "Height Shading"));
    chkLight_->setText(trText("光照效果", "Lighting"));
    chkOverlay_->setText(trText("水体覆盖层", "Overlays"));
    chkShowCaves_->setText(trText("显示洞穴图层", "Show Cave Layers"));
    btnReset_->setText(trText("重置视角", "Reset View"));
    lblLang_->setText(trText(" 语言: ", " Language: "));

    statsGroup_->setTitle(trText("地图统计信息", "Map Statistics"));
    selGroup_->setTitle(trText("导出区域 (按住 Shift+左键框选)", "Selection Bounds (Shift+Drag on map)"));
    lblMinX_->setText(trText("最小 X:", "Min X:"));
    lblMinZ_->setText(trText("最小 Z:", "Min Z:"));
    lblMaxX_->setText(trText("最大 X:", "Max X:"));
    lblMaxZ_->setText(trText("最大 Z:", "Max Z:"));
    btnFullSel_->setText(trText("全选当前地图", "Select Full Map"));

    expGroup_->setTitle(trText("PNG 导出设置", "PNG Export"));
    lblMode_->setText(trText("导出模式:", "Mode:"));
    lblScale_->setText(trText("绘制精度:", "Scale:"));
    lblTileSize_->setText(trText("分块尺寸:", "Tile Size:"));

    exportModeCombo_->setItemText(0, trText("单张完整 PNG", "Single Full-Res PNG"));
    exportModeCombo_->setItemText(1, trText("多张分块 PNG (超大地图)", "Tiled PNGs (Large Maps)"));

    exportScaleCombo_->setItemText(0, trText("1x (1 方块 = 1 像素)", "1x (1 px / block)"));
    exportScaleCombo_->setItemText(1, trText("4x (4x4 像素/方块)", "4x (4x4 px / block)"));
    exportScaleCombo_->setItemText(2, trText("8x (8x8 像素/方块)", "8x (8x8 px / block)"));
    exportScaleCombo_->setItemText(3, trText("16x (1:1 原版方块贴图)", "16x (1:1 Block Textures)"));

    chkPreview_->setText(trText("分块模式同时生成 preview.png", "Generate preview.png (Tiled)"));
    chkAutoStitch_->setText(trText("分块导出后自动流式拼接为整图", "Auto-stitch tiled PNGs after export"));
    btnExport_->setText(trText("导出 PNG...", "Export PNG..."));
    btnStitch_->setText(trText("拼接已有分块...", "Stitch Tiles..."));
    btnCancel_->setText(trText("取消操作", "Cancel"));

    logGroup_->setTitle(trText("运行与错误日志", "Log"));
    if (lblCursor_->text().isEmpty() || lblCursor_->text() == "就绪" || lblCursor_->text() == "Ready") {
        lblCursor_->setText(trText("就绪", "Ready"));
    }

    canvas_->setEnglish(isEnglish_);
    updateStats(activeLayer_);
    if (serverCombo_->count() > 0) {
        const int curIdx = layerCombo_->currentIndex();
        populateLayersForServer(serverCombo_->currentText());
        if (curIdx >= 0 && curIdx < layerCombo_->count()) {
            layerCombo_->blockSignals(true);
            layerCombo_->setCurrentIndex(curIdx);
            layerCombo_->blockSignals(false);
        }
    }
}

void MainWindow::onLanguageChanged(int idx) {
    if (idx < 0 || idx >= langCombo_->count()) return;
    isEnglish_ = langCombo_->itemData(idx).toBool();
    retranslateUi();
}

void MainWindow::openDirectory(const std::filesystem::path& dir) {
    auto res = scanXaeroDirectory(dir);
    if (!res.ok) {
        if (res.error == "XAERO_ROOT_SELECTED") {
            const QString msg = trText(
                "检测到您选择的是 xaero（或 minimap）根目录。\n请重新选择其中的 world-map 子目录（或具体的服务器/维度文件夹）。",
                "You selected the 'xaero' (or 'minimap') root folder.\nPlease re-select the 'world-map' subfolder (or a specific server/dimension folder)."
            );
            appendLog(msg);
            QMessageBox::warning(this, trText("请重新选择目录", "Please Re-select Folder"), msg);
            return;
        }
        appendLog(trText("扫描失败: ", "Scan failed: ") + QString::fromStdString(res.error));
        QMessageBox::warning(this, trText("扫描失败", "Scan Failed"), QString::fromStdString(res.error));
        return;
    }

    for (const auto& w : res.warnings) {
        appendLog(trText("警告: ", "Warning: ") + QString::fromStdString(w));
    }

    allLayers_ = std::move(res.layers);
    appendLog((isEnglish_ ? QString("Scanned %1: found %2 layer(s).")
                          : QString("已扫描 %1：发现 %2 个地图图层。"))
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

    const bool showCaves = chkShowCaves_ && chkShowCaves_->isChecked();
    const std::string target = serverName.toStdString();
    int defaultIdx = 0;
    for (size_t i = 0; i < allLayers_.size(); ++i) {
        if (allLayers_[i].serverName == target) {
            if (!showCaves && allLayers_[i].isCaveLayer) {
                continue;
            }
            filteredLayerIndices_.push_back(static_cast<int>(i));
            QString dimLabel = QString::fromStdString(allLayers_[i].dimensionName);
            if (dimLabel == "null") {
                dimLabel = trText("null (主世界)", "null (Overworld)");
            }
            const QString label = QString(isEnglish_ ? "%1 / %2 (%3 regions)" : "%1 / %2 (%3 个区域)")
                                      .arg(dimLabel)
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
    } else {
        onLayerChanged(-1);
    }
}

void MainWindow::onOpenFolder() {
    QString dir = QFileDialog::getExistingDirectory(
        this,
        trText("选择 Xaero's World Map 目录", "Select Xaero's World Map Folder")
    );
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
        lblStats_->setText(trText("尚未加载地图。", "No map loaded."));
        return;
    }
    const auto b = boundsFromLayer(*layer);
    const QString fmt = isEnglish_
        ? QString("Regions: %1\nRegion Range: X [%2..%3], Z [%4..%5]\nWorld Range: X [%6..%7], Z [%8..%9]\nBase Resolution (1x): %10 x %11 px")
        : QString("区域数量: %1\n区域范围: X [%2..%3], Z [%4..%5]\n方块范围: X [%6..%7], Z [%8..%9]\n原始分辨率 (1x): %10 x %11 像素");
    lblStats_->setText(
        fmt.arg(layer->regions.size())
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
        QMessageBox::information(this, trText("导出", "Export"), trText("请先加载地图图层。", "Please load a map layer first."));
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
                trText("单张导出尺寸超出安全限制", "Area Too Large for Single PNG"),
                (isEnglish_
                     ? QString("Selected area (%2 x %3 px at %1x) exceeds the 32768 px single-PNG limit. Please use Tiled PNG mode or smaller bounds.")
                     : QString("当前选区在 %1x 倍率下输出分辨率为 %2 x %3 像素，已超过单张 PNG 安全上限（32768 像素）。\n请切换为「多张分块 PNG」模式，或缩小选区范围。"))
                    .arg(scale)
                    .arg(outW)
                    .arg(outH)
            );
            return;
        }
        QString file = QFileDialog::getSaveFileName(
            this,
            trText("保存无损 PNG", "Save Lossless PNG"),
            "output/map.png",
            trText("PNG 图片 (*.png)", "PNG Images (*.png)")
        );
        if (file.isEmpty()) return;
        targetPath = std::filesystem::path(file.toStdWString());
    } else {
        QString dir = QFileDialog::getExistingDirectory(
            this,
            trText("选择分块 PNG 输出目录", "Select Output Directory for Tiled PNGs"),
            "output"
        );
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
            appendLog(trText("警告: ", "Warning: ") + QString::fromStdString(w));
        }
        if (res.ok) {
            progressBar_->setValue(100);
            appendLog((isEnglish_
                           ? QString("Export finished: %1 file(s) written, %2 region(s) processed.")
                           : QString("导出完成：共写入 %1 个文件，处理 %2 个区域。"))
                          .arg(res.tilesWritten)
                          .arg(res.regionsProcessed));
            QMessageBox::information(this, trText("导出完成", "Export Complete"), trText("PNG 导出已成功完成。", "PNG export completed successfully."));
        } else {
            appendLog(trText("导出失败: ", "Export failed: ") + QString::fromStdString(res.error));
            QMessageBox::warning(this, trText("导出失败", "Export Failed"), QString::fromStdString(res.error));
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
        QMessageBox::information(this, trText("提示", "Notice"), trText("当前有导出或拼接任务正在运行。", "An export or stitch task is currently running."));
        return;
    }

    QString dir = QFileDialog::getExistingDirectory(
        this,
        trText("选择包含 tiles_meta.json 的分块目录", "Select Tiled Directory Containing tiles_meta.json"),
        "output"
    );
    if (dir.isEmpty()) return;
    std::filesystem::path tiledDir(dir.toStdWString());
    if (!std::filesystem::exists(tiledDir / "tiles_meta.json")) {
        QMessageBox::warning(this, trText("目录无效", "Invalid Directory"), trText("所选目录中未找到 tiles_meta.json。", "tiles_meta.json was not found in the selected directory."));
        return;
    }

    QString outFile = QFileDialog::getSaveFileName(
        this,
        trText("保存流式拼接后的整图 PNG", "Save Stitched Full PNG"),
        QString::fromStdWString((tiledDir / "stitched_full.png").wstring()),
        trText("PNG 图片 (*.png)", "PNG Images (*.png)")
    );
    if (outFile.isEmpty()) return;
    std::filesystem::path outputPng(outFile.toStdWString());

    cancelExport_.store(false);
    btnExport_->setEnabled(false);
    btnStitch_->setEnabled(false);
    btnCancel_->setEnabled(true);
    progressBar_->setValue(0);
    appendLog((isEnglish_ ? QString("Stitching %1 -> %2") : QString("开始流式拼接：%1 -> %2"))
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
            appendLog(trText("警告: ", "Warning: ") + QString::fromStdString(w));
        }
        if (res.ok) {
            progressBar_->setValue(100);
            appendLog((isEnglish_ ? QString("Stitch complete: merged %1 tile(s) -> %2")
                                  : QString("拼接完成：已合并 %1 个分块 -> %2"))
                          .arg(res.tilesWritten)
                          .arg(QString::fromStdString(outputPng.string())));
            QMessageBox::information(this, trText("拼接完成", "Stitch Complete"), trText("分块地图已流式拼接完成。", "Tiled map stitching completed successfully."));
        } else {
            appendLog(trText("拼接失败: ", "Stitch failed: ") + QString::fromStdString(res.error));
            QMessageBox::warning(this, trText("拼接失败", "Stitch Failed"), QString::fromStdString(res.error));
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
    appendLog(trText("正在取消操作...", "Cancelling..."));
}

} // namespace xaero_viewer
