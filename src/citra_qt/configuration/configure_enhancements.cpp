// Copyright 2019-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <utility>
#include <QColorDialog>
#include <QListView>
#include "citra_qt/configuration/configuration_shared.h"
#include "citra_qt/configuration/configure_enhancements.h"
#include "citra_qt/popups.h"
#include "citra_qt/screen_look.h"
#include "citra_qt/uisettings.h"
#include "common/settings.h"
#include "ui_configure_enhancements.h"
#ifdef ENABLE_OPENGL
#include "video_core/renderer_opengl/post_processing_opengl.h"
#endif

ConfigureEnhancements::ConfigureEnhancements(QWidget* parent)
    : QWidget(parent), ui(std::make_unique<Ui::ConfigureEnhancements>()) {
    ui->setupUi(this);
    ScreenLooks::Fill(*ui->screen_look_combobox);

    SetupPerGameUI();
    SetConfiguration();

    const auto graphics_api = Settings::GetWorkingGraphicsAPI();
    const bool hardware_graphics = graphics_api != Settings::GraphicsAPI::Software;
    ui->resolution_factor_combobox->setEnabled(hardware_graphics);
    ui->antialiasing_combobox->setEnabled(hardware_graphics);
    UpdateShaderVisibility(graphics_api);
    ui->screen_look_combobox->setEnabled(hardware_graphics);
    ui->screen_look_adjust->setEnabled(hardware_graphics);
    ui->preset_enhanced->setEnabled(hardware_graphics); // The effects need a graphics card

    connect(ui->preset_original, &QPushButton::clicked, this,
            [this] { ChoosePreset(Fusion::Presets::Choice::Original); });
    connect(ui->preset_enhanced, &QPushButton::clicked, this,
            [this] { ChoosePreset(Fusion::Presets::Choice::Enhanced); });
    connect(ui->screen_look_combobox, &QComboBox::currentIndexChanged, this,
            &ConfigureEnhancements::DescribeScreenLook);
    connect(ui->screen_look_combobox, &QComboBox::activated, this,
            [this] { screen_look_chosen = true; });
    connect(ui->screen_look_adjust, &QPushButton::clicked, this,
            &ConfigureEnhancements::AdjustScreenLook);

    // TODO(wunk): MSAA requires GPU capabilities to be understood at config-time before the backend
    // has actually been created. Disable all UI MSAA options until this feature is available.
    // Hide all AntiAliasing options that involve MSAA.
    QListView* combobox_view = qobject_cast<QListView*>(ui->antialiasing_combobox->view());
    for (int item_index = 0; item_index < ui->antialiasing_combobox->count(); ++item_index) {
        if (Settings::GetAntiAliasingSampleCount(
                static_cast<Settings::AntiAliasingMethod>(item_index)) > 1) {
            combobox_view->setRowHidden(item_index, true);
            ui->antialiasing_combobox->setItemData(item_index, 0, Qt::UserRole - 1);
        }
    }

    connect(ui->render_3d_combobox, qOverload<int>(&QComboBox::currentIndexChanged), this,
            [this](int currentIndex) {
                updateShaders(static_cast<Settings::StereoRenderOption>(currentIndex));
            });
    // Fusion3DS: without depth, a 3D mode shows a flat picture twice. So the first mode the player
    // picks brings half of the depth, and Off takes it away again, as games draw twice for it.
    connect(ui->render_3d_combobox, qOverload<int>(&QComboBox::activated), this, [this](int index) {
        constexpr int HalfDepth = 50;
        const bool is_on =
            static_cast<Settings::StereoRenderOption>(index) != Settings::StereoRenderOption::Off;
        if (is_on && ui->factor_3d->value() == 0) {
            ui->factor_3d->setValue(HalfDepth);
        } else if (!is_on && ui->factor_3d->value() == HalfDepth) {
            ui->factor_3d->setValue(0);
        }
    });

    ui->toggle_preload_textures->setEnabled(ui->toggle_custom_textures->isChecked());
    ui->toggle_async_custom_loading->setEnabled(ui->toggle_custom_textures->isChecked());
    connect(ui->toggle_custom_textures, &QCheckBox::toggled, this, [this] {
        ui->toggle_preload_textures->setEnabled(ui->toggle_custom_textures->isChecked());
        ui->toggle_async_custom_loading->setEnabled(ui->toggle_custom_textures->isChecked());
        if (!ui->toggle_preload_textures->isEnabled())
            ui->toggle_preload_textures->setChecked(false);
    });
}

