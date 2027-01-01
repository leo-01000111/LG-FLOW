#include "ui/CentrePane.hpp"

#include "ui/FlowView.hpp"
#include "ui/FrameBar.hpp"
#include "ui/SectionPlot.hpp"
#include "ui/Style.hpp"
#include "ui/VolumeView.hpp"
#include "ui/Widgets.hpp"

#include <QAction>
#include <QActionGroup>
#include <QBoxLayout>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QVBoxLayout>

namespace
{
constexpr int   PICTURE_WIDTH = 900;  ///< Of a flow in a report [px].
constexpr QSize SECTION_PICTURE{420, 340};

/// A widget with twice the pixels it has on screen, for paper.
QImage sharpPicture(QWidget& widget)
{
    constexpr int SCALE = 2;
    QImage image(widget.size() * SCALE, QImage::Format_RGB32);
    image.setDevicePixelRatio(SCALE);
    image.fill(widget.palette().color(QPalette::Window));
    widget.render(&image);
    return image;
}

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

    m_note = makeOwned<QWidget>();
    m_note->setObjectName("note");
    m_note->setAttribute(Qt::WA_StyledBackground);
    auto* note = makeOwned<QHBoxLayout>(m_note);
    note->setContentsMargins(10, 5, 8, 5);
    note->addWidget(makeOwned<QLabel>("The settings have changed since this was computed."));
    auto* again = Widgets::button("Run again", "Compute the flow with the present settings (F5)");
    again->setProperty("kind", "small");
    connect(again, &QPushButton::clicked, this, &CentrePane::runRequested);
    note->addWidget(again);
    note->addStretch(1);
    m_note->hide();
    layout->addWidget(m_note);
    layout->addWidget(m_flow, 1);
    layout->addWidget(m_volume, 1);
    m_frameBar = makeOwned<FrameBar>();
    connect(m_frameBar, &FrameBar::frameChosen, this, &CentrePane::frameChosen);
    connect(m_frameBar, &FrameBar::exportRequested, this, &CentrePane::framesExportRequested);
    layout->addWidget(m_frameBar);

    QVBoxLayout* plotLayout = nullptr;
    m_sectionPane = Widgets::column("view", &plotLayout);
    m_sectionBar  = titleBar(&m_sectionTitle, &m_sectionNote);
    plotLayout->addWidget(m_sectionBar);
    m_sectionNote->setObjectName("sectionNote");
    plotLayout->addWidget(m_section, 1);
    m_sectionPane->installEventFilter(this);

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
    apply();
}

QWidget* CentrePane::buildToolbar()
{
    QHBoxLayout* layout = nullptr;
    QWidget*     bar    = Widgets::strip("view", 42, &layout);
    const auto menuButton = [&](const char* id, const QString& tip, QMenu** menu) {
        auto* b = Widgets::button(QString(), tip);
        b->setObjectName(id);
        *menu = makeOwned<QMenu>(b);
        connect(b, &QPushButton::clicked, *menu, [b, menu = *menu] {
            menu->popup(b->mapToGlobal(QPoint(0, b->height() + 2)));
        });
        layout->addWidget(b);
        return b;
    };
    m_colourButton = menuButton("colour", "What the colours show", &m_colourMenu);
    m_showButton   = menuButton("show", "What else is shown", &m_showMenu);
    buildColourMenu();
    buildShowMenu();
    m_sketchButton = Widgets::button(QString(), "Draw the shape of the flow with lines, arcs, constraints and sizes");
    m_sketchButton->setObjectName("sketch");
    connect(m_sketchButton, &QPushButton::clicked, this, &CentrePane::sketchRequested);
    layout->addWidget(m_sketchButton);
    m_meshButton = Widgets::button(QString(), "Mesh the drawing as a run would, with the thin cells at walls");
    m_meshButton->setObjectName("makeMesh");
    connect(m_meshButton, &QPushButton::clicked, this, &CentrePane::meshRequested);
    layout->addWidget(m_meshButton);
    m_probe = Widgets::label(QString(), "secondary");
    m_probe->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_probe->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    layout->addWidget(m_probe, 1);
    return bar;
}

