#include "ui/CentrePane.hpp"

#include "ui/FlowView.hpp"
#include "ui/SectionPlot.hpp"
#include "ui/Style.hpp"
#include "ui/VolumeView.hpp"
#include "ui/Widgets.hpp"

#include <QBoxLayout>
#include <QButtonGroup>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSplitter>
#include <QVBoxLayout>

namespace
{
constexpr int STACK_BELOW = 500;  ///< Narrower than this the plot goes under the flow [px].

/// Title bar above a view: a bold name and a note that may be cut off.
QWidget* titleBar(QLabel** title, QLabel** note)
{
    QHBoxLayout* layout = nullptr;
    QWidget* bar = Widgets::strip("view", 30, &layout);
    *title = Widgets::label(QString(), "title");
    *note  = Widgets::label(QString(), "secondary");
    (*note)->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(*title);
    layout->addSpacing(2);
    layout->addWidget(*note, 1);
    return bar;
}
}  // namespace

CentrePane::CentrePane(QWidget* parent) : QWidget(parent)
{
    setProperty("role", "view");
    setAttribute(Qt::WA_StyledBackground);
    auto* layout = makeOwned<QVBoxLayout>(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_flow    = makeOwned<FlowView>();
    m_volume  = makeOwned<VolumeView>();
    m_volume->hide();
    m_section = makeOwned<SectionPlot>();
    layout->addWidget(buildToolbar());

    m_banner = makeOwned<QWidget>();
    m_banner->setObjectName("banner");
    m_banner->setAttribute(Qt::WA_StyledBackground);
    auto* banner = makeOwned<QHBoxLayout>(m_banner);
    banner->setContentsMargins(10, 6, 8, 6);
    m_bannerText = makeOwned<QLabel>();
    m_bannerText->setWordWrap(true);
    m_bannerText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* dismiss = Widgets::button("Dismiss", QString());
    dismiss->setProperty("kind", "small");
    connect(dismiss, &QPushButton::clicked, m_banner, &QWidget::hide);
    banner->addWidget(m_bannerText, 1);
    banner->addWidget(dismiss, 0, Qt::AlignTop);
    m_banner->hide();
    layout->addWidget(m_banner);

    m_views = makeOwned<QSplitter>(Qt::Horizontal);
    m_views->setHandleWidth(1);
    m_views->setChildrenCollapsible(false);

    QVBoxLayout* flowLayout = nullptr;
    QWidget* flowPane = Widgets::column("view", &flowLayout);
    flowLayout->addWidget(titleBar(&m_fieldTitle, &m_probe));
    flowLayout->addWidget(m_flow, 1);
    flowLayout->addWidget(m_volume, 1);
    m_fieldTitle->setText(m_flow->fieldTitle());

    QVBoxLayout* plotLayout = nullptr;
    m_sectionPane = Widgets::column("view", &plotLayout);
    m_sectionBar  = titleBar(&m_sectionTitle, &m_sectionNote);
    plotLayout->addWidget(m_sectionBar);
    m_sectionNote->setObjectName("sectionNote");
    plotLayout->addWidget(m_section, 1);

    m_views->addWidget(flowPane);
    m_views->addWidget(m_sectionPane);
    layout->addWidget(m_views, 1);

    connect(m_flow, &FlowView::probeChanged, m_probe, [this](const QString& text) {
        if (m_volume->isHidden())
            m_probe->setText(text);
    });
    connect(m_flow, &FlowView::sideClicked, this, &CentrePane::sideClicked);
    connect(m_volume, &VolumeView::sideClicked, this, &CentrePane::sideClicked);
    connect(m_flow, &FlowView::sectionPressed, this, &CentrePane::sectionPressed);
    connect(m_flow, &FlowView::sectionMoved, this, &CentrePane::sectionMoved);
    connect(m_flow, &FlowView::sectionReleased, this, &CentrePane::sectionReleased);
    connect(m_section, &SectionPlot::textChanged, this, [this] {
        m_sectionTitle->setText(m_section->title());
        m_sectionNote->setText(m_section->note());
        m_sectionNote->setToolTip(m_section->note());
        wrap();
    });
    connect(m_views, &QSplitter::splitterMoved, this, &CentrePane::wrap);
}

QWidget* CentrePane::buildToolbar()
{
    m_toolbar = makeOwned<QWidget>();
    m_toolbar->setProperty("role", "bar");
    m_toolbar->setAttribute(Qt::WA_StyledBackground);
    m_tools = makeOwned<QBoxLayout>(QBoxLayout::LeftToRight, m_toolbar);
    m_tools->setContentsMargins(8, 4, 8, 4);
    m_tools->setSpacing(4);
    const auto group = [this](QWidget** widget) {
        *widget = makeOwned<QWidget>();
        auto* row = makeOwned<QHBoxLayout>(*widget);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(0);
        m_tools->addWidget(*widget, 0, Qt::AlignLeft);
        return row;
    };
    QHBoxLayout* tools = group(&m_fieldButtons);
    QHBoxLayout* extras = group(&m_toggles);
    m_tools->addStretch(1);
    auto* fields = makeOwned<QButtonGroup>(this);
    struct Option
    {
        FieldKind   kind;
        const char* text;
        const char* id;
    };
    for (const Option& option : {Option{FieldKind::SPEED, "Speed", "field:speed"},
                                 Option{FieldKind::U, "u", "field:u"},
                                 Option{FieldKind::V, "v", "field:v"},
                                 Option{FieldKind::W, "w", "field:w"},
                                 Option{FieldKind::PRESSURE, "Pressure", "field:pressure"},
                                 Option{FieldKind::VORTICITY, "Vorticity", "field:vorticity"},
                                 Option{FieldKind::TEMPERATURE, "Temperature", "field:temperature"},
                                 Option{FieldKind::EDDY_VISCOSITY, "Eddy viscosity", "field:eddy"}})
    {
        auto* b = Widgets::button(option.text, QString());
        b->setObjectName(option.id);
        b->setProperty("kind", "seg");
        b->setCheckable(true);
        b->setChecked(option.kind == FieldKind::SPEED);
        b->setAccessibleName(QString("Show ") + option.text);
        fields->addButton(b);
        if (option.kind == FieldKind::SPEED)
            m_speedButton = b;
        if (option.kind == FieldKind::TEMPERATURE)
            m_temperatureButton = b;
        if (option.kind == FieldKind::EDDY_VISCOSITY)
            m_eddyButton = b;
        if (option.kind == FieldKind::W)
            m_depthButton = b;
        if (option.kind == FieldKind::VORTICITY)
            m_vorticityButton = b;
        tools->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, kind = option.kind] {
            m_flow->setField(kind);
            m_volume->setField(kind);
            m_fieldTitle->setText(m_flow->fieldTitle());
        });
    }
    m_temperatureButton->hide();
    m_eddyButton->hide();
    m_depthButton->hide();
    tools->addSpacing(4);

    const auto toggle = [&](const char* text, const char* id, bool on, auto apply) {
        auto* box = makeOwned<QCheckBox>(text);
        box->setObjectName(id);
        box->setChecked(on);
        box->setFocusPolicy(Qt::TabFocus);
        connect(box, &QCheckBox::toggled, this, apply);
        extras->addWidget(box);
        extras->addSpacing(2);
        return box;
    };
    toggle("Streamlines", "streamlines", true, [this](bool on) {
        m_flow->setStreamlines(on);
        m_volume->setStreamlines(on);
    });
    toggle("Mesh", "mesh", false, [this](bool on) {
        m_flow->setMesh(on);
        m_volume->setMesh(on);
    });
    m_flatToggles.push_back(
        toggle("Vectors", "vectors", false, [this](bool on) { m_flow->setVectors(on); }));
    m_sectionToggle = toggle("Section plot", "sectionPlot", true,
                             [this](bool on) { m_sectionPane->setVisible(on); });
    m_flatToggles.push_back(m_sectionToggle);
    extras->addStretch(1);
    return m_toolbar;
}

