#pragma once

#include "core/Release.hpp"

#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>

#include <memory>
#include <optional>

class QSettings;
class QWidget;

/**
 * @brief Looks for a newer version on GitHub, downloads it and keeps it until the app closes.
 *
 * The installer replaces the program's files, so it may only start once the app has ended:
 * main() asks for it with installOnExit().
 */
class Updater : public QObject
{
    Q_OBJECT

public:
    /** @brief How this copy of the app was installed. */
    enum class Copy
    {
        INSTALLED,  ///< By the installer, which can replace it.
        UNPACKED,   ///< From the zip.
        BUILT       ///< From source.
    };

    /** @brief Where updates come from and what they replace. */
    struct Source
    {
        QUrl           latest;     ///< Description of the newest release.
        QString        downloads;  ///< Address every download has to start with.
        QVersionNumber current;    ///< Version of this app.
        Copy           copy{Copy::BUILT};
        QString        folder;     ///< Where the installer is kept.
        QString        settings;   ///< Settings file; empty for the app's own.

        /** @brief The project's releases, and the running app. */
        [[nodiscard]] static Source github();
    };

    enum class Choice
    {
        NOW,
        ON_CLOSE,
        LATER,
        SKIP  ///< Do not offer this version again by itself.
    };

    /** @param window Parent of the dialogs, closed for "update now". */
    Updater(Source source, QWidget* window);

    /** @brief The daily check, if it is wanted and due; a copy built from source has none. */
    void checkIfDue();

    /**
     * @brief Looks for a newer version.
     * @param asked By the user: then the result is always shown, also "nothing new".
     */
    void check(bool asked);

    [[nodiscard]] bool automatic() const;
    void setAutomatic(bool on);

    /** @brief The installer to start when the app has ended, checked again; empty if none. */
    [[nodiscard]] QString installOnExit() const;

    /** @brief True if the app has to come back after the update. */
    [[nodiscard]] bool reopens() const { return m_reopen; }

    /**
     * @brief True if this copy of the app also runs in another process, whose files must not
     *        be replaced. Notes this process on the first call. Windows only, otherwise false.
     */
    static bool runsTwice();

signals:
    /** @brief A line for the status bar; empty removes it. */
    void status(const QString& text);

protected:
    /** @brief Asks what to do with a new version. Virtual so that tests can answer. */
    virtual Choice ask(const Release& release);
    /** @brief Offers the release page to a copy that cannot replace itself. */
    virtual void offerPage(const Release& release);
    virtual void tell(const QString& text);

private:
    void offer(const Release& release, bool asked);
    void download(const Release& release, bool now);
    void downloaded(bool now);
    [[nodiscard]] QString path(const Release& release) const;
    [[nodiscard]] std::unique_ptr<QSettings> settings() const;

    Source                 m_source;
    QPointer<QWidget>      m_window;
    QNetworkAccessManager  m_network;
    bool                   m_busy{false};
    bool                   m_reopen{false};
    std::optional<Release> m_ready;  ///< Downloaded and waiting for the app to close.
};
