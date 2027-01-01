#include "core/ConsoleCommand.hpp"


#include <QStringList>

namespace
{
ConsoleRequest error(const QString& message)
{
    return {ConsoleRequest::Kind::ERROR, {}, {}, message};
}

/// The table row of a key, also when written as the bc.<side>.value alias.
const Setting* settingOf(const QString& key, const CaseDocument& document)
{
    if (const Setting* found = document.find(key))
        return found;
    if (key.startsWith("bc.") && key.endsWith(".value"))
        return document.find(key + "_x");
    return nullptr;
}
}  // namespace

ConsoleRequest parseConsoleLine(const QString& line, const CaseDocument& document)
{
    using Kind = ConsoleRequest::Kind;
    const QString text = line.trimmed();
    const std::pair<const char*, Kind> commands[] = {{"run", Kind::RUN},
                                                     {"continue", Kind::CONTINUE},
                                                     {"stop", Kind::STOP},
                                                     {"undo", Kind::UNDO},
                                                     {"redo", Kind::REDO},
                                                     {"help", Kind::HELP}};
    for (const auto& [name, kind] : commands)
        if (text.compare(QLatin1String(name), Qt::CaseInsensitive) == 0)
            return {kind, {}, {}, {}};

    const qsizetype equals = text.indexOf('=', 1);  // derived keys start with '='
    const QString key = (equals < 0 ? text : text.left(equals)).trimmed();
    const Setting* setting = settingOf(key, document);
    if (!setting)
    {
        if (equals < 0)
            return error("Type a key and a value, or a command. Type help for the list.");
        return error("No setting called " + key + ".");
    }
    if (equals < 0)
        return {Kind::SHOW, setting->key, {}, {}};
    if (setting->type == SettingType::DERIVED)
        return error(setting->label + " is worked out and cannot be set.");

    QString value = text.mid(equals + 1).trimmed();
    if (value.isEmpty())
        return error("Give a value after the equals sign.");
    if (setting->type == SettingType::CHOICE)
    {
        QStringList allowed;
        for (const Choice& c : setting->choices)
        {
            if (c.value.compare(value, Qt::CaseInsensitive) == 0
                || c.label.compare(value, Qt::CaseInsensitive) == 0)
                return {Kind::SET, setting->key, c.value, {}};
            if (!c.value.isEmpty())
                allowed << c.value;
        }
        return error("Choose one of: " + allowed.join(", ") + ".");
    }
    // A value that is out of range is taken and explained, as in the form.
    return {Kind::SET, setting->key, value, {}};
}

QString consoleHelp()
{
    return "key = value   change a setting, for example solver.nu = 0.002\n"
           "key           show its value\n"
           "run, stop     start or stop the solver\n"
           "continue      go on with the last run\n"
           "undo, redo    take back or repeat a change\n"
           "help          this list";
}
