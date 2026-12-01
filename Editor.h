#include "DialTheme.h"
#include "VoicePresetLibrary.h"

// Editable value fields and combo-box labels are child components in JUCE.
class EditorTooltips final : public juce::Component {
public:
    explicit EditorTooltips(juce::Component& owner) : editor(owner) {
        editor.addChildComponent(*this);
        setAlwaysOnTop(true);
        setOpaque(false);
        setInterceptsMouseClicks(false,false);
    }
    // Use the editor timer for a fresh dwell on every control, even when
    // the previous tip was visible. The native window still handles layout.
    void paint(juce::Graphics& g) override { getLookAndFeel().drawTooltip(g,pending,getWidth(),getHeight()); }
    void updateHover() {
        const auto mouse=juce::Desktop::getInstance().getMainMouseSource();
        const auto point=mouse.getScreenPosition().roundToInt();
        auto* target=editor.getComponentAt(editor.getLocalPoint(nullptr,point));
        juce::String text;
        POINT physical{};
        auto* peer=editor.getPeer();
        if(target && peer && editor.isShowing() && !mouse.isTouch()
           && GetCursorPos(&physical) && GetAncestor(WindowFromPoint(physical),GA_ROOT)==GetAncestor(static_cast<HWND>(peer->getNativeHandle()),GA_ROOT)
           && !juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown()
           && !target->isCurrentlyBlockedByAnotherModalComponent()) {
            for(auto* c=target;c && c!=&editor;c=c->getParentComponent()) {
                if(auto* client=dynamic_cast<juce::TooltipClient*>(c)) text=client->getTooltip();
                if(text.isNotEmpty()) {target=c;break;}
            }
        }
        const auto now=juce::Time::getMillisecondCounter();
        if(text.isEmpty() || hovered.getComponent()!=target || text!=pending) {
            setVisible(false);
            hovered=text.isEmpty()?nullptr:target;
            pending=text;
            entered=now;
        } else if(!isVisible() && now-entered>=1200) {
            setBounds(getLookAndFeel().getTooltipBounds(text,editor.getLocalPoint(nullptr,point),editor.getLocalBounds()));
            setVisible(true);
            toFront(false);
        }
    }
private:
    juce::Component::SafePointer<juce::Component> hovered;
    juce::String pending;
    juce::uint32 entered=0;
    juce::Component& editor;
};

