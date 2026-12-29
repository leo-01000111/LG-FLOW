#pragma once

#include "core/Section.hpp"

#include <QWidget>

#include <memory>
#include <optional>

/**
 * @brief Profile along the section line, with reference data and a comparison run.
 *
 * A vertical section has y up the plot and the value across it, a horizontal one
 * x across and the value up.
 */
class SectionPlot : public QWidget
{
    Q_OBJECT

public:
    explicit SectionPlot(QWidget* parent = nullptr);

    /** @brief Shows a result; nullptr leaves a note to run the case. */
    void setData(std::shared_ptr<const FlowGrid> grid, const ReferenceCase& facts);

    /** @brief Overlays another result under a name; nullptr removes it. */
    void setCompare(std::shared_ptr<const FlowGrid> grid, const QString& name);

    /** @brief Moves or changes the section. @param selected Draw the line in the dye colour. */
    void setSection(const SectionSpec& spec, bool selected);

    /** @brief "Section at x = 0.5 m". */
    [[nodiscard]] QString title() const;

    /** @brief What the reference is and how far the result is from it. */
    [[nodiscard]] QString note() const;

    /** @brief Difference from the reference shown, if any. */
    [[nodiscard]] std::optional<double> rms() const;

signals:
    /** @brief title() or note() may have changed. */
    void textChanged();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    /** @brief What the numbers on the axis are divided by. */
    [[nodiscard]] double unit() const;
    void refresh();

    std::shared_ptr<const FlowGrid> m_grid;
    std::shared_ptr<const FlowGrid> m_compare;
    QString                         m_compareName;
    ReferenceCase                   m_facts;
    SectionSpec                     m_spec;
    std::optional<Reference>        m_reference;
    QString                         m_measuredFile;  ///< Where m_measured comes from.
    SectionAxis                     m_measuredAxis{SectionAxis::VERTICAL};
    std::optional<Reference>        m_measured;
    bool                            m_selected{false};
};
