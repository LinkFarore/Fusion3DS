// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QPixmap>
#include <QSize>

namespace Fusion::Launcher {

/// The same small scene (tools/lantern-isle), drawn by Fusion3DS with the settings of each choice
enum class ChoicePicture {
    Original,
    Enhanced,
};

/// Width by height
constexpr double CHOICE_RATIO = 5.0 / 3.0;

/// One of the pictures with round corners. Where `size` has another shape, the sides or the top and
/// bottom are cut off. The size is in points, with `ratio` pixels each. Empty if there is none.
QPixmap PictureOf(ChoicePicture picture, const QSize& size, double radius, double ratio);

} // namespace Fusion::Launcher
