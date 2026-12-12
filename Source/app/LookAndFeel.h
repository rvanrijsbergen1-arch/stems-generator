#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace HmbColours
{
inline const juce::Colour background { 0xff0d0a18 };   // window
inline const juce::Colour deep       { 0xff0a0814 };   // piano roll
inline const juce::Colour panel      { 0xff100c1f };   // side columns
inline const juce::Colour bar        { 0xff120e22 };   // top bar, transport, layer strip
inline const juce::Colour panelLight { 0xff181331 };   // fields, buttons
inline const juce::Colour border     { 0xff2e2650 };
inline const juce::Colour line       { 0xff241d3d };
inline const juce::Colour accent     { 0xffa020f0 };   // brand purple
inline const juce::Colour accentHi   { 0xffb23cff };
inline const juce::Colour accent2    { 0xff3d8bff };   // brand blue
inline const juce::Colour gold       { 0xffffd23f };   // brand yellow
inline const juce::Colour text       { 0xfff3f0fa };
inline const juce::Colour textSoft   { 0xffcfc6ea };
inline const juce::Colour textDim    { 0xff8f84b3 };
inline const juce::Colour lilac      { 0xffc9a6ff };
} // namespace HmbColours

/** Ephoric look: deep purple surfaces, rounded fields with a thin border, pill buttons, arc knobs. Buttons can be
    styled with component properties: "primary" (purple gradient, bold), "ghost" (outline), "pill" (fully rounded),
    "accentOutline" (purple outline), "flat" combo boxes (no box, for tiles), "layerToggle" toggles (coloured dot +
    name, property "dot" = colour), "lockIcon" text buttons (padlock). */
