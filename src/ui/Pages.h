// Pages.h  -  ui: the four screens of the main window (shared work)
//   DownloadsPage  active download + download history + recent activity
//   DetailsPage    one download in full, with its parallel segments
//   QueuePage      what is waiting, active, paused, finished or failed
//   SettingsPage   the options; things this version can't do yet are shown
//                  but disabled
// Pages only show data and emit signals; MainWindow does the actual work.

#ifndef UI_PAGES_H
#define UI_PAGES_H

#include <cstdint>
#include <vector>

#include <QHash>
#include <QStringList>
#include <QWidget>

#include "core/DownloadQueue.h"
#include "ui/Settings.h"
#include "ui/Widgets.h"

class QButtonGroup;
class QComboBox;
class QGridLayout;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

// What every page reads. MainWindow owns it and keeps it up to date.
struct UiState {
    const DownloadQueue* queue = nullptr;
    long long runningId = 0;   // the download in progress, 0 if none
    double speed = 0.0;        // its current speed (bytes/second)
    AppSettings settings;
    QStringList activity;      // newest first: "20:18  Started file.zip"
};

// Status filter chosen in the sidebar.
enum class StatusFilter { All = 0, Active, Completed, Failed };

// On-disk view of a parallel download: how it was split and how far each part got.
struct SegmentInfo {
    uint64_t total = 0;
    std::vector<uint64_t> have;    // bytes on disk per segment
    std::vector<uint64_t> length;  // bytes each segment owns
};
SegmentInfo readSegments(const std::string& savePath);

// The signals every page can send about one download.
class PageBase : public QWidget {
    Q_OBJECT
public:
    explicit PageBase(const UiState* st, QWidget* parent = nullptr);
    virtual void rebuild() = 0;  // the list of downloads changed
    virtual void tick() {}       // progress changed (called a few times a second)

signals:
    void pauseReq(long long id);
    void resumeReq(long long id);
    void cancelReq(long long id);
    void removeReq(long long id);
    void openFolderReq(long long id);
    void copyUrlReq(long long id);
    void detailsReq(long long id);

protected:
    // Page heading: big serif title + grey line under it, optional widget on the right.
    QWidget* heading(const QString& title, const QString& sub, QWidget* right = nullptr);
    // One download as a history row (type chip, name, status pill, one action).
    QWidget* historyRow(const DownloadTask& t, QWidget* parent);
    const DownloadTask* task(long long id) const;
    const UiState* st_;
};

class DownloadsPage : public PageBase {
    Q_OBJECT
public:
    explicit DownloadsPage(const UiState* st, QWidget* parent = nullptr);
    void rebuild() override;
    void tick() override;
    void setFilter(StatusFilter s, ui::Category c, const QString& search);

private:
    bool matches(const DownloadTask& t) const;
    // Active download card
    ui::ClickFrame* activeCard_ = nullptr;
    QLabel* activeIcon_ = nullptr;
    QLabel* activeName_ = nullptr;
    QLabel* activePill_ = nullptr;
    QLabel* activeMeta_ = nullptr;
    ui::ProgressLine* activeBar_ = nullptr;
    // History
    QLabel* historyCount_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    QVBoxLayout* rows_ = nullptr;
    QLabel* activity_ = nullptr;
    StatusFilter status_ = StatusFilter::All;
    ui::Category category_ = ui::Category::Any;
    QString search_;
};

class DetailsPage : public PageBase {
    Q_OBJECT
public:
    explicit DetailsPage(const UiState* st, QWidget* parent = nullptr);
    void showTask(long long id);
    long long shownId() const { return id_; }
    void rebuild() override;
    void tick() override;

signals:
    void retryReq(long long id);

private:
    void fill(const DownloadTask& t);
    long long id_ = 0;
    QWidget* body_ = nullptr;
    QWidget* empty_ = nullptr;
    QLabel* title_ = nullptr;
    QLabel* stateTag_ = nullptr;
    QLabel* percent_ = nullptr;
    QLabel* sizeLine_ = nullptr;
    QLabel* rate_ = nullptr;
    ui::ProgressLine* bar_ = nullptr;
    QPushButton *pause_, *resume_, *retry_, *cancel_, *folder_, *copy_, *remove_;
    QWidget* banner_ = nullptr;
    QLabel* bannerText_ = nullptr;
    QHash<QString, QLabel*> info_;
    QLabel* segTag_ = nullptr;
    QGridLayout* segGrid_ = nullptr;
    QLabel* segNote_ = nullptr;
    int segCount_ = -1;
    std::vector<QLabel*> segLabels_;
    std::vector<ui::ProgressLine*> segBars_;
};

class QueuePage : public PageBase {
    Q_OBJECT
public:
    explicit QueuePage(const UiState* st, QWidget* parent = nullptr);
    void rebuild() override;
    void tick() override;

signals:
    void startQueueReq();

private:
    int tab_ = 0;  // 0 queued, 1 active, 2 paused, 3 completed, 4 failed
    QLabel* summaryTag_ = nullptr;
    QLabel* summary_ = nullptr;
    QLabel* summaryPct_ = nullptr;
    ui::ProgressLine* summaryBar_ = nullptr;
    QVBoxLayout* list_ = nullptr;
    QWidget* emptyBox_ = nullptr;
    QLabel* emptyTitle_ = nullptr;
    QLabel* emptyText_ = nullptr;
    QLabel* connField_ = nullptr;
};

class SettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(const QString& defaultFolder, QWidget* parent = nullptr);
    void load(const AppSettings& s);

signals:
    void saved(const AppSettings& s);

private:
    AppSettings collect() const;
    QString defaultFolder_;
    QLineEdit* folder_ = nullptr;
    QComboBox* addMode_ = nullptr;
    QSpinBox* connections_ = nullptr;
    ui::ToggleSwitch* askRemove_ = nullptr;
    ui::ToggleSwitch* startOnOpen_ = nullptr;
};

#endif