void CentrePane::buildColourMenu()
{
    auto* group = makeOwned<QActionGroup>(this);
    m_noField   = m_colourMenu->addAction("No colours");
    m_noField->setObjectName("field:none");
    m_noField->setCheckable(true);
    group->addAction(m_noField);
    connect(m_noField, &QAction::triggered, this, [this] {
        layers().flow = false;
        apply();
    });
    m_colourMenu->addSeparator();
    for (const FieldName& option : FIELD_NAMES)
    {
        QAction* action = m_colourMenu->addAction(option.title);
        action->setObjectName(QString("field:") + option.id);
        action->setCheckable(true);
        action->setData(static_cast<int>(option.kind));
        action->setVisible(option.kind != FieldKind::W && option.kind != FieldKind::TEMPERATURE
                           && option.kind != FieldKind::EDDY_VISCOSITY
                           && option.kind != FieldKind::TURBULENT_ENERGY
                           && option.kind != FieldKind::MACH && option.kind != FieldKind::DENSITY);
        group->addAction(action);
        m_fields.push_back(action);
        connect(action, &QAction::triggered, this, [this, kind = option.kind] {
            layers().flow = true;
            setField(kind);
            apply();
        });
    }
    m_colourMenu->addSeparator();
    m_rangeAction = m_colourMenu->addAction("Colour range…");
    m_rangeAction->setObjectName("colourRange");
    connect(m_rangeAction, &QAction::triggered, this, &CentrePane::rangeRequested);
}

void CentrePane::setColourRanges(const ColourRanges& ranges)
{
    m_ranges = ranges;
    spreadRanges();
}

void CentrePane::spreadRanges()
{
    ColourRanges ranges = m_ranges;
    if (m_frames && !ranges.contains(m_field))
    {
        if (!m_frameRanges.contains(m_field))
            m_frameRanges[m_field] = m_frames->colourRange(m_field);
        ranges[m_field] = m_frameRanges[m_field];
    }
    m_flow->setColourRanges(ranges);
    m_volume->setColourRanges(ranges);
}

void CentrePane::setFrames(std::shared_ptr<const FrameStore> frames)
{
    m_frameBar->setFrames(frames);
    m_frames = m_frameBar->hasFrames() ? std::move(frames) : nullptr;
    m_frameRanges.clear();
    spreadRanges();
    apply();
}

std::pair<double, double> CentrePane::colourRange() const
{
    return m_volume->isHidden() ? m_flow->colourRange() : m_volume->colourRange();
}

void CentrePane::buildShowMenu()
{
    const auto toggle = [this](const char* text, const char* id, bool Layers::* layer) {
        QAction* action = m_showMenu->addAction(text);
        action->setObjectName(id);
        action->setCheckable(true);
        connect(action, &QAction::triggered, this, [this, layer](bool on) {
            layers().*layer = on;
            apply();
            if (layer == &Layers::section)
                emit sectionToggled();
        });
        return action;
    };
    m_streamlines = toggle("Streamlines", "streamlines", &Layers::streamlines);
    m_mesh        = toggle("Mesh", "mesh", &Layers::mesh);
    m_worst       = toggle("Worst cells", "worstCells", &Layers::worst);
    m_vectors     = toggle("Vectors", "vectors", &Layers::vectors);
    m_showMenu->addSeparator();
    m_sectionAction = toggle("Section plot", "sectionPlot", &Layers::section);
}

void CentrePane::setField(FieldKind field)
{
    m_field = field;
    spreadRanges();
    m_flow->setField(field);
    m_volume->setField(field);
    emit fieldShown(field);
}

void CentrePane::setStage(Stage stage)
{
    m_stage = stage;
    apply();
}

void CentrePane::apply()
{
    setMeshState(m_meshState);
    m_sketchButton->setVisible(m_sketchable && m_stage == Stage::GEOMETRY);
    const Layers& now  = layers();
    const bool    flow = now.flow && m_snapshot;
    const bool    volume = flow ? m_snapshot->volume != nullptr : m_isVolume;

    m_flow->setStreamlines(now.streamlines);
    m_flow->setMesh(now.mesh);
    m_flow->setWorstCells(now.worst);
    m_flow->setVectors(now.vectors);
    m_flow->setSnapshot(flow && !volume ? m_snapshot : nullptr, m_grid);
    if (!flow || volume)
        m_flow->setGeometryPreview(m_lx, m_ly, m_nx, m_ny);
    m_flow->setHint(hint());
    m_volume->setStreamlines(now.streamlines);
    m_volume->setMesh(now.mesh);
    m_volume->setDomain(flow && volume ? m_snapshot->volume->surface : m_volumeCase);
    m_volume->setResult(flow && volume ? m_snapshot->volume : nullptr);
    if (volume == m_volume->isHidden())
    {
        m_volume->setVisible(volume);
        m_flow->setVisible(!volume);
        m_probe->setText(volume && VolumeScene::isAvailable()
                             ? "Drag to turn, scroll to zoom, click a side to select it"
                             : QString());
    }
    if (showsSection())
        m_flow->setSection(m_spec, m_sectionSelected);
    else
        m_flow->hideSection();
    for (QAction* action : m_fields)
    {
        const auto kind = static_cast<FieldKind>(action->data().toInt());
        if (kind == FieldKind::W)
            offer(action, volume);
        else if (kind == FieldKind::VORTICITY)
            offer(action, !volume);
    }
    for (QAction* flat : {m_vectors, m_sectionAction})
        flat->setVisible(!volume);
    m_worst->setVisible(!volume && m_plane);
    m_note->setVisible(m_stale && flow);
    const bool film = flow && m_frames && (m_stage == Stage::SOLVE || m_stage == Stage::RESULTS);
    if (!film)
        m_frameBar->setPlaying(false);
    m_frameBar->setVisible(film);
    nameMenus();
}

