#include "HTML-Viewer.h"

#include <QApplication>
#include <QFileDialog>
#include <QKeySequence>
#include <QMessageBox>
#include <QStatusBar>
#include <QToolBar>
#include <QMenuBar>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QUrl>
#include <QProcessEnvironment>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QStandardPaths>
#include <QWebEngineProfile>
#include <QWebEnginePage>
#include <QFileDialog>
#include <QInputDialog>
#include <QMap>
#include <QStringList>
#include <QListWidget>
#include <QDialog>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QLabel>
#include <QPixmap>
#include <QScreen>
#include <QGuiApplication>
#include <QTabBar>
#include <QToolButton>
#include <QCloseEvent>
#include <QMenu>
#include <QContextMenuEvent>
#include <QSettings>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFile>
#include <QTextStream>
#include <QDateTime>

#include <unistd.h>
#include <cstdlib>
#include <set>
#include <vector>
#include <string>
#include <sstream>
#include <algorithm>

QString parseMode(int &argc, char *argv[]) {
    QString mode = QProcessEnvironment::systemEnvironment().value("HTML_VIEWER_MODE", "compat");
    if (mode.isEmpty()) mode = "compat";

    int writeIdx = 1;
    for (int i = 1; i < argc; ++i) {
        QString arg = QString::fromLocal8Bit(argv[i]);
        if (arg.startsWith("--mode=")) {
            mode = arg.mid(7).trimmed().toLower();
        } else {
            argv[writeIdx++] = argv[i];
        }
    }
    argc = writeIdx;
    return mode;
}

void prepareQtEnv() {
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (env.value("QT_AUTO_SCREEN_SCALE_FACTOR").isEmpty())
        qputenv("QT_AUTO_SCREEN_SCALE_FACTOR", "0");
    if (env.value("QT_SCALE_FACTOR").isEmpty())
        qputenv("QT_SCALE_FACTOR", "1");
    if (env.value("QT_ENABLE_HIGHDPI_SCALING").isEmpty())
        qputenv("QT_ENABLE_HIGHDPI_SCALING", "0");
    if (env.value("QT_QPA_PLATFORMTHEME").isEmpty())
        qputenv("QT_QPA_PLATFORMTHEME", "");

#ifdef Q_OS_LINUX
    bool isRoot = (geteuid() == 0);
    if (isRoot || env.value("HTML_VIEWER_NO_SANDBOX") == "1")
        qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
#endif
}

void prepareChromium(const QString &mode) {
    std::vector<std::string> flags = {
        "--disable-translate",
        "--disable-sync",
        "--disable-default-apps",
        "--disable-component-update",
        "--disable-extensions",
        "--disable-notifications",
        "--disable-crash-reporter",
        "--disable-breakpad",
        "--no-first-run",
        "--no-default-browser-check",
        "--disable-background-networking",
        "--disable-background-timer-throttling",
        "--disable-renderer-backgrounding",
        "--disable-backgrounding-occluded-windows",
        "--disable-ipc-flooding-protection",
        "--disable-dev-shm-usage",
        "--disk-cache-size=52428800",
        "--renderer-process-limit=1",
        "--process-per-site",
    };

    if (mode == "lowmem") {
        flags.push_back("--enable-low-end-device-mode");
        flags.push_back("--js-flags=--max-old-space-size=128");
        flags.push_back("--disable-gpu");
        flags.push_back("--disable-gpu-compositing");
        flags.push_back("--disable-gpu-rasterization");
        flags.push_back("--disable-accelerated-2d-canvas");
        flags.push_back("--disable-accelerated-video-decode");
    } else if (mode == "gpu") {
        flags.push_back("--enable-gpu-rasterization");
        flags.push_back("--enable-zero-copy");
    } else {
        // 普通模式：不添加低端设备标志，让 Chromium 使用普通浏览器默认设置
    }

    QString userFlags = QProcessEnvironment::systemEnvironment().value("HTML_VIEWER_CHROMIUM_FLAGS", "").trimmed();
    if (!userFlags.isEmpty()) {
        QStringList parts = userFlags.split(' ', Qt::SkipEmptyParts);
        for (const QString &p : parts)
            flags.push_back(p.toStdString());
    }

    std::set<std::string> seen;
    std::vector<std::string> finalFlags;
    for (const auto &f : flags) {
        if (seen.insert(f).second)
            finalFlags.push_back(f);
    }

    std::ostringstream oss;
    for (size_t i = 0; i < finalFlags.size(); ++i) {
        if (i) oss << ' ';
        oss << finalFlags[i];
    }
    qputenv("QTWEBENGINE_CHROMIUM_FLAGS", QString::fromStdString(oss.str()).toUtf8());
}

