#pragma once

#include "core/RunRecord.hpp"

#include <QDateTime>
#include <QImage>
#include <QString>
#include <QStringList>

#include <utility>
#include <vector>

/** @brief What goes into the report of a run. */
struct RunReport
{
    QString   caseName;
    QString   version;   ///< Of the app.
    QDateTime when;
    QString   state;     ///< "Converged", "Stopped" and so on.
    std::vector<std::pair<QString, QString>> facts;     ///< Name and value, in this order.
    std::vector<std::pair<QString, QImage>>  pictures;  ///< Caption and picture.
    std::vector<QStringList> forces;   ///< The first row holds the column titles.
    QString                  settings; ///< The case file of the run.
};

/**
 * @brief The report as one HTML page that needs no other file: the pictures are inside it.
 * @param report What to write. Its texts are escaped.
 * @return The page, to be saved as UTF-8.
 */
[[nodiscard]] QString reportPage(const RunReport& report);

/**
 * @brief The facts of a run: mesh, scheme, steps, time, residuals and, where they apply, y+ and
 *        the difference from reference data.
 */
[[nodiscard]] std::vector<std::pair<QString, QString>> reportFacts(const RunRecord& run);
