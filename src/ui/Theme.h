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
#include <QHash>
#include <QRegularExpression>
#include <QPalette>
#include <QString>
#include <QStringList>
#include <QStyleFactory>

#include "files/Database.h"  // DownloadStatus

namespace theme {

// --- Light or dark -------------------------------------------------------------
// The whole look is written once with the light colours. In dark mode every
// colour is swapped for its partner from this table, so both looks always
// match and nothing can be forgotten.
inline bool& darkState() { static bool d = false; return d; }
inline bool isDark() { return darkState(); }
inline void setDark(bool on) { darkState() = on; }

inline QString map(const QString& lightHex) {
    static const QHash<QString, QString> table = {
        {"#f5efe3", "#1d1a17"},
        {"#fbf7ef", "#26221e"},
        {"#efe7d9", "#191613"},
        {"#2b2622", "#ece4d8"},
        {"#8c8176", "#9a8f82"},
        {"#6b6158", "#b3a797"},
        {"#55504a", "#c9bfb1"},
        {"#e3dacb", "#3a342e"},
        {"#e7dfd2", "#3a342e"},
        {"#c15f3c", "#e07a52"},
        {"#ece2d1", "#3a3029"},
        {"#f4e1d6", "#3d2a21"},
        {"#55733f", "#9cbf7f"},
        {"#e3ead5", "#27301f"},
        {"#a6472f", "#e0806a"},
        {"#f5ddd5", "#3b2420"},
        {"#8f6417", "#d9aa55"},
        {"#f5e7c9", "#3a3020"},
        {"#ebe3d5", "#302a25"},
        {"#9a8f82", "#9a8f82"},
        {"#6b7b52", "#9cbf7f"},
        {"#b8893b", "#d9aa55"},
        {"#a39887", "#6f665c"},
        {"#ab5131", "#c76a46"},
        {"#b0a593", "#6f665c"},
        {"#c7b8a0", "#5a5046"},
        {"#cd6b47", "#ea8a63"},
        {"#d3c4ad", "#51483f"},
        {"#d7cbb6", "#4a4239"},
        {"#dcd1bf", "#4a4239"},
        {"#ddd2c0", "#4a4239"},
        {"#e2d8c6", "#3d362f"},
        {"#e3b8a6", "#6b4536"},
        {"#e4d9c6", "#36302a"},
        {"#e5dccd", "#36302a"},
        {"#e6dccb", "#3d362f"},
        {"#e7c4b8", "#5c3a30"},
        {"#e8cdbf", "#5c3f33"},
        {"#e8dfcf", "#2c2723"},
        {"#ead3a4", "#5a4a2c"},
        {"#efe7d8", "#2a2521"},
        {"#f1e9dc", "#332d28"},
        {"#f4efe6", "#24201c"},
        {"#f8f3ea", "#221e1a"},
        {"#fbf3ee", "#c9a596"},
        {"#fbf3ef", "#2e2220"},
        {"#fbf8f2", "#2a2521"},
        {"#fdf8f1", "#2a241f"},
        {"#fdfaf4", "#2b2622"},
        {"#fdfbf7", "#211d1a"},
        {"#fbf1ea", "#3d2a21"},
        {"#d98a62", "#e89470"},
        {"#d9cfbf", "#4a4239"},
        {"#ffffff", "#ffffff"}
    };
    if (!isDark()) return lightHex;
    return table.value(lightHex.toLower(), lightHex);
}
inline QColor c(const char* lightHex) { return QColor(map(QString::fromLatin1(lightHex))); }

// Swaps every #rrggbb in a stylesheet for the current look.
inline QString mapAll(const QString& css) {
    if (!isDark()) return css;
    static const QRegularExpression hex("#[0-9a-fA-F]{6}");
    QString out;
    out.reserve(css.size());
    qsizetype last = 0;
    auto it = hex.globalMatch(css);
    while (it.hasNext()) {
        const auto m = it.next();
        out += css.mid(last, m.capturedStart() - last);
        out += map(m.captured(0));
        last = m.capturedEnd();
    }
    out += css.mid(last);
    return out;
}

// --- Palette -----------------------------------------------------------------
inline QColor paper() { return c("#f5efe3"); }  // warm cream background
inline QColor panel() { return c("#fbf7ef"); }  // slightly lighter surface
inline QColor ink() { return c("#2b2622"); }  // warm near-black text
inline QColor muted() { return c("#8c8176"); }  // warm grey (secondary)
inline QColor faint() { return c("#55504a"); }  // toolbar labels
inline QColor line() { return c("#e3dacb"); }  // hairline dividers
inline QColor track() { return c("#e7dfd2"); }  // progress groove
inline QColor terra() { return c("#c15f3c"); }  // terracotta accent
inline QColor selection() { return c("#ece2d1"); }  // selected row wash
inline QColor body() { return c("#6b6158"); }  // secondary text
inline QColor side() { return c("#efe7d9"); }  // sidebar / toolbar band
inline QColor terraWash() { return c("#f4e1d6"); }  // accent background
inline QColor green() { return c("#55733f"); }  // completed
inline QColor greenWash() { return c("#e3ead5"); }
inline QColor red() { return c("#a6472f"); }  // failed / remove
inline QColor redWash() { return c("#f5ddd5"); }
inline QColor ochre() { return c("#8f6417"); }  // warnings
inline QColor ochreWash() { return c("#f5e7c9"); }
inline QColor neutralWash() { return c("#ebe3d5"); }

inline QColor statusColor(DownloadStatus s) {
    switch (s) {
        case DownloadStatus::Queued:      return c("#9a8f82");  // warm grey
        case DownloadStatus::Downloading: return c("#c15f3c");  // terracotta
        case DownloadStatus::Paused:      return c("#b8893b");  // ochre
        case DownloadStatus::Completed:   return c("#6b7b52");  // olive
        case DownloadStatus::Failed:      return c("#a6472f");  // brick
    }
    return c("#9a8f82");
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
    return mapAll(QStringLiteral(R"QSS(
QWidget { color: #2b2622; font-size: 13px; }
QMainWindow, QWidget#central, QWidget#page, QScrollArea, QWidget#scrollBody { background: #f5efe3; }
QScrollArea { border: none; }

/* Sidebar */
QWidget#sidebar { background: #efe7d9; border-right: 1px solid #e3dacb; }
QLabel#brandName { font-size: 15px; font-weight: 700; }
QLabel#brandState { font-size: 11px; font-weight: 600; color: #55733f; }
QLabel#brandMark { background: #f4e1d6; border-radius: 10px; }
QLabel#sideHead { font-size: 10px; font-weight: 700; color: #8c8176; letter-spacing: 1px; }
QPushButton#nav, QPushButton#filter {
    text-align: left; background: transparent; border: none; border-radius: 7px;
    color: #6b6158; font-weight: 400;
}
QPushButton#nav { padding: 8px 10px; font-size: 13px; }
QPushButton#filter { padding: 6px 8px; font-size: 12px; }
QPushButton#nav:hover, QPushButton#filter:hover { background: #e8dfcf; color: #2b2622; }
QPushButton#nav:checked, QPushButton#filter:checked {
    background: #e4d9c6; color: #2b2622; font-weight: 600;
}
QFrame#storage { background: #f8f3ea; border: 1px solid #e3dacb; border-radius: 12px; }

/* Toolbar */
QWidget#toolbar { background: #efe7d9; border-bottom: 1px solid #e3dacb; }
QLineEdit#search {
    background: #fbf7ef; border: 1px solid #ddd2c0; border-radius: 8px;
    padding: 7px 10px 7px 32px; font-size: 12px;
}
QLineEdit#search:focus { border: 1px solid #c15f3c; }
QLabel#kbd { color: #8c8176; font-size: 10px; font-family: monospace; background: transparent; }
QLabel#speedChip {
    background: #fbf7ef; border: 1px solid #e3dacb; border-radius: 8px; padding: 5px 10px;
    font-family: monospace; font-size: 12px;
}

/* Page text */
QLabel#sub { color: #6b6158; font-size: 13px; }
QLabel#sectionTitle { font-size: 16px; font-weight: 600; }
QLabel#cardTitle { font-size: 15px; font-weight: 600; background: transparent; }
QLabel#rowLabel { font-size: 13px; background: transparent; }
QLabel#fileName { font-size: 12px; font-weight: 600; background: transparent; }
QLabel#activeName { font-size: 13px; font-weight: 600; background: transparent; }
QLabel#meta { color: #6b6158; font-size: 11px; background: transparent; }
QLabel#mono { font-family: monospace; font-size: 11px; color: #6b6158; background: transparent; }
QLabel#bigPercent { color: #c15f3c; font-size: 26px; font-weight: 700; background: transparent; }
QLabel#infoKey { color: #6b6158; font-size: 11px; font-weight: 600; background: transparent; }
QLabel#infoVal { font-size: 13px; background: transparent; }

/* Cards and rows */
QFrame#card { background: #fbf7ef; border: 1px solid #e3dacb; border-radius: 12px; }
QFrame#activeCard { background: #fdf8f1; border: 1px solid #c15f3c; border-radius: 12px; }
QFrame#histRow { background: #fbf7ef; border: 1px solid #e3dacb; border-radius: 10px; }
QFrame#histRow:hover { border: 1px solid #d3c4ad; background: #fdfaf4; }
QFrame#banner { background: #f5e7c9; border: 1px solid #ead3a4; border-radius: 9px; }
QFrame#queueBanner { background: #f4e1d6; border-radius: 9px; }
QFrame#segChip { background: #f5efe3; border: 1px solid #e3dacb; border-radius: 8px; }
QLabel#typeChip { border-radius: 8px; }

/* Buttons */
QPushButton {
    background: #fbf8f2; color: #2b2622; border: 1px solid #dcd1bf;
    border-radius: 7px; padding: 6px 10px; font-size: 12px; font-weight: 600;
}
QPushButton:hover   { background: #f1e9dc; }
QPushButton:pressed { background: #e6dccb; }
QPushButton:disabled { color: #b0a593; background: #f4efe6; border-color: #e5dccd; }
QPushButton#primary { background: #c15f3c; color: #ffffff; border: 1px solid #c15f3c; }
QPushButton#primary:hover   { background: #cd6b47; border-color: #cd6b47; }
QPushButton#primary:pressed { background: #ab5131; border-color: #ab5131; }
QPushButton#primary:disabled { background: #e3b8a6; border-color: #e3b8a6; color: #fbf3ee; }
QPushButton#danger { color: #a6472f; border-color: #e7c4b8; background: #fbf3ef; }
QPushButton#danger:hover { background: #f5ddd5; }
QPushButton#ghost { background: #ebe3d5; border: none; padding: 3px 8px; font-size: 11px; }
QPushButton#ghost:hover { background: #e2d8c6; }
QPushButton#tab {
    background: transparent; border: none; color: #6b6158; padding: 7px 11px;
}
QPushButton#tab:hover { background: #ebe3d5; color: #2b2622; }
QPushButton#tab:checked { background: #f4e1d6; color: #c15f3c; }

/* Fields */
QLineEdit, QSpinBox, QComboBox, QTimeEdit {
    background: #fdfbf7; color: #2b2622; border: 1px solid #dcd1bf;
    border-radius: 7px; padding: 6px 10px; font-size: 12px;
    selection-background-color: #e8cdbf; selection-color: #2b2622;
}
QLineEdit:focus, QSpinBox:focus, QComboBox:focus { border: 1px solid #c15f3c; }
QLineEdit:disabled, QSpinBox:disabled, QComboBox:disabled, QTimeEdit:disabled {
    color: #a39887; background: #f4efe6; border-color: #e5dccd;
}
QComboBox::drop-down { border: none; width: 22px; }
QComboBox QAbstractItemView {
    background: #fdfbf7; border: 1px solid #dcd1bf; selection-background-color: #f4e1d6;
    selection-color: #2b2622; outline: none;
}
QSpinBox::up-button, QSpinBox::down-button { width: 16px; border: none; }

/* Status bar */
QWidget#statusBand { background: #efe7d9; border-top: 1px solid #e3dacb; }
QLabel#statusText { color: #6b6158; font-size: 11px; background: transparent; }
QLabel#statusStrong { color: #2b2622; font-size: 11px; font-weight: 600; background: transparent; }
QLabel#statusSpeed { font-family: monospace; font-size: 11px; background: transparent; }

/* Dialogs */
QDialog, QMessageBox, QFileDialog { background: #f5efe3; }
QLabel { background: transparent; }

/* Scrollbars */
QScrollBar:vertical { background: transparent; width: 10px; margin: 2px; }
QScrollBar::handle:vertical { background: #d7cbb6; border-radius: 4px; min-height: 30px; }
QScrollBar::handle:vertical:hover { background: #c7b8a0; }
QScrollBar::add-line, QScrollBar::sub-line { height: 0; width: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QScrollBar:horizontal { height: 0; }

/* Tooltips */
QToolTip {
    background: #2b2622; color: #f5efe3; border: none;
    border-radius: 6px; padding: 5px 8px;
}
)QSS"));
}

inline void applyColors(QApplication& app);

inline void apply(QApplication& app) {
    app.setStyle(QStyleFactory::create("Fusion"));
    registerFonts();

    // A point-based base font (so widget setFont and delegate size tweaks work;
    // a pixel font-size in the stylesheet would override setFont everywhere).
    QFont base = app.font();
    if (QFontDatabase::families().contains("Inter")) base.setFamily("Inter");
    base.setPointSize(10);
    app.setFont(base);

    applyColors(app);
}

// The palette and the stylesheet for the current look (light or dark). Called
// again when the theme changes.
inline void applyColors(QApplication& app) {
    QPalette p;
    p.setColor(QPalette::Window, paper());
    p.setColor(QPalette::WindowText, ink());
    p.setColor(QPalette::Base, panel());
    p.setColor(QPalette::AlternateBase, paper());
    p.setColor(QPalette::Text, ink());
    p.setColor(QPalette::Button, c("#efe7d8"));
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