HtmlViewer::HtmlViewer(const QString &modeParam, const QStringList &initialFiles, QWidget *parent)
    : QMainWindow(parent), mode(modeParam), currentDir(QDir::homePath()),
      tabs(nullptr), zoomTimer(nullptr), zoomTarget(1.0), settings(nullptr),
      reloadTimer(nullptr),
      saveSessionOnClose(true), statusPathLabel(nullptr) {
    setWindowTitle("HTML 查看器 v0.1");
    resize(1024, 700);

    settings = new QSettings("HTML-Viewer", "HTML-Viewer", this);
    loadSettings();

    setupProfile();

    tabs = new QTabWidget(this);
    tabs->setTabsClosable(true);
    tabs->setMovable(false); // 禁止拖动标签，保持"+"始终在最右
    tabs->setDocumentMode(true);
    setCentralWidget(tabs);

    // 新标签页"+"标签（始终固定在最右边）
    QWidget *plusWidget = new QWidget(this);
    plusWidget->setFixedSize(24, 0);
    tabs->addTab(plusWidget, "+");
    tabs->tabBar()->setTabButton(tabs->count() - 1, QTabBar::RightSide, nullptr);

    connect(tabs, &QTabWidget::tabCloseRequested, this, &HtmlViewer::closeTab);
    connect(tabs, &QTabWidget::currentChanged, this, &HtmlViewer::switchTab);

    zoomTimer = new QTimer(this);
    zoomTimer->setSingleShot(true);
    zoomTimer->setInterval(120);
    connect(zoomTimer, &QTimer::timeout, this, &HtmlViewer::applyZoom);

    // 自动重载外部修改定时器（每 2 秒检查一次打开的本地文件是否被外部修改）
    reloadTimer = new QTimer(this);
    reloadTimer->setInterval(2000);
    connect(reloadTimer, &QTimer::timeout, this, [this]() {
        for (int i = 0; i < tabs->count(); ++i) {
            QWebEngineView *v = qobject_cast<QWebEngineView*>(tabs->widget(i));
            if (!v) continue;
            QUrl url = v->url();
            if (!url.isLocalFile()) continue;
            QString path = url.toLocalFile();
            if (path.isEmpty()) continue;
            QFileInfo fi(path);
            if (!fi.exists() || !fi.isFile()) continue;
            qint64 mtime = fi.lastModified().toMSecsSinceEpoch();
            qint64 prev = fileModTimes.value(path, 0);
            if (prev == 0) {
                fileModTimes[path] = mtime;
            } else if (mtime != prev) {
                fileModTimes[path] = mtime;
                v->reload();
                statusBar()->showMessage(QString("外部文件已变更，已重新加载: %1").arg(path), 3000);
            }
        }
    });
    reloadTimer->start();

    buildActions();
    buildToolbar();
    buildMenuBar();
    QStatusBar *sb = new QStatusBar(this);
    sb->setStyleSheet("QStatusBar { background-color: #333333; color: #eeeeee; font-size: 13px; }");
    setStatusBar(sb);
    // 左侧常驻标签：显示当前文件路径，不随临时消息消失
    statusPathLabel = new QLabel("", this);
    statusPathLabel->setStyleSheet("color: #eeeeee; font-size: 13px; padding-left: 8px;");
    sb->addPermanentWidget(statusPathLabel);
    statusBar()->showMessage(QString("就绪 (%1 模式) —— Ctrl+T 新标签, Ctrl+O 打开文件").arg(mode));

    setAcceptDrops(true);

    // 先显示窗口，文件加载在显示后异步进行，避免阻塞首屏渲染
    QTimer::singleShot(0, this, [this, initialFiles]() {
        // Restore session
        int scount = settings->beginReadArray("sessionTabs");
        QStringList restored;
        for (int i = 0; i < scount; ++i) {
            settings->setArrayIndex(i);
            QString u = settings->value("url").toString();
            if (u.isEmpty() || u == "about:blank") continue;
            QUrl qu(u);
            if (qu.isLocalFile() || qu.scheme() == "file" || qu.scheme().isEmpty()) {
                QString local = qu.isLocalFile() ? qu.toLocalFile() : (qu.scheme().isEmpty() ? u : qu.toLocalFile());
                if (!local.isEmpty() && !QFileInfo(local).isFile()) continue; // skip stale files
            }
            restored.append(u);
        }
        settings->endArray();

        if (!initialFiles.isEmpty()) {
            for (const QString &f : initialFiles) newTab(f);
        } else if (!restored.isEmpty()) {
            for (const QString &u : restored) newTab(u);
        } else {
            newTab();
        }
    });
}

HtmlViewer::~HtmlViewer() {
    saveSettings();
}