ConfigureEnhancements::~ConfigureEnhancements() = default;

void ConfigureEnhancements::SetConfiguration() {
    ShowPresetNote({});

    if (!Settings::IsConfiguringGlobal()) {
        ConfigurationShared::SetPerGameSetting(ui->resolution_factor_combobox,
                                               &Settings::values.resolution_factor);
        ConfigurationShared::SetPerGameSetting(ui->antialiasing_combobox,
                                               &Settings::values.antialiasing);
        ConfigurationShared::SetPerGameSetting(ui->texture_filter_combobox,
                                               &Settings::values.texture_filter);
        ConfigurationShared::SetPerGameSetting(ui->widescreen_combobox,
                                               &Settings::values.widescreen);
        ConfigurationShared::SetHighlight(ui->widget_resolution,
                                          !Settings::values.resolution_factor.UsingGlobal());
        ConfigurationShared::SetHighlight(ui->widget_antialiasing,
                                          !Settings::values.antialiasing.UsingGlobal());
        ConfigurationShared::SetHighlight(ui->widget_widescreen,
                                          !Settings::values.widescreen.UsingGlobal());
        ConfigurationShared::SetPerGameSetting(ui->ambient_occlusion_combobox,
                                               &Settings::values.ambient_occlusion);
        ConfigurationShared::SetPerGameSetting(ui->rim_light_combobox, &Settings::values.rim_light);
        ConfigurationShared::SetPerGameSetting(ui->sun_shadows_combobox,
                                               &Settings::values.sun_shadows);
        ConfigurationShared::SetHighlight(ui->widget_ambient_occlusion,
                                          !Settings::values.ambient_occlusion.UsingGlobal());
        ConfigurationShared::SetHighlight(ui->widget_rim_light,
                                          !Settings::values.rim_light.UsingGlobal());
        ConfigurationShared::SetHighlight(ui->widget_sun_shadows,
                                          !Settings::values.sun_shadows.UsingGlobal());
        ConfigurationShared::SetHighlight(ui->widget_texture_filter,
                                          !Settings::values.texture_filter.UsingGlobal());
        const auto& screen_look = Settings::values.screen_look;
        ScreenLooks::Select(*ui->screen_look_combobox, Fusion::Look::Parse(screen_look.GetValue()));
        if (screen_look.UsingGlobal()) {
            ui->screen_look_combobox->setCurrentIndex(ConfigurationShared::USE_GLOBAL_INDEX);
        }
        ConfigurationShared::SetHighlight(ui->widget_screen_look, !screen_look.UsingGlobal());
    } else {
        ui->resolution_factor_combobox->setCurrentIndex(
            Settings::values.resolution_factor.GetValue());
        ui->antialiasing_combobox->setCurrentIndex(
            static_cast<int>(Settings::values.antialiasing.GetValue()));
        ui->widescreen_combobox->setCurrentIndex(
            static_cast<int>(Settings::values.widescreen.GetValue()));
        ui->ambient_occlusion_combobox->setCurrentIndex(
            static_cast<int>(Settings::values.ambient_occlusion.GetValue()));
        ui->rim_light_combobox->setCurrentIndex(
            static_cast<int>(Settings::values.rim_light.GetValue()));
        ui->sun_shadows_combobox->setCurrentIndex(
            static_cast<int>(Settings::values.sun_shadows.GetValue()));
        ui->texture_filter_combobox->setCurrentIndex(
            static_cast<int>(Settings::values.texture_filter.GetValue()));
        ScreenLooks::Select(*ui->screen_look_combobox,
                            Fusion::Look::Parse(Settings::values.screen_look.GetValue()));
    }
    DescribeScreenLook();

    ui->render_3d_combobox->setCurrentIndex(
        static_cast<int>(Settings::values.render_3d.GetValue()));
    ui->swap_eyes_3d->setChecked(Settings::values.swap_eyes_3d.GetValue());
    ui->factor_3d->setValue(Settings::values.factor_3d.GetValue());
    ui->mono_rendering_eye->setCurrentIndex(
        static_cast<int>(Settings::values.mono_render_option.GetValue()));
    updateShaders(Settings::values.render_3d.GetValue());
    ui->toggle_linear_filter->setChecked(Settings::values.filter_mode.GetValue());
    ui->use_integer_scaling->setChecked(Settings::values.use_integer_scaling.GetValue());
    ui->toggle_dump_textures->setChecked(Settings::values.dump_textures.GetValue());
    ui->toggle_custom_textures->setChecked(Settings::values.custom_textures.GetValue());
    ui->toggle_preload_textures->setChecked(Settings::values.preload_textures.GetValue());
    ui->toggle_async_custom_loading->setChecked(Settings::values.async_custom_loading.GetValue());
    ui->disable_right_eye_render->setChecked(Settings::values.disable_right_eye_render.GetValue());
    ui->smooth_motion->setChecked(Settings::values.smooth_motion.GetValue());
    ui->smooth_models->setChecked(Settings::values.smooth_models.GetValue());
    ui->lighter_effects->setChecked(Settings::values.lighter_effects.GetValue());
}

