// MainWindow.h  -  ui: the main window (shared work)
// Shows the download table and drives one background worker thread.

#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H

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

    void onProgress(qlonglong id, qulonglong bytes, qulonglong total);
    void onFinished(qlonglong id, int statusInt, qulonglong bytes, qulonglong total,
                    const QString& error);
    void onCancelled(qlonglong id);

private:
    void startNextIfIdle();
    long long selectedId() const;
    void saveRecord(long long id);  // writes the model's task back to the database

    Database db_;
    QString downloadFolder_;
    TaskTableModel* model_ = nullptr;
    QTableView* table_ = nullptr;

    QThread workerThread_;
    DownloadWorker* worker_ = nullptr;

    bool busy_ = false;          // a download is currently running
    long long runningId_ = 0;    // its id, 0 if none
};

#endif