void HtmlViewer::setupProfile() {
    QWebEngineProfile *profile = QWebEngineProfile::defaultProfile();
    profile->setHttpCacheType(QWebEngineProfile::DiskHttpCache);
    profile->setPersistentCookiesPolicy(QWebEngineProfile::AllowPersistentCookies);
    profile->setCachePath(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/HTML-Viewer");
    profile->setPersistentStoragePath(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/HTML-Viewer");
}

void HtmlViewer::loadSettings() {
    // Load bookmarks
    int count = settings->beginReadArray("bookmarks");
    for (int i = 0; i < count; ++i) {
        settings->setArrayIndex(i);
        bookmarks.append(qMakePair(settings->value("name").toString(),
                                 settings->value("url").toString()));
    }
    settings->endArray();
    // Load history
    int hcount = settings->beginReadArray("history");
    for (int i = 0; i < hcount; ++i) {
        settings->setArrayIndex(i);
        history.append(settings->value("path").toString());
    }
    settings->endArray();
}

void HtmlViewer::saveSettings() {
    settings->beginWriteArray("bookmarks");
    for (int i = 0; i < bookmarks.size(); ++i) {
        settings->setArrayIndex(i);
        settings->setValue("name", bookmarks[i].first);
        settings->setValue("url", bookmarks[i].second);
    }
    settings->endArray();
    settings->beginWriteArray("history");
    for (int i = 0; i < history.size(); ++i) {
        settings->setArrayIndex(i);
        settings->setValue("path", history[i]);
    }
    settings->endArray();

    // Save session tabs
    if (saveSessionOnClose) {
        settings->beginWriteArray("sessionTabs");
        for (int i = 0; i < tabs->count(); ++i) {
            settings->setArrayIndex(i);
            QWebEngineView *v = qobject_cast<QWebEngineView*>(tabs->widget(i));
            if (v) {
                QString u = v->url().toString();
                if (u != "about:blank" && !u.isEmpty())
                    settings->setValue("url", u);
            }
        }
        settings->endArray();
    } else {
        settings->remove("sessionTabs");
    }
}

QWebEngineView *HtmlViewer::currentView() const {
    if (tabs->currentIndex() < 0) return nullptr;
    return qobject_cast<QWebEngineView*>(tabs->widget(tabs->currentIndex()));
}

void HtmlViewer::newTab(const QString &url) {
    QWebEngineView *view = new QWebEngineView(this);
    int insertIdx = tabs->count() - 1; // 在"+"标签之前插入，保持"+"在最右
    tabs->insertTab(insertIdx, view, "新标签页");
    int idx = tabs->count() - 2;
    tabs->setCurrentIndex(idx);

    connect(view, &QWebEngineView::titleChanged, this, [this, idx](const QString &t) {
        updateTabTitle(idx, t);
    });
    connect(view, &QWebEngineView::loadFinished, this, [this, view](bool ok) {
        if (ok && view) {
            QUrl u = view->url();
            if (u.isLocalFile()) addToHistory(u.toLocalFile());
        }
    });

    if (!url.isEmpty() && url != "about:blank") {
        QUrl u(url);
        if (u.isLocalFile() || u.scheme() == "file") {
            if (QFileInfo(u.toLocalFile()).isFile())
                view->load(u);
        } else if (u.scheme().isEmpty()) {
            if (QFileInfo(url).isFile())
                view->load(QUrl::fromLocalFile(url));
        } else {
            view->load(u);
        }
    } else {
        // 新标签页欢迎页
        QString welcome = QString(R"(
<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<title>新标签页</title>
<style>
body { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", "PingFang SC", "Microsoft YaHei", sans-serif; background: #f5f5f5; color: #333; display: flex; flex-direction: column; align-items: center; justify-content: center; height: 100vh; margin: 0; }
h1 { font-size: 2rem; margin-bottom: 0.5rem; }
p { margin-bottom: 2rem; color: #666; }
a { color: #0078d4; text-decoration: none; margin: 0 0.5rem; }
a:hover { text-decoration: underline; }
</style>
</head>
<body>
<h1>新标签页</h1>
<p>使用 Ctrl+O 打开 HTML 文件，或将文件拖入窗口。</p>
</body>
</html>
)");
        view->setHtml(welcome);
    }
}

void HtmlViewer::closeTab(int index) {
    if (tabs->count() <= 1) return;
    if (tabs->tabText(index) == "+") return; // 不允许关闭"+"标签
    pinnedTabs.removeAll(index);
    // 修正大于被删除索引的固定索引
    for (int &p : pinnedTabs) if (p > index) --p;
    QWidget *w = tabs->widget(index);
    QWebEngineView *v = qobject_cast<QWebEngineView*>(w);
    if (v) {
        QUrl url = v->url();
        if (url.isLocalFile())
            fileModTimes.remove(url.toLocalFile());
    }
    tabs->removeTab(index);
    delete w;
    // 不在此处自动newTab()：removeTab会触发currentChanged，
    // 如果焦点落在"+"上，switchTab会统一处理新建，避免重复新建
}

void HtmlViewer::renameTabAt(int index) {
    if (index < 0 || tabs->tabText(index) == "+") return;
    bool ok;
    QString name = QInputDialog::getText(this, "重命名标签", "标签名称:", QLineEdit::Normal, tabs->tabText(index), &ok);
    if (ok && !name.trimmed().isEmpty())
        tabs->setTabText(index, name.trimmed());
}

void HtmlViewer::togglePinTabAt(int index) {
    if (index < 0 || tabs->tabText(index) == "+") return;
    if (pinnedTabs.contains(index)) {
        pinnedTabs.removeAll(index);
    } else {
        pinnedTabs.append(index);
    }
    updateTabPinnedState();
}

void HtmlViewer::updateTabPinnedState() {
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i) == "+") continue;
        QWidget *w = tabs->widget(i);
        if (pinnedTabs.contains(i)) {
            w->setMaximumWidth(120);
            w->setMinimumWidth(120);
        } else {
            w->setMaximumWidth(QWIDGETSIZE_MAX);
            w->setMinimumWidth(0);
        }
    }
}

void HtmlViewer::switchTab(int index) {
    if (index < 0) return;
    // 点击"+"标签：在它左边新建标签页，切换过去，保持"+"在最右
    if (tabs->tabText(index) == "+") {
        QWebEngineView *view = new QWebEngineView(this);
        tabs->insertTab(tabs->count() - 1, view, "新标签页");
        int newIdx = tabs->count() - 2;
        tabs->setCurrentIndex(newIdx);
        connect(view, &QWebEngineView::titleChanged, this, [this, newIdx](const QString &t) {
            updateTabTitle(newIdx, t);
        });
        connect(view, &QWebEngineView::loadFinished, this, [this, view](bool ok) {
            if (ok && view) {
                QUrl u = view->url();
                if (u.isLocalFile()) addToHistory(u.toLocalFile());
            }
        });
        return;
    }
    QWebEngineView *view = qobject_cast<QWebEngineView*>(tabs->widget(index));
    if (view) {
        QUrl url = view->url();
        QString shown = url.isLocalFile() ? url.toLocalFile() : url.toString();
        setWindowTitle(QString("%1 — HTML 查看器").arg(url.isLocalFile() ? QFileInfo(url.toLocalFile()).fileName() : shown));
        setStatusPath(shown);
        updateStatusBarFileInfo(shown); // 状态栏只更新一次，避免闪烁
    } else {
        setStatusPath("");
    }
}

void HtmlViewer::contextMenuEvent(QContextMenuEvent *event) {
    // 右键点击标签栏区域时弹出标签页右键菜单
    QPoint tabPos = tabs->tabBar()->mapFromGlobal(event->globalPos());
    int idx = tabs->tabBar()->tabAt(tabPos);
    if (idx < 0 || tabs->tabText(idx) == "+") return;

    QMenu menu(this);
    QAction *closeAct = menu.addAction(QString("关闭当前标签"));
    QAction *closeOthersAct = menu.addAction(QString("关闭其他标签"));
    QAction *closeAllAct = menu.addAction(QString("关闭所有标签"));
    menu.addSeparator();
    QAction *renameAct = menu.addAction(QString("重命名标签..."));
    bool isPinned = pinnedTabs.contains(idx);
    QAction *pinAct = menu.addAction(isPinned ? QString("取消固定") : QString("固定标签"));
    menu.addSeparator();
    QAction *reloadAct = menu.addAction(QString("刷新"));
    QAction *act = menu.exec(event->globalPos());

    if (act == closeAct) {
        closeTab(idx);
    } else if (act == closeOthersAct) {
        // 直接移除其他标签，避免循环中 currentChanged 触发意外新建
        tabs->blockSignals(true);
        QWidget *keepWidget = tabs->widget(idx);
        for (int i = tabs->count() - 1; i >= 0; --i) {
            if (i == idx || tabs->tabText(i) == "+") continue;
            QWidget *w = tabs->widget(i);
            tabs->removeTab(i);
            delete w;
            pinnedTabs.removeAll(i);
            for (int &p : pinnedTabs) if (p > i) --p;
        }
        tabs->blockSignals(false);
        // 重新找到保留的标签并激活它
        int keepIdx = -1;
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->widget(i) == keepWidget) { keepIdx = i; break; }
        }
        if (keepIdx >= 0) {
            tabs->setCurrentIndex(keepIdx);
            switchTab(keepIdx); // 信号被阻塞过，手动刷新状态栏和地址栏
        }
    } else if (act == closeAllAct) {
        // 直接移除标签，避免循环中 currentChanged 触发意外新建
        tabs->blockSignals(true);
        for (int i = tabs->count() - 1; i >= 0; --i) {
            if (tabs->tabText(i) == "+") continue;
            QWidget *w = tabs->widget(i);
            tabs->removeTab(i);
            delete w;
            pinnedTabs.removeAll(i);
            for (int &p : pinnedTabs) if (p > i) --p;
        }
        tabs->blockSignals(false);
        // 如果只剩"+"，自动新建一个标签
        if (tabs->count() == 1) {
            newTab();
        }
    } else if (act == renameAct) {
        renameTabAt(idx);
    } else if (act == pinAct) {
        togglePinTabAt(idx);
    } else if (act == reloadAct) {
        if (auto v = currentView()) v->reload();
    }
}