void ConfigureEnhancements::updateShaders(Settings::StereoRenderOption stereo_option) {
    ui->shader_combobox->clear();
    ui->shader_combobox->setEnabled(true);

    if (stereo_option == Settings::StereoRenderOption::Interlaced ||
        stereo_option == Settings::StereoRenderOption::ReverseInterlaced) {
        ui->shader_combobox->addItem(QStringLiteral("Horizontal (builtin)"));
        ui->shader_combobox->setCurrentIndex(0);
        ui->shader_combobox->setEnabled(false);
        return;
    }

    std::string current_shader;
    if (stereo_option == Settings::StereoRenderOption::Anaglyph) {
        ui->shader_combobox->addItem(QStringLiteral("Dubois (builtin)"));
        current_shader = Settings::values.anaglyph_shader_name.GetValue();
    } else {
        ui->shader_combobox->addItem(QStringLiteral("None (builtin)"));
        current_shader = Settings::values.pp_shader_name.GetValue();
    }

    ui->shader_combobox->setCurrentIndex(0);

#ifdef ENABLE_OPENGL
    for (const auto& shader : OpenGL::GetPostProcessingShaderList(
             stereo_option == Settings::StereoRenderOption::Anaglyph)) {
        ui->shader_combobox->addItem(QString::fromStdString(shader));
        if (current_shader == shader)
            ui->shader_combobox->setCurrentIndex(ui->shader_combobox->count() - 1);
    }
#endif
}

void ConfigureEnhancements::UpdateShaderVisibility(Settings::GraphicsAPI graphics_api) {
#ifdef ENABLE_OPENGL
    const bool is_used = graphics_api == Settings::GraphicsAPI::OpenGL;
#else
    const bool is_used = false;
#endif
    // There is one choice for all games
    ui->widget_shader->setVisible(is_used && Settings::IsConfiguringGlobal());
}

void ConfigureEnhancements::RetranslateUI() {
    ui->retranslateUi(this);
    ScreenLooks::Retranslate(*ui->screen_look_combobox);
    DescribeScreenLook();
    DescribePresets();
}

void ConfigureEnhancements::SetEnhancedScale(u32 scale) {
    enhanced_scale = scale;
    DescribePresets();
}

void ConfigureEnhancements::DescribePresets() {
    ui->preset_enhanced->setToolTip(
        tr("Turns on Smooth Motion, Smooth Models, Ambient Occlusion, Rim Light and Sun Shadows, "
           "and raises the resolution to %1x. A higher one stays, and so does \"Auto\".")
            .arg(enhanced_scale));
}

