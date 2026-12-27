#ifndef HTMLVIEWER_H
#define HTMLVIEWER_H

#include <QMainWindow>
#include <QWebEngineView>
#include <QWebEngineSettings>
#include <QWebEngineFullScreenRequest>
#include <QWebEngineProfile>
#include <QTimer>
#include <QUrl>
#include <QString>
#include <QStringList>
#include <QAction>
#include <QTabWidget>
#include <QTabBar>
#include <QSettings>
#include <QList>
#include <QPair>
#include <QLineEdit>
#include <QToolBar>
#include <QLabel>
#include <QMenu>
#include <QContextMenuEvent>
#include <QPoint>
#include <QMap>

class HtmlViewer : public QMainWindow {
    Q_OBJECT

public:
    explicit HtmlViewer(const QString &mode, const QStringList &initialFiles = QStringList(),
                        QWidget *parent = nullptr);
    ~HtmlViewer();

protected:
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void closeEvent(QCloseEvent *event) override;

public slots:
    void newTab(const QString &url = QString());
    void closeTab(int index);
    void chooseFile();
    void openFile(const QString &path);
    void onTitleChanged(const QString &title);
    void handleFullscreen(QWebEngineFullScreenRequest request);
    void toggleFullscreen(bool on);
    void zoom(double delta);
    void zoomTo(double value);
    void applyZoom();
    void about();
    void addBookmark();
    void showBookmarks();
    void showHistory();
    void printPage();
    void showDevTools();
    void screenshot();
    void switchTab(int index);
    void openRecentFile();
    void renameTabAt(int index);
    void togglePinTabAt(int index);
    void nextTab();
    void prevTab();
    void jumpToTab(int index);
    void openFolder();
    void exportBookmarks();
    void importBookmarks();
protected:
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void buildActions();
    void buildToolbar();
    void buildMenuBar();
    void setupProfile();
    void loadSettings();
    void saveSettings();
    void addToHistory(const QString &path);
    QWebEngineView *currentView() const;
    void updateTabTitle(int index, const QString &title);
    void updateTabPinnedState();
    void updateStatusBarFileInfo(const QString &path);
    void setStatusPath(const QString &path);
    void rebuildRecentMenu();

    QString mode;
    QString currentDir;
    double zoomTarget;

    QTabWidget *tabs;
    QTimer *zoomTimer;

    QAction *actNewTab;
    QAction *actCloseTab;
    QAction *actOpen;
    QAction *actQuit;
    QAction *actBack;
    QAction *actForward;
    QAction *actReload;
    QAction *actZoomIn;
    QAction *actZoomOut;
    QAction *actZoomReset;
    QAction *actFullscreen;
    QAction *actAddBookmark;
    QAction *actShowBookmarks;
    QAction *actShowHistory;
    QAction *actPrint;
    QAction *actDevTools;
    QAction *actScreenshot;
    QAction *actNextTab;
    QAction *actPrevTab;
    QAction *actTabJump[9];
    QAction *actOpenFolder;
    QAction *actExportBookmarks;
    QAction *actImportBookmarks;
    QMenu *recentMenu;
    QSettings *settings;
    QLabel *statusPathLabel;      // 状态栏左侧常驻显示当前文件路径
    QList<QString> sessionTabs;
    QList<QPair<QString, QString>> bookmarks; // name, url
    QList<QString> history;
    QList<int> pinnedTabs;        // 固定标签的索引集合
    QTimer *reloadTimer;          // 自动重载外部修改定时器
    QMap<QString, qint64> fileModTimes; // 每个本地文件的上次修改时间
    bool saveSessionOnClose;      // 退出时是否保存会话标签
};

QString parseMode(int &argc, char *argv[]);
void prepareQtEnv();
void prepareChromium(const QString &mode);

#endif // HTMLVIEWER_H
