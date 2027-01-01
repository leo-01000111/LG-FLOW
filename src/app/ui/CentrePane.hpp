#pragma once

#include "core/FieldNames.hpp"
#include "core/FrameStore.hpp"
#include "core/Section.hpp"
#include "core/SolverWorker.hpp"
#include "core/Stage.hpp"

#include <QImage>
#include <QPolygonF>
#include <QWidget>

#include <array>
#include <memory>
#include <utility>
#include <vector>

class FlowView;
class FrameBar;
class QAction;
class QLabel;
class QMenu;
class QPushButton;
class PlaneMesh;
class SectionPlot;
class VolumeView;

/** @brief The picture with its menus and messages, and the section plot that goes with it. */
class CentrePane : public QWidget
{
    Q_OBJECT

public:
    explicit CentrePane(QWidget* parent = nullptr);

    /** @brief Shows a result in both views; nullptr returns to the preview. */
    void setSnapshot(const SnapshotPtr& snapshot);

    /** @brief Offers the frames of a run in time to be played, in colours that suit all. @param frames May be null. */
    void setFrames(std::shared_ptr<const FrameStore> frames);
    /** @brief The bar that plays them. */
    [[nodiscard]] FrameBar* frameBar() const { return m_frameBar; }

    /** @brief Overlays another result on the section plot; nullptr removes it. */
    void setCompare(const SnapshotPtr& snapshot, const QString& name);

    /**
     * @brief Whether the open case is 3D, and what it looks like from outside.
     * @param surface nullptr in 2D, or while the domain is unknown.
     */
    void setVolume(bool volume, std::shared_ptr<const VolumeSurface> surface);

    /** @brief Domain to draw while there is no result. */
    void setGeometryPreview(double lx, double ly, int nx, int ny);

    /** @brief Solid shape in the domain. @param outline Physical coordinates. */
    void setShape(const QPolygonF& outline);

    /** @brief The mesh file of a 2D case; nullptr without one. */
    void setPlaneMesh(std::shared_ptr<const PlaneMesh> mesh);
    /** @brief Offers the sketch editor. @param drawn The case has a shape of its own already. */
    void setSketchable(bool possible, bool drawn);

    /** @brief How the mesh shown relates to the one a run would use. */
    enum class MeshState
    {
        NONE,     ///< Nothing to make: no drawing.
        PREVIEW,  ///< A quick mesh; the real one can be asked for.
        MAKING,
        MADE
    };
    /** @brief The quantity that the colours show. */
    [[nodiscard]] FieldKind field() const { return m_field; }
    /** @brief Fixes the ends of the colour bar for some quantities. */
    void setColourRanges(const ColourRanges& ranges);
    /** @brief Values at the ends of the colour bar. */
    [[nodiscard]] std::pair<double, double> colourRange() const;
    /** @brief Words the button that makes the mesh of a drawing. */
    void setMeshState(MeshState state);
    /** @brief Offers the temperature only for cases that have one. */
    void setHeat(bool heat);
    /** @brief Offers the Mach number and the density of a gas. */
    void setGas(bool gas);
    /**
     * @brief Offers the eddy viscosity only for turbulent cases.
     * @param hasEnergy Also offers k.
     */
    void setTurbulent(bool turbulent, bool hasEnergy);

    /** @brief Highlights the selected boundary or domain. */
    void setSelection(const QString& side, const QString& label);

    /** @brief Places the section line. @param selected The Section object is selected. */
    void setSection(const SectionSpec& spec, bool selected);

    /** @brief Shows what was last chosen to be seen in this stage. */
    void setStage(Stage stage);

    /** @brief The section plot with its heading, for the window to place. */
    [[nodiscard]] QWidget* sectionPane() const;
    /** @brief Whether the section plot is to be seen now. */
    [[nodiscard]] bool showsSection() const;

    /** @brief The menu of what is shown, to which the window adds its own plots. */
    [[nodiscard]] QMenu* showMenu() const;

    /** @brief A run has started that has no result yet. */
    void setWaiting(bool waiting);

    /** @brief Says that the result on screen is of other settings than the present ones. */
    void setStale(bool stale);

    void showError(const QString& message);
    void hideError();

    /** @brief Redraws after a theme change. */
    void refresh();

    /** @brief Triggers the menu entry or button of that name. */
    void press(const QString& objectName);

    /** @brief The view with each main field in turn, and the section plot if it is shown.
     *  @return Captions and pictures, in the current theme. The view stays as it was. */
    [[nodiscard]] std::vector<std::pair<QString, QImage>> pictures();