void ConfigureEnhancements::ShowPresetNote(const QString& text) {
    ui->preset_note->setText(text);
    ui->preset_note->setVisible(!text.isEmpty());
}

void ConfigureEnhancements::ChoosePreset(Fusion::Presets::Choice choice) {
    using namespace Fusion::Presets;
    const auto& values = Settings::values;
    const bool enhanced = choice == Choice::Enhanced;
    const auto resolution = static_cast<u32>(ui->resolution_factor_combobox->currentIndex());
    const Values wanted = enhanced ? Enhanced(enhanced_scale, resolution) : Original();

    // What the running game has for itself is not what is set for all games
    bool all = true;
    const auto select = [&all](const auto& setting, QComboBox* list, auto value) {
        if (setting.UsingGlobal()) {
            list->setCurrentIndex(static_cast<int>(value));
        } else {
            all = false;
        }
    };
    const auto check = [&all](const auto& setting, QCheckBox* box, bool value) {
        if (setting.UsingGlobal()) {
            box->setChecked(value);
        } else {
            all = false;
        }
    };
    select(values.resolution_factor, ui->resolution_factor_combobox, wanted.resolution);
    check(values.smooth_motion, ui->smooth_motion, wanted.smooth_motion);
    check(values.smooth_models, ui->smooth_models, wanted.smooth_models);
    select(values.ambient_occlusion, ui->ambient_occlusion_combobox, wanted.ambient_occlusion);
    select(values.rim_light, ui->rim_light_combobox, wanted.rim_light);
    select(values.sun_shadows, ui->sun_shadows_combobox, wanted.sun_shadows);

    QStringList notes;
    const auto method =
        static_cast<Settings::AntiAliasingMethod>(ui->antialiasing_combobox->currentIndex());
    if (enhanced && values.antialiasing.UsingGlobal() &&
        Settings::GetAntiAliasingSampleCount(method) > 1) {
        ui->antialiasing_combobox->setCurrentIndex(
            static_cast<int>(Settings::AntiAliasingMethod::None));
        notes += tr("Hardware anti-aliasing was switched off, because the light and shadow effects "
                    "do not work with it.");
    }
    if (!all) {
        notes += tr("Settings that the running game has for itself stay as they are. To change all "
                    "of them, do this without a game.");
    }
    ShowPresetNote(notes.join(QLatin1Char('\n')));
    chosen_preset = choice;
}

Fusion::Look::ScreenLook ConfigureEnhancements::ChosenScreenLook() const {
    return ScreenLooks::Selected(*ui->screen_look_combobox)
        .value_or(Fusion::Look::Parse(Settings::values.screen_look.GetValue(true)));
}

void ConfigureEnhancements::DescribeScreenLook() {
    ui->screen_look_description->setText(ScreenLooks::DescribeWithNeeds(ChosenScreenLook()));
}

void ConfigureEnhancements::AdjustScreenLook() {
    ScreenLooks::Window window(ChosenScreenLook(), this);
    if (Popups::Exec(window) != QDialog::Accepted) {
        return;
    }
    ScreenLooks::Select(*ui->screen_look_combobox, window.GetLook());
    screen_look_chosen = true;
    if (!Settings::IsConfiguringGlobal()) {
        ConfigurationShared::SetHighlight(ui->widget_screen_look, true);
    }
}

