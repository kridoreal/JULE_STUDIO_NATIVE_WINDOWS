#pragma once

#include <QString>

namespace jule {

struct AppSettings
{
    QString tiktokUsername;
    QString ytChannelLiveId;
    QString ytChannelLiveOwner;
    int ytTargetGoal = 1000;
    bool aiChatResponsesEnabled = false;
    QString geminiModel = "gemini-3.5-flash-lite";
    QString geminiTtsVoice = "Kore";
    QString voiceSpeed = "normal";
};

class SettingsStore final
{
public:
    explicit SettingsStore(QString filePath);

    AppSettings load() const;
    void validate(const AppSettings &settings) const;
    void save(const AppSettings &settings) const;

private:
    QString filePath_;
};

} // namespace jule
