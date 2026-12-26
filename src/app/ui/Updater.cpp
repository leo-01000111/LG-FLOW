#include "ui/Updater.hpp"

#include "ui/ProgramFolder.hpp"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QMessageBox>
#include <QNetworkReply>
#include <QProgressDialog>
#include <QPushButton>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>

#include <chrono>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#endif

namespace
{
constexpr std::chrono::seconds START_DELAY{5};  // not while the window is still opening
constexpr std::chrono::seconds CHECK_TIMEOUT{10};
constexpr std::chrono::seconds DOWNLOAD_TIMEOUT{30};  // without any data
constexpr qint64 DAY = 24 * 3600;  // [s]

QNetworkRequest request(const QUrl& url, std::chrono::seconds timeout)
{
    QNetworkRequest result(url);
    result.setHeader(QNetworkRequest::UserAgentHeader,
                     "LG-Flow/" + QCoreApplication::applicationVersion());
    result.setTransferTimeout(timeout);
    return result;
}
}  // namespace

Updater::Source Updater::Source::github()
{
    const QString folder = programFolder();
    Source source;
    source.latest    = QUrl("https://api.github.com/repos/leo-01000111/LG-FLOW/releases/latest");
    source.downloads = "https://github.com/leo-01000111/LG-FLOW/releases/download/";
    source.current   = QVersionNumber::fromString(QCoreApplication::applicationVersion());
    source.folder    = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                    + "/LG-Flow-update";
    // The installer leaves its uninstaller beside the app; the zip only has the cases.
    if (QFileInfo::exists(folder + "/unins000.exe"))
        source.copy = Copy::INSTALLED;
    else if (QFileInfo(folder + "/cases").isDir())
        source.copy = Copy::UNPACKED;
    return source;
}

Updater::Updater(Source source, QWidget* window)
    : QObject(window), m_source(std::move(source)), m_window(window)
{
}

std::unique_ptr<QSettings> Updater::settings() const
{
    if (m_source.settings.isEmpty())
        return std::make_unique<QSettings>();
    return std::make_unique<QSettings>(m_source.settings, QSettings::IniFormat);
}

bool Updater::automatic() const
{
    return settings()->value("updates/automatic", true).toBool();
}

void Updater::setAutomatic(bool on)
{
    settings()->setValue("updates/automatic", on);
}

void Updater::checkIfDue()
{
    const qint64 last = settings()->value("updates/checked", 0).toLongLong();
    if (m_source.copy == Copy::BUILT || !automatic()
        || QDateTime::currentSecsSinceEpoch() - last < DAY)
        return;
    QTimer::singleShot(START_DELAY, this, [this] { check(false); });
}

void Updater::check(bool asked)
{
    if (m_busy)
        return;
    if (m_ready)  // already downloaded: ask again
    {
        offer(*m_ready, asked);
        return;
    }
    m_busy = true;
    if (asked)
        emit status("Looking for a new version…");
    QNetworkReply* reply = m_network.get(request(m_source.latest, CHECK_TIMEOUT));
    connect(reply, &QNetworkReply::finished, this, [this, reply, asked] {
        reply->deleteLater();
        m_busy = false;
        emit status({});
        if (reply->error() != QNetworkReply::NoError)
        {
            if (asked)
                tell("GitHub could not be reached: " + reply->errorString());
            return;
        }
        settings()->setValue("updates/checked", QDateTime::currentSecsSinceEpoch());
        const std::optional<Release> release =
            Release::parse(reply->readAll(), m_source.downloads);
        if (release && release->version > m_source.current)
        {
            offer(*release, asked);
            return;
        }
        QDir(m_source.folder).removeRecursively();  // the installer of this version
        if (asked)
            tell("LG-Flow " + m_source.current.toString() + " is the newest version.");
    });
}

void Updater::offer(const Release& release, bool asked)
{
    const QString version = release.version.toString();
    if (!asked && settings()->value("updates/skipped").toString() == version)
        return;
    if (m_source.copy != Copy::INSTALLED)
    {
        offerPage(release);
        return;
    }
    switch (ask(release))
    {
    case Choice::NOW:
        download(release, true);
        break;
    case Choice::ON_CLOSE:
        download(release, false);
        break;
    case Choice::SKIP:
        settings()->setValue("updates/skipped", version);
        [[fallthrough]];
    case Choice::LATER:
        m_ready.reset();
        emit status({});
        break;
    }
}

QString Updater::path(const Release& release) const
{
    return m_source.folder + '/' + release.file;
}

