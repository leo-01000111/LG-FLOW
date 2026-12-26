#pragma once

#include "core/Section.hpp"
#include "core/SolverWorker.hpp"

#include <QImage>
#include <QPolygonF>
#include <QWidget>

#include <utility>
#include <vector>

class FlowView;
class QBoxLayout;
class QCheckBox;
class QLabel;
class QPushButton;
class QSplitter;
class QHBoxLayout;
class PlaneMesh;
class SectionPlot;
class VolumeView;

/** @brief The view toolbar, the error banner, the flow and the section plot beside it. */
class CentrePane : public QWidget
{
    Q_OBJECT

public:
    explicit CentrePane(QWidget* parent = nullptr);

    /** @brief Shows a result in both views; nullptr returns to the preview. */
    void setSnapshot(const SnapshotPtr& snapshot);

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
    /** @brief Offers the temperature only for cases that have one. */
    void setHeat(bool heat);
    /** @brief Offers the eddy viscosity only for turbulent cases. */
    void setTurbulent(bool turbulent);

    /** @brief Highlights the selected boundary or domain. */
    void setSelection(const QString& side, const QString& label);

    /** @brief Places the section line. @param selected The Section object is selected. */
    void setSection(const SectionSpec& spec, bool selected);

    /** @brief Gives the section plot this part of the width, between 0 and 1. */
    void setSectionShare(double share);

    void showError(const QString& message);
    void hideError();

    /** @brief Redraws after a theme change. */
    void refresh();

    /** @brief Presses the field button or toggle of that name. */
    void press(const QString& objectName);

    /** @brief The view with each main field in turn, and the section plot if it is shown.
     *  @return Captions and pictures, in the current theme. The view stays as it was. */
    [[nodiscard]] std::vector<std::pair<QString, QImage>> pictures();

    [[nodiscard]] FlowView* flow() const;
    [[nodiscard]] SectionPlot* sectionPlot() const;

signals:
    void sideClicked(const QString& side);
    /** @brief The section line was pressed. */
    void sectionPressed();
    /** @brief The line is being dragged or moved with the keys. */
    void sectionMoved(double position);
    /** @brief The drag has ended. */
    void sectionReleased();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void offer(QPushButton* field, bool available);
    /** @brief Shows the 3D or the 2D view, whichever the result or else the case needs. */
    void chooseView();
    [[nodiscard]] QWidget* buildToolbar();
    void arrange();
    /** @brief Breaks the toolbar and the plot heading in two when they do not fit. */
    void wrap();

    FlowView*    m_flow{nullptr};
    VolumeView*  m_volume{nullptr};
    SectionPlot* m_section{nullptr};
    QSplitter*   m_views{nullptr};
    QWidget*     m_sectionPane{nullptr};
    QWidget*     m_toolbar{nullptr};
    QBoxLayout*  m_tools{nullptr};
    QWidget*     m_fieldButtons{nullptr};
    QPushButton* m_speedButton{nullptr};
    QPushButton* m_temperatureButton{nullptr};
    QPushButton* m_eddyButton{nullptr};
    QPushButton* m_depthButton{nullptr};      ///< Velocity in z.
    QPushButton* m_vorticityButton{nullptr};
    std::vector<QCheckBox*> m_flatToggles;    ///< Only for the 2D view.
    QCheckBox*   m_sectionToggle{nullptr};
    bool         m_isVolume{false};
    std::shared_ptr<const VolumeSurface> m_volumeCase;  ///< Outside of the open case, if 3D.
    SnapshotPtr  m_snapshot;
    std::shared_ptr<const FlowGrid> m_grid;   ///< Of m_snapshot, in 2D.
    QPolygonF    m_shape;
    std::shared_ptr<const PlaneMesh> m_plane;
    QString      m_side;                      ///< Selected.
    QWidget*     m_toggles{nullptr};
    QWidget*     m_sectionBar{nullptr};
    QWidget*     m_banner{nullptr};
    QLabel*      m_bannerText{nullptr};
    QLabel*      m_fieldTitle{nullptr};
    QLabel*      m_probe{nullptr};
    QLabel*      m_sectionTitle{nullptr};
    QLabel*      m_sectionNote{nullptr};
    SectionSpec  m_spec;
    double       m_sectionShare{100.0 / 235.0};
};
