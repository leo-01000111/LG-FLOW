#pragma once
#include "Colormap.hpp"
#include "RoundedRect.hpp"
#include "TextInput.hpp"
#include "UIColors.hpp"
#include "UILayout.hpp"

#include <SFML/Graphics/Font.hpp>
#include <SFML/Graphics/RenderTarget.hpp>
#include <SFML/Graphics/RenderWindow.hpp>
#include <SFML/Graphics/Text.hpp>
#include <SFML/Graphics/View.hpp>
#include <SFML/Window/Event.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

// ── AnimVar ───────────────────────────────────────────────────────────────────
// Exponential lerp variable — drives smooth hover/selection animations.
struct AnimVar
{
    float value  = 0.f;
    float target = 0.f;

    void update(float dt, float speed = 14.f)
    {
        value += (target - value) * std::min(1.f, speed * dt);
    }
};

// ── Button ────────────────────────────────────────────────────────────────────
struct Button
{
    sf::FloatRect       bounds;
    std::string         label;
    sf::Color           fillBase;
    sf::Color           fillActive;
    bool                enabled     = true;
    bool                selected    = false;

    AnimVar             hoverAnim;   // 0 = rest, 1 = hovered
    bool                hovered     = false;

    void update(float dt) { hoverAnim.update(dt); }

    void onMouseMove(sf::Vector2f pos)
    {
        hovered = enabled && bounds.contains(pos);
        hoverAnim.target = hovered ? 1.f : 0.f;
    }

    bool onMousePress(sf::Vector2f pos) const
    {
        return enabled && bounds.contains(pos);
    }

    void draw(sf::RenderTarget& target, const sf::Font& font) const
    {
        const float lift  = hoverAnim.value * 3.f;
        const float alpha = enabled ? 1.f : 0.5f;

        sf::FloatRect drawBounds{
            {bounds.position.x, bounds.position.y - lift},
            bounds.size};

        // Shadow
        RoundedPanel shadow;
        shadow.bounds       = drawBounds;
        shadow.radius       = UILayout::RadiusBtn;
        shadow.arcPts       = UILayout::ArcPts;
        shadow.fill         = UIColors::Shadow;
        shadow.shadowOffset = UILayout::ShadowOff + hoverAnim.value * 4.f;
        shadow.shadowColor  = UIColors::Shadow;
        shadow.draw(target);

        // Fill — interpolate base → active color on hover
        const auto lerp8 = [&](uint8_t a, uint8_t b) -> uint8_t {
            return static_cast<uint8_t>(a + (b - a) * hoverAnim.value);
        };
        const sf::Color col{
            lerp8(fillBase.r, fillActive.r),
            lerp8(fillBase.g, fillActive.g),
            lerp8(fillBase.b, fillActive.b),
            static_cast<uint8_t>(fillBase.a * alpha)};

        RoundedPanel btn;
        btn.bounds      = drawBounds;
        btn.radius      = UILayout::RadiusBtn;
        btn.arcPts      = UILayout::ArcPts;
        btn.fill        = col;
        if (selected) {
            btn.borderColor = UIColors::Accent;
            btn.borderThick = 1.5f;
        }
        btn.draw(target);

        // Label text — semi-transparent so it tints with button color
        sf::Text t(font, label, 13u);
        t.setFillColor(sf::Color(UIColors::TextPrimary.r,
                                 UIColors::TextPrimary.g,
                                 UIColors::TextPrimary.b, 190));
        const auto tb  = t.getLocalBounds();
        t.setPosition({
            drawBounds.position.x + (drawBounds.size.x - tb.size.x) * 0.5f - tb.position.x,
            drawBounds.position.y + (drawBounds.size.y - tb.size.y) * 0.5f - tb.position.y});
        target.draw(t);
    }
};

// ── SidePanel ─────────────────────────────────────────────────────────────────
// Left-side control panel with case selector, editable parameters, and run/stop button.
class SidePanel
{
public:
    // ── Public types ──────────────────────────────────────────────────────────
    struct CaseParams {
        int    Nx      = 32;
        int    Ny      = 32;
        double Re      = 100.0;
        int    maxIter = 3000;
    };

    // ── Callbacks ─────────────────────────────────────────────────────────────
    std::function<void(int)>         onCaseSelected;
    std::function<void()>            onRunPressed;
    std::function<void()>            onStopPressed;
    std::function<void(DisplayMode)> onModeSelected;