void ConfigureEnhancements::ApplyConfiguration() {
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.resolution_factor,
                                             ui->resolution_factor_combobox);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.antialiasing,
                                             ui->antialiasing_combobox);
    Settings::values.render_3d =
        static_cast<Settings::StereoRenderOption>(ui->render_3d_combobox->currentIndex());
    Settings::values.swap_eyes_3d = ui->swap_eyes_3d->isChecked();
    Settings::values.factor_3d = ui->factor_3d->value();
    Settings::values.mono_render_option =
        static_cast<Settings::MonoRenderOption>(ui->mono_rendering_eye->currentIndex());
    // A choice that was made with OpenGL is kept while another renderer is used
    if (!ui->widget_shader->isHidden()) {
        const std::string shader = ui->shader_combobox->currentText().toStdString();
        switch (Settings::values.render_3d.GetValue()) {
        case Settings::StereoRenderOption::Anaglyph:
            Settings::values.anaglyph_shader_name = shader;
            break;
        case Settings::StereoRenderOption::Interlaced:
        case Settings::StereoRenderOption::ReverseInterlaced:
            // Always the builtin one
            break;
        default:
            Settings::values.pp_shader_name = shader;
        }
    }

    ConfigurationShared::ApplyPerGameSetting(&Settings::values.filter_mode,
                                             ui->toggle_linear_filter, linear_filter);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.use_integer_scaling,
                                             ui->use_integer_scaling, use_integer_scaling);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.texture_filter,
                                             ui->texture_filter_combobox);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.widescreen, ui->widescreen_combobox);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.ambient_occlusion,
                                             ui->ambient_occlusion_combobox);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.rim_light, ui->rim_light_combobox);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.sun_shadows,
                                             ui->sun_shadows_combobox);
    if (!Settings::IsConfiguringGlobal() && Settings::values.sun_shadows.UsingGlobal()) {
        // The rest of the sun belongs to it. See View > Sun shadows...
        Settings::values.sun_direction.SetGlobal(true);
        Settings::values.sun_height.SetGlobal(true);
        Settings::values.sun_darkness.SetGlobal(true);
    }
    ConfigurationShared::ApplyPerGameSetting(
        &Settings::values.screen_look, ui->screen_look_combobox,
        [this](int) { return Fusion::Look::ToText(ChosenScreenLook()); });
    if (std::exchange(screen_look_chosen, false)) {
        Fusion::Look::EndTrial(); // The hotkey can have shown another one until now
    }
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.dump_textures,
                                             ui->toggle_dump_textures, dump_textures);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.custom_textures,
                                             ui->toggle_custom_textures, custom_textures);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.preload_textures,
                                             ui->toggle_preload_textures, preload_textures);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.async_custom_loading,
                                             ui->toggle_async_custom_loading, async_custom_loading);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.disable_right_eye_render,
                                             ui->disable_right_eye_render,
                                             disable_right_eye_render);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.smooth_motion, ui->smooth_motion,
                                             smooth_motion);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.smooth_models, ui->smooth_models,
                                             smooth_models);
    ConfigurationShared::ApplyPerGameSetting(&Settings::values.lighter_effects, ui->lighter_effects,
                                             lighter_effects);
    if (const auto choice = std::exchange(chosen_preset, {})) {
        UISettings::values.watch_speed = *choice == Fusion::Presets::Choice::Enhanced;
    }
}

