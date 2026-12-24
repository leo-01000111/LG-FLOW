#pragma once

#include <QString>
#include <QStringList>
#include <QWidget>

#include <deque>
#include <utility>

class QLineEdit;
class QPlainTextEdit;

/** @brief A log of what happened with a command line under it. */
class ConsoleView : public QWidget
{
    Q_OBJECT

public:
    /** @brief How a line is printed. */
    enum class Line
    {
        PLAIN,
        COMMAND,
        PROBLEM
    };

    explicit ConsoleView(QWidget* parent = nullptr);

    /** @brief Appends a line; the oldest go after a few hundred. */
    void add(const QString& text, Line kind);

    /** @brief Everything in the log. */
    [[nodiscard]] QString text() const;

    /** @brief Redraws after a theme change. */
    void refresh();

signals:
    void entered(const QString& line);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void print(const QString& text, Line kind);

    QPlainTextEdit*                      m_log{nullptr};
    QLineEdit*                           m_input{nullptr};
    std::deque<std::pair<QString, Line>> m_lines;
    QStringList                          m_history;  ///< Lines typed, oldest first.
    int                                  m_at{0};    ///< Position while browsing them.
};
