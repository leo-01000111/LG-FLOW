#pragma once

#include <QAbstractButton>
#include <QByteArray>

class QMainWindow;

/** @brief Minimise, maximise or close button drawn inside the title bar. */
class WindowButton : public QAbstractButton
{
    Q_OBJECT

public:
    enum class Kind
    {
        MINIMIZE,
        MAXIMIZE,
        CLOSE
    };

    explicit WindowButton(Kind kind, QWidget* parent = nullptr);

    /** @brief Hover state from the system, which keeps the mouse for snap layouts. */
    void setNativeHover(bool on);

    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    Kind m_kind;
    bool m_hover{false};
};

/**
 * @brief Lets a widget of the window replace the Windows title bar.
 *
 * The window keeps the system styles, so that shadow, rounded corners, snap
 * layouts, edge resizing and the system menu work as for any other window; only
 * the area the system would draw is given to the client. Elsewhere the
 * class does nothing and the window manager draws its own title bar.
 */
class WindowFrame
{
public:
    /** @brief True where the title bar is integrated (Windows). */
    [[nodiscard]] static bool isIntegrated();

    /**
     * @brief Prepares the window; call before it is shown.
     * @param window   Window to change.
     * @param bar      Widget that moves the window where it has no control.
     * @param maximize Its maximise button; null where the title bar is not integrated.
     */
    void attach(QMainWindow& window, QWidget& bar, WindowButton* maximize);

    /** @brief Applies the system styles to the native window; call when it is shown. */
    void refresh();

    /**
     * @brief Maximises or restores through the system.
     *
     * Qt only resizes a frameless window to the screen, which leaves dragging
     * it off the top edge and the snap keys without effect.
     */
    void setMaximized(bool on);

    /** @brief Position, size and maximised state, to be stored between sessions. */
    [[nodiscard]] QByteArray saveState() const;

    /** @brief Applies a stored state; call before the window is shown. */
    void restoreState(const QByteArray& state);

    /** @brief To be called from QWidget::nativeEvent(). @return True if handled. */
    [[nodiscard]] bool handle(const QByteArray& eventType, void* message, qintptr* result);

private:
    /// Where a point of the window lies for the system (an HT... value), or 0.
    [[nodiscard]] int hitTest(const QPoint& clientPixel) const;

    QMainWindow*  m_window{nullptr};
    QWidget*      m_bar{nullptr};
    WindowButton* m_maximize{nullptr};
};
