#pragma once

class DialTheme final : public juce::LookAndFeel_V4 {
public:
    const juce::Colour background{0xff191919}, panel{0xff202020}, field{0xff262626},
                       border{0xff454545}, ink{0xffe3e3e3}, muted{0xffb5b5b5};
    juce::Colour accent{0xffcf9ace};

    DialTheme() {
        DWORD value=0, bytes=sizeof(value);
        if(RegGetValueW(HKEY_CURRENT_USER,L"Software\\Microsoft\\Windows\\DWM",L"AccentColor",
                        RRF_RT_REG_DWORD,nullptr,&value,&bytes)==ERROR_SUCCESS) {
            auto system=juce::Colour::fromRGB(BYTE(value),BYTE(value>>8),BYTE(value>>16));
            accent=system.interpolatedWith(juce::Colours::white,.44f);
        }
        setDefaultSansSerifTypefaceName("Segoe UI");
        setColour(juce::Label::textColourId,ink);
        setColour(juce::TooltipWindow::backgroundColourId,juce::Colour(0xfff5f1f7));
        setColour(juce::TooltipWindow::textColourId,juce::Colour(0xff201d25));
        setColour(juce::TooltipWindow::outlineColourId,accent);
        setColour(juce::ComboBox::textColourId,ink);
        setColour(juce::ComboBox::backgroundColourId,field);
        // JUCE uses this colour to decide whether the native popup needs an alpha channel.
        setColour(juce::PopupMenu::backgroundColourId,juce::Colours::transparentBlack);
        setColour(juce::PopupMenu::textColourId,ink);
        setColour(juce::PopupMenu::highlightedBackgroundColourId,field.interpolatedWith(accent,.18f));
        setColour(juce::PopupMenu::highlightedTextColourId,ink);
        setColour(juce::TextEditor::backgroundColourId,field);
        setColour(juce::TextEditor::highlightColourId,accent.withAlpha(.45f));
        setColour(juce::Slider::textBoxTextColourId,ink);
        setColour(juce::Slider::textBoxOutlineColourId,juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId,juce::Colours::transparentBlack);
    }
    juce::TextLayout tooltipLayout(const juce::String& text,float width) const {
        juce::AttributedString paragraph;
        paragraph.setWordWrap(juce::AttributedString::WordWrap::byWord);
        paragraph.setLineSpacing(2.f);
        paragraph.append(text,juce::FontOptions("Segoe UI",17.f,juce::Font::plain),findColour(juce::TooltipWindow::textColourId));
        juce::TextLayout layout;
        layout.createLayout(paragraph,width);
        return layout;
    }
    juce::Rectangle<int> getTooltipBounds(const juce::String& text,juce::Point<int> pointer,juce::Rectangle<int> area) override {
        const auto maxWidth=juce::jmin(350,area.getWidth());
        const auto contentWidth=juce::jmax(1,maxWidth-28);
        auto layout=tooltipLayout(text,float(contentWidth));
        const int width=juce::jmin(maxWidth,juce::roundToInt(std::ceil(layout.getWidth()))+28);
        const int height=juce::roundToInt(std::ceil(layout.getHeight()))+22;
        const int below=pointer.y+22;
        const int y=below+height<=area.getBottom() ? below : pointer.y-height-16;
        return juce::Rectangle<int>(pointer.x+12,y,width,height).constrainedWithin(area.reduced(3));
    }
    void drawTooltip(juce::Graphics& g,const juce::String& text,int width,int height) override {
        auto card=juce::Rectangle<float>(0,0,float(width),float(height)).reduced(.5f);
        g.setColour(findColour(juce::TooltipWindow::backgroundColourId));g.fillRoundedRectangle(card,7.f);
        g.setColour(findColour(juce::TooltipWindow::outlineColourId));g.drawRoundedRectangle(card,7.f,1.f);
        auto content=juce::Rectangle<float>(14.f,11.f,float(width-28),float(height-22));
        tooltipLayout(text,content.getWidth()).draw(g,content);
    }
    static constexpr int rowHeight=32;
    juce::Font getPopupMenuFont() override { return juce::FontOptions(14.f); }
    int getPopupMenuBorderSize() override { return 5; }
    void drawPopupMenuBackground(juce::Graphics& g,int w,int h) override {
        auto bounds=juce::Rectangle<float>(0,0,float(w),float(h)).reduced(.5f);
        if(!juce::Desktop::canUseSemiTransparentWindows()) {
            g.fillAll(panel);
            g.setColour(border); g.drawRect(0,0,w,h);
            return;
        }
        g.setColour(panel); g.fillRoundedRectangle(bounds,7.f);
        g.setColour(border); g.drawRoundedRectangle(bounds,7.f,1.f);
    }
    void getIdealPopupMenuItemSize(const juce::String& text,bool separator,int,int& w,int& h) override {
        h=separator ? 9 : rowHeight;
        w=juce::GlyphArrangement::getStringWidthInt(getPopupMenuFont(),text)+46;
    }
    void getIdealPopupMenuSectionHeaderSizeWithOptions(const juce::String& text,int,int& w,int& h,
                                                       const juce::PopupMenu::Options&) override {
        w=juce::GlyphArrangement::getStringWidthInt(juce::FontOptions(12.5f),text)+20;
        h=25;
    }
    void drawPopupMenuSectionHeader(juce::Graphics& g,const juce::Rectangle<int>& area,const juce::String& name) override {
        g.setColour(muted); g.setFont(juce::FontOptions(12.5f));
        g.drawText(name,area.reduced(9,0),juce::Justification::centredLeft,true);
    }
    void drawPopupMenuItem(juce::Graphics& g,const juce::Rectangle<int>& area,bool separator,bool active,
                           bool hover,bool checked,bool sub,const juce::String& text,const juce::String& shortcut,
                           const juce::Drawable* icon,const juce::Colour* custom) override {
        if(sub || icon || !shortcut.isEmpty()) {
            LookAndFeel_V4::drawPopupMenuItem(g,area,separator,active,hover,checked,sub,text,shortcut,icon,custom);
            return;
        }
        auto row=area.reduced(1,1);
        if(separator) {
            g.setColour(border); g.drawHorizontalLine(row.getCentreY(),float(row.getX()+8),float(row.getRight()-8));
            return;
        }
        if(active && (hover || checked)) {
            g.setColour(field.interpolatedWith(accent,hover ? .19f : .09f));
            g.fillRoundedRectangle(row.toFloat(),4.f);
        }
        auto content=row.reduced(8,0);
        auto mark=content.removeFromRight(19).toFloat().getCentre();
        if(checked) {
            juce::Path check; check.startNewSubPath(mark.x-5,mark.y); check.lineTo(mark.x-1.5f,mark.y+3.5f);
            check.lineTo(mark.x+5.5f,mark.y-4); g.setColour(accent); g.strokePath(check,juce::PathStrokeType(1.7f));
        }
        g.setColour(active ? ink : muted.withAlpha(.54f)); g.setFont(getPopupMenuFont());
        g.drawText(text,content,juce::Justification::centredLeft,true);
    }
    juce::PopupMenu::Options getOptionsForComboBoxPopupMenu(juce::ComboBox& box,juce::Label& label) override {
        return LookAndFeel_V4::getOptionsForComboBoxPopupMenu(box,label)
            .withItemThatMustBeVisible(0).withStandardItemHeight(rowHeight).withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::downwards);
    }
    void controlFrame(juce::Graphics& g,juce::Rectangle<float> bounds,bool hover,bool down,bool focus) {
        auto r=bounds.reduced(.5f);
        g.setColour(down ? field.interpolatedWith(accent,.12f) : hover ? field.brighter(.12f) : field);
        g.fillRoundedRectangle(r,6.f);
        g.setColour(focus ? accent : hover ? border.brighter(.2f) : border);
        g.drawRoundedRectangle(r,6.f,1.f);
    }
    void drawButtonBackground(juce::Graphics& g,juce::Button& b,const juce::Colour&,bool hover,bool down) override {
        auto r=b.getLocalBounds().toFloat();
        if(b.getComponentID()=="resetTiming" && !hover && !down && !b.hasKeyboardFocus(false)) return;
        controlFrame(g,r,hover,down,b.hasKeyboardFocus(false));
    }
    void drawButtonText(juce::Graphics& g,juce::TextButton& b,bool hover,bool down) override {
        if(b.getComponentID()!="presetActions") { LookAndFeel_V4::drawButtonText(g,b,hover,down); return; }
        auto c=b.getLocalBounds().toFloat().getCentre();
        g.setColour(ink);
        for(int i=-1;i<=1;++i) g.fillEllipse(c.x+i*5.f-1.5f,c.y-1.5f,3.f,3.f);
    }
    void drawComboBox(juce::Graphics& g,int w,int h,bool down,int,int,int,int,juce::ComboBox& box) override {
        controlFrame(g,box.getLocalBounds().toFloat(),box.isMouseOver(true),down,box.hasKeyboardFocus(true));
        float x=w-17.f,y=h*.5f;
        juce::Path arrow;arrow.startNewSubPath(x-3.5f,y-1.5f);arrow.lineTo(x,y+2);arrow.lineTo(x+3.5f,y-1.5f);
        g.setColour(muted);g.strokePath(arrow,juce::PathStrokeType(1.4f));
    }
    void drawComboBoxTextWhenNothingSelected(juce::Graphics& g,juce::ComboBox& box,juce::Label& label) override {
        g.setColour(muted);g.setFont(label.getFont());
        g.drawFittedText(box.getTextWhenNothingSelected(),label.getBounds(),juce::Justification::centredLeft,1);
    }
    void positionComboBoxText(juce::ComboBox& box,juce::Label& label) override {
        label.setBounds(10,0,box.getWidth()-35,box.getHeight());
        label.setFont(juce::FontOptions(14.f));label.setBorderSize({});
    }
    void drawToggleButton(juce::Graphics& g,juce::ToggleButton& b,bool hover,bool down) override {
        const bool on=b.getToggleState();
        auto bounds=b.getLocalBounds();
        if(hover || b.hasKeyboardFocus(false)) {
            auto r=bounds.toFloat().reduced(.5f);
            g.setColour(field); g.fillRoundedRectangle(r,5.f);
            if(b.hasKeyboardFocus(false)) { g.setColour(accent); g.drawRoundedRectangle(r,5.f,1.f); }
        }
        auto content=bounds.reduced(9,0);
        auto track=content.removeFromRight(30).withSizeKeepingCentre(30,16).toFloat().reduced(.5f);
        g.setColour(on ? accent : field); g.fillRoundedRectangle(track,8);
        g.setColour(on ? accent : muted.withAlpha(.65f)); g.drawRoundedRectangle(track,8,1);
        const auto size=down ? 9.f : 10.f;
        const float cx=on ? track.getRight()-7.5f : track.getX()+7.5f;
        g.setColour(on ? accent.contrasting() : muted);
        g.fillEllipse(cx-size/2,track.getCentreY()-size/2,size,size);
        g.setColour(ink); g.setFont(juce::FontOptions(14.f));
        g.drawText(b.getButtonText(),content.withTrimmedRight(8),juce::Justification::centredLeft,true);
    }
    juce::Label* createSliderTextBox(juce::Slider& slider) override {
        auto* value=juce::LookAndFeel_V4::createSliderTextBox(slider);
        value->setJustificationType(juce::Justification::centred);
        value->setFont(juce::FontOptions(slider.getComponentID()=="primary" ? 21.f : 16.f));
        return value;
    }
    void drawRotarySlider(juce::Graphics& g,int x,int y,int w,int h,float pos,float start,float end,juce::Slider& s) override {
        bool large=s.getComponentID()=="primary";
        auto c=juce::Point<float>(x+w*.5f,y+h*.5f);
        float radius=std::min({w*.5f-3,h*.5f-3,large?57.f:36.f});
        if(radius<4) return;
        float angle=start+pos*(end-start);
        auto point=[&](float a,float r){return c.getPointOnCircumference(r,a);};
        for(int i=0;i<=20;++i){
            float a=start+(end-start)*i/20.f;
            g.setColour(i%5==0? muted.withAlpha(.72f):border);
            g.drawLine({point(a,radius-1),point(a,radius-(i%5==0?5.f:3.f))},1);
        }
        const float rr=radius-8.f;
        auto arc=[&](float to,juce::Colour colour){
            juce::Path p;p.addCentredArc(c.x,c.y,rr,rr,0,start,to,true);
            g.setColour(colour);g.strokePath(p,juce::PathStrokeType(large?4.f:3.f,juce::PathStrokeType::curved,juce::PathStrokeType::rounded));
        };
        arc(end,border);if(pos>0)arc(angle,accent);
        auto face=juce::Rectangle<float>(2*(rr-5),2*(rr-5)).withCentre(c);
        g.setColour(background);g.fillEllipse(face.translated(0,1.5f).expanded(1));
        g.setColour(juce::Colour(0xff303030));
        g.fillEllipse(face);
        g.setColour(s.hasKeyboardFocus(false)?accent:border.brighter(.12f));g.drawEllipse(face,1);
        g.setColour(accent);g.drawLine({point(angle,rr-9),point(angle,rr-(large?21.f:15.f))},large?3.f:2.f);
    }
};
