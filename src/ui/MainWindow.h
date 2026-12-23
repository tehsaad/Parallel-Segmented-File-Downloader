// MainWindow.h  -  ui: the main window (shared work)
// Sidebar + toolbar + four pages (Downloads, Details, Queue, Settings) + status
// bar. Runs several downloads at once, each on its own thread, retries the
// ones that hit a temporary problem, follows the daily schedule, and keeps
// working from the tray when the window is closed. A local socket lets a
// second copy of the app and the browser extension's helper hand it links.

#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <cstdint>
#include <memory>

#include <QElapsedTimer>
#include <QHash>
#include <QJsonObject>
#include <QMainWindow>
#include <QPointer>
#include <QString>

#include "core/Schedule.h"
#include "files/Database.h"
#include "ui/AddDialog.h"
#include "ui/DownloadWorker.h"
#include "ui/Pages.h"
#include "ui/TaskTableModel.h"

class QButtonGroup;
class QComboBox;
class QLabel;
class QLineEdit;
class QLocalServer;
class QLocalSocket;
class QMenu;
class QStackedWidget;
class QSystemTrayIcon;
class QThread;
class QTimer;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow(const QString& dbPath, const QString& downloadFolder, QWidget* parent = nullptr);
    ~MainWindow() override;

    // Listens for other copies of the app and for the browser helper.
    bool startLocalServer();
    // Start hidden in the tray (login, browser). Falls back to a normal window
    // when there is no tray.
    void startInBackground();
    // A link given on the command line or by a second copy of the app.
    void addFromOutside(const AddRequest& r);

protected:
    void closeEvent(QCloseEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void hideEvent(QHideEvent* e) override;
    void changeEvent(QEvent* e) override;

private:
    // ---- one running download ----
    struct Job {
        QThread* thread = nullptr;
        DownloadWorker* worker = nullptr;
        QElapsedTimer clock;
        uint64_t lastBytes = 0;
        qint64 lastMs = -1;
        double speed = 0.0;
        bool userPaused = false;  // pause pressed: never auto-retry this stop
    };

    // ---- building the window ----
    void buildUi();  // again after a theme change
    QWidget* buildSidebar();
    QWidget* buildToolbar();
    QWidget* buildStatusBand();
    void buildTray();
    void buildShortcuts();
    void showPage(int index);  // 0 downloads, 1 details, 2 queue, 3 settings
    void applyFilter();
    void showWindow();

    // ---- adding ----
    void openAddDialog(const AddRequest& prefill = AddRequest());
    void addRequest(AddRequest r);  // checks the link first if needed
    void finishAdd(AddRequest r);
    void addLinks(const QStringList& urls, bool startNow, const AddRequest& common);
    void pasteLink();

    // ---- actions on one download ----
    void pauseTask(long long id);
    void resumeTask(long long id);
    void cancelTask(long long id);
    void removeTask(long long id);
    void openFolderOf(long long id);
    void openFileOf(long long id);
    void copyUrlOf(long long id);
    void showDetails(long long id);
    void setPriority(long long id, int priority);
    void moveTask(long long id, int direction);
    void computeSha(long long id);
    void pauseAll();
    void resumeAll();

    // ---- running ----
    void startNext();
    void startJob(long long id);
    void onProgress(qlonglong id, qulonglong bytes, qulonglong total);
    void onStage(qlonglong id, const QString& text);
    void onFinished(qlonglong id, int statusInt, qulonglong bytes, qulonglong total, const QString& error,
                    int errorKind, int retryAfter, const QString& sha256, const QString& finalPath);
    void onCancelled(qlonglong id);
    Job* job(long long id);
    void endJob(long long id);
    void housekeeping();  // once a second, also while hidden

    // ---- settings ----
    void applySettings(const AppSettings& s);
    void applyTheme(int theme);
    void registerBrowsers();
    QString findFfmpeg() const;

    // ---- local socket ----
    void onLocalConnection();
    QJsonObject handleMessage(const QJsonObject& m);
    QJsonObject statusJson() const;

    // ---- refresh ----
    void refreshAll();   // the list changed: rebuild the pages
    void refreshTick();  // progress changed: update numbers and bars
    void updateTray();
    void log(const QString& text);
    void notify(const QString& title, const QString& text, long long id);

    // ---- data ----
    void saveRecord(long long id);
    const DownloadTask* find(long long id) const;
    DownloadTask* mutableTask(long long id);
    std::string freeSavePath(const QString& folder, const std::string& fileName) const;

    Database db_;
    QString defaultFolder_;
    TaskTableModel* model_ = nullptr;
    UiState state_;
    QHash<long long, Job> jobs_;
    QHash<long long, std::shared_ptr<std::atomic<bool>>> shaJobs_;
    ScheduleState schedule_;
    int scheduleTick_ = 0;
    bool quitting_ = false;
    bool refreshQueued_ = false;  // a refreshAll() is already on its way
    bool trayHintShown_ = false;
    long long lastNotified_ = 0;
    QString filterSearch_;
    int filterStatus_ = 0;
    int filterCategory_ = 0;

    // pages
    QStackedWidget* stack_ = nullptr;
    DownloadsPage* downloads_ = nullptr;
    DetailsPage* details_ = nullptr;
    QueuePage* queuePage_ = nullptr;
    SettingsPage* settingsPage_ = nullptr;

    // sidebar / toolbar / status
    QButtonGroup* nav_ = nullptr;
    QButtonGroup* statusGroup_ = nullptr;
    QButtonGroup* catGroup_ = nullptr;
    QLabel* brandState_ = nullptr;
    QLabel* countAll_ = nullptr;
    QLabel* countActive_ = nullptr;
    QLabel* countDone_ = nullptr;
    QLabel* countFailed_ = nullptr;
    QLabel* storageText_ = nullptr;
    ui::ProgressLine* storageBar_ = nullptr;
    QLineEdit* search_ = nullptr;
    QComboBox* typeBox_ = nullptr;
    QLabel* speedChip_ = nullptr;
    QLabel* statusDot_ = nullptr;
    QLabel* statusText_ = nullptr;
    QLabel* statusSpeed_ = nullptr;

    QTimer* tick_ = nullptr;   // 4 times a second while the window is on screen
    QTimer* house_ = nullptr;  // once a second, always
    QSystemTrayIcon* tray_ = nullptr;
    QMenu* trayMenu_ = nullptr;
    QLocalServer* server_ = nullptr;
};

#endif
