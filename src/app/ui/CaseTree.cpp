#include "ui/CaseTree.hpp"

#include "ui/Style.hpp"

#include <QPainter>
#include <QSignalBlocker>
#include <QStyledItemDelegate>

namespace
{
enum Role
{
    ID = Qt::UserRole,
    ICON,
    TAG,
    FIX,
    EDITED,
    SEARCH,
    SHOWN  ///< The case has this object.
};

constexpr int ROW_HEIGHT = 26;

/// Paints a whole tree row, as in the design: icon, name, then Fix, ring or tag.
class RowDelegate : public QStyledItemDelegate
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
        const bool group   = !index.parent().isValid();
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

        const auto* tree = qobject_cast<const QTreeWidget*>(option.widget);
        int left = r.left() + (group ? 6 : 24);
        painter->setPen(theme.ink);
        if (group)
        {
            painter->setFont(Style::uiFont(11));
            painter->setPen(theme.ink2);
            painter->drawText(QRect(left, r.top(), 14, r.height()), Qt::AlignCenter,
                              tree && tree->isExpanded(index) ? "▾" : "▸");
            left += 21;
        }
        else
        {
            Style::paintIcon(*painter, index.data(ICON).toString(),
                             QRectF(left, r.center().y() - 7.5, 16, 16));
            left += 23;
        }

        int right = r.right() - 9;
        if (index.data(FIX).toBool())
        {
            painter->setFont(Style::uiFont(14, true));
            painter->setPen(theme.bad);
            const int w = painter->fontMetrics().horizontalAdvance("Fix");
            painter->drawText(QRect(right - w, r.top(), w + 1, r.height()), Qt::AlignVCenter,
                              "Fix");
            right -= w + 7;
        }
        else if (index.data(EDITED).toBool())
        {
            painter->setRenderHint(QPainter::Antialiasing);
            painter->setPen(QPen(theme.ink, 1.5));
            painter->drawEllipse(QPointF(right - 4, r.center().y() + 1), 3, 3);
            right -= 14;
        }
        else if (const QString tag = index.data(TAG).toString(); !tag.isEmpty())
        {
            painter->setFont(Style::uiFont(13));
            painter->setPen(theme.ink2);
            const int w = painter->fontMetrics().horizontalAdvance(tag);
            painter->drawText(QRect(right - w, r.top(), w + 1, r.height()), Qt::AlignVCenter, tag);
            right -= w + 7;
        }

        painter->setFont(Style::uiFont(14, group));
        painter->setPen(theme.ink);
        const QRect name(left, r.top(), right - left, r.height());
        painter->drawText(name, Qt::AlignVCenter,
                          painter->fontMetrics().elidedText(index.data().toString(),
                                                            Qt::ElideRight, name.width()));

        if (tree && tree->hasFocus() && tree->currentIndex() == index)
        {
            painter->setPen(QPen(theme.dye, 2));
            painter->setBrush(Qt::NoBrush);
            painter->drawRect(r.adjusted(1, 1, -1, -1));
        }
        painter->restore();
    }
};
}  // namespace

CaseTree::CaseTree(QWidget* parent) : QTreeWidget(parent)
{
    setHeaderHidden(true);
    setRootIsDecorated(false);
    setIndentation(0);
    setMouseTracking(true);
    setExpandsOnDoubleClick(false);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setItemDelegate(makeOwned<RowDelegate>(this));
    setAccessibleName("Case tree");
    build(CaseDocument());

    connect(this, &QTreeWidget::itemClicked, this, [](QTreeWidgetItem* item) {
        if (!item->parent())
            item->setExpanded(!item->isExpanded());
    });
    connect(this, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (item && item->parent())
            emit objectSelected(item->data(0, ID).toString());
    });
}

void CaseTree::paintEvent(QPaintEvent* event)
{
    QTreeWidget::paintEvent(event);
    for (int g = 0; g < topLevelItemCount(); ++g)
        if (!topLevelItem(g)->isHidden())
            return;
    QPainter painter(viewport());
    painter.setFont(Style::uiFont());
    painter.setPen(Style::theme().ink2);
    painter.drawText(viewport()->rect().adjusted(16, 16, -16, -16),
                     Qt::AlignTop | Qt::TextWordWrap,
                     "Nothing matches. Clear the filter to see the whole case.");
}

