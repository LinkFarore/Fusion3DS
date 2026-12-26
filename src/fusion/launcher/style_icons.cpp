// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <QApplication>
#include <QIconEngine>
#include <QPainter>
#include <QPainterPath>
#include "fusion/launcher/look.h"
#include "fusion/launcher/style.h"
#include "fusion/launcher/style_icons.h"

namespace Fusion::Launcher {

namespace {

QPainterPath FolderPath(double top) {
    QPainterPath path;
    path.moveTo(0.08, top + 0.07);
    path.quadTo(0.08, top, 0.15, top);
    path.lineTo(0.37, top);
    path.lineTo(0.46, top + 0.10);
    path.lineTo(0.85, top + 0.10);
    path.quadTo(0.92, top + 0.10, 0.92, top + 0.17);
    path.lineTo(0.92, 0.75);
    path.quadTo(0.92, 0.82, 0.85, 0.82);
    path.lineTo(0.15, 0.82);
    path.quadTo(0.08, 0.82, 0.08, 0.75);
    path.closeSubpath();
    return path;
}

QPainterPath FilePath() {
    QPainterPath path;
    path.moveTo(0.20, 0.14);
    path.quadTo(0.20, 0.07, 0.27, 0.07);
    path.lineTo(0.56, 0.07);
    path.lineTo(0.82, 0.33);
    path.lineTo(0.82, 0.86);
    path.quadTo(0.82, 0.93, 0.75, 0.93);
    path.lineTo(0.27, 0.93);
    path.quadTo(0.20, 0.93, 0.20, 0.86);
    path.closeSubpath();
    return path;
}

QColor ink; ///< See IconInk

/// White where it can be seen.
QColor SignOn(const QColor& color) {
    return Tone::Contrast(Qt::white, color) >= 3.0 ? QColor(Qt::white) : QColor(24, 24, 28);
}

class SignEngine final : public QIconEngine {
public:
    explicit SignEngine(Sign sign_) : sign{sign_} {}

    void paint(QPainter* painter, const QRect& area, QIcon::Mode mode, QIcon::State) override {
        const Style* const style = CurrentStyle();
        // A search field that is as old as the home screen keeps its cross without it
        Look plain;
        plain.text = plain.muted = plain.on_accent = plain.disabled =
            QApplication::palette().color(QPalette::Text);
        const Look& look = style ? style->GetLook() : plain;
        const QColor color = ink.isValid()             ? ink
                             : mode == QIcon::Disabled ? look.disabled
                             : mode == QIcon::Selected ? look.on_accent
                                                       : look.text;
        const double side = std::min(area.width(), area.height());
        const QPointF middle = QRectF(area).center();
        painter->save();
        if (mode == QIcon::Disabled && !ink.isValid()) {
            painter->setOpacity(painter->opacity() * 0.7);
        }
        PaintSign(*painter, sign, QRectF(middle.x() - side / 2, middle.y() - side / 2, side, side),
                  color, look);
        painter->restore();
    }

    QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override {
        QPixmap picture(size);
        picture.fill(Qt::transparent);
        QPainter painter(&picture);
        paint(&painter, QRect(QPoint(0, 0), size), mode, state);
        return picture;
    }