void ConfigureEnhancements::SetupPerGameUI() {
    // Block the global settings if a game is currently running that overrides them
    if (Settings::IsConfiguringGlobal()) {
        ui->widget_resolution->setEnabled(Settings::values.resolution_factor.UsingGlobal());
        ui->widget_antialiasing->setEnabled(Settings::values.antialiasing.UsingGlobal());
        ui->widget_texture_filter->setEnabled(Settings::values.texture_filter.UsingGlobal());
        ui->widget_widescreen->setEnabled(Settings::values.widescreen.UsingGlobal());
        ui->widget_ambient_occlusion->setEnabled(Settings::values.ambient_occlusion.UsingGlobal());
        ui->widget_rim_light->setEnabled(Settings::values.rim_light.UsingGlobal());
        ui->widget_sun_shadows->setEnabled(Settings::values.sun_shadows.UsingGlobal());
        ui->widget_screen_look->setEnabled(Settings::values.screen_look.UsingGlobal());
        ui->toggle_linear_filter->setEnabled(Settings::values.filter_mode.UsingGlobal());
        ui->use_integer_scaling->setEnabled(Settings::values.use_integer_scaling.UsingGlobal());
        ui->toggle_dump_textures->setEnabled(Settings::values.dump_textures.UsingGlobal());
        ui->toggle_custom_textures->setEnabled(Settings::values.custom_textures.UsingGlobal());
        ui->toggle_preload_textures->setEnabled(Settings::values.preload_textures.UsingGlobal());
        ui->toggle_async_custom_loading->setEnabled(
            Settings::values.async_custom_loading.UsingGlobal());
        ui->disable_right_eye_render->setEnabled(
            Settings::values.disable_right_eye_render.UsingGlobal());
        ui->smooth_motion->setEnabled(Settings::values.smooth_motion.UsingGlobal());
        ui->smooth_models->setEnabled(Settings::values.smooth_models.UsingGlobal());
        ui->lighter_effects->setEnabled(Settings::values.lighter_effects.UsingGlobal());
        return;
    }

    // There is one choice for all games
    ui->render_3d_combobox->setEnabled(false);
    ui->swap_eyes_3d->setEnabled(false);
    ui->factor_3d->setEnabled(false);
    ui->mono_rendering_eye->setEnabled(false);

    ui->widget_shader->setVisible(false);
    ui->widget_presets->setVisible(false);

    ConfigurationShared::SetColoredTristate(ui->toggle_linear_filter, Settings::values.filter_mode,
                                            linear_filter);
    ConfigurationShared::SetColoredTristate(
        ui->use_integer_scaling, Settings::values.use_integer_scaling, use_integer_scaling);
    ConfigurationShared::SetColoredTristate(ui->toggle_dump_textures,
                                            Settings::values.dump_textures, dump_textures);
    ConfigurationShared::SetColoredTristate(ui->toggle_custom_textures,
                                            Settings::values.custom_textures, custom_textures);
    ConfigurationShared::SetColoredTristate(ui->toggle_preload_textures,
                                            Settings::values.preload_textures, preload_textures);
    ConfigurationShared::SetColoredTristate(ui->toggle_async_custom_loading,
                                            Settings::values.async_custom_loading,
                                            async_custom_loading);
    ConfigurationShared::SetColoredTristate(ui->disable_right_eye_render,
                                            Settings::values.disable_right_eye_render,
                                            disable_right_eye_render);
    ConfigurationShared::SetColoredTristate(ui->smooth_motion, Settings::values.smooth_motion,
                                            smooth_motion);
    ConfigurationShared::SetColoredTristate(ui->smooth_models, Settings::values.smooth_models,
                                            smooth_models);
    ConfigurationShared::SetColoredTristate(ui->lighter_effects, Settings::values.lighter_effects,
                                            lighter_effects);

    ConfigurationShared::SetColoredComboBox(
        ui->resolution_factor_combobox, ui->widget_resolution,
        static_cast<int>(Settings::values.resolution_factor.GetValue(true)));

    ConfigurationShared::SetColoredComboBox(
        ui->antialiasing_combobox, ui->widget_antialiasing,
        static_cast<int>(Settings::values.antialiasing.GetValue(true)));

    ConfigurationShared::SetColoredComboBox(
        ui->widescreen_combobox, ui->widget_widescreen,
        static_cast<int>(Settings::values.widescreen.GetValue(true)));

    ConfigurationShared::SetColoredComboBox(
        ui->ambient_occlusion_combobox, ui->widget_ambient_occlusion,
        static_cast<int>(Settings::values.ambient_occlusion.GetValue(true)));
    ConfigurationShared::SetColoredComboBox(
        ui->rim_light_combobox, ui->widget_rim_light,
        static_cast<int>(Settings::values.rim_light.GetValue(true)));
    ConfigurationShared::SetColoredComboBox(
        ui->sun_shadows_combobox, ui->widget_sun_shadows,
        static_cast<int>(Settings::values.sun_shadows.GetValue(true)));

    ConfigurationShared::SetColoredComboBox(
        ui->texture_filter_combobox, ui->widget_texture_filter,
        static_cast<int>(Settings::values.texture_filter.GetValue(true)));

    // Its entries have no numbers. This one selects the look for all games
    ScreenLooks::Select(*ui->screen_look_combobox,
                        Fusion::Look::Parse(Settings::values.screen_look.GetValue(true)));
    ConfigurationShared::SetColoredComboBox(ui->screen_look_combobox, ui->widget_screen_look,
                                            ui->screen_look_combobox->currentIndex());
}
