#pragma once

#include <QString>
#include <QWidget>

#include <functional>
#include <vector>

class QLabel;
class QLineEdit;
class QListWidget;

/** @brief One thing the search box can find. */
struct SearchEntry
{
    QString               name;      ///< Command, case, object or setting label.
    QString               kind;      ///< "Command", "Case", "Object" or the owning object.
    QString               value;     ///< Current value of a setting.
    QString               key;       ///< Case-file key of a setting.
    QString               keywords;  ///< Searched as well, not shown.
    std::function<void()> run;
};

/**
 * @brief The Ctrl+K search box, drawn over the whole window.
 *
 * Every word typed must occur in the name, kind, key or keywords. Up and Down
 * choose, Enter runs, Escape or a click outside closes.
 */
class CommandPalette : public QWidget
{
    Q_OBJECT

public:
    /** @brief @param window The widget to cover; becomes the parent. */
    explicit CommandPalette(QWidget* window);

    /** @brief Shows the box over the window with these entries. */
    void open(std::vector<SearchEntry> entries);

    /** @brief Hides the box and returns the focus. */
    void dismiss();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void filter(const QString& text);
    void activate(int row);
    void place();

    std::vector<SearchEntry> m_entries;
    std::vector<int>         m_hits;  ///< Indices into m_entries, one per list row.
    QWidget*                 m_panel{nullptr};
    QLineEdit*               m_input{nullptr};
    QListWidget*             m_list{nullptr};
    QLabel*                  m_empty{nullptr};
    QWidget*                 m_before{nullptr};  ///< Had the focus.
};
