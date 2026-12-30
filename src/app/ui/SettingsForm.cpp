#include "ui/SettingsForm.hpp"

#include "ui/Style.hpp"
#include "ui/Widgets.hpp"

#include <QAbstractButton>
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
#include <QScrollBar>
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

constexpr int ROW_HEIGHT  = 48;
constexpr int LABEL_WIDTH = 100;  ///< Of a label that always fits, also beside a reset ring [px].
constexpr int FIELD_INSET = 16;  ///< Of the fields in an open row.
}  // namespace

class SettingsForm::ObjectRow : public QAbstractButton
{
public:
    explicit ObjectRow(const SettingObject& object) : m_id(object.id), m_icon(object.icon)
    {
        setObjectName("object:" + object.id);
        setToolTip(object.description);
        setCheckable(true);
        setAttribute(Qt::WA_Hover);
        setFocusPolicy(Qt::TabFocus);
        setFixedHeight(ROW_HEIGHT);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    [[nodiscard]] const QString& id() const { return m_id; }
    [[nodiscard]] QSize sizeHint() const override { return {200, ROW_HEIGHT}; }

    void setState(const QString& name, const QString& summary, bool edited, bool bad)
    {
        setText(name);
        m_summary = summary;
        m_edited  = edited;
        m_bad     = bad;
        setAccessibleName(name);
        setAccessibleDescription(summary + (bad ? ", needs fixing" : edited ? ", edited" : ""));
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const Theme& theme = Style::theme();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        if (isChecked())
        {
            painter.fillRect(rect(), theme.dyeWash);
            painter.fillRect(QRect(0, 0, 4, height()), theme.dye);
        }
        else
        {
            if (underMouse())
                painter.fillRect(rect(), theme.hover);
            painter.fillRect(QRect(0, height() - 1, width(), 1), theme.soft);
        }
        constexpr int TEXT = 40;
        const int     right = width() - 32;
        Style::paintIcon(painter, m_icon, QRectF(13, (height() - 16) / 2.0, 16, 16));

        painter.setPen(QPen(theme.ink2, 1.5));
        const QPointF c(width() - 17.0, height() / 2.0);
        painter.drawPolyline(isChecked()
                                 ? QPolygonF{c + QPointF(-4, -2), c + QPointF(0, 2),
                                             c + QPointF(4, -2)}
                                 : QPolygonF{c + QPointF(-2, -4), c + QPointF(2, 0),
                                             c + QPointF(-2, 4)});

        const auto line = [&](int y, int limit, const QString& words) {
            const QString shown =
                painter.fontMetrics().elidedText(words, Qt::ElideRight, limit - TEXT);
            painter.drawText(QRect(TEXT, y, limit - TEXT, 20), Qt::AlignVCenter, shown);
            return TEXT + painter.fontMetrics().horizontalAdvance(shown);
        };
        painter.setPen(theme.ink);
        painter.setFont(Style::uiFont(14, true));
        const int end = line(5, right - 34, text());
        if (m_bad)
        {
            painter.setPen(theme.bad);
            painter.drawText(QRect(end + 8, 5, 40, 20), Qt::AlignVCenter, "Fix");
        }
        else if (m_edited)
        {
            painter.setPen(QPen(theme.ink, 1.5));
            painter.drawEllipse(QPointF(end + 12, 15.5), 3, 3);
        }
        painter.setPen(theme.ink2);
        painter.setFont(Style::uiFont(13));
        line(24, right, m_summary);
        if (hasFocus())
        {
            painter.setBrush(Qt::NoBrush);
            painter.setPen(QPen(theme.dye, 2));
            painter.drawRect(rect().adjusted(1, 1, -1, -1));
        }
    }

private:
    QString m_id;
    QString m_icon;
    QString m_summary;
    bool    m_edited{false};
    bool    m_bad{false};
};

SettingsForm::SettingsForm(CaseDocument& document, QWidget* parent)
    : QScrollArea(parent), m_document(document)
{
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFocusPolicy(Qt::NoFocus);
}

void SettingsForm::showStage(Stage stage, const QString& objectId)
{
    if (stage != m_stage)
        verticalScrollBar()->setValue(0);
    const bool moves = stage != m_stage || objectId != m_object;
    m_stage  = stage;
    m_object = objectId;
    refresh();
    if (!moves)
        return;
    for (ObjectRow* row : m_objects)
        if (row->id() == m_object)
        {
            // The end of its fields first, so that the row itself wins if both do not fit.
            if (!m_rows.empty())
                ensureWidgetVisible(m_rows.back().label, 0, 40);
            ensureWidgetVisible(row, 0, 0);
            horizontalScrollBar()->setValue(0);
        }
}

void SettingsForm::setShowKeys(bool on)
{
    m_showKeys = on;
    for (Row& row : m_rows)
        row.key->setVisible(on);
}

std::vector<std::reference_wrapper<const SettingObject>> SettingsForm::shownObjects() const
{
    std::vector<std::reference_wrapper<const SettingObject>> shown;
    for (const SettingObject& object : m_document.objects())
        if (stageOf(object) == m_stage && m_document.isShown(object))
            shown.emplace_back(object);
    return shown;
}

bool SettingsForm::isTuckedAway(const Setting& setting) const
{
    return setting.more && !m_more.contains(setting.objectId) && !m_document.isEdited(setting.key)
           && m_document.problem(setting).isEmpty();
}

QString SettingsForm::shownKeys() const
{
    QString keys = stageName(m_stage) + '|' + m_object;
    for (const SettingObject& object : shownObjects())
        keys += '|' + object.id;
    for (const Setting& s : m_document.settings())
        if (s.objectId == m_object && m_document.isVisible(s) && !isTuckedAway(s))
            keys += '|' + s.key + m_document.label(s);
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
    for (ObjectRow* row : m_objects)
        for (const SettingObject& object : m_document.objects())
        {
            if (object.id != row->id())
                continue;
            bool edited = false, bad = false;
            for (const Setting& s : m_document.settings())
                if (s.objectId == object.id)
                {
                    edited = edited || m_document.isEdited(s.key);
                    bad    = bad || !m_document.problem(s).isEmpty();
                }
            row->setState(m_document.objectName(object), m_document.summary(object), edited, bad);
        }
}

void SettingsForm::rebuild()
{
    m_built = shownKeys();
    m_rows.clear();
    m_objects.clear();
    const int scrolled = verticalScrollBar()->value();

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

    const auto objects = shownObjects();
    const auto sides   = std::ranges::count_if(
        objects, [](const SettingObject& object) { return !object.side.isEmpty(); });
    bool titled = false;
    for (const SettingObject& object : objects)
    {
        if (!object.side.isEmpty() && !titled)
        {
            titled = true;
            auto* title = makeOwned<QLabel>(QString("Sides  <span style='font-weight:400'>%1</span>")
                                                .arg(sides));
            title->setProperty("role", "title");
            title->setContentsMargins(12, 16, 12, 5);
            layout->addWidget(title);
        }
        auto* row = makeOwned<ObjectRow>(object);
        row->setChecked(object.id == m_object);
        row->installEventFilter(this);
        connect(row, &QAbstractButton::clicked, this, [this, id = object.id] {
            emit objectOpened(id == m_object ? QString() : id);
        });
        layout->addWidget(row);
        m_objects.push_back(row);
        if (object.id == m_object)
            addFields(*layout);
    }
    layout->addStretch(1);
    setWidget(page);
    page->show();
    layout->activate();
    page->adjustSize();
    verticalScrollBar()->setValue(scrolled);
}

void SettingsForm::addFields(QVBoxLayout& layout)
{
    auto* holder = makeOwned<QWidget>();
    holder->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* body = makeOwned<QVBoxLayout>(holder);
    body->setContentsMargins(FIELD_INSET, 8, 12, 12);
    body->setSpacing(2);
    layout.addWidget(holder);

    std::vector<std::reference_wrapper<const Setting>> shown;
    QSet<QString> sections;
    int           hidden = 0;
    for (const Setting& setting : m_document.settings())
    {
        if (setting.objectId != m_object || !m_document.isVisible(setting))
            continue;
        if (isTuckedAway(setting))
        {
            ++hidden;
            continue;
        }
        shown.emplace_back(setting);
        sections.insert(setting.section);
    }
    QString section;
    for (const Setting& setting : shown)
    {
        if (setting.section != section && sections.size() > 1)
        {
            auto* title = makeOwned<QLabel>(setting.section);
            title->setProperty("role", "title");
            title->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
            title->setContentsMargins(0, section.isEmpty() ? 0 : 10, 0, 2);
            body->addWidget(title);
        }
        section = setting.section;
        addField(*body, setting);
    }
    if (hidden > 0)
    {
        auto* more = makeOwned<QPushButton>(QString("%1 more").arg(hidden));
        more->setObjectName("more");
        more->setProperty("kind", "link");
        more->setFocusPolicy(Qt::TabFocus);
        more->setAccessibleName(QString("Show %1 more settings").arg(hidden));
        more->setToolTip("Settings that are seldom needed");
        connect(more, &QPushButton::clicked, this, [this] {
            m_more.insert(m_object);
            refresh();
        });
        body->addWidget(more, 0, Qt::AlignLeft);
    }
    if (m_object == "export")
        addExportButtons(*body);
}

void SettingsForm::addField(QVBoxLayout& layout, const Setting& setting)
{
    Row row;
    row.setting = &setting;
    auto* line = makeOwned<QHBoxLayout>();
    line->setContentsMargins(0, 2, 0, 2);
    line->setSpacing(6);

    const QString label = m_document.label(setting);
    row.label = makeOwned<QLabel>(label);
    // Only where needed: a label that may wrap asks for more height than its one line.
    row.label->setWordWrap(row.label->sizeHint().width() > LABEL_WIDTH);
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
        if (setting.key.endsWith("file"))
        {
            auto* browse = makeOwned<QPushButton>("…");
            browse->setObjectName("browse:" + setting.key);
            browse->setProperty("kind", "browse");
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
    layout.addLayout(line);

    row.message = makeOwned<QLabel>();
    row.message->setProperty("role", "bad");
    row.message->setWordWrap(true);
    row.message->hide();  // before the layout counts it
    layout.addWidget(row.message);
    row.key = makeOwned<QLabel>(setting.type == SettingType::DERIVED ? "worked out"
                                                                     : setting.key);
    row.key->setProperty("role", "secondary");
    row.key->setStyleSheet("font-family: \"" + Style::monoFont().family()
                           + "\"; font-size: 13px;");
    row.key->setTextInteractionFlags(Qt::TextSelectableByMouse);
    row.key->setVisible(m_showKeys);
    layout.addWidget(row.key);
    m_rows.push_back(row);
}

void SettingsForm::addExportButtons(QVBoxLayout& layout)
{
    auto* results = makeOwned<QPushButton>("Export results…");
    results->setObjectName("exportResults");
    results->setToolTip("Write result.vtu and history.csv of the shown result");
    connect(results, &QPushButton::clicked, this, &SettingsForm::exportRequested);
    auto* report = makeOwned<QPushButton>("Write a report…");
    report->setObjectName("writeReport");
    report->setToolTip("One page with the pictures, forces and settings of the shown result");
    connect(report, &QPushButton::clicked, this, &SettingsForm::reportRequested);
    auto* row = makeOwned<QHBoxLayout>();
    row->setContentsMargins(0, 10, 0, 0);
    for (QPushButton* button : {results, report})
    {
        button->setFocusPolicy(Qt::TabFocus);
        row->addWidget(button);
    }
    row->addStretch(1);
    layout.addLayout(row);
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
        : key.startsWith("sheet.") ? "Drawings (*.draw *.sketch)"
        : key.endsWith(".curve") ? "Tables (*.csv *.txt);;All files (*)"
        : key.endsWith(".profile") ? "Profiles (*.txt *.csv *.prof);;All files (*)"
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
    if (isTuckedAway(*setting))
        m_more.insert(setting->objectId);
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
    // The arrows go from row to row, as in a list.
    if (event->type() == QEvent::KeyPress)
        for (std::size_t k = 0; k < m_objects.size(); ++k)
        {
            if (m_objects[k] != watched)
                continue;
            const int key = static_cast<QKeyEvent*>(event)->key();
            if (key != Qt::Key_Down && key != Qt::Key_Up)
                break;
            const std::size_t next = key == Qt::Key_Down ? k + 1 : k - 1;
            if (next < m_objects.size())
            {
                m_objects[next]->setFocus(Qt::TabFocusReason);
                ensureWidgetVisible(m_objects[next], 0, 0);
            }
            return true;
        }
    // The wheel scrolls the form, it does not change a choice by accident.
    if (event->type() == QEvent::Wheel && qobject_cast<QComboBox*>(watched))
    {
        event->ignore();
        return true;
    }
    return QScrollArea::eventFilter(watched, event);
}
