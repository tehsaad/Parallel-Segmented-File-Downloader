// MainWindow.h  -  ui: the main window (shared work)
// Sidebar + toolbar + four pages (Downloads, Details, Queue, Settings) + status
// bar. Drives one background worker thread that runs one download at a time.

#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <cstdint>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QString>
#include <QThread>

#include "files/Database.h"
#include "ui/DownloadWorker.h"
#include "ui/Pages.h"
#include "ui/TaskTableModel.h"

class QButtonGroup;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QStackedWidget;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString& dbPath, const QString& downloadFolder,
                        QWidget* parent = nullptr);
    ~MainWindow() override;

signals:
    // Picked up by the worker on its own thread (queued connection).
    void startTask(qlonglong id, const QString& url, const QString& savePath, int parts);

private slots:
    void addUrl();
    void onProgress(qlonglong id, qulonglong bytes, qulonglong total);
    void onFinished(qlonglong id, int statusInt, qulonglong bytes, qulonglong total,
                    const QString& error);
    void onCancelled(qlonglong id);

private:
    // --- building the window ---
    QWidget* buildSidebar();
    QWidget* buildToolbar();
    QWidget* buildStatusBand();
    void showPage(int index);  // 0 downloads, 1 details, 2 queue, 3 settings
    void applyFilter();

    // --- actions on one download ---
    void pauseTask(long long id);
    void resumeTask(long long id);
    void cancelTask(long long id);
    void removeTask(long long id);
    void openFolderOf(long long id);
    void copyUrlOf(long long id);
    void showDetails(long long id);
    void pauseAll();
    void resumeAll();

    // --- refresh ---
    void refreshAll();   // the list changed: rebuild the pages
    void refreshTick();  // progress changed: update numbers and bars
    void log(const QString& text);

    // Second half of addUrl(), run once the link's type has been checked in
    // the background. contentType is "" when the server did not say.
    void finishAdd(const std::string& url, const std::string& typedName,
                   int number, const std::string& contentType);
    void startNextIfIdle();
    void saveRecord(long long id);  // writes the model's task back to the database
    const DownloadTask* find(long long id) const;
    // A save path that no existing file, .part file, or queued task already uses.
    std::string freeSavePath(const std::string& fileName) const;
    // Bytes already on disk for a task: its .part file plus any segment files.
    uint64_t onDiskBytes(const std::string& savePath) const;

    Database db_;
    QString defaultFolder_;
    TaskTableModel* model_ = nullptr;  // holds the downloads (no table view any more)
    UiState state_;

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

    QThread workerThread_;
    DownloadWorker* worker_ = nullptr;

    bool busy_ = false;          // a download is currently running
    long long runningId_ = 0;    // its id, 0 if none

    QElapsedTimer runTimer_;     // measures speed of the running download
    // Current speed, like Haul's SpeedMeter: bytes in the last ~0.5 s,
    // smoothed so the number does not jump around.
    uint64_t lastBytes_ = 0;      // bytes at the previous sample
    qint64 lastMs_ = -1;          // time of the previous sample (-1 = none yet)
    double speed_ = 0.0;          // smoothed bytes per second
};

#endif