void HtmlViewer::updateTabTitle(int index, const QString &title) {
    if (index < 0 || index >= tabs->count()) return;
    QString display = title.isEmpty() ? "新标签页" : title;
    if (display.length() > 20) display = display.left(20) + "...";
    tabs->setTabText(index, display);
    if (index == tabs->currentIndex() && !title.isEmpty())
        setWindowTitle(QString("%1 — HTML 查看器").arg(title));
}

void HtmlViewer::buildActions() {
    actNewTab = new QAction("新标签页", this);
    actNewTab->setShortcut(QKeySequence("Ctrl+T"));
    connect(actNewTab, &QAction::triggered, this, [this]() { newTab(); });

    actCloseTab = new QAction("关闭标签页", this);
    actCloseTab->setShortcut(QKeySequence("Ctrl+W"));
    connect(actCloseTab, &QAction::triggered, this, [this]() {
        if (tabs->count() > 1) closeTab(tabs->currentIndex());
    });

    actOpen = new QAction("打开...", this);
    actOpen->setShortcut(QKeySequence::Open);
    connect(actOpen, &QAction::triggered, this, &HtmlViewer::chooseFile);

    actQuit = new QAction("退出", this);
    actQuit->setShortcut(QKeySequence::Quit);
    connect(actQuit, &QAction::triggered, this, &QWidget::close);

    actBack = new QAction("后退", this);
    actBack->setShortcut(QKeySequence::Back);
    connect(actBack, &QAction::triggered, this, [this]() {
        if (auto v = currentView()) v->back();
    });

    actForward = new QAction("前进", this);
    actForward->setShortcut(QKeySequence::Forward);
    connect(actForward, &QAction::triggered, this, [this]() {
        if (auto v = currentView()) v->forward();
    });

    actReload = new QAction("刷新", this);
    actReload->setShortcut(QKeySequence::Refresh);
    connect(actReload, &QAction::triggered, this, [this]() {
        if (auto v = currentView()) v->reload();
    });

    actZoomIn = new QAction("放大", this);
    actZoomIn->setShortcuts(QList<QKeySequence>() << QKeySequence("Ctrl+=") << QKeySequence("Ctrl++"));
    connect(actZoomIn, &QAction::triggered, this, [this]() { zoom(0.1); });

    actZoomOut = new QAction("缩小", this);
    actZoomOut->setShortcut(QKeySequence("Ctrl+-"));
    connect(actZoomOut, &QAction::triggered, this, [this]() { zoom(-0.1); });

    actZoomReset = new QAction("实际大小", this);
    actZoomReset->setShortcut(QKeySequence("Ctrl+0"));
    connect(actZoomReset, &QAction::triggered, this, [this]() { zoomTo(1.0); });

    actFullscreen = new QAction("全屏", this);
    actFullscreen->setShortcut(QKeySequence("F11"));
    actFullscreen->setCheckable(true);
    connect(actFullscreen, &QAction::toggled, this, &HtmlViewer::toggleFullscreen);

    actAddBookmark = new QAction("添加书签", this);
    actAddBookmark->setShortcut(QKeySequence("Ctrl+D"));
    connect(actAddBookmark, &QAction::triggered, this, &HtmlViewer::addBookmark);

    actShowBookmarks = new QAction("书签管理", this);
    actShowBookmarks->setShortcut(QKeySequence("Ctrl+B"));
    connect(actShowBookmarks, &QAction::triggered, this, &HtmlViewer::showBookmarks);

    actShowHistory = new QAction("历史记录", this);
    actShowHistory->setShortcut(QKeySequence("Ctrl+H"));
    connect(actShowHistory, &QAction::triggered, this, &HtmlViewer::showHistory);

    actPrint = new QAction("打印", this);
    actPrint->setShortcut(QKeySequence::Print);
    connect(actPrint, &QAction::triggered, this, &HtmlViewer::printPage);

    actDevTools = new QAction("开发者工具", this);
    actDevTools->setShortcut(QKeySequence("F12"));
    connect(actDevTools, &QAction::triggered, this, &HtmlViewer::showDevTools);

    actScreenshot = new QAction("截图", this);
    actScreenshot->setShortcut(QKeySequence("Ctrl+Shift+S"));
    connect(actScreenshot, &QAction::triggered, this, &HtmlViewer::screenshot);

    actOpenFolder = new QAction("打开文件夹...", this);
    actOpenFolder->setShortcut(QKeySequence("Ctrl+Shift+O"));
    connect(actOpenFolder, &QAction::triggered, this, &HtmlViewer::openFolder);

    actExportBookmarks = new QAction("导出书签...", this);
    connect(actExportBookmarks, &QAction::triggered, this, &HtmlViewer::exportBookmarks);

    actImportBookmarks = new QAction("导入书签...", this);
    connect(actImportBookmarks, &QAction::triggered, this, &HtmlViewer::importBookmarks);

    // 新增快捷键
    actNextTab = new QAction("下一个标签页", this);
    actNextTab->setShortcut(QKeySequence("Ctrl+Tab"));
    connect(actNextTab, &QAction::triggered, this, &HtmlViewer::nextTab);
    addAction(actNextTab);

    actPrevTab = new QAction("上一个标签页", this);
    actPrevTab->setShortcut(QKeySequence("Ctrl+Shift+Tab"));
    connect(actPrevTab, &QAction::triggered, this, &HtmlViewer::prevTab);
    addAction(actPrevTab);

    for (int i = 0; i < 9; ++i) {
        actTabJump[i] = new QAction(QString("跳转到标签 %1").arg(i + 1), this);
        actTabJump[i]->setShortcut(QKeySequence(QString("Ctrl+%1").arg(i + 1)));
        actTabJump[i]->setData(i); // 0-based index
        connect(actTabJump[i], &QAction::triggered, this, [this, i]() { jumpToTab(i); });
        addAction(actTabJump[i]);
    }

}

