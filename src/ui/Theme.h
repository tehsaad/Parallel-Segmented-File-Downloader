// Theme.h  -  ui: the app's "editorial / warm paper" look in one place.
// A light, magazine-style theme: cream paper, ink text, a terracotta accent and
// a Playfair Display serif for the title. Header-only so widgets and delegates
// share the exact same palette.

#ifndef THEME_H
#define THEME_H

#include <QApplication>
#include <QCoreApplication>
#include <QColor>
#include <QFont>
#include <QFontDatabase>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <QStyleFactory>

#include "files/Database.h"  // DownloadStatus

namespace theme {

// --- Palette -----------------------------------------------------------------
inline QColor paper()    { return QColor("#f5efe3"); }  // warm cream background
inline QColor panel()    { return QColor("#fbf7ef"); }  // slightly lighter surface
inline QColor ink()      { return QColor("#2b2622"); }  // warm near-black text
inline QColor muted()    { return QColor("#8c8176"); }  // warm grey (secondary)
inline QColor faint()    { return QColor("#55504a"); }  // toolbar labels
inline QColor line()     { return QColor("#e3dacb"); }  // hairline dividers
inline QColor track()    { return QColor("#e7dfd2"); }  // progress groove
inline QColor terra()    { return QColor("#c15f3c"); }  // terracotta accent
inline QColor selection(){ return QColor("#ece2d1"); }  // selected row wash

inline QColor statusColor(DownloadStatus s) {
    switch (s) {
        case DownloadStatus::Queued:      return QColor("#9a8f82");  // warm grey
        case DownloadStatus::Downloading: return QColor("#c15f3c");  // terracotta
        case DownloadStatus::Paused:      return QColor("#b8893b");  // ochre
        case DownloadStatus::Completed:   return QColor("#6b7b52");  // olive
        case DownloadStatus::Failed:      return QColor("#a6472f");  // brick
    }
    return QColor("#9a8f82");
}

// The serif family for the title, resolved once in apply(). Falls back to a
// system serif if the bundled Playfair Display is not found.
inline QString& serifState() { static QString s = "Serif"; return s; }
inline QString serifFamily() { return serifState(); }

inline void registerFonts() {
    const QStringList dirs = {
        "assets/fonts",
        QCoreApplication::applicationDirPath() + "/assets/fonts",
        QCoreApplication::applicationDirPath() + "/../assets/fonts",
        // Installed by the .deb: /usr/share/parallel-segmented-downloader/fonts
        QCoreApplication::applicationDirPath() + "/../share/parallel-segmented-downloader/fonts",
    };
    bool loaded = false;
    for (const QString& d : dirs) {
        int a = QFontDatabase::addApplicationFont(d + "/PlayfairDisplay-700.ttf");
        int b = QFontDatabase::addApplicationFont(d + "/PlayfairDisplay-400.ttf");
        if (a != -1 || b != -1) { loaded = true; break; }
    }
    if (loaded && QFontDatabase::families().contains("Playfair Display"))
        serifState() = "Playfair Display";
    else {
        // Pick the nicest installed serif available.
        for (const char* f : {"Noto Serif", "DejaVu Serif", "Liberation Serif", "Georgia"})
            if (QFontDatabase::families().contains(f)) { serifState() = f; break; }
    }
}

// A serif QFont for display headings.
inline QFont serif(int pointSize, bool bold = true) {
    QFont f(serifFamily());
    f.setPointSize(pointSize);
    f.setBold(bold);
    f.setStyleHint(QFont::Serif);
    return f;
}

// --- Stylesheet --------------------------------------------------------------
inline QString styleSheet() {
    return QStringLiteral(R"QSS(
QWidget { color: #2b2622; }
QMainWindow, QWidget#central { background: #f5efe3; }

/* Header bar */
QWidget#headerBar { background: #f5efe3; }
QLabel#appTitle { color: #2b2622; }
QLabel#appSub   { color: #8c8176; font-size: 14px; }
QLabel#appBadge {
    color: #c15f3c; background: transparent;
    border: 1px solid #c15f3c; border-radius: 13px;
    padding: 5px 14px; font-size: 11px; font-weight: 700;
}

/* Toolbars */
QToolBar { background: #f5efe3; border: none; padding: 6px 40px; spacing: 10px; }
QToolBar#headerToolBar { padding: 0; spacing: 0; }
QToolBar::separator { background: #e3dacb; width: 1px; margin: 6px 8px; }
QToolButton {
    color: #55504a; background: transparent; padding: 8px 12px;
    border-radius: 9px; font-weight: 600;
}
QToolButton:hover   { background: #ece2d1; color: #2b2622; }
QToolButton:pressed { background: #e3d6c2; }
QToolButton#primaryAction {
    color: #ffffff; background: #c15f3c; padding: 9px 18px; font-weight: 700;
}
QToolButton#primaryAction:hover   { background: #cd6b47; }
QToolButton#primaryAction:pressed { background: #ab5131; }

/* Table / list */
QTableView {
    background: #f5efe3; color: #2b2622; border: none; outline: none;
    gridline-color: transparent;
    selection-background-color: #ece2d1; selection-color: #2b2622;
}
QTableView::item { border: none; }

/* Status bar */
QStatusBar { background: #f5efe3; color: #8c8176; border-top: 1px solid #e3dacb; }
QStatusBar::item { border: none; }

/* Dialogs */
QDialog, QInputDialog, QMessageBox, QFileDialog { background: #f5efe3; }
QLabel { color: #2b2622; }
QLineEdit {
    background: #fcfaf5; color: #2b2622; border: 1px solid #d9cfbd;
    border-radius: 8px; padding: 8px 11px; selection-background-color: #e8cdbf;
}
QLineEdit:focus { border: 1px solid #c15f3c; }
QPushButton {
    background: #efe7d8; color: #2b2622; border: 1px solid #d9cfbd;
    border-radius: 8px; padding: 7px 16px; font-weight: 600;
}
QPushButton:hover   { background: #e7dcc9; }
QPushButton:default { background: #c15f3c; border: 1px solid #c15f3c; color: #ffffff; }
QPushButton:default:hover { background: #cd6b47; }

/* Scrollbars */
QScrollBar:vertical { background: transparent; width: 11px; margin: 2px; }
QScrollBar::handle:vertical { background: #d7cbb6; border-radius: 5px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: #c7b8a0; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }

/* Tooltips */
QToolTip {
    background: #2b2622; color: #f5efe3; border: none;
    border-radius: 6px; padding: 5px 8px;
}
)QSS");
}

inline void apply(QApplication& app) {
    app.setStyle(QStyleFactory::create("Fusion"));
    registerFonts();

    // A point-based base font (so widget setFont and delegate size tweaks work;
    // a pixel font-size in the stylesheet would override setFont everywhere).
    QFont base = app.font();
    base.setPointSize(10);
    app.setFont(base);

    QPalette p;
    p.setColor(QPalette::Window, paper());
    p.setColor(QPalette::WindowText, ink());
    p.setColor(QPalette::Base, panel());
    p.setColor(QPalette::AlternateBase, paper());
    p.setColor(QPalette::Text, ink());
    p.setColor(QPalette::Button, QColor("#efe7d8"));
    p.setColor(QPalette::ButtonText, ink());
    p.setColor(QPalette::ToolTipBase, ink());
    p.setColor(QPalette::ToolTipText, paper());
    p.setColor(QPalette::Highlight, selection());
    p.setColor(QPalette::HighlightedText, ink());
    p.setColor(QPalette::PlaceholderText, muted());
    p.setColor(QPalette::Link, terra());
    p.setColor(QPalette::Disabled, QPalette::Text, muted());
    p.setColor(QPalette::Disabled, QPalette::ButtonText, muted());
    app.setPalette(p);
    app.setStyleSheet(styleSheet());
}

}  // namespace theme

#endif
