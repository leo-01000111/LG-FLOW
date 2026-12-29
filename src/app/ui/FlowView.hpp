#pragma once

#include "core/FieldNames.hpp"
#include "core/Guide.hpp"
#include "core/PlaneMesh.hpp"
#include "core/Section.hpp"

#include <QImage>
#include <QPixmap>
#include <QPolygonF>
#include <QWidget>

#include <optional>

/** @brief The flow field with streamlines, mesh, boundary highlight and colour bar. */
class FlowView : public QWidget
{
    Q_OBJECT

public:
    /** @brief An empty view of a 1 m square. */
    explicit FlowView(QWidget* parent = nullptr);

    /**
     * @brief Domain to draw while there is no result.
     * @param lx Width [m]. @param ly Height [m]. @param nx Cells in x. @param ny Cells in y.
     */
    void setGeometryPreview(double lx, double ly, int nx, int ny);

    /**
     * @brief Shows a solver snapshot; nullptr returns to the preview.
     * @param grid Grid of that snapshot.
     */
    void setSnapshot(std::shared_ptr<const FlowSnapshot> snapshot,
                     std::shared_ptr<const FlowGrid> grid);

    /**
     * @brief Draws the section line.
     * @param selected Highlight it; arrow keys across it then move it.
     */
    void setSection(const SectionSpec& spec, bool selected);
    /** @brief Takes the section line away. */
    void hideSection();
    /** @brief Text in the middle while there is no result; empty for none. */
    void setHint(const QString& hint);

    /** @brief Solid shape to draw over the field. @param outline Physical coordinates. */
    void setShape(const QPolygonF& outline);

    /** @brief The mesh file the case runs on, for its outline and sides; nullptr without one. */
    void setPlaneMesh(std::shared_ptr<const PlaneMesh> mesh);
    /** @brief Size of a view this wide that a domain fills, within reason. */
    [[nodiscard]] static QSize sizeFor(double lx, double ly, int width);
    /** @brief Pixel of a physical point, for drawing tests and hit tests. */
    [[nodiscard]] QPointF pixelOf(const QPointF& physical) const;

    /** @brief How much larger than the whole domain in the view, 1 when all of it shows. */
    [[nodiscard]] double zoom() const;
    /** @brief Zooms and keeps a point where it is. @param factor Above 1 to zoom in. */
    void zoomAt(const QPointF& pixel, double factor);
    /** @brief Shows the whole domain again. */
    void fit();

    /** @brief Chooses the quantity shown. */
    void setField(FieldKind field);
    /** @brief Fixes the ends of the colour bar for some quantities; the others follow the result. */
    void setColourRanges(const ColourRanges& ranges);
    /** @brief Values at the ends of the colour bar. */
    [[nodiscard]] std::pair<double, double> colourRange() const;
    /** @brief Shows or hides streamlines. */
    void setStreamlines(bool on);
    /** @brief Shows or hides the cell lines. */
    void setMesh(bool on);
    /** @brief Marks the cells of a mesh file with the sharpest corners. */
    void setWorstCells(bool on);
    /** @brief Shows or hides velocity arrows. */
    void setVectors(bool on);

    /**
     * @brief Highlights the selected object in the flow.
     * @param side  Boundary name, "all" for the whole domain, or empty.
     * @param label Text of the boundary label.
     */
    void setSelection(const QString& side, const QString& label);

    /** @brief Writes a name at each of these sides; a click on it is one on the side. */
    void setSideNames(std::vector<std::pair<QString, QString>> names);

    /** @brief Draws these circles and boxes, given in physical coordinates, as dashed lines. */
    void setGuides(std::vector<Guide> guides);

    /** @brief Where the domain is drawn, in or out of sight [px]. */
    [[nodiscard]] QRectF domainRect() const;

    /** @brief Redraws after a theme change. */
    void refresh();

    /** @brief "Speed, m/s" and so on. */
    [[nodiscard]] QString fieldTitle() const;

signals:
    /** @brief Cursor readout text. */
    void probeChanged(const QString& text);

    /** @brief The user clicked an edge of the domain. */
    void sideClicked(const QString& side);

    /** @brief The section line was pressed. */
    void sectionPressed();
    /** @brief The line is being dragged or moved with the keys. */
    void sectionMoved(double position);
    /** @brief A drag of the line has ended. */
    void sectionReleased();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    [[nodiscard]] ViewTransform transform() const;
    /** @brief Pixels where the flow may be drawn: all but the margins and the colour bar. */
    [[nodiscard]] QRectF plotArea() const;
    /** @brief Part of the domain in sight [px]. */
    [[nodiscard]] QRectF visibleRect() const;
    /** @brief Part of the domain in sight, from its lower left corner [m]. */
    [[nodiscard]] QRectF visiblePart() const;
    /** @brief Moves the point in the middle of the view, without leaving the domain. */
    void centreOn(QPointF physical);
    [[nodiscard]] QString sideAt(const QPointF& pixel) const;
    [[nodiscard]] bool onSectionLine(const QPointF& pixel) const;
    /** @brief Position rounded to a hundredth of the domain and kept inside it. */
    [[nodiscard]] double snapped(double position) const;
    void invalidate();
    void drawBase(QPainter& painter) const;
    void drawSection(QPainter& painter, const QRectF& rect) const;
    void drawVectors(QPainter& painter, const ViewTransform& view) const;
    void setProbe(const std::optional<QPointF>& physical);
    void renderImage(const QSize& pixels, const QRectF& part);
    void drawSelection(QPainter& painter, const QRectF& rect) const;
    /** @brief Where the name of a side goes. Empty if there is no such side. */
    [[nodiscard]] QRectF labelBox(const QString& side, const QString& text) const;
    /** @brief Names to draw, in the order of setSideNames(). One that has no room is empty. */
    [[nodiscard]] std::vector<QRectF> nameBoxes() const;
    void drawColourBar(QPainter& painter, const QRectF& rect) const;

    std::shared_ptr<const FlowSnapshot> m_snapshot;
    std::shared_ptr<const FlowGrid>     m_grid;
    StreamFunction                      m_stream;   ///< For snapshots without streamlines.
    QPixmap                             m_base;     ///< Cache of all but the overlays.
    std::optional<SectionSpec>          m_section;
    bool                                m_sectionSelected{false};
    QString                             m_hint;
    bool                                m_dragging{false};
    std::vector<QLineF>                 m_streams;  ///< Physical coordinates.
    std::vector<Guide>                  m_guides;
    QPolygonF                           m_shape;    ///< Physical coordinates.
    std::shared_ptr<const PlaneMesh>    m_plane;    ///< Replaces the rectangle.
    QImage                              m_image;    ///< Cache of the coloured field.
    std::optional<QPointF>              m_probe;    ///< Physical coordinates.
    QRectF    m_imagePart;      ///< Part of the domain in m_image [m].
    double    m_zoom{1.0};
    QPointF   m_centre;         ///< Middle of a zoomed view [m].
    std::optional<QPointF> m_grabbed;  ///< Point under the cursor while the view is dragged [m].
    double    m_lx{1.0};
    double    m_ly{1.0};
    int       m_nx{1};
    int       m_ny{1};
    FieldKind m_field{FieldKind::SPEED};
    ColourRanges m_ranges;
    bool      m_showStreams{true};
    bool      m_showWorst{false};
    bool      m_showMesh{false};
    bool      m_showVectors{false};
    std::vector<std::pair<QString, QString>> m_names;  ///< Of the sides: which, and the text.
    QString   m_side;
    QString   m_label;
};