void HtmlViewer::nextTab() {
    int idx = tabs->currentIndex();
    if (idx < 0) return;
    int realCnt = tabs->count() - 1; // 不包括"+"标签
    if (realCnt <= 0) return;       // 只有"+"标签，无法切换
    int nxt = idx + 1;
    while (nxt < tabs->count() && tabs->tabText(nxt) == "+") ++nxt;
    if (nxt >= tabs->count()) nxt = 0; // 循环回第一个
    tabs->setCurrentIndex(nxt);
}

void HtmlViewer::prevTab() {
    int idx = tabs->currentIndex();
    if (idx < 0) return;
    int realCnt = tabs->count() - 1; // 不包括"+"标签
    if (realCnt <= 0) return;       // 只有"+"标签，无法切换
    int prv = idx - 1;
    while (prv >= 0 && tabs->tabText(prv) == "+") --prv;
    if (prv < 0) prv = tabs->count() - 2; // 循环到最后一个真实标签
    tabs->setCurrentIndex(prv);
}

void HtmlViewer::jumpToTab(int index) {
    if (index < 0 || index >= tabs->count() - 1) return; // 不包括"+"标签
    tabs->setCurrentIndex(index);
}

void HtmlViewer::buildToolbar() {
    // 所有操作已移入顶部菜单栏，不再显示工具栏
    (void)0;
}

