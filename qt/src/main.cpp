#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("Linamp"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QCoreApplication::setOrganizationName(QStringLiteral("Linamp"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Linamp cross-platform audio player"));
    parser.addHelpOption();
    parser.addVersionOption();
    parser.addPositionalArgument(
        QStringLiteral("sources"),
        QStringLiteral("Audio files, folders or HTTP(S) stream URLs to open."),
        QStringLiteral("[source ...]"));
    parser.process(app);

    MainWindow window;
    window.show();
    window.openArguments(parser.positionalArguments());

    return app.exec();
}
