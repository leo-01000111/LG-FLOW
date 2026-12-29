#pragma once

#include "core/SketchEditor.hpp"

#include <QPainterPath>
#include <QPolygonF>
#include <QSizeF>
#include <QWidget>

#include <optional>
#include <vector>

class QLineEdit;

/** @brief What a click on the drawing does. */
enum class SketchTool
{
    SELECT,
    LINE,
    ARC,
    CIRCLE,
    RECTANGLE,
    SIZE,
    FILLET,
    TRIM
};

/**
 * @brief The drawing surface of the sketch editor.
 *
 * Draws curves with their rules and sizes, and turns clicks into changes of the sketch. What is
 * drawn snaps to points, curves and the directions of the axes, and those become rules.
 */
class SketchView : public QWidget
{
    Q_OBJECT

public:
    /** @brief @param editor Holds the sketch; must outlive the view. */
    explicit SketchView(SketchEditor& editor, QWidget* parent = nullptr);

    void setTool(SketchTool tool);
    [[nodiscard]] SketchTool tool() const { return m_tool; }

    /** @brief Shows or hides the marks of the constraints. */
    void setRulesShown(bool on);

    /** @brief Shows the whole sketch. */
    void fit();
    /** @brief Puts a closed outline in the middle of what is shown, as large as it is [m]. */
    void insertOutline(std::vector<Eigen::Vector2d> corners);
    /** @brief How large a sketch is going to be about, for the scale of an empty one [m]. */
    void setSheet(double width, double height);

    /** @brief Pixel of a place in the sketch, and the other way round. */
    [[nodiscard]] QPointF         pixelOf(const Eigen::Vector2d& place) const;
    [[nodiscard]] Eigen::Vector2d placeOf(const QPointF& pixel) const;

    /** @brief Opens the box in which a size is typed. */
    void editSize(RuleId id);
    /** @brief Middle of the text of a size, for tests. */
    [[nodiscard]] QPointF sizeText(RuleId id) const;

    /** @brief Gives up what is being drawn; without anything, goes back to selecting. */
    void cancel();

signals:
    void toolChanged(SketchTool tool);
    /** @brief What to do next, and where the cursor is. */
    void hintChanged(const QString& text);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    bool focusNextPrevChild(bool next) override;

private:
    /// A place with what it was caught by.
    struct Snap
    {
        Eigen::Vector2d        place{0.0, 0.0};
        Eigen::Vector2d        cursor{0.0, 0.0};   ///< Where it would be without snapping.
        std::optional<PointId> point{};
        std::optional<CurveId> curve{};
        bool                   middle{false};
        bool                   horizontal{false};  ///< From the last point.
        bool                   vertical{false};
        std::vector<Eigen::Vector2d> aligned{};    ///< Points it is level with.
    };

    /// A size as it is drawn [px].
    struct SizeShape
    {
        QPainterPath lines{};
        QPolygonF    arrows{};  ///< Tip and direction in turn.
        QPointF      text{};
        QString      words{};
        QRectF       box{};
    };

    /// The mark of a constraint [px].
    struct Mark
    {
        RuleId rule{};
        QRectF box{};
    };

    [[nodiscard]] double pixels(double length) const { return length * m_scale; }
    [[nodiscard]] QPainterPath pathOf(const DrawnCurve& curve) const;
    [[nodiscard]] QPainterPath pathOf(CurveId id) const;
    [[nodiscard]] Snap snapAt(const QPointF& pixel, const Snap* from) const;
    [[nodiscard]] std::optional<PointId> pointAt(const QPointF& pixel) const;
    [[nodiscard]] std::optional<CurveId> curveAt(const QPointF& pixel) const;
    [[nodiscard]] std::optional<RuleId>  ruleAt(const QPointF& pixel) const;
    [[nodiscard]] Eigen::Vector2d nearestOn(CurveId id, const Eigen::Vector2d& place) const;
    [[nodiscard]] double gridStep() const;
    /** @brief Middle of all points, to put sizes on the outside. */
    [[nodiscard]] Eigen::Vector2d middle() const;
    [[nodiscard]] QRectF extent() const;

    [[nodiscard]] SizeShape shapeOf(const SketchRule& rule, const QString& words, int order) const;
    [[nodiscard]] QString   wordsOf(RuleId id) const;
    void                    layOutRules();

    /** @brief The point for a snap in a sketch, made and given its rules if need be. */
    [[nodiscard]] static PointId pointFor(Sketch& sketch, const Snap& snap);

    void click(const QPointF& pixel, bool more);
    void clickLine(const Snap& snap);
    void clickArc(const Snap& snap);
    void clickCircle(const Snap& snap, const QString& size);
    void clickRectangle(const Snap& snap, const QString& width, const QString& height);
    void clickSize(const QPointF& pixel);
    void clickFillet(const QPointF& pixel);
    /** @brief Draws what was begun with the typed size. */
    void finishTyped();
    void drag(const QPointF& pixel);
    /** @brief The size that the picked things would get with its text at a pixel. */
    [[nodiscard]] std::optional<SketchRule> pendingSize(const QPointF& pixel) const;
    /** @brief Centre and direction of the arc through the first two places and the cursor. */
    [[nodiscard]] std::optional<DrawnCurve> pendingArc(const Snap& through, CurveId* tangent) const;
    void forget();
    void say();
    void closeBox(bool take);

    void paintGrid(QPainter& painter) const;
    void paintCurves(QPainter& painter) const;
    void paintSizes(QPainter& painter) const;
    void paintSize(QPainter& painter, const SizeShape& shape, const QColor& colour, bool filled) const;
    void paintPending(QPainter& painter) const;

    SketchEditor& m_editor;
    SketchTool    m_tool{SketchTool::SELECT};
    bool          m_rulesShown{true};
    double        m_scale{500.0};         ///< [px/m]
    Eigen::Vector2d m_centre{0.0, 0.0};   ///< In the middle of the view [m].
    bool          m_fitted{false};        ///< The user has not zoomed or moved the view yet.

    std::vector<Snap> m_places;           ///< Clicked so far with a drawing tool.
    std::optional<PointId> m_chain;       ///< End of the last line, from which the next one goes on.
    QString       m_typed;                ///< Size typed for what is being drawn.
    SketchEditor::Selection m_measured;   ///< Picked with the size tool.
    QString       m_filletSize;           ///< Last radius given.

    QPointF       m_cursor;
    bool          m_inside{false};
    QPointF       m_pressed;
    Qt::MouseButton m_button{Qt::NoButton};
    QSizeF m_sheet{1.0, 0.7};
    bool          m_dragging{false};
    Eigen::Vector2d m_grabbed{0.0, 0.0};  ///< Place under the cursor when it was pressed.
    std::optional<PointId> m_dragPoint;
    std::optional<CurveId> m_dragCurve;
    std::optional<RuleId>  m_dragSize;
    std::vector<std::pair<PointId, Eigen::Vector2d>> m_dragFrom;  ///< Ends of a dragged line.
    std::optional<QRectF>  m_band;        ///< Rectangle that selects what is in it.

    std::vector<Mark> m_marks;
    std::vector<std::pair<RuleId, SizeShape>> m_sizes;
    QLineEdit*    m_box{nullptr};
    std::optional<RuleId> m_boxRule;
};
