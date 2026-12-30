#include "ui/SketchIcons.hpp"

#include <array>

QPainterPath SketchIcons::path(const QString& name)
{
    QPainterPath path;
    const auto   line = [&path](double x1, double y1, double x2, double y2) {
        path.moveTo(x1, y1);
        path.lineTo(x2, y2);
    };
    const auto dot = [&path](double x, double y) { path.addEllipse(QPointF(x, y), 1.5, 1.5); };

    if (name == "sketch:select")
    {
        path.moveTo(4, 2);
        path.lineTo(4, 13);
        path.lineTo(7, 10.2);
        path.lineTo(9, 14.3);
        path.lineTo(10.8, 13.4);
        path.lineTo(8.8, 9.5);
        path.lineTo(12.6, 9.3);
        path.closeSubpath();
    }
    else if (name == "sketch:line")
    {
        line(4, 12, 12, 4);
        dot(3, 13);
        dot(13, 3);
    }
    else if (name == "sketch:arc")
    {
        path.arcMoveTo(QRectF(-8, 3, 21, 21), 0);
        path.arcTo(QRectF(-8, 3, 21, 21), 0, 86);
        dot(13, 13.5);
        dot(3, 3);
    }
    else if (name == "sketch:circle")
    {
        path.addEllipse(QPointF(8, 8), 6, 6);
        dot(8, 8);
    }
    else if (name == "sketch:rectangle")
        path.addRect(2, 4, 12, 8);
    else if (name == "sketch:outline")
    {
        path.moveTo(14.5, 9.5);
        path.cubicTo(9, 4.5, 1.5, 3.5, 1.5, 7.5);
        path.cubicTo(1.5, 11, 8, 10.5, 14.5, 9.5);
    }
    else if (name == "sketch:size")
    {
        line(2.5, 3, 2.5, 13);
        line(13.5, 3, 13.5, 13);
        line(3, 8, 13, 8);
        line(3, 8, 5.5, 6);
        line(3, 8, 5.5, 10);
        line(13, 8, 10.5, 6);
        line(13, 8, 10.5, 10);
    }
    else if (name == "sketch:fillet")
    {
        path.moveTo(2, 3);
        path.lineTo(6, 3);
        path.quadTo(13, 3, 13, 10);
        path.lineTo(13, 14);
    }
    else if (name == "sketch:trim")
    {
        path.addEllipse(QPointF(4.2, 12), 2, 2);  // scissors
        path.addEllipse(QPointF(11.8, 12), 2, 2);
        line(5.2, 10.2, 11, 2);
        line(10.8, 10.2, 5, 2);
    }
    else if (name == "sketch:mirror")
    {
        line(8, 1.5, 8, 14.5);
        path.addPolygon(QPolygonF{QPointF(5.8, 3.5), QPointF(5.8, 12), QPointF(1.5, 12), QPointF(5.8, 3.5)});
        path.addPolygon(QPolygonF{QPointF(10.2, 3.5), QPointF(10.2, 12), QPointF(14.5, 12), QPointF(10.2, 3.5)});
    }
    else if (name == "sketch:copies")
    {
        for (const QPointF& p : {QPointF(8, 3), QPointF(12.8, 6.4), QPointF(11, 12), QPointF(5, 12),
                                 QPointF(3.2, 6.4)})
            path.addEllipse(p, 1.8, 1.8);
    }
    else if (name == "sketch:thin")
    {
        line(8, 2, 8, 14);
        line(1.5, 5, 5, 5);  // flow on both sides
        line(1.5, 11, 5, 11);
        line(11, 5, 14.5, 5);
        line(11, 11, 14.5, 11);
    }
    else if (name == "sketch:construction")
    {
        line(2, 14, 4.5, 11.5);
        line(6.5, 9.5, 9.5, 6.5);
        line(11.5, 4.5, 14, 2);
    }
    else if (name == "sketch:fit")
    {
        for (const auto& [x, y, dx, dy] : {std::array{2.0, 2.0, 4.0, 4.0}, std::array{14.0, 2.0, -4.0, 4.0},
                                          std::array{2.0, 14.0, 4.0, -4.0}, std::array{14.0, 14.0, -4.0, -4.0}})
        {
            path.moveTo(x + dx, y);
            path.lineTo(x, y);
            path.lineTo(x, y + dy);
        }
    }
    else if (name == "rule:horizontal")
        line(2, 8, 14, 8);
    else if (name == "rule:vertical")
        line(8, 2, 8, 14);
    else if (name == "rule:parallel")
    {
        line(3, 13, 8, 3);
        line(8, 13, 13, 3);
    }
    else if (name == "rule:perpendicular")
    {
        line(8, 3, 8, 13);
        line(2, 13, 14, 13);
    }
    else if (name == "rule:tangent")
    {
        path.addEllipse(QPointF(8, 9.5), 4.5, 4.5);
        line(1.5, 4, 14.5, 4);
    }
    else if (name == "rule:equal")
    {
        line(3, 6, 13, 6);
        line(3, 10.5, 13, 10.5);
    }
    else if (name == "rule:concentric")
    {
        path.addEllipse(QPointF(8, 8), 6, 6);
        path.addEllipse(QPointF(8, 8), 2.6, 2.6);
    }
    else if (name == "rule:on")
    {
        line(1.5, 12, 14.5, 4);
        path.addEllipse(QPointF(8, 8), 2.4, 2.4);
    }
    else if (name == "rule:middle")
    {
        line(1.5, 11, 14.5, 11);
        path.addPolygon(QPolygonF{QPointF(8, 10.5), QPointF(4.8, 5), QPointF(11.2, 5), QPointF(8, 10.5)});
    }
    else if (name == "rule:symmetric")
    {
        line(8, 2, 8, 14);
        dot(3.4, 8);
        dot(12.6, 8);
    }
    else if (name == "rule:fixed")
    {
        path.addRect(3.5, 7.5, 9, 6);  // a lock
        path.moveTo(5.5, 7.5);
        path.lineTo(5.5, 5);
        path.cubicTo(5.5, 1.6, 10.5, 1.6, 10.5, 5);
        path.lineTo(10.5, 7.5);
    }
    return path;
}