std::vector<std::pair<QString, QImage>> CentrePane::pictures()
{
    std::vector<std::pair<QString, QImage>> taken;
    QPushButton* before = nullptr;
    std::vector<QPushButton*> wanted;
    for (QPushButton* button : m_fieldButtons->findChildren<QPushButton*>())
    {
        const QString id = button->objectName();
        if (button->isChecked())
            before = button;
        // The components and the vorticity only when one of them is what the user looks at.
        const bool main = id == "field:speed" || id == "field:pressure" || id == "field:temperature"
                          || id == "field:eddy";
        if (!button->isHidden() && (main || button->isChecked()))
            wanted.push_back(button);
    }
    for (QPushButton* button : wanted)
    {
        button->click();
        QWidget* view = m_isVolume ? m_volume->canvas() : static_cast<QWidget*>(m_flow);
        taken.emplace_back(m_fieldTitle->text(), view->grab().toImage());
    }
    if (before)
        before->click();
    if (!m_isVolume && m_sectionToggle->isChecked())
        taken.emplace_back(m_sectionTitle->text(), m_section->grab().toImage());
    return taken;
}

void CentrePane::wrap()
{
    const int needed = m_fieldButtons->sizeHint().width() + m_toggles->sizeHint().width() + 20;
    const bool two = width() < needed;
    m_tools->setDirection(two ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    m_toolbar->setFixedHeight(two ? 62 : 34);

    // The plot heading: the note goes under the title when there is no room beside it.
    auto* heading = static_cast<QBoxLayout*>(m_sectionBar->layout());
    const bool under = m_sectionTitle->sizeHint().width()
                           + m_sectionNote->fontMetrics().horizontalAdvance(m_sectionNote->text())
                           + 34
                       > m_sectionPane->width();
    heading->setDirection(under ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
    heading->setContentsMargins(10, under ? 3 : 0, 10, under ? 3 : 0);
    heading->setSpacing(under ? 0 : 8);
    m_sectionBar->setFixedHeight(under ? 42 : 30);
}

void CentrePane::setSnapshot(const SnapshotPtr& snapshot)
{
    m_snapshot = snapshot;
    chooseView();
    m_volume->setDomain(snapshot && snapshot->volume ? snapshot->volume->surface : m_volumeCase);
    m_volume->setResult(snapshot ? snapshot->volume : nullptr);
    std::shared_ptr<const FlowGrid> grid;
    ReferenceCase facts;
    if (snapshot && snapshot->volume)
    {
        m_flow->setSnapshot(nullptr, nullptr);
        m_section->setData(nullptr, facts);
        return;
    }
    if (snapshot)
    {
        grid  = snapshot->grid ? snapshot->grid : std::make_shared<const FlowGrid>(*snapshot);
        facts = {snapshot->boundaries, snapshot->lx, snapshot->ly, snapshot->ny, snapshot->nu,
                 snapshot->meshEdges != nullptr};
    }
    m_flow->setSnapshot(snapshot, grid);
    // At the start the fluid is at rest, which is not worth a plot.
    m_section->setData(snapshot && snapshot->step > 0 ? grid : nullptr, facts);
}

void CentrePane::setCompare(const SnapshotPtr& snapshot, const QString& name)
{
    m_section->setCompare(snapshot ? snapshot->grid : nullptr, name);
}

void CentrePane::setGeometryPreview(double lx, double ly, int nx, int ny)
{
    m_flow->setGeometryPreview(lx, ly, nx, ny);
}

void CentrePane::setVolume(bool volume, std::shared_ptr<const VolumeSurface> surface)
{
    m_isVolume   = volume;
    m_volumeCase = std::move(surface);
    if (!m_snapshot)
        m_volume->setDomain(m_volumeCase);
    chooseView();
}

void CentrePane::chooseView()
{
    const bool volume = m_snapshot ? m_snapshot->volume != nullptr : m_isVolume;
    if (volume == !m_volume->isHidden())
        return;
    m_volume->setVisible(volume);
    m_flow->setVisible(!volume);
    m_sectionPane->setVisible(!volume && m_sectionToggle->isChecked());
    for (QCheckBox* box : m_flatToggles)
        box->setVisible(!volume);
    offer(m_depthButton, volume);
    offer(m_vorticityButton, !volume);
    m_probe->setText(volume && VolumeScene::isAvailable()
                         ? "Drag to turn, scroll to zoom, click a side to select it"
                         : QString());
    wrap();
}

void CentrePane::offer(QPushButton* field, bool available)
{
    if (field->isHidden() == !available)
        return;
    if (!available && field->isChecked())
        m_speedButton->click();
    field->setVisible(available);
    wrap();
}

void CentrePane::setHeat(bool heat) { offer(m_temperatureButton, heat); }

void CentrePane::setTurbulent(bool turbulent) { offer(m_eddyButton, turbulent); }

void CentrePane::setShape(const QPolygonF& outline) { m_flow->setShape(outline); }

void CentrePane::setSelection(const QString& side, const QString& label)
{
    m_flow->setSelection(side, label);
    m_volume->setSide(side);
}

void CentrePane::setSection(const SectionSpec& spec, bool selected)
{
    m_flow->setSection(spec, selected);
    m_section->setSection(spec, selected);
}

void CentrePane::showError(const QString& message)
{
    m_bannerText->setText(message);
    m_banner->show();
}

void CentrePane::hideError() { m_banner->hide(); }

void CentrePane::refresh()
{
    m_flow->refresh();
    m_volume->update();
    m_section->update();
}

void CentrePane::press(const QString& objectName)
{
    if (auto* b = findChild<QAbstractButton*>(objectName))
        b->click();
}

FlowView* CentrePane::flow() const { return m_flow; }

SectionPlot* CentrePane::sectionPlot() const { return m_section; }

void CentrePane::setSectionShare(double share)
{
    m_sectionShare = share;
    arrange();
}

void CentrePane::arrange()
{
    const Qt::Orientation wanted = width() < STACK_BELOW ? Qt::Vertical : Qt::Horizontal;
    m_views->setOrientation(wanted);
    const int total = wanted == Qt::Horizontal ? width() : m_views->height();
    const int section = static_cast<int>(total * m_sectionShare);
    m_views->setSizes({total - section, section});
    wrap();
}

void CentrePane::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    arrange();
}
