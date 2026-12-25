#include "core/Release.hpp"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

std::optional<Release> Release::parse(const QByteArray& json, const QString& downloads)
{
    static const QRegularExpression TAG("^v(\\d+\\.\\d+\\.\\d+)$");
    static const QRegularExpression INSTALLER("^LG-Flow-[\\w.-]+-setup\\.exe$");
    static const QRegularExpression DIGEST("^sha256:([0-9a-f]{64})$");

    const QJsonObject data = QJsonDocument::fromJson(json).object();
    const QRegularExpressionMatch tag = TAG.match(data["tag_name"].toString());
    if (data["draft"].toBool() || data["prerelease"].toBool() || !tag.hasMatch())
        return std::nullopt;
    const QJsonArray assets = data["assets"].toArray();
    for (const QJsonValue& value : assets)
    {
        const QJsonObject asset = value.toObject();
        const QString     name  = asset["name"].toString();
        const QString     url   = asset["browser_download_url"].toString();
        const QRegularExpressionMatch digest = DIGEST.match(asset["digest"].toString());
        if (!INSTALLER.match(name).hasMatch() || !url.startsWith(downloads) || !digest.hasMatch())
            continue;
        return Release{QVersionNumber::fromString(tag.captured(1)),
                       QUrl(data["html_url"].toString()),
                       name,
                       QUrl(url),
                       asset["size"].toInteger(),
                       digest.captured(1).toLatin1()};
    }
    return std::nullopt;
}

bool Release::matches(const QString& path) const
{
    QFile installer(path);
    if (!installer.open(QIODevice::ReadOnly) || installer.size() != size)
        return false;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    return hash.addData(&installer) && hash.result().toHex() == sha256;
}

QStringList installerArguments(bool reopen)
{
    // /relaunch is read by packaging/windows/lgflow.iss.
    QStringList arguments{"/SUPPRESSMSGBOXES", "/NORESTART"};
    if (reopen)
        arguments << "/SILENT" << "/relaunch=1";
    else
        arguments << "/VERYSILENT";
    return arguments;
}
