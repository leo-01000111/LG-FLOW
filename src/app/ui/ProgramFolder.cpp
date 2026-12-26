#include "ui/ProgramFolder.hpp"

#include <QCoreApplication>
#include <QDir>

QString programFolder()
{
    const QString folder    = QCoreApplication::applicationDirPath();
    const QString resources = QDir::cleanPath(folder + "/../Resources");
    return QDir(resources).exists("cases") ? resources : folder;
}
