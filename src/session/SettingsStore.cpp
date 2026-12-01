#include "SettingsStore.h"

namespace liverig
{

juce::String AppSettings::toJson() const
{
    auto* root = new juce::DynamicObject();
    root->setProperty ("schemaVersion", kSchemaVersion);
    root->setProperty ("engine", engine.toVar());
    root->setProperty ("routing", routing.toVar());
    if (! channels.isVoid())
        root->setProperty ("channels", channels);
    if (! recording.isVoid())
        root->setProperty ("recording", recording);
    return juce::JSON::toString (juce::var (root));
}

std::optional<AppSettings> AppSettings::fromJson (const juce::String& json, juce::String& error)
{
    juce::var root;
    if (auto r = juce::JSON::parse (json, root); r.failed())
    {
        error = "settings: invalid JSON: " + r.getErrorMessage();
        return std::nullopt;
    }

    if (! root.isObject())
    {
        error = "settings: expected a JSON object";
        return std::nullopt;
    }

    const int version = (int) root.getProperty ("schemaVersion", 0);
    if (version != kSchemaVersion)
    {
        error = "settings: unsupported schemaVersion " + juce::String (version);
        return std::nullopt;
    }

    auto engine = EngineConfig::fromVar (root["engine"], error);
    if (! engine)
        return std::nullopt;

    auto routing = ChannelMap::fromVar (root["routing"], error);
    if (! routing)
        return std::nullopt;

    AppSettings s;
    s.engine = *engine;
    s.routing = *routing;
    s.channels = root.getProperty ("channels", juce::var());
    s.recording = root.getProperty ("recording", juce::var());
    return s;
}

SettingsStore::SettingsStore (juce::File f) : file (std::move (f)) {}

juce::File SettingsStore::defaultLocation()
{
    // On macOS userApplicationDataDirectory is ~/Library; on Linux ~/.config.
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
   #if JUCE_MAC
    base = base.getChildFile ("Application Support");
   #endif
    return base.getChildFile ("LiveRig").getChildFile ("settings.json");
}

juce::Result SettingsStore::save (const AppSettings& settings) const
{
    if (auto r = file.getParentDirectory().createDirectory(); r.failed())
        return r;

    juce::TemporaryFile temp (file);

    if (! temp.getFile().replaceWithText (settings.toJson()))
        return juce::Result::fail ("Could not write " + temp.getFile().getFullPathName());

    if (! temp.overwriteTargetFileWithTemporary())
        return juce::Result::fail ("Could not replace " + file.getFullPathName());

    return juce::Result::ok();
}

std::optional<AppSettings> SettingsStore::load (juce::String& error) const
{
    if (! file.existsAsFile())
    {
        error = "No settings file at " + file.getFullPathName();
        return std::nullopt;
    }

    return AppSettings::fromJson (file.loadFileAsString(), error);
}

} // namespace liverig
