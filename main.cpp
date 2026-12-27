#include "HTML-Viewer.h"

#include <QApplication>
#include <QStringList>

int main(int argc, char *argv[]) {
    QApplication::setAttribute(Qt::AA_ShareOpenGLContexts, true);
    QApplication app(argc, argv);
    app.setApplicationName("HTML 查看器");

    QString mode = parseMode(argc, argv);

    prepareQtEnv();
    prepareChromium(mode);

    QStringList initialFiles;
    for (int i = 1; i < argc; ++i) {
        QString arg = QString::fromLocal8Bit(argv[i]);
        if (!arg.startsWith("-")) {
            initialFiles.append(arg);
        }
    }

    HtmlViewer viewer(mode, initialFiles);
    viewer.show();
    return app.exec();
}