    [[nodiscard]] FlowView* flow() const;
    [[nodiscard]] SectionPlot* sectionPlot() const;

signals:
    /** @brief The section plot was asked for or hidden. */
    void sectionToggled();
    /** @brief The shape is to be edited as a sketch. */
    void sketchRequested();
    /** @brief The user wants the mesh of the run without running. */
    void meshRequested();
    /** @brief The picture shows another quantity. */
    void fieldShown(FieldKind field);
    /** @brief The user wants to set the colour range. */
    void rangeRequested();
    /** @brief Another frame is to be shown. @param index From 0. */
    void frameChosen(int index);
    /** @brief The user wants the frames as files. */
    void framesExportRequested();
    /** @brief The user wants the present settings computed. */
    void runRequested();
    void sideClicked(const QString& side);
    /** @brief The section line was pressed. */
    void sectionPressed();
    /** @brief The line is being dragged or moved with the keys. */
    void sectionMoved(double position);
    /** @brief The drag has ended. */
    void sectionReleased();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /// What is drawn in a stage.
    struct Layers
    {
        bool flow{false};
        bool streamlines{true};
        bool mesh{false};
        bool vectors{false};
        bool section{false};
        bool worst{false};
    };

    [[nodiscard]] QWidget* buildToolbar();
    void buildColourMenu();
    void buildShowMenu();
    [[nodiscard]] Layers& layers() { return m_layers[indexOf(m_stage)]; }
    [[nodiscard]] const Layers& layers() const { return m_layers[indexOf(m_stage)]; }
    void offer(QAction* field, bool available);
    void setField(FieldKind field);
    /** @brief Gives the views the ranges set by hand, and that of all frames for the field on show. */
    void spreadRanges();
    /** @brief Gives both views what the stage shows, and the 3D or the 2D one the room. */
    void apply();
    /** @brief Writes on the buttons what their menus are set to. */
    void nameMenus();
    [[nodiscard]] QString hint() const;
    /** @brief Breaks the heading of the section plot in two when it does not fit. */
    void wrap();

    Stage        m_stage{Stage::GEOMETRY};
    std::array<Layers, STAGES.size()> m_layers{{{false, true, true, false, false, false},
                                                {false, true, false, false, false, false},
                                                {true, true, false, false, false, false},
                                                {true, true, false, false, true, false}}};
    FieldKind    m_field{FieldKind::SPEED};
    bool         m_waiting{false};
    bool         m_stale{false};
    FlowView*    m_flow{nullptr};
    VolumeView*  m_volume{nullptr};
    SectionPlot* m_section{nullptr};
    FrameBar*    m_frameBar{nullptr};
    std::shared_ptr<const FrameStore> m_frames;
    ColourRanges m_frameRanges;  ///< Worked out so far.
    QWidget*     m_sectionPane{nullptr};
    QWidget*     m_sectionBar{nullptr};
    QPushButton* m_colourButton{nullptr};
    QPushButton* m_showButton{nullptr};
    QPushButton* m_sketchButton{nullptr};
    bool         m_sketchable{false};
    MeshState    m_meshState{MeshState::NONE};
    QPushButton* m_meshButton{nullptr};
    QMenu*       m_colourMenu{nullptr};
    QMenu*       m_showMenu{nullptr};
    QAction*     m_noField{nullptr};
    std::vector<QAction*> m_fields;
    QAction*     m_rangeAction{nullptr};
    ColourRanges m_ranges;
    QAction*     m_streamlines{nullptr};
    QAction*     m_mesh{nullptr};
    QAction*     m_worst{nullptr};
    QAction*     m_vectors{nullptr};
    QAction*     m_sectionAction{nullptr};
    bool         m_isVolume{false};
    std::shared_ptr<const VolumeSurface> m_volumeCase;  ///< Outside of the open case, if 3D.
    SnapshotPtr  m_snapshot;
    std::shared_ptr<const FlowGrid> m_grid;   ///< Of m_snapshot, in 2D.
    QPolygonF    m_shape;
    std::shared_ptr<const PlaneMesh> m_plane;
    QString      m_side;                      ///< Selected.
    double       m_lx{1.0}, m_ly{1.0};        ///< Of the open case.
    int          m_nx{1}, m_ny{1};
    QWidget*     m_banner{nullptr};
    QLabel*      m_bannerText{nullptr};
    QWidget*     m_note{nullptr};
    QLabel*      m_probe{nullptr};
    QLabel*      m_sectionTitle{nullptr};
    QLabel*      m_sectionNote{nullptr};
    SectionSpec  m_spec;
    bool         m_sectionSelected{false};
};
