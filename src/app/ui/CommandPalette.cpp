#include "ui/CommandPalette.hpp"

#include "ui/Style.hpp"

#include <QApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPainter>
#include <QPointer>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>
#include <array>

namespace
{
constexpr std::size_t LIMIT = 40;
constexpr int WIDTH      = 660;
constexpr int ROW_HEIGHT = 48;

enum Role
{
    KIND = Qt::UserRole,
    VALUE,
    KEY
};

/// Two lines: name and value, then where it lives and its case-file key.
class HitDelegate : public QStyledItemDelegate
{
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
    {
        return {100, ROW_HEIGHT};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        const Theme& theme = Style::theme();
        const QRect r      = option.rect;
        painter->save();
        if (option.state & QStyle::State_Selected)
        {
            painter->fillRect(r, theme.dyeWash);
            painter->fillRect(QRect(r.left(), r.top(), 4, r.height()), theme.dye);
        }
        else if (option.state & QStyle::State_MouseOver)
        {
            painter->fillRect(r, theme.hover);
        }
        const QRect top(r.left() + 15, r.top() + 5, r.width() - 30, 20);
        const QRect low(r.left() + 15, r.top() + 25, r.width() - 30, 18);

        painter->setFont(Style::uiFont(13));
        painter->setPen(theme.ink2);
        const QString value = index.data(VALUE).toString();
        painter->drawText(top, Qt::AlignRight | Qt::AlignVCenter, value);
        const int taken = painter->fontMetrics().horizontalAdvance(value) + 14;
        painter->drawText(low, Qt::AlignLeft | Qt::AlignVCenter, index.data(KIND).toString());
        painter->setFont(Style::monoFont(13));
        painter->drawText(low, Qt::AlignRight | Qt::AlignVCenter, index.data(KEY).toString());

        painter->setFont(Style::uiFont());
        painter->setPen(theme.ink);
        painter->drawText(top, Qt::AlignLeft | Qt::AlignVCenter,
                          painter->fontMetrics().elidedText(index.data().toString(),
                                                            Qt::ElideRight, top.width() - taken));
        painter->restore();
    }
};
}  // namespace

CommandPalette::CommandPalette(QWidget* window) : QWidget(window)
{
    setObjectName("palette");
    hide();
    window->installEventFilter(this);

    m_panel = makeOwned<QWidget>(this);
    m_panel->setObjectName("palettePanel");
    m_panel->setAttribute(Qt::WA_StyledBackground);
    auto* layout = makeOwned<QVBoxLayout>(m_panel);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);

    m_input = makeOwned<QLineEdit>();
    m_input->setObjectName("paletteInput");
    m_input->setPlaceholderText("Try viscosity, lid or streamlines");
    m_input->setAccessibleName("Find a setting, object or command");
    m_input->installEventFilter(this);
    m_list = makeOwned<QListWidget>();
    m_list->setObjectName("paletteList");
    m_list->setAccessibleName("Search results");
    m_list->setFocusPolicy(Qt::NoFocus);
    m_list->setMouseTracking(true);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setItemDelegate(makeOwned<HitDelegate>(m_list));
    m_empty = makeOwned<QLabel>("Nothing found. Try a setting name or its key.");
    m_empty->setProperty("role", "secondary");
    m_empty->setContentsMargins(16, 16, 16, 16);
    layout->addWidget(m_input);
    layout->addWidget(m_list);
    layout->addWidget(m_empty);

    connect(m_input, &QLineEdit::textChanged, this, &CommandPalette::filter);
    connect(m_list, &QListWidget::itemClicked, this,
            [this](QListWidgetItem* item) { activate(m_list->row(item)); });
}

void CommandPalette::open(std::vector<SearchEntry> entries)
{
    if (!isVisible())
        m_before = QApplication::focusWidget();
    m_entries = std::move(entries);
    setGeometry(parentWidget()->rect());
    raise();
    show();
    m_input->clear();
    filter({});
    m_input->setFocus(Qt::ShortcutFocusReason);
}

void CommandPalette::dismiss()
{
    if (!isVisible())
        return;
    const QPointer<QWidget> back = m_before;
    hide();
    if (back)
        back->setFocus(Qt::OtherFocusReason);
}

