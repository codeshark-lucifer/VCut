#pragma once

#include <string>

#include "core/UserSettings.hpp"

namespace vcut {

std::string defaultSettingsPath();
std::string autoSaveProjectPath();
std::string defaultModelsDir();

std::string serializeSettingsJson(const UserSettings& settings);
bool deserializeSettingsJson(const std::string& jsonText, UserSettings& outSettings,
                             std::string* error = nullptr);

bool saveUserSettings(const UserSettings& settings,
                      const std::string& path = defaultSettingsPath(),
                      std::string* error = nullptr);
UserSettings loadUserSettings(const std::string& path = defaultSettingsPath(),
                              std::string* error = nullptr);

}  // namespace vcut