    explicit SidePanel(const sf::Font& font)
        : m_font(font)
    {
        rebuild();
    }

    /**
     * @brief Sets the entries of the scrollable case list.
     * @param names      Display titles (truncated with an ellipsis if too long).
     * @param selectable false shows the entries greyed out and disables Run
     *                   (used for the "no cases found" placeholder).
     */
    void setCases(const std::vector<std::string>& names, bool selectable = true)
    {
        m_caseNames      = names;
        m_caseSelectable = selectable;
        m_caseScroll     = 0.f;
        m_selectedCase   = 0;
        rebuild();
    }

    // Call this after setCases() to supply per-case defaults.
    void setCaseDefaults(std::vector<CaseParams> defaults)
    {
        m_caseDefaults = std::move(defaults);
        if (m_caseSelectable &&
            static_cast<std::size_t>(m_selectedCase) < m_caseDefaults.size())
            applyParams(m_caseDefaults[static_cast<std::size_t>(m_selectedCase)]);
    }

    [[nodiscard]] CaseParams getParams() const
    {
        CaseParams p;
        p.Nx      = m_inputs[0].getInt(32);
        p.Ny      = m_inputs[1].getInt(32);
        p.Re      = m_inputs[2].getDouble(100.0);
        p.maxIter = m_inputs[3].getInt(3000);
        return p;
    }

    void setRunning(bool running) { m_running = running; }

    void update(float dt, sf::Vector2f mousePos)
    {
        for (auto& btn : m_caseBtns) {
            btn.update(dt);
            btn.onMouseMove(toCaseContent(mousePos));
        }
        for (auto& btn : m_modeBtns) {
            btn.update(dt);
            btn.onMouseMove(mousePos);
        }
        m_runBtn.update(dt);
        m_runBtn.onMouseMove(mousePos);

        for (auto& inp : m_inputs) inp.onMouseMove(mousePos);

        m_blinkTimer += dt;
        if (m_blinkTimer > 1.f) m_blinkTimer -= 1.f;
    }

    void handleEvent(const sf::Event& event, const sf::RenderWindow& window)
    {
        if (const auto* mp = event.getIf<sf::Event::MouseButtonPressed>()) {
            const sf::Vector2f pos = window.mapPixelToCoords(mp->position);
            const sf::Vector2f cpos = toCaseContent(pos);
            for (int i = 0; i < static_cast<int>(m_caseBtns.size()); ++i) {
                if (m_caseBtns[static_cast<std::size_t>(i)].onMousePress(cpos)) {
                    m_selectedCase = i;
                    for (auto& b : m_caseBtns) b.selected = false;
                    m_caseBtns[static_cast<std::size_t>(i)].selected = true;
                    if (!m_caseDefaults.empty() &&
                        static_cast<std::size_t>(i) < m_caseDefaults.size())
                        applyParams(m_caseDefaults[static_cast<std::size_t>(i)]);
                    if (onCaseSelected) onCaseSelected(i);
                }
            }
            if (m_runBtn.onMousePress(pos)) {
                if (m_running) { if (onStopPressed) onStopPressed(); }
                else           { if (onRunPressed)  onRunPressed();  }
            }
            const DisplayMode modes[] = {
                DisplayMode::Pressure, DisplayMode::Velocity, DisplayMode::Streamlines};
            for (int i = 0; i < static_cast<int>(m_modeBtns.size()); ++i) {
                if (m_modeBtns[static_cast<std::size_t>(i)].onMousePress(pos)) {
                    m_displayMode = modes[i];
                    for (auto& b : m_modeBtns) b.selected = false;
                    m_modeBtns[static_cast<std::size_t>(i)].selected = true;
                    if (onModeSelected) onModeSelected(m_displayMode);
                }
            }
            // TextInput focus handling — blur all then let the clicked one focus
            bool anyFocused = false;
            for (auto& inp : m_inputs) {
                if (inp.onMousePress(pos)) anyFocused = true;
            }
            // If a different input was clicked, the others are already blurred
            // because onMousePress() sets focused = contains(pos).
            (void)anyFocused;
        }
        if (const auto* mm = event.getIf<sf::Event::MouseMoved>()) {
            const sf::Vector2f pos = window.mapPixelToCoords(mm->position);
            for (auto& btn : m_caseBtns) btn.onMouseMove(toCaseContent(pos));
            for (auto& btn : m_modeBtns) btn.onMouseMove(pos);
            m_runBtn.onMouseMove(pos);
        }
        if (const auto* mw = event.getIf<sf::Event::MouseWheelScrolled>()) {
            const sf::Vector2f pos = window.mapPixelToCoords(mw->position);
            if (m_caseRegion.contains(pos))
                scrollCases(-mw->delta * UILayout::CaseScrollStep);
        }
        if (const auto* te = event.getIf<sf::Event::TextEntered>()) {
            for (auto& inp : m_inputs) inp.handleText(te->unicode);
        }
        if (const auto* kp = event.getIf<sf::Event::KeyPressed>()) {
            for (auto& inp : m_inputs) inp.handleKey(kp->code);
        }
    }

