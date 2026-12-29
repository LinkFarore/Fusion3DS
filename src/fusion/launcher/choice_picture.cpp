// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include "common/logging/log.h"
#include "fusion/launcher/choice_picture.h"

// Needed for resources in a static library, and only allowed outside of namespaces
static void InitResources() {
    Q_INIT_RESOURCE(launcher_choice);
}

namespace Fusion::Launcher {

namespace {

const QImage& Whole(ChoicePicture picture) {
    static const std::array<QImage, 2> images = [] {
        InitResources();
        std::array<QImage, 2> read{QImage(QStringLiteral(":/choice/original.jpg")),
                                   QImage(QStringLiteral(":/choice/enhanced.jpg"))};
        for (const QImage& image : read) {
            if (image.isNull()) {
                LOG_ERROR(Frontend, "A picture for the choice of the look cannot be read");
            }
        }
        return read;
    }();
    return images[picture == ChoicePicture::Original ? 0 : 1];
}

} // Anonymous namespace

QPixmap PictureOf(ChoicePicture picture, const QSize& size, double radius, double ratio) {
    const QImage& whole = Whole(picture);
    const QSize pixels = (QSizeF(size) * ratio).toSize();
    if (whole.isNull() || pixels.isEmpty()) {
        return {};
    }
    const QImage scaled =
        whole.scaled(pixels, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    QPixmap result(pixels);
    result.fill(Qt::transparent);
    QPainter painter(&result);
    painter.setRenderHint(QPainter::Antialiasing);
    // As a brush, so that the corners get smooth edges
    QBrush brush(scaled);
    brush.setTransform(QTransform::fromTranslate((pixels.width() - scaled.width()) / 2,
                                                 (pixels.height() - scaled.height()) / 2));
    painter.setPen(Qt::NoPen);
    painter.setBrush(brush);
    painter.drawRoundedRect(QRect(QPoint(0, 0), pixels), radius * ratio, radius * ratio);
    painter.end();
    result.setDevicePixelRatio(ratio);
    return result;
}

} // namespace Fusion::Launcher
