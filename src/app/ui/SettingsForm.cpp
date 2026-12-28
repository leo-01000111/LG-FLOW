#include "ui/SettingsForm.hpp"

#include "ui/Style.hpp"
#include "ui/Widgets.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QKeyEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QStylePainter>
#include <QVBoxLayout>

#include <algorithm>

namespace
{
constexpr int CONTROL_WIDTH = 142;
constexpr int CONTROL_HEIGHT = 26;

void restyle(QWidget* widget, const char* property, bool on)
{
    if (widget->property(property).toBool() == on)
        return;
    widget->setProperty(property, on);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
}

/// The dye bar down the left edge of the form heading.
class Heading : public QWidget
{
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter painter(this);
        painter.fillRect(QRect(0, 0, 4, height() - 1), Style::theme().dye);
        painter.fillRect(QRect(0, height() - 1, width(), 1), Style::theme().soft);
    }
};
}  // namespace

SettingsForm::SettingsForm(CaseDocument& document, QWidget* parent)
    : QScrollArea(parent), m_document(document)
{
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::NoFocus);
}

void SettingsForm::setObject(const QString& objectId)
{
    m_object = objectId;
    m_built.clear();
    refresh();
}

void SettingsForm::setShowKeys(bool on)
{
    m_showKeys = on;
    for (Row& row : m_rows)
        row.key->setVisible(on);
}

QString SettingsForm::shownKeys() const
{
    QString keys = m_object;
    for (const Setting& s : m_document.settings())
        if (s.objectId == m_object && m_document.isVisible(s))
            keys += '|' + s.key + m_document.label(s);
    for (const SettingObject& object : m_document.objects())
        if (object.id == m_object)
            keys += m_document.objectName(object);
    return keys;
}

void SettingsForm::refresh()
{
    if (shownKeys() != m_built)
    {
        const QString focused = QApplication::focusWidget()
                                    ? QApplication::focusWidget()->objectName()
                                    : QString();
        rebuild();
        if (!focused.isEmpty())
            if (auto* w = findChild<QWidget*>(focused))
                w->setFocus(Qt::OtherFocusReason);
    }
    for (Row& row : m_rows)
        update(row);
}

