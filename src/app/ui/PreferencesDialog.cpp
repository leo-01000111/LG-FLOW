#include "ui/PreferencesDialog.hpp"

#include "ui/Style.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>

namespace
{
/// A colour set drawn in its own colours: heading, flow map, selection dye.
class Card : public QPushButton
{
public:
    explicit Card(PaletteId id) : m_id(id)
    {
        setCheckable(true);
        setProperty("kind", "card");
        setAccessibleName(paletteName(id) + " colours");
        setAccessibleDescription(paletteDescription(id));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const Theme theme = makeTheme(m_id, Style::theme().dark);
        QPainter painter(this);
        painter.fillRect(rect(), theme.panel);
        painter.fillRect(QRect(0, 0, width(), 30), theme.chrome);
        painter.setFont(Style::uiFont(14, true));
        painter.setPen(theme.ink);
        painter.drawText(QRect(10, 0, width() - 20, 30), Qt::AlignVCenter, paletteName(m_id));
        for (int x = 10; x < width() - 10; ++x)
            painter.fillRect(x, 40, 1, 18,
                             QColor::fromRgb(mapColour(m_id, false,
                                                       double(x - 10) / (width() - 21))));
        painter.fillRect(10, 66, width() - 20, 18, theme.dyeWash);
        painter.fillRect(10, 66, 4, 18, theme.dye);
        painter.setFont(Style::uiFont(13));
        painter.drawText(QRect(20, 66, width() - 30, 18), Qt::AlignVCenter, "Selected");
        painter.setPen(theme.ink2);
        painter.drawText(QRect(10, 90, width() - 20, height() - 94), Qt::TextWordWrap,
                         paletteDescription(m_id));
        const QColor frame = hasFocus() ? Style::theme().dye
                             : isChecked() ? Style::theme().ink
                                           : Style::theme().line;
        const int w = hasFocus() || isChecked() ? 3 : 1;
        painter.setPen(QPen(frame, w, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
        painter.drawRect(QRectF(rect()).adjusted(w / 2.0, w / 2.0, -w / 2.0, -w / 2.0));
    }

private:
    PaletteId m_id;
};
}  // namespace

PreferencesDialog::PreferencesDialog(Appearance appearance, PaletteId palette, bool findUpdates,
                                     QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle("Preferences");
    auto* layout = makeOwned<QVBoxLayout>(this);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);

    auto* row = makeOwned<QHBoxLayout>();
    row->setSpacing(0);
    auto* title = makeOwned<QLabel>("Appearance");
    title->setProperty("role", "title");
    row->addWidget(title);
    row->addStretch(1);
    auto* modes = makeOwned<QButtonGroup>(this);
    const std::pair<Appearance, const char*> options[] = {
        {Appearance::SYSTEM, "System"}, {Appearance::LIGHT, "Light"}, {Appearance::DARK, "Dark"}};
    for (const auto& [mode, name] : options)
    {
        auto* button = makeOwned<QPushButton>(name);
        button->setCheckable(true);
        button->setChecked(mode == appearance);
        button->setProperty("kind", "seg");
        button->setAccessibleName(QString("Appearance ") + name);
        modes->addButton(button);
        row->addWidget(button);
        connect(button, &QPushButton::clicked, this,
                [this, mode] { emit appearanceChosen(mode); });
    }
    layout->addLayout(row);

    auto* heading = makeOwned<QLabel>("Colours");
    heading->setProperty("role", "title");
    layout->addWidget(heading);
    auto* cards = makeOwned<QHBoxLayout>();
    cards->setSpacing(14);
    auto* sets = makeOwned<QButtonGroup>(this);
    for (const PaletteId id : {PaletteId::COOL, PaletteId::WARM})
    {
        auto* card = makeOwned<Card>(id);
        card->setChecked(id == palette);
        sets->addButton(card);
        cards->addWidget(card);
        connect(card, &QPushButton::clicked, this, [this, id] { emit paletteChosen(id); });
    }
    layout->addLayout(cards);

    auto* updates = makeOwned<QLabel>("Updates");
    updates->setProperty("role", "title");
    layout->addWidget(updates);
    auto* find = makeOwned<QHBoxLayout>();
    auto* daily = makeOwned<QCheckBox>("Look for a new version once a day");
    daily->setObjectName("findUpdates");
    daily->setChecked(findUpdates);
    connect(daily, &QCheckBox::toggled, this, &PreferencesDialog::findUpdatesChosen);
    find->addWidget(daily);
    find->addStretch(1);
    auto* version = makeOwned<QLabel>("Version " + QCoreApplication::applicationVersion());
    version->setProperty("role", "secondary");
    find->addWidget(version);
    auto* look = makeOwned<QPushButton>("Look now");
    look->setAutoDefault(false);
    connect(look, &QPushButton::clicked, this, &PreferencesDialog::updateWanted);
    find->addWidget(look);
    layout->addLayout(find);

    auto* bottom = makeOwned<QHBoxLayout>();
    bottom->addStretch(1);
    auto* done = makeOwned<QPushButton>("Done");
    done->setDefault(true);
    connect(done, &QPushButton::clicked, this, &QDialog::accept);
    bottom->addWidget(done);
    layout->addLayout(bottom);
}
