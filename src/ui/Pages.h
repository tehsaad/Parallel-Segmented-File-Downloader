// Pages.h  -  ui: the four screens of the main window (shared work)
//   DownloadsPage  the downloads running now + download history + speed graph
//   DetailsPage    everything about one download, with its live segments
//   QueuePage      order, priority, limits and the daily schedule
//   SettingsPage   every option, saved with QSettings
// Pages only show data and emit signals; MainWindow does the actual work.

#ifndef UI_PAGES_H
#define UI_PAGES_H

#include <cstdint>
#include <string>
#include <vector>

#include <QHash>
#include <QLabel>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include "core/DownloadQueue.h"
#include "core/SegmentPlan.h"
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
class QTimeEdit;
class QVBoxLayout;

// What the pages read. MainWindow owns it and keeps it up to date.
struct UiState {
    const DownloadQueue* queue = nullptr;
    std::vector<long long> running;    // ids downloading now, oldest first
    QHash<long long, double> speeds;   // current speed of each running download
    QHash<long long, QString> stages;  // "Joining video and sound", "Retrying in 8 s"
    double speed = 0.0;                // all downloads together (bytes/second)
    QVector<double> history;           // total speed, one sample a second, newest last
    AppSettings settings;
    QStringList activity;              // newest first: "20:18  Started file.zip"
    QString scheduleText;              // "Next start: today 02:00" or ""
    QString ffmpeg;                    // ffmpeg that will be used, "" if none
    QStringList browsers;              // where the browser helper is registered
    QString extensionFolder;
    QHash<long long, int> checking;    // SHA-256 being computed: id -> percent

    bool isRunning(long long id) const;
    double speedOf(long long id) const { return speeds.value(id, 0.0); }
};

enum class StatusFilter { All = 0, Active, Completed, Failed };

// The ranges of a download and how much of each is on disk.
struct SegmentInfo {
    uint64_t total = 0;
    std::vector<Segment> segments;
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
    void openFileReq(long long id);
    void copyUrlReq(long long id);
    void detailsReq(long long id);
    void priorityReq(long long id, int priority);
    void moveReq(long long id, int direction);  // -1 up, +1 down

protected:
    QWidget* heading(const QString& title, const QString& sub, QWidget* right = nullptr);
    // One download as a row. With queueControls: priority and up/down buttons.
    QWidget* historyRow(const DownloadTask& t, QWidget* parent, bool queueControls = false);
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
    struct ActiveView {
        long long id = 0;
        QLabel* icon = nullptr;
        QLabel* name = nullptr;
        QLabel* pill = nullptr;
        QLabel* meta = nullptr;
        ui::ProgressLine* bar = nullptr;
    };
    bool matches(const DownloadTask& t) const;
    void buildActive();
    std::vector<long long> shownActive() const;  // the running ids that get a card

    QVBoxLayout* activeBox_ = nullptr;
    std::vector<ActiveView> active_;
    std::vector<long long> activeIds_;
    QLabel* historyCount_ = nullptr;
    QScrollArea* scroll_ = nullptr;
    QVBoxLayout* rows_ = nullptr;
    QLabel* activity_ = nullptr;
    ui::SpeedGraph* graph_ = nullptr;
    QLabel* graphText_ = nullptr;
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
    void computeShaReq(long long id);

private:
    void fill(const DownloadTask& t);
    long long id_ = 0;
    QWidget* body_ = nullptr;
    QWidget* scrollArea_ = nullptr;
    QWidget* empty_ = nullptr;
    QLabel* title_ = nullptr;
    QLabel* stateTag_ = nullptr;
    QLabel* percent_ = nullptr;
    QLabel* sizeLine_ = nullptr;
    QLabel* rate_ = nullptr;
    ui::ProgressLine* bar_ = nullptr;
    QPushButton *pause_, *resume_, *retry_, *cancel_, *open_, *folder_, *copy_, *remove_;
    QPushButton* computeSha_ = nullptr;
    QPushButton* copySha_ = nullptr;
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
    void stopQueueReq();
    void settingsEdited(const AppSettings& s);

private:
    void loadControls();
    AppSettings edited() const;
    int tab_ = 0;  // 0 queued, 1 active, 2 paused, 3 completed, 4 failed
    QPushButton* startStop_ = nullptr;
    QLabel* summaryTag_ = nullptr;
    QLabel* summary_ = nullptr;
    QLabel* summaryPct_ = nullptr;
    ui::ProgressLine* summaryBar_ = nullptr;
    QVBoxLayout* list_ = nullptr;
    QScrollArea* listScroll_ = nullptr;
    QWidget* emptyBox_ = nullptr;
    QLabel* emptyTitle_ = nullptr;
    QLabel* emptyText_ = nullptr;
    QSpinBox* simultaneous_ = nullptr;
    QSpinBox* connections_ = nullptr;
    QSpinBox* speedLimit_ = nullptr;
    ui::ToggleSwitch* schedOn_ = nullptr;
    ui::ToggleSwitch* schedStopOn_ = nullptr;
    QTimeEdit* schedStart_ = nullptr;
    QTimeEdit* schedStop_ = nullptr;
    QVector<QPushButton*> days_;
    QLabel* schedText_ = nullptr;
};

class SettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SettingsPage(const QString& defaultFolder, QWidget* parent = nullptr);
    void load(const AppSettings& s);
    // Shows what was found: ffmpeg, browsers the helper is registered in.
    void showStatus(const UiState& st);

signals:
    void saved(const AppSettings& s);
    void registerBrowsersReq();
    void openExtensionFolderReq();

private:
    AppSettings collect() const;
    QString defaultFolder_;
    AppSettings loaded_;
    QLineEdit* folder_ = nullptr;
    QComboBox* addMode_ = nullptr;
    QSpinBox* connections_ = nullptr;
    QSpinBox* simultaneous_ = nullptr;
    QSpinBox* speedLimit_ = nullptr;
    ui::ToggleSwitch* autoRetry_ = nullptr;
    QSpinBox* attempts_ = nullptr;
    QSpinBox* delay_ = nullptr;
    ui::ToggleSwitch* computeSha_ = nullptr;
    QComboBox* theme_ = nullptr;
    ui::ToggleSwitch* askRemove_ = nullptr;
    ui::ToggleSwitch* startOnOpen_ = nullptr;
    ui::ToggleSwitch* resumeInterrupted_ = nullptr;
    ui::ToggleSwitch* closeToTray_ = nullptr;
    ui::ToggleSwitch* notifications_ = nullptr;
    ui::ToggleSwitch* login_ = nullptr;
    ui::ToggleSwitch* browser_ = nullptr;
    ui::ToggleSwitch* confirmBrowser_ = nullptr;
    QLabel* browserStatus_ = nullptr;
    QLineEdit* ffmpeg_ = nullptr;
    QLabel* ffmpegPill_ = nullptr;
    ui::ToggleSwitch* merge_ = nullptr;
};

#endif
