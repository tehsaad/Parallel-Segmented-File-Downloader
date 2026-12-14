// MainWindow.h  -  ui: the main window (shared work)
// Shows the download table and drives one background worker thread.

#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

#include <cstdint>
#include <QElapsedTimer>
#include <QMainWindow>
#include <QString>
#include <QThread>

#include "files/Database.h"
#include "ui/DownloadWorker.h"
#include "ui/TaskTableModel.h"

class QTableView;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString& dbPath, const QString& downloadFolder,
                        QWidget* parent = nullptr);
    ~MainWindow() override;

signals:
    // Picked up by the worker on its own thread (queued connection).
    void startTask(qlonglong id, const QString& url, const QString& savePath);

private slots:
    void addUrl();
    void pauseSelected();
    void resumeSelected();
    void cancelSelected();
    void removeSelected();
    void openFolder();
    void chooseFolder();

    void onProgress(qlonglong id, qulonglong bytes, qulonglong total);
    void onFinished(qlonglong id, int statusInt, qulonglong bytes, qulonglong total,
                    const QString& error);
    void onCancelled(qlonglong id);

private:
    // Second half of addUrl(), run once the link's type has been checked in
    // the background. contentType is "" when the server did not say.
    void finishAdd(const std::string& url, const std::string& typedName,
                   int number, const std::string& contentType);
    void startNextIfIdle();
    long long selectedId() const;
    void saveRecord(long long id);  // writes the model's task back to the database
    // A save path that no existing file, .part file, or queued task already uses.
    std::string freeSavePath(const std::string& fileName) const;
    // Bytes already on disk for a task: its .part file plus any segment files.
    uint64_t onDiskBytes(const std::string& savePath) const;

    Database db_;
    QString downloadFolder_;
    TaskTableModel* model_ = nullptr;
    QTableView* table_ = nullptr;

    QThread workerThread_;
    DownloadWorker* worker_ = nullptr;

    bool busy_ = false;          // a download is currently running
    long long runningId_ = 0;    // its id, 0 if none

    QElapsedTimer runTimer_;     // measures speed of the running download
    uint64_t runStartBytes_ = 0;  // bytes already on disk when it started
    // Current speed, like Haul's SpeedMeter: bytes in the last ~0.5 s,
    // smoothed so the number does not jump around.
    uint64_t lastBytes_ = 0;      // bytes at the previous sample
    qint64 lastMs_ = -1;          // time of the previous sample (-1 = none yet)
    double speed_ = 0.0;          // smoothed bytes per second
};

#endif
