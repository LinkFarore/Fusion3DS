// Copyright Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <QVariant>
#include "citra_qt/uisettings.h"
#include "common/settings.h"

class QSettings;

class QtConfig {
public:
    enum class ConfigType : u32 { GlobalConfig, PerGameConfig };

    explicit QtConfig(const std::string& config_name = "qt-config",
                      ConfigType config_type = ConfigType::GlobalConfig);
    ~QtConfig();

    void Reload();
    void Save();
    /// Writes everything to the file, lets `change` write to it, and uses what is in it then.
    void ChangeFile(const std::function<void()>& change);

    /// Fusion3DS: when the program ends, the settings for all games and those of single games are
    /// deleted instead of written.
    static void SetResetOnExit(bool reset);

    /// Fusion3DS: a folder for saves that the settings name, but that is not there, or nothing. Its
    /// drive can be missing. The usual folder is used then, and this one stays in the settings.
    const std::string& MissingSdmc() const {
        return missing_sdmc;
    }
    /// The same for the data of the console
    const std::string& MissingNand() const {
        return missing_nand;
    }

    /// Fusion3DS: writes the look of the screen for all games into this file, and nothing else.
    /// Returns false if the file cannot be written.
    bool SaveScreenLook();
    /// The same for the file of one game, which has the name that the constructor would get. With
    /// the look for all games, it only notes that the game has none of its own.
    static bool SaveScreenLookOfGame(const std::string& config_name);
    /// The same two for where the small screen of the Overlay layout is
    bool SaveSmallScreenPlace();
    static bool SaveSmallScreenPlaceOfGame(const std::string& config_name);
    /// The same for what the screen workshop makes: the layout, which screen is big, the pieces
    static bool SaveScreensOfGame(const std::string& config_name);
    /// Writes only the settings with these labels as they are now, in the file of a game.
    static bool SaveSomeOfGame(const std::string& config_name, const QStringList& labels);
    /// The same for the five effects of Enhanced, see Fusion::Presets.
    static bool SaveEffectsOfGame(const std::string& config_name);

    /// Fusion3DS: the same two for the sun and its shadows
    bool SaveSun();
    static bool SaveSunOfGame(const std::string& config_name);

    static const std::array<int, Settings::NativeButton::NumButtons> default_buttons;
    static const std::array<std::array<int, 5>, Settings::NativeAnalog::NumAnalogs> default_analogs;
    static const std::vector<UISettings::Shortcut> default_hotkeys;

private:
    /// For the functions of one game: neither reads nor writes any setting.
    explicit QtConfig(ConfigType config_type);

    void OpenFile(const std::string& config_name);
    void Initialize(const std::string& config_name);

    void ReadValues();
    void ReadAudioValues();
    void ReadCameraValues();
    void ReadControlValues();
    void ReadCoreValues();
    void ReadDataStorageValues();
    void ReadDebuggingValues();
    void ReadLayoutValues();
    void ReadMiscellaneousValues();
    void ReadMultiplayerValues();
    void ReadPathValues();
    void ReadRendererValues();
    void ReadShortcutValues();
    void ReadSystemValues();
    void ReadUIValues();
    void ReadUIGameListValues();
    void ReadSeenValues();
    void ReadUILayoutValues();
    void ReadUtilityValues();
    void ReadWebServiceValues();
    void ReadVideoDumpingValues();

    void SaveValues();
    void SaveAudioValues();
    void SaveCameraValues();
    void SaveControlValues();
    void SaveCoreValues();
    void SaveDataStorageValues();
    void SaveDebuggingValues();
    void SaveLayoutValues();
    void SaveMiscellaneousValues();
    void SaveMultiplayerValues();
    void SavePathValues();
    void SaveRendererValues();
    void WriteSun(); ///< Within the group of the renderer
    void SaveShortcutValues();
    void SaveSystemValues();
    void SaveUIValues();
    void SaveUIGameListValues();
    void SaveSeenValues();
    void SaveUILayoutValues();
    void SaveUtilityValues();
    void SaveWebServiceValues();
    void SaveVideoDumpingValues();

    /**
     * Reads a setting from the qt_config.
     *
     * @param name The setting's identifier
     * @param default_value The value to use when the setting is not already present in the config
     */
    QVariant ReadSetting(const QString& name) const;
    QVariant ReadSetting(const QString& name, const QVariant& default_value) const;

    /**
     * Writes a setting to the qt_config.
     *
     * @param name The setting's idetentifier
     * @param value Value of the setting
     * @param default_value Default of the setting if not present in qt_config
     */
    void WriteSetting(const QString& name, const QVariant& value);
    void WriteSetting(const QString& name, const QVariant& value, const QVariant& default_value);

    /**
     * Reads a value from the qt_config and applies it to the setting, using its label and default
     * value. If the config is a custom config, this will also read the global state of the setting
     * and apply that information to it.
     *
     * @param The setting
     */
    template <typename Type, bool ranged>
    void ReadGlobalSetting(Settings::SwitchableSetting<Type, ranged>& setting);

    /**
     * Sets a value to the qt_config using the setting's label and default value. If the config is a
     * custom config, it will apply the global state, and the custom value if needed.
     *
     * @param The setting
     */
    template <typename Type, bool ranged>
    void WriteGlobalSetting(const Settings::SwitchableSetting<Type, ranged>& setting);

    /**
     * Reads a value from the qt_config using the setting's label and default value and applies the
     * value to the setting.
     *
     * @param The setting
     */
    template <typename Type, bool ranged>
    void ReadBasicSetting(Settings::Setting<Type, ranged>& setting);

    // Add overload for vectors
    template <typename Type, bool ranged>
    void ReadBasicSetting(Settings::Setting<std::vector<Type>, ranged>& setting);

    /** Sets a value from the setting in the qt_config using the setting's label and default value.
     *
     * @param The setting
     */
    template <typename Type, bool ranged>
    void WriteBasicSetting(const Settings::Setting<Type, ranged>& setting);

    template <typename Type, bool ranged>
    void WriteBasicSetting(const Settings::Setting<std::vector<Type>, ranged>& setting);

    ConfigType type;
    std::unique_ptr<QSettings> qt_config;
    std::string qt_config_loc;
    bool global;
    std::string missing_sdmc;
    std::string missing_nand;
};