void Updater::download(const Release& release, bool now)
{
    if (release.matches(path(release)))  // from an earlier try
    {
        m_ready = release;
        downloaded(now);
        return;
    }
    auto file = std::make_shared<QSaveFile>(path(release));
    if (!QDir().mkpath(m_source.folder) || !file->open(QIODevice::WriteOnly))
    {
        tell("The update could not be saved in " + m_source.folder + ".");
        return;
    }

    m_busy = true;
    emit status("Downloading LG-Flow " + release.version.toString() + "…");
    QNetworkReply* reply = m_network.get(request(release.download, DOWNLOAD_TIMEOUT));
    if (now)
    {
        auto* dialog = std::make_unique<QProgressDialog>(
                           "Downloading LG-Flow " + release.version.toString() + "…", "Cancel", 0,
                           1000, m_window)
                           .release();
        dialog->setWindowTitle("Update");
        dialog->setWindowModality(Qt::WindowModal);
        dialog->setMinimumDuration(0);
        dialog->setAutoClose(false);
        dialog->setAutoReset(false);
        dialog->setValue(0);
        connect(dialog, &QProgressDialog::canceled, reply, &QNetworkReply::abort);
        connect(reply, &QNetworkReply::downloadProgress, dialog,
                [dialog, size = release.size](qint64 received, qint64) {
                    dialog->setValue(static_cast<int>(qMin(received * 1000 / size, 1000LL)));
                });
        connect(reply, &QNetworkReply::finished, dialog, [dialog] {
            dialog->disconnect();  // closing counts as cancelling
            dialog->close();
            dialog->deleteLater();
        });
    }
    connect(reply, &QNetworkReply::readyRead, this, [reply, file] { file->write(reply->readAll()); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, release, now] {
        reply->deleteLater();
        m_busy = false;
        emit status({});
        if (reply->error() == QNetworkReply::OperationCanceledError)
            return;
        if (reply->error() != QNetworkReply::NoError)
        {
            tell("The update could not be downloaded: " + reply->errorString());
            return;
        }
        file->write(reply->readAll());
        if (!file->commit() || !release.matches(path(release)))
        {
            QFile::remove(path(release));
            tell("The downloaded update was damaged, so it was deleted.");
            return;
        }
        m_ready = release;
        downloaded(now);
    });
}

void Updater::downloaded(bool now)
{
    if (now && runsTwice())
    {
        tell("LG-Flow is open in another window. Close that one first, then update.");
        now = false;
    }
    // Closing asks about unsaved changes, and may be refused.
    m_reopen = now;
    if (now && m_window && m_window->close())
        return;
    m_reopen = false;
    emit status("LG-Flow " + m_ready->version.toString() + " installs when you close the app");
}

QString Updater::installOnExit() const
{
    return m_ready && m_ready->matches(path(*m_ready)) ? path(*m_ready) : QString();
}

Updater::Choice Updater::ask(const Release& release)
{
    QMessageBox box(m_window);
    box.setWindowTitle("Update available");
    box.setTextFormat(Qt::RichText);
    box.setTextInteractionFlags(Qt::TextBrowserInteraction);
    box.setText(QString("LG-Flow %1 is available. You have %2. <a href=\"%3\">What is new</a>")
                    .arg(release.version.toString(), m_source.current.toString(),
                         release.page.toString().toHtmlEscaped()));
    const QPushButton* now     = box.addButton("Update now", QMessageBox::AcceptRole);
    QPushButton*       onClose = box.addButton("Update when I close", QMessageBox::ActionRole);
    QPushButton*       later   = box.addButton("Later", QMessageBox::RejectRole);
    const QPushButton* skip    = box.addButton("Skip this version", QMessageBox::DestructiveRole);
    box.setInformativeText("Updating now closes LG-Flow, which also ends a run, and opens the "
                           "new version.");
    box.setDefaultButton(onClose);
    box.setEscapeButton(later);
    box.exec();
    const QAbstractButton* clicked = box.clickedButton();
    return clicked == now       ? Choice::NOW
           : clicked == onClose ? Choice::ON_CLOSE
           : clicked == skip    ? Choice::SKIP
                                : Choice::LATER;
}

void Updater::offerPage(const Release& release)
{
    const QString how = m_source.copy == Copy::UNPACKED
                            ? "This copy came as an archive, which cannot update itself."
                            : "This copy was built from source, so it cannot update itself.";
    if (QMessageBox::question(m_window, "Update available",
                              QString("LG-Flow %1 is available. You have %2. %3 Open the "
                                      "download page?")
                                  .arg(release.version.toString(), m_source.current.toString(),
                                       how))
        == QMessageBox::Yes)
        QDesktopServices::openUrl(release.page);
}

void Updater::tell(const QString& text)
{
    QMessageBox::information(m_window, "Update", text);
}

bool Updater::runsTwice()
{
#ifdef _WIN32
    // One name per installed copy, held by every process of it.
    static const std::wstring name =
        L"Local\\LG-Flow-"
        + QString::fromLatin1(QCryptographicHash::hash(
                                  QCoreApplication::applicationDirPath().toLower().toUtf8(),
                                  QCryptographicHash::Sha1)
                                  .toHex())
              .toStdWString();
    static HANDLE own = nullptr;
    if (own)
        CloseHandle(own);
    own              = CreateMutexW(nullptr, FALSE, name.c_str());
    return own && GetLastError() == ERROR_ALREADY_EXISTS;
#else
    return false;
#endif
}
