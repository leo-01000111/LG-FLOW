// Updates against a small web server on this machine.
#include "ui/Updater.hpp"

#include <QCloseEvent>
#include <QCryptographicHash>
#include <QFile>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QWidget>
#include <gtest/gtest.h>

#include <functional>
#include <map>
#include <memory>

namespace
{
constexpr int TIMEOUT_MS = 10000;
const QString PREFIX = "https://example.test/download/";

QByteArray releaseJson(const QString& tag, const QString& file, const QString& url,
                       const QByteArray& content, const QString& extra = {})
{
    const QByteArray sum =
        QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex();
    return QString(R"({"tag_name":"%1","html_url":"https://example.test/notes",%2"assets":[
        {"name":"other.zip","browser_download_url":"%4","size":1,"digest":"sha256:00"},
        {"name":"%3","browser_download_url":"%4","size":%5,"digest":"sha256:%6"}]})")
        .arg(tag, extra, file, url, QString::number(content.size()), QString::fromLatin1(sum))
        .toUtf8();
}

/// Answers GET requests from a table, everything else with 404.
class Server : public QTcpServer
{
public:
    std::map<QString, QByteArray> pages;

    Server()
    {
        listen(QHostAddress::LocalHost);
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket* socket = nextPendingConnection();
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            connect(socket, &QTcpSocket::readyRead, socket, [this, socket] {
                const QString path = QString::fromLatin1(socket->readAll()).section(' ', 1, 1);
                const auto page  = pages.find(path);
                const bool found = page != pages.end();
                const QByteArray body = found ? page->second : QByteArray();
                socket->write((found ? "HTTP/1.1 200 OK\r\n" : "HTTP/1.1 404 Not Found\r\n")
                              + QByteArray("Connection: close\r\nContent-Length: ")
                              + QByteArray::number(body.size()) + "\r\n\r\n" + body);
                socket->disconnectFromHost();
            });
        });
    }

    [[nodiscard]] QString url(const QString& path) const
    {
        return QString("http://127.0.0.1:%1%2").arg(serverPort()).arg(path);
    }
};

/// Answers the questions itself.
class SilentUpdater : public Updater
{
public:
    using Updater::Updater;
    Choice      choice{Choice::LATER};
    int         asked{0}, pages{0};
    QStringList told;

protected:
    Choice ask(const Release&) override
    {
        ++asked;
        return choice;
    }
    void offerPage(const Release&) override { ++pages; }
    void tell(const QString& text) override { told << text; }
};

class Window : public QWidget
{
public:
    bool mayClose{true};

protected:
    void closeEvent(QCloseEvent* event) override { event->setAccepted(mayClose); }
};

/// A server that offers 9.1.0 to an installed 9.0.0.
struct Setting
{
    QTemporaryDir  dir;
    Server         server;
    QByteArray     installer = QByteArray(300000, 'x');
    Window         window;
    SilentUpdater* updater = nullptr;

    explicit Setting(Updater::Copy copy = Updater::Copy::INSTALLED,
                     const QString& tag = "v9.1.0")
    {
        const QString file = "LG-Flow-9.1.0-setup.exe";
        server.pages["/latest"] = releaseJson(tag, file, server.url("/get/" + file), installer);
        server.pages["/get/" + file] = installer;
        Updater::Source source;
        source.latest    = QUrl(server.url("/latest"));
        source.downloads = server.url("/get/");
        source.current   = QVersionNumber(9, 0, 0);
        source.copy      = copy;
        source.folder    = dir.filePath("update");
        source.settings  = dir.filePath("settings.ini");
        updater = std::make_unique<SilentUpdater>(source, &window).release();
        window.show();
    }

    /// Checks, and waits until nothing is under way: every step ends with a status line.
    void check(bool asked, const std::function<bool()>& done)
    {
        QSignalSpy status(updater, &Updater::status);
        updater->check(asked);
        while (!done() && status.wait(TIMEOUT_MS))
        {
        }
        EXPECT_TRUE(done());
    }
};
}  // namespace

TEST(Release, Parse_InstallerAmongTheFiles_IsFound)
{
    const auto release = Release::parse(
        releaseJson("v1.10.0", "LG-Flow-1.10.0-setup.exe", PREFIX + "a.exe", "abc"), PREFIX);
    ASSERT_TRUE(release);
    EXPECT_EQ(release->version, QVersionNumber(1, 10, 0));
    EXPECT_GT(release->version, QVersionNumber(1, 9, 9));
    EXPECT_EQ(release->size, 3);
    EXPECT_EQ(release->file, "LG-Flow-1.10.0-setup.exe");
}