void CommandPalette::filter(const QString& text)
{
    const QStringList words = text.split(' ', Qt::SkipEmptyParts);
    m_list->clear();
    m_hits.clear();
    // Matches in the name come first: a word at its start, then anywhere in it,
    // then in the key, the place or the help.
    std::array<std::vector<int>, 3> ranked;
    for (std::size_t k = 0; k < m_entries.size(); ++k)
    {
        const SearchEntry& entry = m_entries[k];
        const QString searched = entry.name + ' ' + entry.kind + ' ' + entry.key + ' '
                                 + entry.keywords;
        if (!std::all_of(words.begin(), words.end(), [&](const QString& word) {
                return searched.contains(word, Qt::CaseInsensitive);
            }))
            continue;
        std::size_t rank = 2;
        if (words.isEmpty() || (' ' + entry.name).contains(' ' + words.first(), Qt::CaseInsensitive))
            rank = 0;
        else if (entry.name.contains(words.first(), Qt::CaseInsensitive))
            rank = 1;
        ranked[rank].push_back(static_cast<int>(k));
    }
    for (const std::vector<int>& group : ranked)
        m_hits.insert(m_hits.end(), group.begin(), group.end());
    if (m_hits.size() > LIMIT)
        m_hits.resize(LIMIT);
    for (const int hit : m_hits)
    {
        const SearchEntry& entry = m_entries[static_cast<std::size_t>(hit)];
        auto* item = makeOwned<QListWidgetItem>(entry.name, m_list);
        item->setData(KIND, entry.kind);
        item->setData(VALUE, entry.value);
        item->setData(KEY, entry.key);
        item->setData(Qt::AccessibleTextRole,
                      entry.name + ", " + entry.kind
                          + (entry.value.isEmpty() ? QString() : ", " + entry.value));
    }
    m_list->setVisible(!m_hits.empty());
    m_empty->setVisible(m_hits.empty());
    if (!m_hits.empty())
        m_list->setCurrentRow(0);
    place();
}

void CommandPalette::place()
{
    const int w = std::min(WIDTH, width() - 32);
    const int rows = static_cast<int>(m_hits.size()) * ROW_HEIGHT;
    const int top = height() * 9 / 100;
    m_list->setFixedHeight(std::max(ROW_HEIGHT, std::min(rows, height() * 52 / 100)));
    m_panel->setFixedWidth(w);
    m_panel->layout()->activate();
    m_panel->resize(w, m_panel->sizeHint().height());
    m_panel->move((width() - w) / 2, top);
}

void CommandPalette::activate(int row)
{
    if (row < 0 || row >= static_cast<int>(m_hits.size()))
        return;
    const auto run = m_entries[static_cast<std::size_t>(m_hits[static_cast<std::size_t>(row)])].run;
    dismiss();
    run();
}

bool CommandPalette::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == parentWidget() && event->type() == QEvent::Resize && isVisible())
    {
        setGeometry(parentWidget()->rect());
        place();
    }
    if (watched == m_input && event->type() == QEvent::ShortcutOverride
        && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape)
    {
        event->accept();
        return true;
    }
    if (watched == m_input && event->type() == QEvent::KeyPress)
    {
        const int key = static_cast<QKeyEvent*>(event)->key();
        const int row = m_list->currentRow();
        const int last = static_cast<int>(m_hits.size()) - 1;
        switch (key)
        {
        case Qt::Key_Down:
            m_list->setCurrentRow(std::min(last, row + 1));
            return true;
        case Qt::Key_Up:
            m_list->setCurrentRow(std::max(0, row - 1));
            return true;
        case Qt::Key_Return:
        case Qt::Key_Enter:
            activate(row);
            return true;
        case Qt::Key_Escape:
            dismiss();
            return true;
        case Qt::Key_Tab:
        case Qt::Key_Backtab:
            return true;  // the focus stays in the box
        default:
            break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void CommandPalette::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.fillRect(rect(), QColor(0, 0, 0, 100));
}

void CommandPalette::mousePressEvent(QMouseEvent* event)
{
    if (!m_panel->geometry().contains(event->position().toPoint()))
        dismiss();
}