    QIconEngine* clone() const override {
        return new SignEngine(sign);
    }

private:
    Sign sign;
};

Sign SignOf(QStyle::StandardPixmap standard) {
    switch (standard) {
    case QStyle::SP_MessageBoxInformation:
    case QStyle::SP_DialogHelpButton:
        return Sign::Information;
    case QStyle::SP_MessageBoxQuestion:
        return Sign::Question;
    case QStyle::SP_MessageBoxWarning:
        return Sign::Warning;
    case QStyle::SP_MessageBoxCritical:
        return Sign::Critical;
    case QStyle::SP_ArrowUp:
    case QStyle::SP_FileDialogToParent:
    case QStyle::SP_TitleBarShadeButton:
        return Sign::Up;
    case QStyle::SP_ArrowDown:
    case QStyle::SP_TitleBarUnshadeButton:
    case QStyle::SP_ToolBarVerticalExtensionButton:
        return Sign::Down;
    case QStyle::SP_ArrowLeft:
    case QStyle::SP_ArrowBack:
    case QStyle::SP_FileDialogBack:
        return Sign::Left;
    case QStyle::SP_ArrowRight:
    case QStyle::SP_ArrowForward:
    case QStyle::SP_ToolBarHorizontalExtensionButton:
        return Sign::Right;
    case QStyle::SP_DialogOkButton:
    case QStyle::SP_DialogYesButton:
    case QStyle::SP_DialogApplyButton:
        return Sign::Check;
    case QStyle::SP_TitleBarCloseButton:
    case QStyle::SP_DockWidgetCloseButton:
    case QStyle::SP_TabCloseButton:
    case QStyle::SP_DialogCloseButton:
    case QStyle::SP_DialogCancelButton:
    case QStyle::SP_DialogNoButton:
    case QStyle::SP_LineEditClearButton:
    case QStyle::SP_BrowserStop:
        return Sign::Close;
    case QStyle::SP_TitleBarMinButton:
        return Sign::Minimize;
    case QStyle::SP_TitleBarMaxButton:
        return Sign::Maximize;
    case QStyle::SP_TitleBarNormalButton:
        return Sign::Restore;
    case QStyle::SP_DirIcon:
    case QStyle::SP_DirClosedIcon:
    case QStyle::SP_DirLinkIcon:
        return Sign::Folder;
    case QStyle::SP_DirOpenIcon:
    case QStyle::SP_DirLinkOpenIcon:
    case QStyle::SP_DialogOpenButton:
        return Sign::FolderOpen;
    case QStyle::SP_FileDialogNewFolder:
        return Sign::NewFolder;
    case QStyle::SP_FileIcon:
    case QStyle::SP_FileLinkIcon:
        return Sign::File;
    case QStyle::SP_DirHomeIcon:
        return Sign::Home;
    case QStyle::SP_ComputerIcon:
    case QStyle::SP_DesktopIcon:
        return Sign::Computer;
    case QStyle::SP_DriveFDIcon:
    case QStyle::SP_DriveHDIcon:
    case QStyle::SP_DriveCDIcon:
    case QStyle::SP_DriveDVDIcon:
    case QStyle::SP_DriveNetIcon:
        return Sign::Drive;
    case QStyle::SP_TrashIcon:
    case QStyle::SP_DialogDiscardButton:
        return Sign::Trash;
    case QStyle::SP_DialogSaveButton:
        return Sign::Save;
    case QStyle::SP_BrowserReload:
    case QStyle::SP_DialogResetButton:
    case QStyle::SP_RestoreDefaultsButton:
        return Sign::Reload;
    case QStyle::SP_FileDialogDetailedView:
    case QStyle::SP_FileDialogInfoView:
    case QStyle::SP_FileDialogContentsView:
        return Sign::Details;
    case QStyle::SP_FileDialogListView:
        return Sign::List;
    default:
        return Sign::None;
    }
}

} // Anonymous namespace

void PaintChevron(QPainter& painter, Qt::ArrowType direction, const QPointF& center, double size,
                  const QColor& color, double width) {
    const double wide = size * 0.5, deep = size * 0.27;
    std::array<QPointF, 3> points;
    switch (direction) {
    case Qt::UpArrow:
        points = {QPointF(-wide, deep), QPointF(0, -deep), QPointF(wide, deep)};
        break;
    case Qt::LeftArrow:
        points = {QPointF(deep, -wide), QPointF(-deep, 0), QPointF(deep, wide)};
        break;
    case Qt::RightArrow:
        points = {QPointF(-deep, -wide), QPointF(deep, 0), QPointF(-deep, wide)};
        break;
    default:
        points = {QPointF(-wide, -deep), QPointF(0, deep), QPointF(wide, -deep)};
        break;
    }
    for (QPointF& point : points) {
        point += center;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter.drawPolyline(points.data(), static_cast<int>(points.size()));
    painter.restore();
}

void PaintSign(QPainter& painter, Sign sign, const QRectF& area, const QColor& color,
               const Look& look) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(area.topLeft());
    painter.scale(area.width(), area.height());
    const auto line = [&](double width) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    };
    const auto fill = [&](const QColor& with) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(with);
    };
    const auto polyline = [&](std::initializer_list<QPointF> points) {
        painter.drawPolyline(std::data(points), static_cast<int>(points.size()));
    };
    const auto bar = [&](double x, double y, double w, double h) {
        const double round = std::min(w, h) / 2;
        painter.drawRoundedRect(QRectF(x, y, w, h), round, round);
    };
    // A disc with some light from above
    const auto disc = [&](const QColor& with) {
        QLinearGradient gradient(0, 0, 0, 1);
        gradient.setColorAt(0, Tone::Mix(with, Qt::white, 0.16));
        gradient.setColorAt(1, with);
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawEllipse(QRectF(0.03, 0.03, 0.94, 0.94));
    };

    // On a card, folders have the accent. Elsewhere it might be the color of the ground
    const bool on_card = !ink.isValid() && (color == look.text || color == look.disabled);
    const QColor front = on_card ? look.accent : color;
    const QColor back =
        on_card ? Tone::Mix(look.accent, look.raised, 0.25) : Tone::Faded(color, 0.65);

    switch (sign) {
    case Sign::None:
        break;
    case Sign::Information:
        disc(look.accent);
        fill(look.on_accent);
        painter.drawEllipse(QPointF(0.5, 0.29), 0.075, 0.075);
        bar(0.435, 0.43, 0.13, 0.34);
        break;
    case Sign::Question: {
        disc(look.accent);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(look.on_accent, 0.12, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        QPainterPath path;
        path.moveTo(0.355, 0.375);
        path.cubicTo(0.36, 0.17, 0.66, 0.18, 0.65, 0.39);
        path.cubicTo(0.64, 0.50, 0.50, 0.48, 0.50, 0.605);
        painter.drawPath(path);
        fill(look.on_accent);
        painter.drawEllipse(QPointF(0.5, 0.765), 0.072, 0.072);
        break;
    }
    case Sign::Warning: {
        QPainterPath path;
        path.moveTo(0.5, 0.14);
        path.lineTo(0.90, 0.84);
        path.lineTo(0.10, 0.84);
        path.closeSubpath();
        painter.setPen(QPen(look.warning, 0.14, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(look.warning);
        painter.drawPath(path);
        fill(SignOn(look.warning));
        bar(0.44, 0.33, 0.12, 0.28);
        painter.drawEllipse(QPointF(0.5, 0.735), 0.068, 0.068);
        break;
    }
    case Sign::Critical:
        disc(look.danger);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(SignOn(look.danger), 0.12, Qt::SolidLine, Qt::RoundCap));
        painter.drawLine(QPointF(0.35, 0.35), QPointF(0.65, 0.65));
        painter.drawLine(QPointF(0.65, 0.35), QPointF(0.35, 0.65));
        break;
    case Sign::Up:
        line(0.14);
        polyline({{0.22, 0.63}, {0.50, 0.36}, {0.78, 0.63}});
        break;
    case Sign::Down:
        line(0.14);
        polyline({{0.22, 0.37}, {0.50, 0.64}, {0.78, 0.37}});
        break;
    case Sign::Left:
        line(0.14);
        polyline({{0.63, 0.22}, {0.36, 0.50}, {0.63, 0.78}});
        break;
    case Sign::Right:
        line(0.14);
        polyline({{0.37, 0.22}, {0.64, 0.50}, {0.37, 0.78}});
        break;
    case Sign::Check:
        line(0.15);
        polyline({{0.20, 0.53}, {0.42, 0.74}, {0.80, 0.30}});
        break;
    case Sign::Close:
        line(0.13);
        polyline({{0.26, 0.26}, {0.74, 0.74}});
        polyline({{0.74, 0.26}, {0.26, 0.74}});
        break;
    case Sign::Plus:
        line(0.13);
        polyline({{0.5, 0.18}, {0.5, 0.82}});
        polyline({{0.18, 0.5}, {0.82, 0.5}});
        break;
    case Sign::Minimize:
        line(0.12);
        polyline({{0.24, 0.72}, {0.76, 0.72}});
        break;
    case Sign::Maximize:
        line(0.10);
        painter.drawRoundedRect(QRectF(0.22, 0.22, 0.56, 0.56), 0.10, 0.10);
        break;
    case Sign::Restore:
        line(0.09);
        painter.drawRoundedRect(QRectF(0.18, 0.34, 0.48, 0.48), 0.09, 0.09);
        polyline({{0.38, 0.18}, {0.74, 0.18}, {0.82, 0.26}, {0.82, 0.62}});
        break;
    case Sign::Folder:
        fill(back);
        painter.drawPath(FolderPath(0.18));
        fill(front);
        painter.drawRoundedRect(QRectF(0.08, 0.37, 0.84, 0.45), 0.07, 0.07);
        break;
    case Sign::FolderOpen: {
        fill(back);
        painter.drawPath(FolderPath(0.18));
        fill(front);
        QPainterPath path;
        path.moveTo(0.25, 0.43);
        path.lineTo(0.98, 0.43);
        path.lineTo(0.86, 0.82);
        path.lineTo(0.10, 0.82);
        path.closeSubpath();
        painter.setPen(QPen(front, 0.05, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(path);
        break;
    }
    case Sign::NewFolder:
        line(0.085);
        painter.drawPath(FolderPath(0.18));
        polyline({{0.50, 0.42}, {0.50, 0.70}});
        polyline({{0.36, 0.56}, {0.64, 0.56}});
        break;
    case Sign::File:
        painter.setPen(
            QPen(on_card ? look.edge : color, 0.06, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(!on_card ? QColor(Qt::transparent) : look.dark ? look.raised : look.field);
        painter.drawPath(FilePath());
        polyline({{0.56, 0.08}, {0.56, 0.33}, {0.81, 0.33}});
        fill(front);
        bar(0.33, 0.50, 0.36, 0.07);
        bar(0.33, 0.66, 0.24, 0.07);
        break;
    case Sign::Home:
        line(0.09);
        polyline({{0.12, 0.50}, {0.50, 0.15}, {0.88, 0.50}});
        polyline({{0.24, 0.45}, {0.24, 0.84}, {0.76, 0.84}, {0.76, 0.45}});
        polyline({{0.50, 0.84}, {0.50, 0.62}});
        break;
    case Sign::Computer:
        line(0.085);
        painter.drawRoundedRect(QRectF(0.10, 0.17, 0.80, 0.52), 0.08, 0.08);
        polyline({{0.32, 0.86}, {0.68, 0.86}});
        polyline({{0.50, 0.70}, {0.50, 0.86}});
        break;
    case Sign::Drive:
        line(0.085);
        painter.drawRoundedRect(QRectF(0.10, 0.30, 0.80, 0.42), 0.09, 0.09);
        fill(color);
        painter.drawEllipse(QPointF(0.74, 0.51), 0.06, 0.06);
        break;
    case Sign::Trash:
        line(0.085);
        polyline({{0.15, 0.27}, {0.85, 0.27}});
        polyline({{0.38, 0.27}, {0.41, 0.14}, {0.59, 0.14}, {0.62, 0.27}});
        polyline({{0.24, 0.27}, {0.29, 0.86}, {0.71, 0.86}, {0.76, 0.27}});
        break;
    case Sign::Save:
        line(0.10);
        polyline({{0.50, 0.14}, {0.50, 0.60}});
        polyline({{0.30, 0.42}, {0.50, 0.61}, {0.70, 0.42}});
        polyline({{0.16, 0.62}, {0.16, 0.85}, {0.84, 0.85}, {0.84, 0.62}});
        break;
    case Sign::Reload: {
        line(0.10);
        painter.drawArc(QRectF(0.18, 0.18, 0.64, 0.64), 60 * 16, 285 * 16);
        fill(color);
        const std::array points{QPointF(0.62, 0.06), QPointF(0.90, 0.27), QPointF(0.60, 0.42)};
        painter.drawPolygon(points.data(), static_cast<int>(points.size()));
        break;
    }
    case Sign::Details:
    case Sign::List:
        fill(color);
        for (const double y : {0.20, 0.45, 0.70}) {
            bar(0.12, y, 0.11, 0.11);
            if (sign == Sign::Details) {
                bar(0.33, y, 0.30, 0.11);
                bar(0.72, y, 0.18, 0.11);
            } else {
                bar(0.33, y, 0.55, 0.11);
            }
        }
        break;
    }
    painter.restore();
}

IconInk::IconInk(const QColor& color) : before{ink} {
    ink = color;
}

IconInk::~IconInk() {
    ink = before;
}

QIcon SignIcon(QStyle::StandardPixmap standard) {
    const Sign sign = SignOf(standard);
    return sign == Sign::None ? QIcon{} : QIcon(new SignEngine(sign));
}

} // namespace Fusion::Launcher