void HtmlViewer::buildMenuBar() {
    QMenuBar *mb = menuBar();

    QMenu *mFile = mb->addMenu("文件(&F)");
    mFile->addAction(actNewTab);
    mFile->addAction(actCloseTab);
    mFile->addAction(actOpen);
    mFile->addSeparator();
    recentMenu = mFile->addMenu("最近文件(&R)");
    rebuildRecentMenu();
    mFile->addSeparator();
    mFile->addAction(actOpenFolder);
    mFile->addSeparator();
    mFile->addAction(actPrint);
    mFile->addAction(actScreenshot);
    mFile->addSeparator();
    mFile->addAction(actQuit);

    QMenu *mView = mb->addMenu("视图(&V)");
    mView->addAction(actBack);
    mView->addAction(actForward);
    mView->addAction(actReload);
    mView->addSeparator();
    mView->addAction(actZoomIn);
    mView->addAction(actZoomOut);
    mView->addAction(actZoomReset);
    mView->addSeparator();
    mView->addAction(actFullscreen);
    mView->addSeparator();
    mView->addAction(actDevTools);

    QMenu *mBookmarks = mb->addMenu("书签(&B)");
    mBookmarks->addAction(actAddBookmark);
    mBookmarks->addAction(actShowBookmarks);
    mBookmarks->addSeparator();
    mBookmarks->addAction(actExportBookmarks);
    mBookmarks->addAction(actImportBookmarks);

    QMenu *mHistory = mb->addMenu("历史(&H)");
    mHistory->addAction(actShowHistory);

    QMenu *mHelp = mb->addMenu("帮助(&H)");
    QAction *about = new QAction("关于", this);
    connect(about, &QAction::triggered, this, &HtmlViewer::about);
    mHelp->addAction(about);
}

void HtmlViewer::chooseFile() {
    QString path = QFileDialog::getOpenFileName(
        this, "选择 HTML 文件", currentDir,
        "网页文件 (*.html *.htm *.xhtml);;所有文件 (*)");
    if (!path.isEmpty())
        openFile(path);
}

void HtmlViewer::openFile(const QString &path) {
    QString absPath = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    QFileInfo p(absPath);
    if (!p.isFile()) {
        QMessageBox::warning(this, "打不开", QString("找不到文件:\n%1").arg(absPath));
        return;
    }
    currentDir = p.absoluteDir().absolutePath();
    if (auto v = currentView()) {
        v->load(QUrl::fromLocalFile(absPath));
        addToHistory(absPath);
    } else {
        newTab(absPath);
    }
    setStatusPath(absPath);
    updateStatusBarFileInfo(absPath);
    rebuildRecentMenu();
}

void HtmlViewer::openFolder() {
    QString dir = QFileDialog::getExistingDirectory(this, "选择文件夹", currentDir);
    if (dir.isEmpty()) return;
    currentDir = dir;
    QDirIterator it(dir, QStringList() << "*.html" << "*.htm" << "*.xhtml",
                    QDir::Files, QDirIterator::Subdirectories);
    QStringList files;
    while (it.hasNext()) files.append(it.next());
    std::sort(files.begin(), files.end());
    if (files.isEmpty()) {
        QMessageBox::information(this, "打开文件夹", "文件夹内没有找到 HTML 文件。");
        return;
    }
    for (const QString &f : files) {
        newTab(f);
        updateStatusBarFileInfo(f);
    }
    statusBar()->showMessage(QString("已从文件夹打开 %1 个文件").arg(files.size()));
    rebuildRecentMenu();
}

void HtmlViewer::openRecentFile() {
    QAction *action = qobject_cast<QAction*>(sender());
    if (!action) return;
    openFile(action->data().toString());
}

void HtmlViewer::rebuildRecentMenu() {
    recentMenu->clear();
    bool hasAny = false;
    for (int i = 0; i < history.size(); ++i) {
        const QString &path = history[i];
        if (!path.isEmpty() && QFileInfo(path).isFile()) {
            recentMenu->addAction(path, this, &HtmlViewer::openRecentFile)
                ->setData(path);
            hasAny = true;
        }
    }
    if (!hasAny) {
        QAction *empty = recentMenu->addAction("(无)");
        empty->setEnabled(false);
    }
}