    void draw(sf::RenderTarget& target) const
    {
        // Panel background
        RoundedPanel bg;
        bg.bounds       = {
            {UILayout::SideX, UILayout::SideY},
            {UILayout::SideW, UILayout::SideH}};
        bg.radius       = UILayout::RadiusPanel;
        bg.arcPts       = UILayout::ArcPts;
        bg.fill         = UIColors::Surface;
        bg.borderColor  = UIColors::Border;
        bg.borderThick  = UILayout::BorderThick;
        bg.shadowColor  = UIColors::Shadow;
        bg.shadowOffset = UILayout::ShadowOff;
        bg.draw(target);

        // Title
        sf::Text title(m_font, "LG-Flow", 18u);
        title.setFillColor(UIColors::Accent);
        title.setPosition({UILayout::SideX + UILayout::Pad,
                           UILayout::SideY + UILayout::Pad});
        target.draw(title);

        sf::Text sub(m_font, "CFD Solver", 11u);
        sub.setFillColor(UIColors::TextMuted);
        sub.setPosition({UILayout::SideX + UILayout::Pad,
                         UILayout::SideY + UILayout::Pad + 22.f});
        target.draw(sub);

        // Section label — cases
        sf::Text lbl(m_font, "CASES", 10u);
        lbl.setFillColor(UIColors::TextMuted);
        lbl.setPosition({UILayout::SideX + UILayout::Pad,
                         UILayout::SideY + 66.f});
        target.draw(lbl);

        drawCaseList(target);

        // Section label — params
        sf::Text plbl(m_font, "PARAMS", 10u);
        plbl.setFillColor(UIColors::TextMuted);
        plbl.setPosition({UILayout::SideX + UILayout::Pad, m_paramsLabelY});
        target.draw(plbl);

        // Parameter inputs
        for (const auto& inp : m_inputs)
            inp.draw(target, m_font, m_blinkTimer);

        // Section label — display mode
        sf::Text dlbl(m_font, "DISPLAY", 10u);
        dlbl.setFillColor(UIColors::TextMuted);
        dlbl.setPosition({UILayout::SideX + UILayout::Pad, m_displayLabelY});
        target.draw(dlbl);

        // Display mode buttons
        for (const auto& btn : m_modeBtns)
            btn.draw(target, m_font);

        // Run/Stop button
        Button runDraw = m_runBtn;
        runDraw.label     = m_running ? "Stop" : "Run";
        runDraw.fillBase  = m_running ? sf::Color{80, 40, 40, 255}
                                      : sf::Color{40, 80, 50, 255};
        runDraw.fillActive = m_running ? UIColors::Danger : UIColors::Success;
        runDraw.draw(target, m_font);
    }

private:
    const sf::Font&           m_font;
    std::vector<std::string>  m_caseNames;
    std::vector<std::string>  m_caseLabels;       // truncated to fit a row
    std::vector<Button>       m_caseBtns;         // bounds in unscrolled content space
    sf::FloatRect             m_caseRegion;       // visible list area (panel space)
    float                     m_caseScroll    = 0.f;
    float                     m_caseContentH  = 0.f;
    bool                      m_caseSelectable = true;
    std::vector<Button>       m_modeBtns;
    Button                    m_runBtn;
    std::array<TextInput, 4>  m_inputs;
    std::vector<CaseParams>   m_caseDefaults;
    int                       m_selectedCase  = 0;
    bool                      m_running       = false;
    DisplayMode               m_displayMode   = DisplayMode::Pressure;
    float                     m_displayLabelY = 0.f;
    float                     m_paramsLabelY  = 0.f;
    float                     m_blinkTimer    = 0.f;

    [[nodiscard]] float maxCaseScroll() const
    {
        return std::max(0.f, m_caseContentH - m_caseRegion.size.y);
    }

