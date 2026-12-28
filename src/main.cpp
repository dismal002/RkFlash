#include <QApplication>
#include <QPalette>
#include <QFont>
#include <QFontDatabase>
#include <QStyleFactory>

#include "mainwindow.h"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("FactoryTool");
    app.setOrganizationName("FactoryTool");

    // Classic Windows-like palette on top of the Fusion style.
    if (QStyleFactory::keys().contains("Fusion"))
        app.setStyle("Fusion");
    QPalette pal = app.palette();
    pal.setColor(QPalette::Window, QColor(240, 240, 240));
    pal.setColor(QPalette::Button, QColor(240, 240, 240));
    pal.setColor(QPalette::Base, QColor(255, 255, 255));
    pal.setColor(QPalette::Text, QColor(0, 0, 0));
    pal.setColor(QPalette::WindowText, QColor(0, 0, 0));
    pal.setColor(QPalette::ButtonText, QColor(0, 0, 0));
    for (int group = 0; group < 2; ++group) {
        QPalette::ColorGroup cg = group == 0 ? QPalette::Active : QPalette::Inactive;
        pal.setColor(cg, QPalette::Highlight, QColor(42, 127, 212));
        pal.setColor(cg, QPalette::HighlightedText, QColor(255, 255, 255));
    }
    app.setPalette(pal);

    QFont font("MS Sans Serif");
    if (!QFontDatabase().families().contains("MS Sans Serif")) {
        if (QFontDatabase().families().contains("Tahoma"))
            font = QFont("Tahoma", 8);
        else
            font = QFont("DejaVu Sans", 8);
    } else {
        font.setPointSize(8);
    }
    app.setFont(font);

    MainWindow w;
    w.show();
    return app.exec();
}