void HtmlViewer::setStatusPath(const QString &path) {
    if (statusPathLabel) {
        if (path.isEmpty())
            statusPathLabel->setText("无打开的标签");
        else
            statusPathLabel->setText(QString("当前: %1").arg(path));
    }
}

// onLoadFinished 已移除：未连接到任何视图，所有 loadFinished 均使用内联 lambda（已捕获实际 view）

void HtmlViewer::updateStatusBarFileInfo(const QString &path) {
    QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) return;
    qint64 size = fi.size();
    QString sizeStr;
    if (size < 1024) sizeStr = QString::number(size) + " B";
    else if (size < 1024 * 1024) sizeStr = QString::number(size / 1024) + " KB";
    else sizeStr = QString::number(size / (1024 * 1024)) + " MB";
    QString modified = fi.lastModified().toString("yyyy-MM-dd hh:mm");
    statusBar()->showMessage(QString("%1  (%2, 修改于 %3)").arg(path).arg(sizeStr).arg(modified));
}

void HtmlViewer::onTitleChanged(const QString &title) {
    if (auto v = currentView()) {
        int idx = tabs->indexOf(v);
        if (idx >= 0) updateTabTitle(idx, title);
    }
    if (!title.isEmpty())
        setWindowTitle(QString("%1 — HTML 查看器").arg(title));
}

void HtmlViewer::handleFullscreen(QWebEngineFullScreenRequest request) {
    request.accept();
    if (request.toggleOn())
        showFullScreen();
    else
        showNormal();
}

void HtmlViewer::toggleFullscreen(bool on) {
    if (on)
        showFullScreen();
    else
        showNormal();
}

void HtmlViewer::zoom(double delta) {
    zoomTarget = std::max(0.25, std::min(5.0, zoomTarget + delta));
    zoomTimer->start();
}

void HtmlViewer::zoomTo(double value) {
    zoomTarget = value;
    zoomTimer->start();
}

void HtmlViewer::applyZoom() {
    if (auto v = currentView()) v->setZoomFactor(zoomTarget);
    statusBar()->showMessage(QString("缩放:%1%").arg(int(zoomTarget * 100)), 2000);
}

void HtmlViewer::about() {
    QMessageBox::information(this, "关于",
        QString("HTML 查看器 v0.1\n\n"
                "引擎:QtWebEngine (Chromium)\n"
                "当前模式:%1\n\n"
                "作者:Grass114(BlueCat114)\n"
                "GitHub:github.com/grass114\n\n"
                "模式切换:\n"
                "  --mode=compat  兼容性优先(默认)\n"
                "  --mode=gpu     GPU 加速\n"
                "  --mode=lowmem  极限省内存\n"
                "或设置环境变量 HTML_VIEWER_MODE").arg(mode));
}

void HtmlViewer::dragEnterEvent(QDragEnterEvent *event) {
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void HtmlViewer::dropEvent(QDropEvent *event) {
    bool first = true;
    for (const QUrl &url : event->mimeData()->urls()) {
        QString local = url.toLocalFile();
        if (!local.isEmpty() && QFileInfo(local).isFile()) {
            QString suffix = QFileInfo(local).suffix().toLower();
            if (suffix != "html" && suffix != "htm" && suffix != "xhtml") continue;
            if (first) {
                openFile(local);
                first = false;
            } else {
                newTab(local);
            }
        }
    }
}

void HtmlViewer::closeEvent(QCloseEvent *event) {
    int realTabs = 0;
    for (int i = 0; i < tabs->count(); ++i) {
        if (tabs->tabText(i) != "+") ++realTabs;
    }
    if (realTabs > 1) {
        int ret = QMessageBox::question(this, "退出确认",
            QString("当前有 %1 个标签页打开，退出前是否保存当前会话？").arg(realTabs),
            QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel);
        if (ret == QMessageBox::Cancel) {
            event->ignore();
            return;
        }
        saveSessionOnClose = (ret == QMessageBox::Yes);
    }
    saveSettings();
    event->accept();
}

void HtmlViewer::addToHistory(const QString &path) {
    if (history.contains(path)) history.removeAll(path);
    history.prepend(path);
    if (history.size() > 50) history.removeLast();
}

void HtmlViewer::addBookmark() {
    if (auto v = currentView()) {
        QUrl url = v->url();
        QString path = url.isLocalFile() ? url.toLocalFile() : url.toString();
        bool ok;
        QString name = QInputDialog::getText(this, "添加书签", "名称:", QLineEdit::Normal, QFileInfo(path).fileName(), &ok);
        if (ok && !name.isEmpty()) {
            bookmarks.append(qMakePair(name, path));
            statusBar()->showMessage("书签已添加", 3000);
            saveSettings();
        }
    }
}

void HtmlViewer::showBookmarks() {
    QDialog dlg(this);
    dlg.setWindowTitle("书签管理");
    dlg.resize(400, 300);
    QVBoxLayout *layout = new QVBoxLayout(&dlg);
    QListWidget *list = new QListWidget(&dlg);
    for (const auto &bm : bookmarks) {
        list->addItem(bm.first + "  —  " + bm.second);
    }
    layout->addWidget(list);
    QHBoxLayout *btnLayout = new QHBoxLayout();
    QPushButton *openBtn = new QPushButton("打开", &dlg);
    QPushButton *delBtn = new QPushButton("删除", &dlg);
    QPushButton *closeBtn = new QPushButton("关闭", &dlg);
    btnLayout->addWidget(openBtn);
    btnLayout->addWidget(delBtn);
    btnLayout->addWidget(closeBtn);
    layout->addLayout(btnLayout);

    connect(openBtn, &QPushButton::clicked, [&]() {
        int row = list->currentRow();
        if (row >= 0 && row < bookmarks.size()) {
            openFile(bookmarks[row].second);
            dlg.accept();
        }
    });
    connect(delBtn, &QPushButton::clicked, [&]() {
        int row = list->currentRow();
        if (row >= 0 && row < bookmarks.size()) {
            bookmarks.removeAt(row);
            list->takeItem(row);
            saveSettings(); // 删除后立即保存，避免重启恢复
        }
    });
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    dlg.exec();
}

void HtmlViewer::showHistory() {
    QDialog dlg(this);
    dlg.setWindowTitle("历史记录");
    dlg.resize(400, 300);
    QVBoxLayout *layout = new QVBoxLayout(&dlg);
    QListWidget *list = new QListWidget(&dlg);
    for (const QString &h : history) {
        list->addItem(h);
    }
    layout->addWidget(list);
    QHBoxLayout *btnLayout = new QHBoxLayout();
    QPushButton *openBtn = new QPushButton("打开", &dlg);
    QPushButton *clearBtn = new QPushButton("清空", &dlg);
    QPushButton *closeBtn = new QPushButton("关闭", &dlg);
    btnLayout->addWidget(openBtn);
    btnLayout->addWidget(clearBtn);
    btnLayout->addWidget(closeBtn);
    layout->addLayout(btnLayout);

    connect(openBtn, &QPushButton::clicked, [&]() {
        int row = list->currentRow();
        if (row >= 0 && row < history.size()) {
            openFile(history[row]);
            dlg.accept();
        }
    });
    connect(clearBtn, &QPushButton::clicked, [&]() {
        history.clear();
        list->clear();
        saveSettings(); // 清空后立即保存，避免重启恢复
    });
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);

    dlg.exec();
}