void SettingsForm::rebuild()
{
    m_built = shownKeys();
    m_rows.clear();

    // The old page may hold the widget whose signal got us here.
    if (QWidget* old = takeWidget())
    {
        old->hide();
        old->deleteLater();
    }

    auto* page = makeOwned<QWidget>();
    page->setProperty("role", "panel");
    auto* layout = makeOwned<QVBoxLayout>(page);
    layout->setContentsMargins(0, 0, 0, 24);
    layout->setSpacing(0);

    for (const SettingObject& object : m_document.objects())
    {
        if (object.id != m_object)
            continue;
        auto* head   = makeOwned<Heading>();
        auto* column = makeOwned<QVBoxLayout>(head);
        column->setContentsMargins(12, 12, 12, 10);
        column->setSpacing(4);
        auto* title = makeOwned<QLabel>(m_document.objectName(object));
        title->setProperty("role", "heading");
        title->setWordWrap(true);
        auto* text = makeOwned<QLabel>(object.description);
        text->setProperty("role", "secondary");
        text->setWordWrap(true);
        column->addWidget(title);
        column->addWidget(text);
        layout->addWidget(head);
    }

    QString section;
    QVBoxLayout* body = nullptr;
    for (const Setting& setting : m_document.settings())
    {
        if (setting.objectId != m_object || !m_document.isVisible(setting))
            continue;

        if (setting.section != section)
        {
            section = setting.section;
            const QString id   = m_object + "/" + section;
            const bool    open = !m_closed.contains(id);
            // A closed section says how much it hides.
            const auto hidden = std::ranges::count_if(
                m_document.settings(), [&](const Setting& s) {
                    return s.objectId == m_object && s.section == section
                           && m_document.isVisible(s);
                });
            auto* header = makeOwned<QPushButton>(
                section
                + (open ? QString("  ▾")
                        : QString("  ·  %1 setting%2  ▸").arg(hidden).arg(hidden > 1 ? "s" : "")));
            header->setObjectName("section:" + id);
            header->setProperty("kind", "section");
            header->setFocusPolicy(Qt::TabFocus);
            header->setAccessibleName(section + (open ? ", expanded" : ", collapsed"));
            connect(header, &QPushButton::clicked, this, [this, id] {
                if (!m_closed.remove(id))
                    m_closed.insert(id);
                m_built.clear();
                refresh();
            });
            layout->addSpacing(6);
            layout->addWidget(header);
            auto* holder = makeOwned<QWidget>();
            body = makeOwned<QVBoxLayout>(holder);
            body->setContentsMargins(12, 0, 12, 0);
            body->setSpacing(2);
            // Shown before it has a parent, it would count as an opaque window and keep
            // old pixels when its rows move.
            layout->addWidget(holder);
            holder->setVisible(open);
        }

        Row row;
        row.setting = &setting;
        auto* line = makeOwned<QHBoxLayout>();
        line->setContentsMargins(0, 2, 0, 2);
        line->setSpacing(6);

        const QString label = m_document.label(setting);
        row.label = makeOwned<QLabel>(label);
        row.label->setWordWrap(true);
        row.reset = makeOwned<QPushButton>();
        row.reset->setObjectName("reset:" + setting.key);
        row.reset->setProperty("kind", "reset");
        row.reset->setFocusPolicy(Qt::TabFocus);
        row.reset->setAccessibleName("Reset " + label);
        connect(row.reset, &QPushButton::clicked, this, [this, key = setting.key] {
            emit changeRequested(key, m_document.loadedValue(key));
            reload(key);
            emit committed();
        });
        line->addWidget(row.label, 0);
        line->addWidget(row.reset, 0, Qt::AlignVCenter);
        line->addStretch(1);

        const QString help = setting.help
                             + (setting.unit.isEmpty() ? QString() : " Unit: " + setting.unit + ".");
        QWidget* control = nullptr;
        if (setting.type == SettingType::CHOICE)
        {
            row.combo = makeOwned<ComboBox>();
            for (const Choice& c : setting.choices)
                if (m_document.offers(setting, c.value) || m_document.value(setting.key) == c.value)
                    row.combo->addItem(c.label, c.value);
            row.combo->setFocusPolicy(Qt::StrongFocus);
            row.combo->installEventFilter(this);
            connect(row.combo, &QComboBox::activated, this,
                    [this, key = setting.key, box = row.combo](int index) {
                        emit changeRequested(key, box->itemData(index).toString());
                        emit committed();
                    });
            control = row.combo;
        }
        else
        {
            row.frame = makeOwned<QFrame>();
            auto* inside = makeOwned<QHBoxLayout>(row.frame);
            inside->setContentsMargins(1, 1, 1, 1);
            inside->setSpacing(0);
            row.edit = makeOwned<QLineEdit>();
            row.edit->installEventFilter(this);
            inside->addWidget(row.edit, 1);
            if (!setting.unit.isEmpty())
                inside->addWidget(makeOwned<QLabel>(setting.unit));
            if (setting.key.endsWith(".file"))
            {
                auto* browse = makeOwned<QPushButton>("…");
                browse->setObjectName("browse:" + setting.key);
                browse->setProperty("kind", "reset");
                browse->setFocusPolicy(Qt::TabFocus);
                browse->setToolTip("Choose a file");
                browse->setAccessibleName("Choose a file for " + label);
                connect(browse, &QPushButton::clicked, this,
                        [this, key = setting.key] { chooseFile(key); });
                inside->addWidget(browse);
            }
            if (setting.type != SettingType::TEXT)
            {
                row.edit->setAlignment(Qt::AlignRight);
                row.edit->setFont(Style::monoFont());
                row.edit->setStyleSheet("font-family: \"" + Style::monoFont().family()
                                        + "\"; font-size: 13px;");
            }
            if (setting.type == SettingType::DERIVED)
            {
                row.edit->setReadOnly(true);
                row.edit->setFocusPolicy(Qt::NoFocus);
                row.frame->setProperty("role", "derived");
            }
            else
            {
                row.frame->setProperty("role", "input");
                connect(row.edit, &QLineEdit::textEdited, this,
                        [this, key = setting.key](const QString& text) {
                            emit changeRequested(key, text);
                        });
                connect(row.edit, &QLineEdit::editingFinished, this, &SettingsForm::committed);
            }
            control = row.frame;
        }
        QWidget* input = row.combo ? static_cast<QWidget*>(row.combo) : row.edit;
        input->setObjectName(setting.key);
        input->setAccessibleName(label);
        input->setAccessibleDescription(help);
        input->setToolTip(help);
        row.label->setBuddy(input);
        row.label->setToolTip(help);
        control->setFixedSize(CONTROL_WIDTH, CONTROL_HEIGHT);
        line->addWidget(control);
        body->addLayout(line);

        row.message = makeOwned<QLabel>();
        row.message->setProperty("role", "bad");
        row.message->setWordWrap(true);
        body->addWidget(row.message);
        row.key = makeOwned<QLabel>(setting.type == SettingType::DERIVED ? "worked out"
                                                                         : setting.key);
        row.key->setProperty("role", "secondary");
        row.key->setStyleSheet("font-family: \"" + Style::monoFont().family()
                               + "\"; font-size: 13px;");
        row.key->setTextInteractionFlags(Qt::TextSelectableByMouse);
        row.key->setVisible(m_showKeys);
        body->addWidget(row.key);
        m_rows.push_back(row);
    }
    if (m_object == "export")
    {
        auto* button = makeOwned<QPushButton>("Export results…");
        button->setObjectName("exportResults");
        button->setFocusPolicy(Qt::TabFocus);
        button->setToolTip("Write result.vtu and history.csv of the shown result");
        connect(button, &QPushButton::clicked, this, &SettingsForm::exportRequested);
        auto* row = makeOwned<QHBoxLayout>();
        row->setContentsMargins(12, 10, 12, 0);
        row->addWidget(button);
        auto* report = makeOwned<QPushButton>("Write a report…");
        report->setObjectName("writeReport");
        report->setFocusPolicy(Qt::TabFocus);
        report->setToolTip("One page with the pictures, forces and settings of the shown result");
        connect(report, &QPushButton::clicked, this, &SettingsForm::reportRequested);
        row->addWidget(report);
        row->addStretch(1);
        layout->addLayout(row);
    }
    layout->addStretch(1);
    setWidget(page);
}

