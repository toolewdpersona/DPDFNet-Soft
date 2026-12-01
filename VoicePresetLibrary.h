#pragma once

struct VoicePreset {
    juce::String id, name;
    std::array<float,7> values{};
    bool operator==(const VoicePreset&) const = default;
};

class VoicePresetLibrary {
public:
    static juce::File folder() {
        return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory)
            .getChildFile(JucePlugin_Name).getChildFile("Presets");
    }
    static std::vector<VoicePreset> read() {
        std::vector<VoicePreset> list;
        for(const auto& file:folder().findChildFiles(juce::File::findFiles,false,"*.xml")) {
            auto xml=juce::XmlDocument::parse(file);
            if(!xml || !xml->hasTagName("VoicePreset")) continue;
            VoicePreset preset;
            preset.id=file.getFileNameWithoutExtension(); preset.name=xml->getStringAttribute("name").trim();
            if(juce::Uuid(preset.id).toString()!=preset.id || preset.name.isEmpty()) continue;
            bool valid=true;
            for(size_t i=0;i<preset.values.size();++i) {
                const double fallback=i>=5 ? 0.0 : std::numeric_limits<double>::quiet_NaN();
                preset.values[i]=float(xml->getDoubleAttribute(keys[i],fallback));
                valid=valid && std::isfinite(preset.values[i]);
            }
            // A 1.6.14 preset may select the retired backend via host automation.
            if(xml->getDoubleAttribute("yelovsk",0.)>=.5) preset.values[6]=1.f;
            if(valid) list.push_back(std::move(preset));
        }
        std::sort(list.begin(),list.end(),[](const auto& a,const auto& b){return a.name.compareNatural(b.name)<0;});
        return list;
    }
    // A null replacement deletes the selected entry. Compare the original under
    // the lock so another instance's edits cannot be silently overwritten.
    static juce::Result change(const VoicePreset* original,const VoicePreset* replacement) {
        juce::InterProcessLock lock("DPDFNetSoft-Presets");
        if(!lock.enter(300)) return fail("Библиотека занята. Повторите сохранение.");
        juce::ScopeGuard unlock([&]{lock.exit();});
        auto list=read();
        if(original && std::find(list.begin(),list.end(),*original)==list.end())
            return fail("Пресет изменился. Выберите его снова.");
        const auto& id=replacement ? replacement->id : original->id;
        if(juce::Uuid(id).toString()!=id) return fail("Некорректный идентификатор.");
        const auto dir=folder(), file=dir.getChildFile(id+".xml");
        if(!replacement) return file.deleteFile() ? juce::Result::ok() : fail("Не удалось удалить пресет.");
        if(replacement->name.trim().isEmpty()) return fail("Введите название пресета.");
        for(const auto& p:list) if(p.id!=id && p.name.equalsIgnoreCase(replacement->name))
            return fail("Такое название уже есть.");
        if(!dir.createDirectory()) return fail("Не удалось открыть папку пресетов.");
        juce::XmlElement xml("VoicePreset");xml.setAttribute("name",replacement->name);
        for(size_t i=0;i<replacement->values.size();++i) xml.setAttribute(keys[i],double(replacement->values[i]));
        juce::TemporaryFile temp(file);
        if(!xml.writeTo(temp.getFile()) || !temp.overwriteTargetFileWithTemporary())
            return fail("Не удалось сохранить файл пресета.");
        return juce::Result::ok();
    }
private:
    static juce::Result fail(const char* message){return juce::Result::fail(juce::String::fromUTF8(message));}
    static constexpr const char* keys[]={"detail","strength","model","agc","gain","overloadProtection","int8"};
};
