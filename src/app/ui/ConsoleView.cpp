#include "ui/ConsoleView.hpp"

#include "ui/Style.hpp"
#include "ui/Widgets.hpp"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
constexpr std::size_t KEPT = 500;
}

ConsoleView::ConsoleView(QWidget* parent) : QWidget(parent)
{
    auto* layout = makeOwned<QVBoxLayout>(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_log = makeOwned<QPlainTextEdit>();
    m_log->setObjectName("console");
    m_log->setReadOnly(true);
    m_log->setAccessibleName("Console log");
    m_log->setFocusPolicy(Qt::StrongFocus);
    layout->addWidget(m_log, 1);

    QHBoxLayout* row = nullptr;
    QWidget* bar = Widgets::strip("panel", 32, &row);
    row->addWidget(Widgets::label(">", "secondary"));
    m_input = makeOwned<QLineEdit>();
    m_input->setObjectName("command");
    m_input->setPlaceholderText("solver.nu = 0.002");
    m_input->setAccessibleName("Command");
    m_input->setToolTip("A key and a value, or run, stop, help. Up and Down recall lines.");
    m_input->installEventFilter(this);
    row->addWidget(m_input, 1);
    layout->addWidget(bar);

    connect(m_input, &QLineEdit::returnPressed, this, [this] {
        const QString line = m_input->text().trimmed();
        if (line.isEmpty())
            return;
        m_history.removeAll(line);
        m_history << line;
        m_at = static_cast<int>(m_history.size());
        m_input->clear();
        emit entered(line);
    });
}

void ConsoleView::print(const QString& text, Line kind)
{
    QTextCharFormat format;
    format.setForeground(kind == Line::PROBLEM ? Style::theme().bad : Style::theme().ink);
    format.setFontWeight(kind == Line::COMMAND ? QFont::Bold : QFont::Normal);
    QTextCursor cursor(m_log->document());
    cursor.movePosition(QTextCursor::End);
    if (!m_log->document()->isEmpty())
        cursor.insertBlock();
    cursor.insertText(text, format);
}

void ConsoleView::add(const QString& text, Line kind)
{
    m_lines.emplace_back(text, kind);
    if (m_lines.size() > KEPT)
    {
        m_lines.pop_front();
        refresh();
    }
    else
    {
        print(text, kind);
    }
    m_log->verticalScrollBar()->setValue(m_log->verticalScrollBar()->maximum());
}

QString ConsoleView::text() const { return m_log->toPlainText(); }

void ConsoleView::refresh()
{
    m_log->clear();
    for (const auto& [text, kind] : m_lines)
        print(text, kind);
    m_log->verticalScrollBar()->setValue(m_log->verticalScrollBar()->maximum());
}

bool ConsoleView::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_input && event->type() == QEvent::KeyPress)
    {
        const int key = static_cast<QKeyEvent*>(event)->key();
        if (key == Qt::Key_Up || key == Qt::Key_Down)
        {
            const int size = static_cast<int>(m_history.size());
            m_at = std::clamp(m_at + (key == Qt::Key_Up ? -1 : 1), 0, size);
            m_input->setText(m_at < size ? m_history[m_at] : QString());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}
