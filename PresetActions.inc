// Included inside SoftEditor. All preset I/O and editor actions run on the message thread.
    enum class PresetAction { closed,create,edit,remove };
    static constexpr int userBase=100;
    std::vector<VoicePreset> library;
    PresetAction action=PresetAction::closed;
    VoicePreset original;
    juce::TextButton manage,accept,cancel;
    juce::TextEditor nameInput;
    juce::Label question;
    int libraryTicks=0;

    const VoicePreset* selectedEntry() const {
        auto id=processor.selectedUser();
        for(const auto& p:library) if(p.id==id) return &p;
        return nullptr;
    }
    void refreshLibrary() {
        library=VoicePresetLibrary::read();
        presets.clear(juce::dontSendNotification);
        // Show increasing detail while preserving the program IDs saved by hosts.
        if(!library.empty()) presets.addSectionHeading(tr("Встроенные","Factory presets"));
        constexpr const char* englishNames[]={"Clean speech","Natural speech","Balanced speech"};
        for(int i:{0,2,1}) presets.addItem(english ? juce::String(englishNames[i]) : processor.factoryName(i),i+1);
        if(!library.empty()) presets.addSectionHeading(tr("Мои пресеты","My presets"));
        for(size_t i=0;i<library.size();++i) presets.addItem(library[i].name,userBase+int(i));
        if(!selectedEntry()) processor.selectUser({});
        syncSelection();
    }
    void syncSelection() {
        int id=processor.presetId();
        if(auto* p=selectedEntry()) {
            id=userBase+int(p-library.data());
            const bool changed=p->values!=processor.currentValues();
            auto text=p->name+(changed ? " *" : "");
            if(presets.getItemText(presets.indexOfItemId(id))!=text) presets.changeItemText(id,text);
        }
        presets.setSelectedId(id,juce::dontSendNotification);
    }
    void choosePreset() {
        int id=presets.getSelectedId();
        if(id<=0) return;
        if(id<userBase) processor.applyFactoryPreset(id-1);
        else {
            auto index=size_t(id-userBase);
            if(index>=library.size()) return;
            auto& p=library[index];processor.applyValues(p.values);
            processor.selectUser(p.id);
        }
        endAction();
        processor.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
    }
    void setupLibrary() {
        manage.setComponentID("presetActions");
        manage.setButtonText(juce::String::fromUTF8("•••"));
        manage.onClick=[this]{
            refreshLibrary();
            juce::PopupMenu menu;
            menu.setLookAndFeel(&theme);
            menu.addItem(1,tr("Сохранить как новый…","Save as new…"));
            menu.addItem(2,tr("Изменить пресет…","Edit preset…"),selectedEntry()!=nullptr);
            menu.addSeparator();
            menu.addItem(3,tr("Удалить пресет…","Delete preset…"),selectedEntry()!=nullptr);
            juce::Component::SafePointer<SoftEditor> editor(this);
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&manage).withMinimumWidth(215)
                               .withStandardItemHeight(DialTheme::rowHeight).withPreferredPopupDirection(juce::PopupMenu::Options::PopupDirection::downwards),[editor](int item){
                if(editor!=nullptr && item>=1 && item<=3) editor->beginAction(static_cast<PresetAction>(item));
            });
        };
        addAndMakeVisible(manage);
        for(auto* b:{&manage,&accept,&cancel}) b->setColour(juce::TextButton::buttonColourId,theme.field);
        addChildComponent(nameInput);addChildComponent(question);addChildComponent(accept);addChildComponent(cancel);
        nameInput.setInputRestrictions(48);
        nameInput.setFont(juce::FontOptions(14.f));
        nameInput.setIndents(9,6);
        nameInput.onReturnKey=[this]{commitAction();};
        nameInput.onEscapeKey=[this]{endAction();};
        cancel.onClick=[this]{endAction();};accept.onClick=[this]{commitAction();};
        question.setFont(juce::FontOptions(14.f));question.setBorderSize({});
    }
    juce::String lastError;
    juce::String presetError(const juce::String& message) const {
        if(!english || message.isEmpty()) return message;
        if(message==juce::String::fromUTF8("Библиотека занята. Повторите сохранение.")) return "Preset library busy. Try saving again.";
        if(message==juce::String::fromUTF8("Пресет изменился. Выберите его снова.")) return "The preset changed. Select it again.";
        if(message==juce::String::fromUTF8("Некорректный идентификатор.")) return "Invalid preset identifier.";
        if(message==juce::String::fromUTF8("Не удалось удалить пресет.")) return "Could not delete the preset.";
        if(message==juce::String::fromUTF8("Введите название пресета.")) return "Enter a preset name.";
        if(message==juce::String::fromUTF8("Такое название уже есть.")) return "A preset with this name already exists.";
        if(message==juce::String::fromUTF8("Не удалось открыть папку пресетов.")) return "Could not open the preset folder.";
        if(message==juce::String::fromUTF8("Не удалось сохранить файл пресета.")) return "Could not save the preset file.";
        return message;
    }
    void localiseLibrary() {
        manage.setTitle(tr("Управление пресетами","Manage presets"));
        nameInput.setTitle(tr("Название пресета","Preset name"));
        nameInput.setTextToShowWhenEmpty(nameInput.getTitle(),theme.muted);
        cancel.setButtonText(tr("Отмена","Cancel"));
    }
    void updateFormText() {
        const bool deleting=action==PresetAction::remove;
        question.setText(tr("Удалить «","Delete “")+original.name+tr("»?","”?"),juce::dontSendNotification);
        accept.setButtonText(deleting ? tr("Удалить","Delete") : tr("Сохранить","Save"));
        accept.setTooltip(deleting ? tr("Удаляет выбранный пресет из библиотеки.","Deletes the selected user preset.") :
            tr("Сохраняет текущие настройки под указанным названием.","Saves the current settings with this name."));
        if(action!=PresetAction::closed) status.setText(presetError(lastError),juce::dontSendNotification);
    }
    void beginAction(PresetAction mode) {
        action=mode;
        if(mode!=PresetAction::create) {
            auto* p=selectedEntry(); if(!p){endAction();return;} original=*p;
        }
        const bool deleting=mode==PresetAction::remove;
        lastError.clear(); updateFormText();
        question.setVisible(deleting);nameInput.setVisible(!deleting);
        nameInput.setText(mode==PresetAction::edit ? original.name : juce::String(),false);
        accept.setVisible(true);cancel.setVisible(true);sync();resized();
        if(!deleting){nameInput.grabKeyboardFocus();nameInput.selectAll();}
    }
    void endAction() {
        action=PresetAction::closed;nameInput.setVisible(false);question.setVisible(false);
        accept.setVisible(false);cancel.setVisible(false);sync();resized();
    }
    void commitAction() {
        if(action==PresetAction::closed) return;
        auto fresh=action==PresetAction::create;
        auto deleting=action==PresetAction::remove;
        VoicePreset p{fresh?juce::Uuid().toString():original.id,nameInput.getText().trim(),processor.currentValues()};
        auto result=VoicePresetLibrary::change(fresh?nullptr:&original,deleting?nullptr:&p);
        if(result.failed()) {lastError=result.getErrorMessage(); updateFormText(); return;}
        processor.selectUser(deleting?juce::String():p.id);
        processor.updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withNonParameterStateChanged(true));
        refreshLibrary();endAction();
    }
    int formHeight() const {return action==PresetAction::closed ? 0 : 44;}
    void positionForm() {
        auto area=juce::Rectangle<int>(28,120,getWidth()-56,DialTheme::rowHeight);
        cancel.setBounds(area.removeFromRight(70));area.removeFromRight(6);
        accept.setBounds(area.removeFromRight(92));area.removeFromRight(8);
        nameInput.setBounds(area);question.setBounds(area);
    }