    void scrollCases(float delta)
    {
        m_caseScroll = std::clamp(m_caseScroll + delta, 0.f, maxCaseScroll());
    }

    // Maps a panel-space mouse position into list content space. Positions outside
    // the visible region map far away so no row reports hover or click.
    [[nodiscard]] sf::Vector2f toCaseContent(sf::Vector2f pos) const
    {
        if (!m_caseRegion.contains(pos))
            return {-1.0e9f, -1.0e9f};
        return {pos.x, pos.y + m_caseScroll};
    }

    // Shortens text with a trailing "..." until it fits maxWidth at the list font size.
    [[nodiscard]] std::string truncateToWidth(const std::string& text, float maxWidth) const
    {
        const auto fits = [&](const std::string& str) {
            sf::Text t(m_font, str, static_cast<unsigned>(UILayout::CaseFontSize));
            return t.getLocalBounds().size.x <= maxWidth;
        };
        if (fits(text)) return text;
        std::string cut = text;
        while (!cut.empty() && !fits(cut + "..."))
            cut.pop_back();
        return cut + "...";
    }

    // Draws the case rows clipped to the list region (a sub-view of the current view,
    // shifted by the scroll offset) and a thin scroll bar when the list overflows.
    void drawCaseList(sf::RenderTarget& target) const
    {
        const sf::View prev = target.getView();
        const sf::FloatRect vp = prev.getViewport();
        const sf::Vector2f  sz = prev.getSize();
        const sf::Vector2f  tl = prev.getCenter() - sz * 0.5f;

        sf::View clip(m_caseRegion);
        clip.setCenter({m_caseRegion.position.x + m_caseRegion.size.x * 0.5f,
                        m_caseRegion.position.y + m_caseRegion.size.y * 0.5f + m_caseScroll});
        clip.setViewport(sf::FloatRect{
            {vp.position.x + (m_caseRegion.position.x - tl.x) / sz.x * vp.size.x,
             vp.position.y + (m_caseRegion.position.y - tl.y) / sz.y * vp.size.y},
            {m_caseRegion.size.x / sz.x * vp.size.x,
             m_caseRegion.size.y / sz.y * vp.size.y}});
        target.setView(clip);

        for (std::size_t i = 0; i < m_caseBtns.size(); ++i) {
            const Button& btn = m_caseBtns[i];
            const float   h   = btn.hoverAnim.value;
            const auto lerp8 = [&](uint8_t a, uint8_t b) -> uint8_t {
                return static_cast<uint8_t>(a + (b - a) * h);
            };
            RoundedPanel row;
            row.bounds = btn.bounds;
            row.radius = UILayout::RadiusBtn;
            row.arcPts = UILayout::ArcPts;
            row.fill   = sf::Color{
                lerp8(btn.fillBase.r, btn.fillActive.r),
                lerp8(btn.fillBase.g, btn.fillActive.g),
                lerp8(btn.fillBase.b, btn.fillActive.b),
                btn.fillBase.a};
            if (btn.selected) {
                row.borderColor = UIColors::Accent;
                row.borderThick = UILayout::BorderThick;
            }
            row.draw(target);

            sf::Text t(m_font, m_caseLabels[i],
                       static_cast<unsigned>(UILayout::CaseFontSize));
            t.setFillColor(sf::Color(UIColors::TextPrimary.r, UIColors::TextPrimary.g,
                                     UIColors::TextPrimary.b, btn.enabled ? 210 : 110));
            const auto tb = t.getLocalBounds();
            t.setPosition({btn.bounds.position.x + UILayout::CaseRowPadX - tb.position.x,
                           btn.bounds.position.y +
                               (btn.bounds.size.y - tb.size.y) * 0.5f - tb.position.y});
            target.draw(t);
        }
        target.setView(prev);

        // Scroll bar
        if (maxCaseScroll() > 0.f) {
            const float trackH = m_caseRegion.size.y;
            const float thumbH = std::max(16.f, trackH * trackH / m_caseContentH);
            const float thumbY = m_caseRegion.position.y +
                (trackH - thumbH) * (m_caseScroll / maxCaseScroll());
            RoundedPanel thumb;
            thumb.bounds = {{m_caseRegion.position.x + m_caseRegion.size.x - UILayout::ScrollBarW,
                             thumbY},
                            {UILayout::ScrollBarW, thumbH}};
            thumb.radius = UILayout::ScrollBarW * 0.5f;
            thumb.arcPts = 4;
            thumb.fill   = UIColors::ScrollThumb;
            thumb.draw(target);
        }
    }