void HtmlViewer::exportBookmarks() {
    QString path = QFileDialog::getSaveFileName(this, "导出书签", QDir::homePath() + "/bookmarks.json",
        "JSON 文件 (*.json)");
    if (path.isEmpty()) return;
    QJsonArray arr;
    for (const auto &bm : bookmarks) {
        QJsonObject obj;
        obj["name"] = bm.first;
        obj["url"] = bm.second;
        arr.append(obj);
    }
    QJsonDocument doc(arr);
    QFile file(path);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(doc.toJson(QJsonDocument::Indented));
        file.close();
        statusBar()->showMessage(QString("书签已导出:%1").arg(path), 3000);
    } else {
        QMessageBox::warning(this, "导出失败", QString("无法写入文件:\n%1").arg(path));
    }
}

void HtmlViewer::importBookmarks() {
    QString path = QFileDialog::getOpenFileName(this, "导入书签", QDir::homePath(),
        "JSON 文件 (*.json)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "导入失败", QString("无法读取文件:\n%1").arg(path));
        return;
    }
    QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!doc.isArray()) {
        QMessageBox::warning(this, "导入失败", "无效的书签文件格式。");
        return;
    }
    int added = 0;
    for (const QJsonValue &val : doc.array()) {
        QJsonObject obj = val.toObject();
        QString name = obj["name"].toString();
        QString url = obj["url"].toString();
        if (!name.isEmpty() && !url.isEmpty()) {
            bookmarks.append(qMakePair(name, url));
            ++added;
        }
    }
    statusBar()->showMessage(QString("已导入 %1 个书签").arg(added), 3000);
    saveSettings();
}

void HtmlViewer::printPage() {
    if (auto v = currentView()) {
        QString path = QFileDialog::getSaveFileName(this, "保存为 PDF", QDir::homePath() + "/page.pdf",
            "PDF 文件 (*.pdf)");
        if (path.isEmpty()) return;
        v->page()->printToPdf(path);
        statusBar()->showMessage(QString("PDF 已保存:%1").arg(path), 3000);
    }
}

void HtmlViewer::showDevTools() {
    if (auto v = currentView()) {
        QWebEngineView *devTools = new QWebEngineView();
        devTools->setAttribute(Qt::WA_DeleteOnClose);
        v->page()->setDevToolsPage(devTools->page());
        devTools->show();
        devTools->resize(800, 600);
        devTools->setWindowTitle("开发者工具");
    }
}

void HtmlViewer::screenshot() {
    if (auto v = currentView()) {
        QString path = QFileDialog::getSaveFileName(this, "保存截图", QDir::homePath() + "/screenshot.png",
            "PNG 图片 (*.png);;JPEG 图片 (*.jpg *.jpeg)");
        if (path.isEmpty()) return;
        v->grab().save(path);
        statusBar()->showMessage(QString("截图已保存:%1").arg(path), 3000);
    }
}


