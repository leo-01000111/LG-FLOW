#pragma once

#include "core/CaseDocument.hpp"

#include <QString>

/** @brief What a line typed in the console asks for. */
struct ConsoleRequest
{
    enum class Kind
    {
        SET,    ///< key and value
        SHOW,   ///< key
        RUN,
        CONTINUE,
        STOP,
        UNDO,
        REDO,
        HELP,
        ERROR   ///< message
    };

    Kind    kind{Kind::ERROR};
    QString key;
    QString value;
    QString message;
};

/**
 * @brief Reads "key = value", a key, or a command.
 *
 * Keys are those of the settings table; bc.<side>.value stands for value_x. A
 * choice may be given by its value or its label and comes back as the value.
 * @param document Case whose sides count as well, if it runs on a mesh file.
 */
[[nodiscard]] ConsoleRequest parseConsoleLine(const QString& line,
                                              const CaseDocument& document = {});

/** @brief The text of the help command. */
[[nodiscard]] QString consoleHelp();