    void applyParams(const CaseParams& p)
    {
        m_inputs[0].setValue(p.Nx);
        m_inputs[1].setValue(p.Ny);
        m_inputs[2].setValue(p.Re);
        m_inputs[3].setValue(p.maxIter);
    }

    void rebuild()
    {
        m_caseBtns.clear();
        m_modeBtns.clear();

        const float bx = UILayout::SideX + UILayout::Pad;
        const float bw = UILayout::SideW - 2.f * UILayout::Pad;
        constexpr float ModeH   = 34.f;
        constexpr float InputH  = 26.f;
        constexpr float InputGap =  5.f;

        // Case list: compact rows inside a fixed-height, scrollable region
        m_caseRegion = {{bx, UILayout::SideY + UILayout::CaseListTop},
                        {bw, UILayout::CaseListH}};
        const float stride = UILayout::CaseRowH + UILayout::CaseRowGap;
        const std::size_t n = m_caseNames.size();
        m_caseContentH = n == 0 ? 0.f : static_cast<float>(n) * stride - UILayout::CaseRowGap;
        const bool  overflow = m_caseContentH > m_caseRegion.size.y;
        const float rowW = overflow
            ? bw - UILayout::ScrollBarW - UILayout::ScrollBarGap : bw;
        m_caseScroll = std::clamp(m_caseScroll, 0.f, maxCaseScroll());

        m_caseLabels.clear();
        for (std::size_t i = 0; i < n; ++i) {
            Button btn;
            btn.bounds     = {{bx, m_caseRegion.position.y + static_cast<float>(i) * stride},
                              {rowW, UILayout::CaseRowH}};
            btn.label      = m_caseNames[i];
            btn.fillBase   = UIColors::SurfaceHigh;
            btn.fillActive = UIColors::AccentDim;
            btn.enabled    = m_caseSelectable;
            btn.selected   = m_caseSelectable && (static_cast<int>(i) == m_selectedCase);
            m_caseBtns.push_back(btn);
            m_caseLabels.push_back(
                truncateToWidth(m_caseNames[i], rowW - 2.f * UILayout::CaseRowPadX));
        }
        float y = m_caseRegion.position.y + m_caseRegion.size.y;

        // PARAMS section
        m_paramsLabelY = y + UILayout::Gap;
        y = m_paramsLabelY + 16.f;

        const char* inputLabels[] = {"Nx", "Ny", "Re", "Max Iter"};
        const bool  inputIntOnly[] = {true, true, false, true};
        for (int i = 0; i < 4; ++i) {
            m_inputs[static_cast<std::size_t>(i)].bounds  = {{bx, y}, {bw, InputH}};
            m_inputs[static_cast<std::size_t>(i)].label   = inputLabels[i];
            m_inputs[static_cast<std::size_t>(i)].intOnly = inputIntOnly[i];
            y += InputH + InputGap;
        }

        // Apply defaults for the selected case if available
        if (m_caseSelectable &&
            static_cast<std::size_t>(m_selectedCase) < m_caseDefaults.size())
            applyParams(m_caseDefaults[static_cast<std::size_t>(m_selectedCase)]);

        // Display mode buttons
        m_displayLabelY = y + UILayout::Gap;
        y = m_displayLabelY + 16.f;
        const char* modeLabels[] = {"Pressure", "Velocity", "Streamlines"};
        const DisplayMode modes[] = {
            DisplayMode::Pressure, DisplayMode::Velocity, DisplayMode::Streamlines};
        for (int i = 0; i < 3; ++i) {
            Button btn;
            btn.bounds     = {{bx, y}, {bw, ModeH}};
            btn.label      = modeLabels[i];
            btn.fillBase   = UIColors::SurfaceHigh;
            btn.fillActive = UIColors::AccentDim;
            btn.selected   = (modes[i] == m_displayMode);
            m_modeBtns.push_back(btn);
            y += ModeH + UILayout::Gap;
        }

        // Run button at bottom
        const float runY = UILayout::SideY + UILayout::SideH
                         - UILayout::BtnH - UILayout::Pad;
        m_runBtn.bounds    = {{bx, runY}, {bw, UILayout::BtnH}};
        m_runBtn.label     = "Run";
        m_runBtn.fillBase  = sf::Color{40, 80, 50, 255};
        m_runBtn.fillActive = UIColors::Success;
        m_runBtn.enabled    = m_caseSelectable;
    }
};
