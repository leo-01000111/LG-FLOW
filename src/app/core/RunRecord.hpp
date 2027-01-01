#pragma once

#include "core/FrameStore.hpp"
#include "core/SolverWorker.hpp"

#include <QString>
#include <QStringList>

#include <array>
#include <memory>
#include <string>
#include <vector>

/** @brief A finished run of this session. */
struct RunRecord
{
    int         number{0};
    QString     caseName;
    QStringList changes;    ///< "key = value" for every setting that differs from the file.
    QString     mesh;       ///< "64 × 64".
    QString     scheme;
    int         steps{0};
    double      residual{0.0};
    qint64      milliseconds{0};  ///< Time from start to end.
    QString     error;      ///< Difference from reference data, empty when none applies.
    QString     state;      ///< "Converged", "Stopped" and so on.
    SnapshotPtr snapshot;   ///< Last fields; null when the run failed at once.
    std::shared_ptr<const FrameStore> frames;  ///< Of a run in time; null without them.
    std::string runText;    ///< Case text it was computed from.
    std::vector<std::array<double, 3>> residuals;  ///< Every step.
    bool        exported{false};  ///< Written to a folder since it ended.
};