class HmbLookAndFeel : public juce::LookAndFeel_V4
{
public:
    HmbLookAndFeel()
    {
        using namespace HmbColours;
       #if JUCE_WINDOWS
        setDefaultSansSerifTypefaceName ("Segoe UI");
       #elif JUCE_MAC
        setDefaultSansSerifTypefaceName ("Helvetica Neue");
       #endif
        setColour (juce::ResizableWindow::backgroundColourId, background);
        setColour (juce::ComboBox::backgroundColourId, panelLight);
        setColour (juce::ComboBox::outlineColourId, border);
        setColour (juce::ComboBox::textColourId, text);
        setColour (juce::ComboBox::arrowColourId, textDim);
        setColour (juce::PopupMenu::backgroundColourId, juce::Colour (0xff1a1430));
        setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.55f));
        setColour (juce::PopupMenu::textColourId, text);
        setColour (juce::PopupMenu::headerTextColourId, textDim);
        setColour (juce::TextButton::buttonColourId, panelLight);
        setColour (juce::TextButton::buttonOnColourId, accent);
        setColour (juce::TextButton::textColourOffId, textSoft);
        setColour (juce::TextButton::textColourOnId, juce::Colours::white);
        setColour (juce::ToggleButton::textColourId, textSoft);
        setColour (juce::ToggleButton::tickColourId, accentHi);
        setColour (juce::ToggleButton::tickDisabledColourId, textDim);
        setColour (juce::Slider::textBoxTextColourId, text);
        setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::Slider::textBoxHighlightColourId, accent.withAlpha (0.4f));
        setColour (juce::Slider::rotarySliderFillColourId, accent);
        setColour (juce::Slider::trackColourId, accent);
        setColour (juce::Label::textColourId, text);
        setColour (juce::TextEditor::backgroundColourId, panelLight);
        setColour (juce::TextEditor::outlineColourId, border);
        setColour (juce::TextEditor::focusedOutlineColourId, accent);
        setColour (juce::TextEditor::textColourId, text);
        setColour (juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::ScrollBar::thumbColourId, border.brighter (0.2f));
        setColour (juce::ProgressBar::foregroundColourId, accent);
        setColour (juce::ProgressBar::backgroundColourId, panelLight);
        setColour (juce::TooltipWindow::backgroundColourId, juce::Colour (0xff1a1430));
        setColour (juce::TooltipWindow::textColourId, text);
        setColour (juce::TooltipWindow::outlineColourId, border);
        setColour (juce::CaretComponent::caretColourId, accentHi);
    }

    static juce::Font uiFont (float size, bool bold = false)
    {
        return juce::Font (juce::FontOptions (size, bold ? juce::Font::bold : juce::Font::plain));
    }

    // ---- knobs: thick arc with the value in the middle (the value text box is hidden)
    void drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float startAngle, float endAngle,
                           juce::Slider& s) override
    {
        auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
        const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) / 2.0f - 3.0f;
        const auto centre = bounds.getCentre();
        const float angle = startAngle + pos * (endAngle - startAngle);
        const float track = juce::jmax (4.0f, radius * 0.17f);
        const auto colour = s.findColour (juce::Slider::rotarySliderFillColourId);

        juce::Path bg, val;
        bg.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, endAngle, true);
        val.addCentredArc (centre.x, centre.y, radius, radius, 0.0f, startAngle, angle, true);
        g.setColour (juce::Colour (0xff2a2347));
        g.strokePath (bg, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        if (s.isMouseOverOrDragging()) { g.setColour (colour.withAlpha (0.25f)); g.strokePath (val, juce::PathStrokeType (track + 5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); }
        g.setColour (colour);
        g.strokePath (val, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (HmbColours::text);
        g.setFont (uiFont (radius * 0.52f, true));
        g.drawText (juce::String (juce::roundToInt (s.getValue())), bounds, juce::Justification::centred);
    }

    void drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour& bg, bool over, bool down) override
    {
        using namespace HmbColours;
        auto r = b.getLocalBounds().toFloat().reduced (0.5f);
        const auto& props = b.getProperties();
        const bool pill = (bool) props.getWithDefault ("pill", false);
        const float radius = pill ? r.getHeight() * 0.5f : juce::jmin (8.0f, r.getHeight() * 0.3f);
        const bool on = b.getToggleState();
        if ((bool) props.getWithDefault ("primary", false))
        {
            auto c1 = accentHi, c2 = juce::Colour (0xff7a2be0);
            if (over) { c1 = c1.brighter (0.1f); c2 = c2.brighter (0.1f); }
            if (down) { c1 = c1.darker (0.15f); c2 = c2.darker (0.15f); }
            if (! b.isEnabled()) { c1 = c1.withMultipliedAlpha (0.45f); c2 = c2.withMultipliedAlpha (0.45f); }
            g.setColour (accent.withAlpha (0.28f));
            g.fillRoundedRectangle (r.translated (0, 4.0f).reduced (6.0f, 2.0f), radius);
            g.setGradientFill (juce::ColourGradient (c1, r.getX(), r.getY(), c2, r.getRight(), r.getBottom(), false));
            g.fillRoundedRectangle (r, radius);
            return;
        }
        if ((bool) props.getWithDefault ("lockIcon", false))
        {
            if (over) { g.setColour (panelLight.brighter (0.08f)); g.fillRoundedRectangle (r, radius); }
            drawPadlock (g, r.withSizeKeepingCentre (12.0f, 14.0f), on ? gold : (over ? textSoft : textDim), on);
            return;
        }
        juce::Colour fill = on ? b.findColour (juce::TextButton::buttonOnColourId) : bg;
        juce::Colour outline = on ? fill : border;
        if ((bool) props.getWithDefault ("ghost", false) && ! on) fill = juce::Colours::transparentBlack;
        if ((bool) props.getWithDefault ("accentOutline", false) && ! on) outline = juce::Colour (0xff4b2e8f);
        if (over && ! on) { fill = fill.isTransparent() ? panelLight : fill.brighter (0.07f); outline = outline.brighter (0.25f); }
        if (down) fill = fill.brighter (0.12f);
        if (! b.isEnabled()) { fill = fill.withMultipliedAlpha (0.5f); outline = outline.withMultipliedAlpha (0.5f); }
        g.setColour (fill);
        g.fillRoundedRectangle (r, radius);
        g.setColour (outline);
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    static void drawPadlock (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool closed)
    {
        const float w = r.getWidth(), h = r.getHeight();
        auto body = juce::Rectangle<float> (r.getX(), r.getY() + h * 0.45f, w, h * 0.55f);
        juce::Path shackle;
        const float sx = r.getX() + w * 0.2f, sw = w * 0.6f, top = r.getY();
        shackle.startNewSubPath (sx, body.getY());
        shackle.lineTo (sx, top + sw * 0.5f);
        shackle.addArc (sx, top, sw, sw, -juce::MathConstants<float>::halfPi, juce::MathConstants<float>::halfPi, false);
        shackle.lineTo (sx + sw, closed ? body.getY() : body.getY() - h * 0.18f);
        g.setColour (c);
        g.strokePath (shackle, juce::PathStrokeType (1.6f));
        g.fillRoundedRectangle (body, 1.8f);
    }

    juce::Font getTextButtonFont (juce::TextButton& b, int buttonHeight) override
    {
        if ((bool) b.getProperties().getWithDefault ("primary", false))
            return uiFont (juce::jmin (16.0f, (float) buttonHeight * 0.36f), true).withExtraKerningFactor (0.12f);
        const float size = (float) b.getProperties().getWithDefault ("fontSize", juce::jmin (12.5f, (float) buttonHeight * 0.48f));
        return uiFont (size, true);
    }

    void drawButtonText (juce::Graphics& g, juce::TextButton& b, bool over, bool down) override
    {
        if ((bool) b.getProperties().getWithDefault ("lockIcon", false)) return;
        LookAndFeel_V4::drawButtonText (g, b, over, down);
    }

    // ---- layer on/off: coloured dot + name
    void drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool over, bool down) override
    {
        if (! (bool) b.getProperties().getWithDefault ("layerToggle", false)) { LookAndFeel_V4::drawToggleButton (g, b, over, down); return; }
        const auto dot = juce::Colour ((juce::uint32) (juce::int64) b.getProperties().getWithDefault ("dot", (juce::int64) 0xffffffff));
        const float cy = (float) b.getHeight() * 0.5f;
        juce::Rectangle<float> d (2.0f, cy - 5.0f, 10.0f, 10.0f);
        if (b.getToggleState())
        {
            g.setColour (dot.withAlpha (0.35f));
            g.fillEllipse (d.expanded (3.0f));
            g.setColour (dot);
            g.fillEllipse (d);
        }
        else
        {
            g.setColour (HmbColours::textDim.withAlpha (over ? 0.9f : 0.6f));
            g.drawEllipse (d.reduced (0.5f), 1.4f);
        }
        g.setColour (b.getToggleState() ? HmbColours::text : HmbColours::textDim);
        g.setFont (uiFont (12.5f, true));
        g.drawText (b.getButtonText(), 18, 0, b.getWidth() - 18, b.getHeight(), juce::Justification::centredLeft, true);
    }

    void drawTickBox (juce::Graphics& g, juce::Component& c, float x, float y, float w, float h, bool ticked, bool enabled, bool over, bool down) override
    {
        juce::ignoreUnused (c, down);
        auto r = juce::Rectangle<float> (x, y, w, h).reduced (1.0f);
        g.setColour (ticked ? HmbColours::accent : HmbColours::panelLight);
        g.fillRoundedRectangle (r, 3.5f);
        g.setColour (ticked ? HmbColours::accent : (over ? HmbColours::textDim : HmbColours::border));
        g.drawRoundedRectangle (r, 3.5f, 1.0f);
        if (ticked)
        {
            juce::Path tick;
            tick.startNewSubPath (r.getX() + r.getWidth() * 0.24f, r.getCentreY());
            tick.lineTo (r.getX() + r.getWidth() * 0.43f, r.getBottom() - r.getHeight() * 0.27f);
            tick.lineTo (r.getRight() - r.getWidth() * 0.22f, r.getY() + r.getHeight() * 0.27f);
            g.setColour (juce::Colours::white.withAlpha (enabled ? 1.0f : 0.5f));
            g.strokePath (tick, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
    }

    // ---- combo boxes: rounded field, or "flat" (tiles: just the text and a small arrow)
    void drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box) override
    {
        auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (0.5f);
        const bool flat = (bool) box.getProperties().getWithDefault ("flat", false);
        if (! flat)
        {
            g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
            g.fillRoundedRectangle (r, 8.0f);
            g.setColour (box.isMouseOver (true) ? HmbColours::border.brighter (0.3f) : HmbColours::border);
            g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
        }
        juce::Path arrow;
        const float ax = (float) w - (flat ? 7.0f : 14.0f), ay = (float) h * 0.5f;
        arrow.startNewSubPath (ax - 3.5f, ay - 1.75f);
        arrow.lineTo (ax, ay + 1.75f);
        arrow.lineTo (ax + 3.5f, ay - 1.75f);
        g.setColour (box.isMouseOver (true) ? HmbColours::textSoft : HmbColours::textDim);
        g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    juce::Font getComboBoxFont (juce::ComboBox& box) override
    {
        const bool flat = (bool) box.getProperties().getWithDefault ("flat", false);
        return uiFont (flat ? 14.5f : 13.0f, true);
    }

    void positionComboBoxText (juce::ComboBox& box, juce::Label& label) override
    {
        const bool flat = (bool) box.getProperties().getWithDefault ("flat", false);
        label.setBounds (flat ? 0 : 10, 1, box.getWidth() - (flat ? 14 : 28), box.getHeight() - 2);
        label.setFont (getComboBoxFont (box));
    }

    juce::Font getPopupMenuFont() override { return uiFont (14.0f); }

    void drawPopupMenuBackground (juce::Graphics& g, int w, int h) override
    {
        g.fillAll (findColour (juce::PopupMenu::backgroundColourId));
        g.setColour (HmbColours::border);
        g.drawRect (0, 0, w, h, 1);
    }

    // ---- sliders: thin track, round thumb; LinearBar = value tile (BPM), drag to change
    void drawLinearSlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float, float,
                           juce::Slider::SliderStyle style, juce::Slider& s) override
    {
        if (style == juce::Slider::LinearBar)
        {
            const float frac = (float) ((s.getValue() - s.getMinimum()) / juce::jmax (1e-9, s.getMaximum() - s.getMinimum()));
            const auto tile = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (0.5f);
            g.setColour (HmbColours::panelLight.withAlpha (s.isEnabled() ? 1.0f : 0.5f));
            g.fillRoundedRectangle (tile, 8.0f);
            g.setColour (s.isMouseOverOrDragging() && s.isEnabled() ? HmbColours::accent : HmbColours::border.brighter (0.2f));
            g.drawRoundedRectangle (tile, 8.0f, 1.0f);
            g.setColour (HmbColours::accent.withAlpha (s.isEnabled() ? 0.9f : 0.35f));
            g.fillRoundedRectangle ((float) x, (float) (y + h - 3), (float) w * frac, 2.0f, 1.0f);
            return;
        }
        if (style != juce::Slider::LinearHorizontal) { LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, 0, 0, style, s); return; }
        const float cy = (float) y + (float) h * 0.5f;
        const auto c = s.findColour (juce::Slider::trackColourId);
        g.setColour (juce::Colour (0xff2a2347));
        g.fillRoundedRectangle ((float) x, cy - 2.0f, (float) w, 4.0f, 2.0f);
        g.setColour (c);
        g.fillRoundedRectangle ((float) x, cy - 2.0f, pos - (float) x, 4.0f, 2.0f);
        g.setColour (HmbColours::text);
        g.fillEllipse (pos - 7.0f, cy - 7.0f, 14.0f, 14.0f);
        g.setColour (c);
        g.drawEllipse (pos - 7.0f, cy - 7.0f, 14.0f, 14.0f, 2.0f);
    }

    juce::Label* createSliderTextBox (juce::Slider& s) override
    {
        auto* l = LookAndFeel_V4::createSliderTextBox (s);
        l->setFont (uiFont (s.getSliderStyle() == juce::Slider::LinearBar ? 13.5f : 12.0f, true));
        l->setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        l->setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
        if (s.getSliderStyle() == juce::Slider::LinearBar) l->setJustificationType (juce::Justification::centred);
        return l;
    }

    void drawLabel (juce::Graphics& g, juce::Label& label) override
    {
        // slider value boxes never get a box around them (the old white outline)
        if (dynamic_cast<juce::Slider*> (label.getParentComponent()) != nullptr)
            label.setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
        LookAndFeel_V4::drawLabel (g, label);
    }

    void drawScrollbar (juce::Graphics& g, juce::ScrollBar&, int x, int y, int w, int h, bool vertical, int thumbPos, int thumbSize, bool over, bool) override
    {
        auto thumb = vertical ? juce::Rectangle<int> (x + w / 2 - 2, thumbPos, 4, thumbSize) : juce::Rectangle<int> (thumbPos, y + h / 2 - 2, thumbSize, 4);
        g.setColour (HmbColours::border.brighter (over ? 0.4f : 0.15f));
        g.fillRoundedRectangle (thumb.toFloat(), 2.0f);
    }
};