QString CentrePane::hint() const
{
    if (!layers().flow || m_snapshot)
        return {};
    return m_waiting ? "Making the mesh…" : "Press Run to compute the flow";
}

void CentrePane::nameMenus()
{
    const Layers& now = layers();
    m_noField->setChecked(!now.flow);
    for (QAction* action : m_fields)
        action->setChecked(now.flow && action->data().toInt() == static_cast<int>(m_field));
    m_streamlines->setChecked(now.streamlines);
    m_mesh->setChecked(now.mesh);
    m_worst->setChecked(now.worst);
    m_vectors->setChecked(now.vectors);
    m_sectionAction->setChecked(now.section);

    m_colourButton->setText((now.flow ? m_flow->fieldTitle() : QString("No colours")) + "  ▾");
    m_colourButton->setAccessibleName("Colours: "
                                      + (now.flow ? m_flow->fieldTitle() : QString("none")));
    QStringList shown;
    if (now.flow && now.streamlines)
        shown << "streamlines";
    if (now.mesh)
        shown << "mesh";
    if (now.worst && m_worst->isVisible())
        shown << "worst cells";
    if (now.flow && now.vectors && m_vectors->isVisible())
        shown << "vectors";
    m_showButton->setText((shown.empty() ? QString("Show") : "Show " + shown.join(", ")) + "  ▾");
    m_showButton->setAccessibleName(shown.empty() ? QString("Show")
                                                  : "Shown: " + shown.join(", "));
}

std::vector<std::pair<QString, QImage>> CentrePane::pictures()
{
    std::vector<std::pair<QString, QImage>> taken;
    if (!m_snapshot)
        return taken;
    std::vector<FieldKind> fields;
    for (const QAction* action : m_fields)
    {
        const auto kind = static_cast<FieldKind>(action->data().toInt());
        // The components and the vorticity only when one of them is what the user looks at.
        const bool main = kind == FieldKind::SPEED || kind == FieldKind::PRESSURE
                          || kind == FieldKind::TEMPERATURE || kind == FieldKind::EDDY_VISCOSITY
                          || kind == FieldKind::TURBULENT_ENERGY || kind == FieldKind::MACH;
        if (action->isVisible() && (main || kind == m_field))
            fields.push_back(kind);
    }

    // A view of its own, as large as the domain needs, with nothing selected.
    FlowView view;
    view.setShape(m_shape);
    view.setPlaneMesh(m_plane);
    view.setSection(m_spec, false);
    view.setColourRanges(m_ranges);
    if (m_snapshot->volume)
    {
        // Also when the stage shows the geometry only.
        const bool flow = std::exchange(layers().flow, true);
        apply();
        m_volume->setSide({});
        for (const FieldKind field : fields)
        {
            view.setField(field);
            m_volume->setField(field);
            taken.emplace_back(view.fieldTitle(), m_volume->canvas()->grab().toImage());
        }
        m_volume->setField(m_field);
        m_volume->setSide(m_side);
        layers().flow = flow;
        apply();
        return taken;
    }
    view.resize(FlowView::sizeFor(m_snapshot->lx, m_snapshot->ly, PICTURE_WIDTH));
    view.setSnapshot(m_snapshot, m_grid);
    for (const FieldKind field : fields)
    {
        view.setField(field);
        taken.emplace_back(view.fieldTitle(), sharpPicture(view));
    }
    if (m_layers[indexOf(Stage::RESULTS)].section)
    {
        if (!m_section->isVisible())
            m_section->resize(SECTION_PICTURE);
        taken.emplace_back(m_sectionTitle->text(), sharpPicture(*m_section));
    }
    return taken;
}

void CentrePane::wrap()
{
    // The note goes under the title when there is no room beside it.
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
    m_grid.reset();
    ReferenceCase facts;
    if (snapshot && !snapshot->volume)
    {
        m_grid = snapshot->grid ? snapshot->grid : std::make_shared<const FlowGrid>(*snapshot);
        facts  = {snapshot->boundaries, snapshot->lx, snapshot->ly, snapshot->ny, snapshot->nu,
                  snapshot->meshEdges != nullptr};
    }
    // At the start the fluid is at rest, which is not worth a plot.
    m_section->setData(snapshot && snapshot->step > 0 ? m_grid : nullptr, facts);
    apply();
}

