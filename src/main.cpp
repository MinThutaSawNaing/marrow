#include "MainWindow.h"

#include <QApplication>
#include <QFont>

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("Marrow"));
    app.setOrganizationName(QStringLiteral("Marrow"));
    app.setApplicationVersion(QStringLiteral("2.0.0"));

    QFont defaultFont(QStringLiteral("Segoe UI"), 9);
    defaultFont.setStyleStrategy(QFont::PreferAntialias);
    app.setFont(defaultFont);

    MainWindow window;
    window.show();
    return app.exec();
}