TEST(Release, Parse_NothingToInstall_IsEmpty)
{
    const QString file = "LG-Flow-1.0.0-setup.exe", url = PREFIX + file;
    EXPECT_FALSE(Release::parse("not json", PREFIX));
    EXPECT_FALSE(Release::parse(releaseJson("v1.0.0", file, url, "a", "\"draft\":true,"), PREFIX));
    EXPECT_FALSE(
        Release::parse(releaseJson("v1.0.0", file, url, "a", "\"prerelease\":true,"), PREFIX));
    EXPECT_FALSE(Release::parse(releaseJson("nightly", file, url, "a"), PREFIX));
    EXPECT_FALSE(Release::parse(releaseJson("v1.0.0", "../" + file, url, "a"), PREFIX));
    EXPECT_FALSE(Release::parse(releaseJson("v1.0.0", file, "https://other.test/a", "a"), PREFIX));
    QByteArray unsummed = releaseJson("v1.0.0", file, url, "a");
    unsummed.replace("sha256:", "");
    EXPECT_FALSE(Release::parse(unsummed, PREFIX));
}

TEST(Updater, Check_UpdateOnClose_KeepsAVerifiedInstaller)
{
    Setting s;
    s.updater->choice = Updater::Choice::ON_CLOSE;
    s.check(false, [&] { return !s.updater->installOnExit().isEmpty(); });
    EXPECT_TRUE(s.window.isVisible());
    EXPECT_FALSE(s.updater->reopens());

    // Changed on disk after the download: must not be run.
    QFile file(s.updater->installOnExit());
    ASSERT_TRUE(file.open(QIODevice::ReadWrite));
    file.write("y");
    file.close();
    EXPECT_TRUE(s.updater->installOnExit().isEmpty());
}

TEST(Updater, Check_UpdateNow_ClosesTheWindow)
{
    Setting s;
    s.updater->choice = Updater::Choice::NOW;
    s.window.mayClose = false;  // unsaved changes kept
    s.check(true, [&] { return !s.updater->installOnExit().isEmpty(); });
    EXPECT_TRUE(s.window.isVisible());
    EXPECT_FALSE(s.updater->reopens());

    s.window.mayClose = true;
    s.updater->check(true);  // already downloaded
    EXPECT_FALSE(s.window.isVisible());
    EXPECT_TRUE(s.updater->reopens());
    EXPECT_FALSE(s.updater->installOnExit().isEmpty());
}

TEST(Updater, Check_DamagedDownload_IsDeleted)
{
    Setting s;
    s.server.pages["/get/LG-Flow-9.1.0-setup.exe"][5] = 'y';
    s.updater->choice = Updater::Choice::ON_CLOSE;
    s.check(false, [&] { return !s.updater->told.isEmpty(); });
    EXPECT_TRUE(s.updater->installOnExit().isEmpty());
    EXPECT_FALSE(QFile::exists(s.dir.filePath("update/LG-Flow-9.1.0-setup.exe")));
}

TEST(Updater, Check_SkippedVersion_IsOnlyOfferedWhenAsked)
{
    Setting s;
    s.updater->choice = Updater::Choice::SKIP;
    s.check(false, [&] { return s.updater->asked == 1; });
    QSignalSpy status(s.updater, &Updater::status);
    s.updater->check(false);
    ASSERT_TRUE(status.wait(TIMEOUT_MS));
    EXPECT_EQ(s.updater->asked, 1);
    s.check(true, [&] { return s.updater->asked == 2; });
}

TEST(Updater, Check_NoNewerVersion_TellsOnlyWhenAsked)
{
    Setting s(Updater::Copy::INSTALLED, "v9.0.0");
    QSignalSpy status(s.updater, &Updater::status);
    s.updater->check(false);
    ASSERT_TRUE(status.wait(TIMEOUT_MS));
    EXPECT_TRUE(s.updater->told.isEmpty());
    s.check(true, [&] { return s.updater->told.size() == 1; });
    s.server.pages.clear();
    s.check(true, [&] { return s.updater->told.size() == 2; });
    EXPECT_EQ(s.updater->asked, 0);
}

TEST(Updater, Check_UnpackedCopy_IsSentToThePage)
{
    Setting s(Updater::Copy::UNPACKED);
    s.check(false, [&] { return s.updater->pages == 1; });
    EXPECT_EQ(s.updater->asked, 0);
    EXPECT_TRUE(s.updater->automatic());
    s.updater->setAutomatic(false);
    EXPECT_FALSE(s.updater->automatic());
}
