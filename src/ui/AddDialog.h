// AddDialog.h  -  ui: the "New download" dialog
// While you type, the link is checked in the background: its name, size and
// type, a warning for web pages, and for videos (HLS / DASH) the qualities to
// choose from. Also: where to save it, an optional SHA-256 to check the file
// against, and "Download now" or "Download later".

#ifndef ADD_DIALOG_H
#define ADD_DIALOG_H

#include <memory>

#include <QDialog>
#include <QString>
#include <QTimer>

#include "network/LinkInspector.h"
#include "ui/Settings.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

// One download to add, from the dialog, the browser or the command line.
struct AddRequest {
    QString url;
    QString fileName;        // typed / suggested name, "" = from the link
    QString folder;          // "" = the default folder
    QString expectedSha256;
    QString kind;            // "" = find out, else "file" / "hls" / "dash"
    QString quality;         // stream quality id, "" = best
    QString referer, cookies, userAgent;
    bool startNow = true;
    bool fromBrowser = false;
    bool pageConfirmed = false;           // the user already said "a web page is fine"
    std::shared_ptr<LinkReport> report;   // filled once the link was checked
};

// A file name extension for a content type when the name has none ("application/pdf" -> ".pdf").
QString extensionForType(const QString& contentType);

class AddDialog : public QDialog {
    Q_OBJECT
public:
    AddDialog(const AppSettings& settings, QWidget* parent = nullptr);
    void prefill(const AddRequest& r);
    AddRequest request() const;

private:
    void startProbe();
    void onProbe(int generation, const std::shared_ptr<LinkReport>& report);
    void tryAccept(bool startNow);
    void updateNameHint();

    QLineEdit* url_ = nullptr;
    QLineEdit* name_ = nullptr;
    QLineEdit* folder_ = nullptr;
    QLineEdit* sha_ = nullptr;
    QComboBox* quality_ = nullptr;
    QLabel* qualityLabel_ = nullptr;
    QLabel* info_ = nullptr;
    QLabel* error_ = nullptr;
    QPushButton* now_ = nullptr;
    QPushButton* later_ = nullptr;
    QTimer debounce_;
    int generation_ = 0;
    std::shared_ptr<LinkReport> report_;
    QString reportUrl_;
    QString referer_, cookies_, userAgent_;
    bool fromBrowser_ = false;
    bool startNow_ = true;
};

// "Download all links on this page": a list to tick, with a filter.
class QListWidget;
class LinkListDialog : public QDialog {
    Q_OBJECT
public:
    struct Link { QString url, name; };
    LinkListDialog(const QList<Link>& links, QWidget* parent = nullptr);
    QStringList chosen() const;  // the ticked links
    bool startNow() const { return startNow_; }

private:
    void applyFilter();
    QLineEdit* filter_ = nullptr;
    QListWidget* list_ = nullptr;
    QLabel* count_ = nullptr;
    bool startNow_ = true;
};

#endif