void CaseTree::build(const CaseDocument& document)
{
    QStringList ids;
    for (const SettingObject& object : document.objects())
        ids << object.id;
    if (ids == m_ids)
        return;
    m_ids = ids;
    const QString selected =
        currentItem() ? currentItem()->data(0, ID).toString() : QString();
    QStringList closed;
    for (int g = 0; g < topLevelItemCount(); ++g)
        if (!topLevelItem(g)->isExpanded())
            closed << topLevelItem(g)->text(0);
    {
        const QSignalBlocker quiet(this);
        clear();
        QTreeWidgetItem* group = nullptr;
        for (const SettingObject& object : document.objects())
        {
            if (!group || group->text(0) != object.group)
            {
                group = makeOwned<QTreeWidgetItem>(this, QStringList{object.group});
                group->setFlags(Qt::ItemIsEnabled);
                group->setExpanded(!closed.contains(object.group));
            }
            auto* item = makeOwned<QTreeWidgetItem>(group, QStringList{object.name});
            item->setData(0, ID, object.id);
            item->setData(0, ICON, object.icon);
            if (object.id == selected)
                setCurrentItem(item);
        }
    }
    // The side of another mesh may be gone.
    if (!selected.isEmpty() && !currentItem())
        select("domain");
}

void CaseTree::refresh(const CaseDocument& document)
{
    build(document);
    for (int g = 0; g < topLevelItemCount(); ++g)
    {
        for (int k = 0; k < topLevelItem(g)->childCount(); ++k)
        {
            QTreeWidgetItem* item = topLevelItem(g)->child(k);
            const QString id      = item->data(0, ID).toString();
            for (const SettingObject& object : document.objects())
            {
                if (object.id != id)
                    continue;
                bool fix     = false;
                bool edited  = false;
                QString text = document.objectName(object);
                for (const Setting& s : document.settings())
                {
                    if (s.objectId != id)
                        continue;
                    fix    = fix || !document.problem(s).isEmpty();
                    edited = edited || document.isEdited(s.key);
                    text += ' ' + document.label(s) + ' ' + s.key;
                }
                item->setText(0, document.objectName(object));
                item->setData(0, SHOWN, document.isShown(object));
                item->setData(0, TAG, document.objectTag(object));
                item->setData(0, FIX, fix);
                item->setData(0, EDITED, edited);
                item->setData(0, SEARCH, text);
                item->setData(0, Qt::AccessibleTextRole,
                              document.objectName(object)
                                  + (fix ? ", needs fixing" : edited ? ", edited" : ""));
            }
        }
    }
    applyFilter();
    viewport()->update();
}

void CaseTree::setFilter(const QString& text, bool editedOnly)
{
    m_filter     = text;
    m_editedOnly = editedOnly;
    applyFilter();
}

void CaseTree::applyFilter()
{
    for (int g = 0; g < topLevelItemCount(); ++g)
    {
        QTreeWidgetItem* group = topLevelItem(g);
        bool any = false;
        for (int k = 0; k < group->childCount(); ++k)
        {
            QTreeWidgetItem* item = group->child(k);
            const bool show = item->data(0, SHOWN).toBool() && (m_filter.isEmpty()
                               || item->data(0, SEARCH).toString().contains(m_filter,
                                                                            Qt::CaseInsensitive))
                              && (!m_editedOnly || item->data(0, EDITED).toBool());
            item->setHidden(!show);
            any = any || show;
        }
        group->setHidden(!any);
        if (any && (!m_filter.isEmpty() || m_editedOnly))
            group->setExpanded(true);
    }
}

void CaseTree::select(const QString& objectId)
{
    for (int g = 0; g < topLevelItemCount(); ++g)
        for (int k = 0; k < topLevelItem(g)->childCount(); ++k)
            if (topLevelItem(g)->child(k)->data(0, ID).toString() == objectId)
            {
                topLevelItem(g)->setExpanded(true);
                setCurrentItem(topLevelItem(g)->child(k));
                return;
            }
}
