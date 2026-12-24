#pragma once

#include <QString>

/** @brief What a line typed in the console asks for. */
struct ConsoleRequest
{
    enum class Kind
    {
        SET,    ///< key and value
        SHOW,   ///< key
        RUN,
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
 */
[[nodiscard]] ConsoleRequest parseConsoleLine(const QString& line);

/** @brief The text of the help command. */
[[nodiscard]] QString consoleHelp();
