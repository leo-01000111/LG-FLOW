#pragma once

#include "core/SketchEditor.hpp"

#include <QWidget>

class QLabel;
class SketchView;

/** @brief The sketch editor in place of the picture: tools, hints, messages and the drawing. */
class SketchPane : public QWidget
{
    Q_OBJECT

public:
    /** @brief @param editor Holds the sketch; must outlive the pane. */
    explicit SketchPane(SketchEditor& editor, QWidget* parent = nullptr);

    [[nodiscard]] SketchView* view() const { return m_view; }

    /** @brief Reads the points of an outline and puts it into the sketch. Asks for a file without one. */
    void insertOutline(QString file = {});

    /** @brief Shows a message until the next change. */
    void showMessage(const QString& text);

private:
    SketchView* m_view{nullptr};
    QLabel*     m_hint{nullptr};
    QLabel*     m_message{nullptr};
};
