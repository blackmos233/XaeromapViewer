#include "main_window.hpp"

#include <QApplication>
#include <QFont>
#include <QStyleFactory>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName("Xaero 离线地图浏览器");
    app.setStyle(QStyleFactory::create("Fusion"));

    QFont f = app.font();
    f.setPointSize(10); // >= 12px on Windows 96 DPI
    app.setFont(f);

    QPalette pal;
    pal.setColor(QPalette::Window, QColor(30, 32, 37));
    pal.setColor(QPalette::WindowText, QColor(225, 228, 234));
    pal.setColor(QPalette::Base, QColor(22, 24, 28));
    pal.setColor(QPalette::AlternateBase, QColor(36, 39, 45));
    pal.setColor(QPalette::Text, QColor(225, 228, 234));
    pal.setColor(QPalette::Button, QColor(45, 49, 58));
    pal.setColor(QPalette::ButtonText, QColor(225, 228, 234));
    pal.setColor(QPalette::Highlight, QColor(59, 130, 246));
    pal.setColor(QPalette::HighlightedText, Qt::white);
    app.setPalette(pal);

    xaero_viewer::MainWindow win;
    win.show();
    return app.exec();
}