void CentrePane::setCompare(const SnapshotPtr& snapshot, const QString& name)
{
    m_section->setCompare(snapshot ? snapshot->grid : nullptr, name);
}

void CentrePane::setGeometryPreview(double lx, double ly, int nx, int ny)
{
    m_lx = lx;
    m_ly = ly;
    m_nx = nx;
    m_ny = ny;
    m_flow->setGeometryPreview(lx, ly, nx, ny);
}

void CentrePane::setVolume(bool volume, std::shared_ptr<const VolumeSurface> surface)
{
    if (m_isVolume == volume && m_volumeCase == surface)
        return;
    m_isVolume   = volume;
    m_volumeCase = std::move(surface);
    apply();
}

void CentrePane::setSketchable(bool possible, bool drawn)
{
    m_sketchable = possible;
    m_sketchButton->setText(drawn ? "Edit sketch" : "Draw");
    m_sketchButton->setVisible(m_sketchable && m_stage == Stage::GEOMETRY);
}

void CentrePane::setMeshState(MeshState state)
{
    m_meshState = state;
    m_meshButton->setText(state == MeshState::MAKING ? "Making the mesh…"
                          : state == MeshState::MADE ? "Mesh made" : "Make the mesh");
    m_meshButton->setEnabled(state == MeshState::PREVIEW);
    m_meshButton->setVisible(state != MeshState::NONE && m_stage == Stage::GEOMETRY);
}

void CentrePane::offer(QAction* field, bool available)
{
    if (field->isVisible() == available)
        return;
    field->setVisible(available);
    if (!available && field->data().toInt() == static_cast<int>(m_field))
        setField(FieldKind::SPEED);
    nameMenus();
}

void CentrePane::setHeat(bool heat)
{
    for (QAction* action : m_fields)
        if (action->data().toInt() == static_cast<int>(FieldKind::TEMPERATURE))
            offer(action, heat);
}

void CentrePane::setGas(bool gas)
{
    for (QAction* action : m_fields)
        if (const auto kind = static_cast<FieldKind>(action->data().toInt());
            kind == FieldKind::MACH || kind == FieldKind::DENSITY)
            offer(action, gas);
}

void CentrePane::setTurbulent(bool turbulent, bool hasEnergy)
{
    for (QAction* action : m_fields)
    {
        if (action->data().toInt() == static_cast<int>(FieldKind::TURBULENT_ENERGY))
            offer(action, hasEnergy);
        if (action->data().toInt() == static_cast<int>(FieldKind::EDDY_VISCOSITY))
            offer(action, turbulent);
    }
}

void CentrePane::setWaiting(bool waiting)
{
    m_waiting = waiting;
    m_flow->setHint(hint());
}

void CentrePane::setStale(bool stale)
{
    m_stale = stale;
    m_note->setVisible(stale && layers().flow && m_snapshot);
}

QWidget* CentrePane::sectionPane() const { return m_sectionPane; }

bool CentrePane::showsSection() const
{
    const bool volume = m_snapshot ? m_snapshot->volume != nullptr : m_isVolume;
    return layers().section && !volume;
}

QMenu* CentrePane::showMenu() const { return m_showMenu; }

void CentrePane::setShape(const QPolygonF& outline)
{
    m_shape = outline;
    m_flow->setShape(outline);
}

void CentrePane::setPlaneMesh(std::shared_ptr<const PlaneMesh> mesh)
{
    m_plane = std::move(mesh);
    m_flow->setPlaneMesh(m_plane);
    m_worst->setVisible(!m_isVolume && m_plane);
    nameMenus();
}

void CentrePane::setSelection(const QString& side, const QString& label)
{
    m_flow->setSelection(side, label);
    m_volume->setSide(side);
    m_side = side;
}

void CentrePane::setSection(const SectionSpec& spec, bool selected)
{
    m_spec            = spec;
    m_sectionSelected = selected;
    if (showsSection())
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
    if (auto* action = findChild<QAction*>(objectName))
        action->trigger();
    else if (auto* b = findChild<QAbstractButton*>(objectName))
        b->click();
}

FlowView* CentrePane::flow() const { return m_flow; }

SectionPlot* CentrePane::sectionPlot() const { return m_section; }

bool CentrePane::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_sectionPane && event->type() == QEvent::Resize)
        wrap();
    return QWidget::eventFilter(watched, event);
}
