#pragma once

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <QVersionNumber>

#include <optional>

/** @brief A published version that can be installed. */
struct Release
{
    QVersionNumber version;
    QUrl           page;      ///< Release notes.
    QString        file;      ///< Name of the installer.
    QUrl           download;
    qint64         size{0};   ///< [bytes]
    QByteArray     sha256;    ///< Lower-case hexadecimal.

    /**
     * @brief Reads GitHub's description of a release.
     * @param json      Answer of `releases/latest`.
     * @param downloads Address every download has to start with.
     * @return Nothing for a draft, a pre-release, a tag that is not a version, or a release
     *         without an installer that has a checksum and lies under @p downloads.
     */
    [[nodiscard]] static std::optional<Release> parse(const QByteArray& json,
                                                      const QString& downloads);

    /** @brief True if the file has the size and the checksum of the installer. */
    [[nodiscard]] bool matches(const QString& path) const;
};

/**
 * @brief Arguments for the installer to replace the installed copy without questions.
 * @param reopen Show the progress and start LG-Flow afterwards; otherwise nothing is shown.
 */
[[nodiscard]] QStringList installerArguments(bool reopen);
