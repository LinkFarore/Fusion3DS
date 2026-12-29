// Copyright 2019-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <memory>
#include <QWidget>
#include "common/common_types.h"

namespace Settings {
enum class GraphicsAPI;
enum class StereoRenderOption : u32;
}

namespace ConfigurationShared {
enum class CheckState;
}

namespace Fusion::Look {
struct ScreenLook;
}

namespace Ui {
class ConfigureEnhancements;
}

class ConfigureEnhancements : public QWidget {
    Q_OBJECT

public:
    explicit ConfigureEnhancements(QWidget* parent = nullptr);
    ~ConfigureEnhancements();

    void ApplyConfiguration();
    void RetranslateUI();
    void SetConfiguration();

    void SetupPerGameUI();

    /// Shows the list of shaders with the only renderer that uses them.
    void UpdateShaderVisibility(Settings::GraphicsAPI graphics_api);

private:
    void updateShaders(Settings::StereoRenderOption stereo_option);
    void updateTextureFilter(int index);

    /// Fusion3DS: the look that is chosen here, which can be the one for all games.
    Fusion::Look::ScreenLook ChosenScreenLook() const;
    void DescribeScreenLook();
    void AdjustScreenLook();
    bool screen_look_chosen = false; ///< Also if it is the one that was selected before

    std::unique_ptr<Ui::ConfigureEnhancements> ui;
    ConfigurationShared::CheckState linear_filter;
    ConfigurationShared::CheckState use_integer_scaling;
    ConfigurationShared::CheckState dump_textures;
    ConfigurationShared::CheckState custom_textures;
    ConfigurationShared::CheckState preload_textures;
    ConfigurationShared::CheckState async_custom_loading;
    ConfigurationShared::CheckState disable_right_eye_render;
    ConfigurationShared::CheckState smooth_motion;
    ConfigurationShared::CheckState smooth_models;
    QColor bg_color;
};