class SoftEditor final : public juce::AudioProcessorEditor,private juce::Timer {
public:
    explicit SoftEditor(SoftProcessor& p):AudioProcessorEditor(p),processor(p) {
        setLookAndFeel(&theme);
        label(title,JucePlugin_Name,23);
        label(versionLabel,"v" JucePlugin_VersionString,15);
        versionLabel.setColour(juce::Label::textColourId,theme.muted);
        label(presetLabel,""); label(modelLabel,"");
        label(softLabel,""); label(strengthLabel,"");
        label(outputLabel,""); label(status,"",12);
        languageSelect.addItem("English",1);
        languageSelect.addItem(juce::String::fromUTF8("Русский"),2);
        languageSelect.setTitle(juce::String::fromUTF8("Language / Язык"));
        languageSelect.setSelectedId(english ? 1 : 2,juce::dontSendNotification);
        languageSelect.onChange=[this] {
            english=languageSelect.getSelectedId()==1;
            applyLanguage();
            const auto file=languageFile();
            if(!file.getParentDirectory().createDirectory() || !file.replaceWithText(english ? "en" : "ru")) {
                languageSelect.setTooltip(tr("Не удалось сохранить выбор языка.","Could not save the language preference."));
            }
        };
        addAndMakeVisible(languageSelect);
        setupLibrary();
        presets.onChange=[this] { choosePreset(); };
        addAndMakeVisible(presets);
        soft.setComponentID("primary");
#if DPDF_LITE
        label(fixedModel,"DPDFNet2 HR · INT8");
#else
        models.addItem("DPDFNet8 HR",1); models.addItem("DPDFNet2 HR",2);
        models.addItem(juce::String::fromUTF8("DPDFNet8 HR · INT8"),3);
        models.addItem(juce::String::fromUTF8("DPDFNet2 HR · INT8"),4);
        addAndMakeVisible(models);
        models.onChange=[this] {
            const int id=models.getSelectedId()-1;
            if(id<0 || id>=4) return;
            auto set=[this](juce::RangedAudioParameter& param,float value) {
                if(param.getValue()==value) return;
                param.setValue(value); changed();
            };
            set(*processor.network,float(id%2));
            set(*processor.int8,id>=2 ? 1.f : 0.f);
        };
#endif
        label(attenuationCaption,"",14);
        label(attenuation,"0,0",14);
        label(attenuationUnit,"",14);
        attenuationCaption.setJustificationType(juce::Justification::centredRight);
        attenuation.setJustificationType(juce::Justification::centredRight);
        slider(soft,*p.softness); slider(strength,*p.strength);
        soft.setTextValueSuffix(" %");
        strength.textFromValueFunction=[](double v) {return juce::String(v,std::abs(v-std::round(v))<.001?0:1)+" %";};
        strength.updateText();
        slider(output,*p.outputGain);
        output.textFromValueFunction=[this](double v) {
            return (v>.049 ? juce::String("+") : juce::String())+juce::String(v,1)+tr(" дБ"," dB");
        };
        output.setDoubleClickReturnValue(true,0.);
        output.updateText();
        addAndMakeVisible(agc); agc.onClick=[this]{processor.autoGain->setValueNotifyingHost(agc.getToggleState()?1.f:0.f); changed();};
        addAndMakeVisible(protect);
        protect.onClick=[this]{processor.protect->setValueNotifyingHost(protect.getToggleState()?1.f:0.f); changed();};
        label(performance,"",15);
        label(routeLabel,"");
        routeSelect.addItem("Cleaned voice",1);
        routeSelect.addItem("Removed sound",2);
        addAndMakeVisible(routeSelect);
        routeSelect.onChange=[this]{processor.route->setValueNotifyingHost(routeSelect.getSelectedId()==2?1.f:0.f); changed();};
        bypass.setButtonText("Bypass"); addAndMakeVisible(bypass);
        bypassAttach=std::make_unique<juce::ButtonParameterAttachment>(*p.bypass,bypass);
        label(peakTime,"",13);label(lateCount,"",13);
        resetTiming.setComponentID("resetTiming");
        resetTiming.setColour(juce::TextButton::textColourOffId,theme.muted);
        addAndMakeVisible(resetTiming);resetTiming.onClick=[this]{processor.monitor.clearRequested=true;};
        for(auto* caption:{&presetLabel,&modelLabel}) {
            caption->setFont(juce::FontOptions(12.5f));
            caption->setColour(juce::Label::textColourId,theme.muted);
        }
        for(auto* caption:{&softLabel,&strengthLabel,&outputLabel})
            caption->setJustificationType(juce::Justification::centred);
        addAndMakeVisible(view); addAndMakeVisible(outputMeter);
        applyLanguage();
        sync(); startTimerHz(25);
    }
    ~SoftEditor() override {processor.spectra.visible=false;
        if(IsWindow(iconWindow)) for(int i=0;i<2;++i) {
            auto type=i==0?ICON_SMALL:ICON_BIG;
            if(icons[i] && SendMessageW(iconWindow,WM_GETICON,type,0)==reinterpret_cast<LRESULT>(icons[i]))
                SendMessageW(iconWindow,WM_SETICON,type,previousIcons[i]);
        }
        setLookAndFeel(nullptr);}
    void paint(juce::Graphics& g) override {
        g.fillAll(theme.background);
        // The header mark uses the same accent as the active control arcs.
        g.setColour(theme.accent);
        const int lengths[]={6,13,22,15,8};
        for(int i=0;i<5;++i) g.fillRoundedRectangle(21.f+4*i,25.f-lengths[i]*.5f,2.5f,float(lengths[i]),1.25f);
        g.setColour(theme.border);g.drawHorizontalLine(50,20.f,getWidth()-20.f);
        auto deck=juce::Rectangle<float>(16,124+formHeight(),float(getWidth()-32),210+OutputMeter::height);
        g.setColour(theme.panel);g.fillRoundedRectangle(deck,12);
        g.setColour(theme.border.withAlpha(.55f));g.drawRoundedRectangle(deck.reduced(.5f),12,1);
        g.drawHorizontalLine(293+formHeight()+OutputMeter::height,28.f,getWidth()-28.f);
        auto panel=juce::Rectangle<float>(16,monitorTop(),float(getWidth()-32),graphHeight+80);
        g.setColour(theme.panel);g.fillRoundedRectangle(panel,12);
        g.setColour(theme.border.withAlpha(.55f));g.drawRoundedRectangle(panel.reduced(.5f),12,1);
        g.drawHorizontalLine(monitorTop()+graphHeight+42,28.f,getWidth()-28.f);
    }
    void resized() override {
        const int w=getWidth(), dy=formHeight();
        const int offset = DPDF_LITE ? 40 : 0;
        title.setBounds(52,7,132+offset,36);
        versionLabel.setBounds(190+offset,8,55,36);
        languageSelect.setBounds(w-244,10,100,30);
        status.setBounds(28,monitorTop()+graphHeight+83,w-56,21);
        bypass.setBounds(w-131,9,112,32);
        auto fields=juce::Rectangle<int>(28,80,w-56,DialTheme::rowHeight);
        auto presetGroup=fields.removeFromLeft((fields.getWidth()-16)*53/100);
        fields.removeFromLeft(16);
        presetLabel.setBounds(presetGroup.withY(59).withHeight(19));
        modelLabel.setBounds(fields.withY(59).withHeight(19));
        manage.setBounds(presetGroup.removeFromRight(DialTheme::rowHeight));
        presetGroup.removeFromRight(4);
        presets.setBounds(presetGroup); models.setBounds(fields); fixedModel.setBounds(fields); positionForm();
        int inner=w-48, side=inner*3/10, mid=inner-2*side;
        auto dial=[dy](juce::Label& name,juce::Slider& s,int x,int width){
            name.setBounds(x,134+dy,width,19);s.setBounds(x,153+dy,width,139);
        };
        dial(strengthLabel,strength,24,side);
        dial(softLabel,soft,24+side,mid);
        dial(outputLabel,output,24+side+mid,side);
        outputMeter.setBounds(28,292+dy,w-56,OutputMeter::height);
        auto switches=juce::Rectangle<int>(20,296+dy+OutputMeter::height,w-40,34);
        agc.setBounds(switches.removeFromLeft((switches.getWidth()-16)/2));
        switches.removeFromLeft(16); protect.setBounds(switches);
        const int top=monitorTop();
        performance.setBounds(28,top+4,104,28);
        routeLabel.setBounds(140,top+4,46,28);
        routeSelect.setBounds(190,top+4,165,26);
        attenuationCaption.setBounds(w-166,top+4,80,28);
        attenuation.setBounds(w-82,top+4,32,28);
        attenuationUnit.setBounds(w-46,top+4,22,28);
        view.setBounds(28,top+34,w-56,graphHeight);
        const int footer=view.getBottom()+13;
        peakTime.setBounds(28,footer,186,26);
        lateCount.setBounds(224,footer,w-340,26);
        resetTiming.setBounds(w-108,footer+1,80,24);
    }
private:
#include "PresetActions.inc"
    static constexpr int graphHeight=212;
    int monitorTop() const {return 344+formHeight()+OutputMeter::height;}
    static juce::File languageFile() {
        auto folder=juce::SystemStats::getEnvironmentVariable("APPDATA",{});
        auto base=folder.isEmpty() ? juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory) : juce::File(folder);
        return base.getChildFile("DPDFNet Soft").getChildFile("language.txt");
    }
    static bool initialEnglish() {
        const auto saved=languageFile().loadFileAsString().trim();
        if(saved=="ru" || saved=="en") return saved=="en";
        return PRIMARYLANGID(GetUserDefaultUILanguage())!=LANG_RUSSIAN;
    }
    juce::String tr(const char* ru,const char* en) const {return juce::String::fromUTF8(english ? en : ru);}
    juce::String number(double value,int decimals) const {
        auto text=juce::String(value,decimals);
        return english ? text : text.replaceCharacter('.',',');
    }
    void applyLanguage() {
        const auto silent=juce::dontSendNotification;
        presetLabel.setText(tr("Пресет","Preset"),silent);
        modelLabel.setText(tr("Модель · 48 кГц","Model · 48 kHz"),silent);
        softLabel.setText(tr("Детали голоса","Voice detail"),silent);
        strengthLabel.setText(tr("Сила шумодава","Denoise strength"),silent);
        outputLabel.setText(tr("Выходное усиление","Output gain"),silent);
        attenuationCaption.setText(tr("Ослабление","Attenuation"),silent);
        attenuationUnit.setText(tr("дБ","dB"),silent);
        performance.setText(tr("Мониторинг","Monitoring"),silent);
        routeLabel.setText(tr("Выход","Output"),silent);
        presets.setTextWhenNothingSelected(tr("Свои настройки","Custom settings"));
        presets.setTitle(tr("Пресет","Preset"));
        models.setTitle(tr("Модель","Model"));
        attenuation.setTitle(tr("Ослабление","Attenuation"));
        strength.setTooltip(tr("0 % — исходный микрофон, 100 % — полностью обработанный сигнал.","0% passes the original microphone signal. 100% uses the fully processed signal."));
        soft.setTooltip(tr("Сохраняет дыхание и шипящие на протяжных звуках.","Preserves breaths and sibilants during sustained sounds."));
        agc.setButtonText(tr("Автогромкость (AGC)","Automatic gain (AGC)"));
        protect.setButtonText(tr("Защита от перегрузки","Overload protection"));
        protect.setTooltip(tr("После трёх опозданий подряд временно пропускает исходный голос. Через 10 секунд пробует вернуть обработку.","After three consecutive late steps, passes the original voice and retries processing after 10 seconds."));
        routeSelect.setTitle(tr("Сигнал на выходе плагина","Plugin output signal"));
        bypass.setTooltip(tr("Передаёт исходное стерео и приостанавливает шумоподавление.","Passes the original stereo signal and pauses denoising."));
        resetTiming.setButtonText(tr("Сбросить","Reset"));
        routeSelect.changeItemText(1,tr("Очищенный голос","Cleaned voice"));
        routeSelect.changeItemText(2,tr("Удалённый звук","Removed sound"));
        strength.setTitle(strengthLabel.getText()); soft.setTitle(softLabel.getText()); output.setTitle(outputLabel.getText());
        output.updateText();
        view.setEnglish(english);
        localiseLibrary();
        setupHelp();
        refreshLibrary();
        updateFormText();
        lastMeterPaint=0; sync();
    }
    void setupHelp() {
        auto tip=[this](auto& control,const char* ru,const char* en){control.setTooltip(tr(ru,en));};
        tip(presets,"Применяет сохранённые настройки модели и обработки.","Applies the saved model and processing settings.");
        tip(models,"DPDFNet8 требует больше вычислений. DPDFNet2 легче. Варианты INT8 используют ускоренные расчёты на процессоре.","DPDFNet8 needs more CPU time than DPDFNet2. INT8 variants use accelerated integer calculations.");
        tip(output,"Меняет громкость после шумоподавления и AGC. Двойной щелчок возвращает 0 дБ.","Adjusts level after denoising and AGC. Double-click to return to 0 dB.");
        tip(agc,"Автоматически выравнивает громкость голоса после шумоподавления, перед выходным усилением.","Levels the cleaned voice before output gain.");
        tip(routeSelect,"Выбирает звук для всех приложений, использующих этот микрофон. «Удалённый звук» передаёт всё, что убрал шумодав, включая приглушённые части речи.","Selects the signal sent to apps using this microphone. Removed sound includes noise and any speech suppressed by the model.");
        routeLabel.setTooltip(routeSelect.getTooltip());
        tip(attenuation,"На сколько децибел шумодав приглушил сигнал. Измеряется до AGC и выходного усиления. В тишине отображается 0,0 дБ.","Signal attenuation measured before AGC and output gain. Silence reads 0.0 dB.");
        attenuationCaption.setTooltip(attenuation.getTooltip());
        attenuationUnit.setTooltip(attenuation.getTooltip());
        tip(peakTime,"Самый долгий шаг модели с момента запуска или сброса. На обработку одного шага отводится 10 мс.","Longest model step since startup or reset. Each step has a 10 ms budget.");
        tip(lateCount,"Сколько шагов модели заняли больше 10 мс с момента запуска или сброса.","Number of model steps that exceeded 10 ms since startup or reset.");
        tip(resetTiming,"Обнуляет пик и число опозданий.","Resets the peak time and late-step count.");
        tip(outputMeter,"Верхняя полоса — левый канал, нижняя — правый. Тёмная риска показывает средний уровень (RMS), цветная удерживает пик 20 секунд. При 0 dBFS достигнут цифровой предел.","Top bar: left channel. Bottom bar: right channel. The dark marker shows RMS and the colored marker holds the peak for 20 seconds. 0 dBFS is the digital ceiling.");
        tip(view,"Сверху — вход микрофона, снизу — выход плагина с учётом усиления. Новые звуки появляются справа.","Microphone input above, plugin output after gain below. New audio appears on the right.");
        tip(manage,"Сохранить новый пресет, изменить или удалить свой пресет.","Save a new preset, edit a user preset, or delete it.");
        tip(nameInput,"Название, под которым настройки появятся в списке пресетов.","Name displayed in the preset list.");
        tip(cancel,"Закрывает форму без изменений в библиотеке пресетов.","Closes the form and discards the pending edit.");
        for(auto pair : {std::pair<juce::Label*,juce::TooltipClient*>{&presetLabel,&presets},
                         {&modelLabel,&models},{&strengthLabel,&strength},{&softLabel,&soft},{&outputLabel,&output}})
            pair.first->setTooltip(pair.second->getTooltip());
    }
    void label(juce::Label& l,const char* text,float size=14) {
        addAndMakeVisible(l); l.setText(juce::String::fromUTF8(text),juce::dontSendNotification);
        l.setFont(juce::FontOptions(size)); l.setBorderSize({});
    }
    void changed() {
        processor.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
    }
    void slider(juce::Slider& s,juce::RangedAudioParameter& param) {
        addAndMakeVisible(s); s.setSliderStyle(juce::Slider::RotaryHorizontalVerticalDrag);
        s.setRotaryParameters(juce::MathConstants<float>::pi*1.25f,juce::MathConstants<float>::pi*2.75f,true);
        s.setTextBoxStyle(juce::Slider::TextBoxBelow,false,100,29);
        const auto range=param.getNormalisableRange();
        s.setRange(range.start,range.end,range.interval);
        s.onValueChange=[this,&s,&param]{ param.setValue(param.convertTo0to1(float(s.getValue()))); changed(); };
    }
    void updateAttenuationLabel() {
        const auto now=juce::Time::getMillisecondCounter();
        if(now-lastMeterPaint<100) return;
        lastMeterPaint=now;
        const float db=processor.monitor.attenuationDb.load(std::memory_order_relaxed);
        if(db>=0.f) {
            lastSignal=now;
            attenuation.setText(number(db,1),juce::dontSendNotification);
        } else if(now-lastSignal>=450) {
            attenuation.setText(number(0.,1),juce::dontSendNotification);
        }
    }
    void sync() {
        auto refresh=[](juce::Slider& slider,float value) {
            if(!slider.isMouseButtonDown() && std::abs(slider.getValue()-value)>1.e-5)
                slider.setValue(value,juce::dontSendNotification);
        };
        refresh(soft,processor.softness->get()); refresh(strength,processor.strength->get());
        refresh(output,processor.outputGain->get());
        agc.setToggleState(processor.autoGain->get(),juce::dontSendNotification);
        protect.setToggleState(processor.protect->get(),juce::dontSendNotification);
        routeSelect.setSelectedId(processor.route->getIndex()+1,juce::dontSendNotification);
        const int selected=processor.requestedModel();
        const auto mask=processor.modelMask.load();
        for(int i=0;i<4;++i) models.setItemEnabled(i+1,mask==0 || (mask&(1u<<i))!=0);
        if(models.getSelectedId()!=selected+1) models.setSelectedId(selected+1,juce::dontSendNotification);
        syncSelection();
        const bool show=isShowing();
        if(show) updateAttenuationLabel();
        if (show && !processor.spectra.visible.load(std::memory_order_relaxed)) {
            processor.outputLevel.take(); outputMeter.clear();
        }
        processor.spectra.visible.store(show,std::memory_order_relaxed);
        if(show) {
            peakTime.setText(tr("Пик   ","Peak   ")+number(processor.monitor.peakUs.load()/1000.,2)
                +tr(" / 10 мс"," / 10 ms"),juce::dontSendNotification);
            lateCount.setText(tr("Опозданий   ","Late steps   ")+juce::String(processor.monitor.lateHops.load()),juce::dontSendNotification);
        }
        auto info=!processor.available ? tr("Обработка недоступна","Processing unavailable") : (processor.monitor.recovering ? tr("Защита от перегрузки активна","Overload protection active") : (!DPDF_LITE && !processor.bothModels ? tr("Доступна одна модель","One model available") : juce::String()));
        if(processor.available && !(mask&(1u<<selected))) info=tr("Модель недоступна · резервная","Model unavailable · using fallback");
        if(action==PresetAction::closed) status.setText(info,juce::dontSendNotification);
        const int height=monitorTop()+graphHeight+90+(status.getText().isNotEmpty()?22:0);
        if(getHeight()!=height) setSize(562,height);
    }
    void styleHostFrame() {
        if(frameStyled || !isShowing() || !getPeer()) return;
        auto window=GetAncestor(static_cast<HWND>(getPeer()->getNativeHandle()),GA_ROOT);
        wchar_t name[64]{};
        GetWindowTextW(window,name,64);
        if(juce::String(name)!=processor.getName()) return;
        if(!juce::File::getSpecialLocation(juce::File::hostApplicationPath).getFileName().equalsIgnoreCase("MicVst.exe")) return;
        BOOL dark=TRUE;
        DwmSetWindowAttribute(window,20,&dark,sizeof(dark));
        COLORREF colour=RGB(theme.background.getRed(),theme.background.getGreen(),theme.background.getBlue());
        DwmSetWindowAttribute(window,35,&colour,sizeof(colour));
        HMODULE module=nullptr;
        if(GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              reinterpret_cast<LPCWSTR>(&Runtime::instance),&module)) {
            iconWindow=window;
            for(int i=0;i<2;++i) {
                const int size=GetSystemMetrics(i==0?SM_CXSMICON:SM_CXICON);
                icons[i]=static_cast<HICON>(LoadImageW(module,MAKEINTRESOURCEW(210),IMAGE_ICON,size,size,LR_SHARED));
                if(icons[i]) previousIcons[i]=SendMessageW(window,WM_SETICON,i==0?ICON_SMALL:ICON_BIG,reinterpret_cast<LPARAM>(icons[i]));
            }
        }
        frameStyled=true;
    }
    void timerCallback() override {styleHostFrame();
        if(++libraryTicks>=75 && action==PresetAction::closed && !presets.isPopupActive()) {
            libraryTicks=0;
            const auto timestamp=VoicePresetLibrary::folder().getLastModificationTime();
            if(timestamp!=libraryTime) {libraryTime=timestamp;refreshLibrary();}
        }
        sync(); tooltips.updateHover(); if(processor.spectra.visible) {
            outputMeter.advance(processor.outputLevel.take());
            view.advance(processor.spectra);
        }
    }
    bool english=initialEnglish();
    SoftProcessor& processor;
    juce::ComboBox languageSelect;
    DialTheme theme;
    juce::Time libraryTime;
    bool frameStyled=false;
    HWND iconWindow=nullptr;
    HICON icons[2]{};
    LRESULT previousIcons[2]{};
    juce::Label fixedModel,title,versionLabel,presetLabel,modelLabel,softLabel,strengthLabel,outputLabel,status;
    juce::Label routeLabel;
    juce::ComboBox presets,models,routeSelect;
    juce::Slider soft,strength,output;
    juce::ToggleButton agc,protect,bypass;
    juce::Label performance,peakTime,lateCount;juce::TextButton resetTiming;
    OutputMeter outputMeter{theme.muted};
    SpectrumView view{theme.background,theme.border,theme.ink,theme.muted,theme.accent};
    EditorTooltips tooltips{*this};
    juce::Label attenuationCaption,attenuation,attenuationUnit;
    juce::uint32 lastSignal=0,lastMeterPaint=0;
    std::unique_ptr<juce::ButtonParameterAttachment> bypassAttach;
};