void SettingsForm::update(Row& row)
{
    const Setting& setting = *row.setting;
    const QString  value   = m_document.value(setting.key);
    const QString  problem = m_document.problem(setting);
    const bool     changed = m_document.isEdited(setting.key);

    if (row.combo)
    {
        int index = -1;
        for (int i = 0; i < row.combo->count(); ++i)
            if (row.combo->itemData(i).toString().compare(value, Qt::CaseInsensitive) == 0)
                index = i;
        if (index < 0)
        {
            row.combo->addItem(value, value);
            index = row.combo->count() - 1;
        }
        row.combo->setCurrentIndex(index);
        restyle(row.combo, "invalid", !problem.isEmpty());
    }
    else
    {
        // Never rewrite the text under the user's cursor.
        if (!row.edit->hasFocus() && row.edit->text() != value)
        {
            row.edit->setText(value);
            row.edit->setCursorPosition(0);
        }
        if (setting.type != SettingType::DERIVED)
            restyle(row.frame, "invalid", !problem.isEmpty());
    }

    row.reset->setVisible(changed);
    const QString was = m_document.loadedValue(setting.key);
    row.reset->setToolTip("Edited. Click to go back to "
                          + (was.isEmpty() ? QString("not set") : was) + ".");
    row.message->setText(problem);
    row.message->setVisible(!problem.isEmpty());
}

void SettingsForm::chooseFile(const QString& key)
{
    const QFileInfo now(QFileInfo(m_document.path()).dir(), m_document.value(key));
    const QString   path = QFileDialog::getOpenFileName(
        this, "Choose a file", now.absolutePath(),
        key == "mesh.file"     ? "Meshes and drawings (*.msh *.draw *.sketch)"
        : key == "section.file" ? "Text files (*.txt *.dat *.csv *.xy);;All files (*)"
        : m_document.is3D() ? "STL files (*.stl)"
                               : "Text files (*.txt *.dat *.csv);;All files (*)");
    if (path.isEmpty())
        return;
    emit changeRequested(key, path);
    reload(key);
    emit committed();
}

void SettingsForm::reload(const QString& key)
{
    for (Row& row : m_rows)
        if (row.edit && row.setting->key == key)
        {
            row.edit->setText(m_document.value(key));
            row.edit->setCursorPosition(row.edit->hasFocus() ? row.edit->text().size() : 0);
        }
}

void SettingsForm::focusSetting(const QString& key)
{
    const Setting* setting = m_document.find(key);
    if (!setting)
        return;
    if (m_closed.remove(setting->objectId + "/" + setting->section))
        m_built.clear();
    refresh();
    for (const Row& row : m_rows)
    {
        if (row.setting != setting)
            continue;
        QWidget* input = row.combo ? static_cast<QWidget*>(row.combo) : row.edit;
        widget()->layout()->activate();
        ensureWidgetVisible(input, 0, 80);
        input->setFocus(Qt::ShortcutFocusReason);
    }
}

bool SettingsForm::eventFilter(QObject* watched, QEvent* event)
{
    if (auto* edit = qobject_cast<QLineEdit*>(watched))
    {
        if (event->type() == QEvent::ShortcutOverride)
        {
            const auto* key = static_cast<QKeyEvent*>(event);
            if (key->matches(QKeySequence::Undo) || key->matches(QKeySequence::Redo))
            {
                event->ignore();
                return true;
            }
        }
        if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut)
        {
            auto* frame = qobject_cast<QFrame*>(edit->parentWidget());
            if (frame && frame->property("role") == "input")
                restyle(frame, "focused", event->type() == QEvent::FocusIn);
        }
    }
    // The wheel scrolls the form, it does not change a choice by accident.
    if (event->type() == QEvent::Wheel && qobject_cast<QComboBox*>(watched))
    {
        event->ignore();
        return true;
    }
    return QScrollArea::eventFilter(watched, event);
}
