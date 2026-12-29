#pragma once

#include "core/SketchEditor.hpp"

#include <QWidget>

class QLabel;
class QVBoxLayout;
class SketchView;

/**
 * @brief The lists beside the drawing: what is selected with its constraints, the sides and the
 *        sizes. Sides and sizes are renamed here.
 */
class SketchPanel : public QWidget
{
    Q_OBJECT

public:
    /** @brief @param editor Holds the sketch. @param view Its drawing. Both must outlive the panel. */
    SketchPanel(SketchEditor& editor, SketchView& view, QWidget* parent = nullptr);

signals:
    /** @brief The sketch is to be saved and used. */
    void finished();
    /** @brief The changes are to be thrown away. */
    void discarded();

private:
    /** @brief Brings all parts up to date, and keeps the field that is being typed in. */
    void refresh();
    void fillSelection(QVBoxLayout& layout);
    void fillSides(QVBoxLayout& layout);
    void fillSizes(QVBoxLayout& layout);
    /** @brief What the selection consists of, in words. */
    [[nodiscard]] QString selectionName() const;
    void addCopies();
    void mirror();

    SketchEditor& m_editor;
    SketchView&   m_view;
    QLabel*       m_state{nullptr};
    QWidget*      m_page{nullptr};
    QVBoxLayout*  m_pageHolder{nullptr};
    QString       m_built;  ///< Text of what is on screen, to leave it alone when nothing changed.
    bool          m_busy{false};
};
