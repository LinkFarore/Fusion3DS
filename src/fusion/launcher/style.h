// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <QProxyStyle>
#include "fusion/launcher/look.h"

class QStyleOptionButton;
class QStyleOptionComboBox;
class QStyleOptionGroupBox;
class QStyleOptionMenuItem;
class QStyleOptionSlider;
class QStyleOptionSpinBox;
class QStyleOptionTab;
class QStyleOptionToolButton;

namespace Fusion::Launcher {

class Motion;

/// Draws the controls of Qt (buttons, boxes, sliders, lists, menus ...) in the look of a theme, so
/// that settings and questions belong to the home screen. All sizes grow with the font of the
/// control.
class Style final : public QProxyStyle {
    Q_OBJECT

public:
    explicit Style(const Look& look);
    ~Style() override;

    const Look& GetLook() const {
        return look;
    }

    /// All widgets have to be painted anew after this.
    void SetLook(const Look& look);

    using QProxyStyle::polish;
    using QProxyStyle::unpolish;
    void polish(QWidget* widget) override;
    void unpolish(QWidget* widget) override;
    void polish(QPalette& palette) override;
    QPalette standardPalette() const override;

    int styleHint(StyleHint hint, const QStyleOption* option = nullptr,
                  const QWidget* widget = nullptr, QStyleHintReturn* data = nullptr) const override;
    int pixelMetric(PixelMetric metric, const QStyleOption* option = nullptr,
                    const QWidget* widget = nullptr) const override;
    QSize sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& contents,
                           const QWidget* widget = nullptr) const override;
    QRect subElementRect(SubElement element, const QStyleOption* option,
                         const QWidget* widget = nullptr) const override;
    QRect subControlRect(ComplexControl control, const QStyleOptionComplex* option, SubControl part,
                         const QWidget* widget = nullptr) const override;
    QIcon standardIcon(StandardPixmap standard, const QStyleOption* option = nullptr,
                       const QWidget* widget = nullptr) const override;
    QPixmap standardPixmap(StandardPixmap standard, const QStyleOption* option = nullptr,
                           const QWidget* widget = nullptr) const override;

    // style_paint.cpp
    void drawItemText(QPainter* painter, const QRect& area, int flags, const QPalette& palette,
                      bool enabled, const QString& text,
                      QPalette::ColorRole role = QPalette::NoRole) const override;
    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget = nullptr) const override;
    void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                     const QWidget* widget = nullptr) const override;
    void drawComplexControl(ComplexControl control, const QStyleOptionComplex* option,
                            QPainter* painter, const QWidget* widget = nullptr) const override;

protected:
    bool eventFilter(QObject* object, QEvent* event) override;

private:
    /// The color of the palette if somebody has changed it for this widget, otherwise `normal`.
    QColor Own(const QStyleOption* option, QPalette::ColorRole role, const QColor& normal) const;
    bool IsOurs(const QColor& color) const;
    double Hover(const QStyleOption* option, const QWidget* widget) const;
    double Press(const QStyleOption* option, const QWidget* widget, bool pressed) const;

    void PaintButton(QPainter& painter, const QStyleOptionButton& option,
                     const QWidget* widget) const;
    void PaintButtonLabel(QPainter& painter, const QStyleOptionButton& option,
                          const QWidget* widget) const;
    void PaintSwitch(QPainter& painter, const QStyleOption& option, const QWidget* widget) const;
    void PaintSmallBox(QPainter& painter, const QStyleOption& option, const QWidget* widget,
                       bool selected) const;
    void PaintRadio(QPainter& painter, const QStyleOption& option, const QWidget* widget) const;
    void PaintField(QPainter& painter, const QStyleOption& option, const QWidget* widget,
                    bool editable) const;
    void PaintFrame(QPainter& painter, const QStyleOption& option, const QWidget* widget) const;
    void PaintRow(QPainter& painter, const QStyleOption& option, const QWidget* widget) const;
    void PaintMenuItem(QPainter& painter, const QStyleOptionMenuItem& option,
                       const QWidget* widget) const;
    void PaintTab(QPainter& painter, const QStyleOptionTab& option, const QWidget* widget) const;
    void PaintTabLabel(QPainter& painter, const QStyleOptionTab& option,
                       const QWidget* widget) const;
    void PaintSlider(QPainter& painter, const QStyleOptionSlider& option,
                     const QWidget* widget) const;
    void PaintScrollBar(QPainter& painter, const QStyleOptionSlider& option,
                        const QWidget* widget) const;
    void PaintSpinBox(QPainter& painter, const QStyleOptionSpinBox& option,
                      const QWidget* widget) const;
    void PaintComboBox(QPainter& painter, const QStyleOptionComboBox& option,
                       const QWidget* widget) const;
    void PaintToolButton(QPainter& painter, const QStyleOptionToolButton& option,
                         const QWidget* widget) const;
    void PaintToolLabel(QPainter& painter, const QStyleOptionToolButton& option,
                        const QWidget* widget, const QRectF& area, const QColor& color) const;
    void PaintGroupBox(QPainter& painter, const QStyleOptionGroupBox& option,
                       const QWidget* widget) const;

    Look look;
    QPalette palette;
    Motion* const motion;
};

/// Gives the whole application this look, or changes it.
void UseStyle(const Theme& theme);

/// Gives the application the style back that it started with. Its style sheet is up to the caller.
void LeaveStyle();

/// Null while the application has its own style.
const Style* CurrentStyle();

/// Shows that a setting has a value of its own: with a colored field behind it, in its group.
void SetMarked(QWidget* widget, bool marked);

} // namespace Fusion::Launcher
