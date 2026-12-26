// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <optional>
#include "fusion/launcher/look.h"

namespace Fusion::Launcher {

namespace Tone {

QColor Mix(const QColor& from, const QColor& to, double part) {
    const auto mix = [part](int a, int b) {
        return static_cast<int>(std::lround(a + (b - a) * part));
    };
    return QColor(mix(from.red(), to.red()), mix(from.green(), to.green()),
                  mix(from.blue(), to.blue()));
}

QColor Faded(QColor color, double part) {
    color.setAlphaF(static_cast<float>(color.alphaF() * std::clamp(part, 0.0, 1.0)));
    return color;
}

} // namespace Tone

namespace {

using Tone::Mix;

const QColor INK(24, 24, 28); ///< Dark texts on something light

double Luminance(const QColor& color) {
    const auto linear = [](double value) {
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
           0.0722 * linear(color.blueF());
}

double LeastContrast(const QColor& color, std::initializer_list<QColor> backgrounds) {
    double least = 21;
    for (const QColor& background : backgrounds) {
        least = std::min(least, Tone::Contrast(color, background));
    }
    return least;
}

/// 0 for grey, 1 for a pure color.
double Colorful(const QColor& color) {
    const auto [least, most] = std::minmax({color.red(), color.green(), color.blue()});
    return (most - least) / 255.0;
}

double Distance(const QColor& a, const QColor& b) {
    return std::hypot(a.red() - b.red(), a.green() - b.green(), a.blue() - b.blue()) / 255.0;
}

QColor Middle(const Gradient& gradient) {
    return Mix(gradient.top, gradient.bottom, 0.5);
}

/// How much a button catches the eye.
double Loudness(const Gradient& gradient, const QColor& card) {
    const QColor middle = Middle(gradient);
    return (Tone::Contrast(middle, card) - 1) / 2 + Colorful(middle);
}

struct Accent {
    QColor color, on;
    double shift = 0; ///< How far it is from the color of the theme
};

/// Finds the closest color that stands out on the backgrounds, and on which a text can be read.
/// White texts are preferred, unless the color itself is a light one.
std::optional<Accent> MakeAccent(const QColor& color, std::initializer_list<QColor> backgrounds) {
    std::optional<Accent> best;
    for (const QColor& on : {QColor(Qt::white), INK}) {
        const QColor end = on == INK ? Qt::white : Qt::black;
        const double price = on == INK && Tone::Contrast(Qt::white, color) > 3.0 ? 0.3 : 0.0;
        for (int step = -60; step <= 90; ++step) {
            // Away from the text, or a little towards it
            const double part = std::abs(step) / 120.0;
            const QColor tried = Mix(color, step < 0 ? on : end, part);
            if (Tone::Contrast(tried, on) >= 4.5 && LeastContrast(tried, backgrounds) >= 3.0 &&
                (!best || part + price < best->shift)) {
                best = Accent{tried, on, part + price};
            }
        }
    }
    return best;
}

/// Makes a text readable on all of a gradient, which gives way a little if it has to.
void Fit(QColor& text, Gradient& gradient) {
    text = Tone::Readable(text, {gradient.top, Middle(gradient), gradient.bottom}, 4.5);
    const QColor away = Luminance(text) > 0.4 ? Qt::black : Qt::white;
    for (QColor* const end : {&gradient.top, &gradient.bottom}) {
        while (Tone::Contrast(text, *end) < 4.5) {
            *end = Mix(*end, away, 0.05);
        }
    }
}

} // Anonymous namespace

namespace Tone {

double Contrast(const QColor& a, const QColor& b) {
    const double first = Luminance(a), second = Luminance(b);
    return (std::max(first, second) + 0.05) / (std::min(first, second) + 0.05);
}

QColor FadedReadable(const QColor& color, const QColor& background, double part, double contrast) {
    while (part < 1 && Contrast(Mix(background, color, part), background) < contrast) {
        part += 0.05;
    }
    return Faded(color, part);
}

QColor Readable(const QColor& color, std::initializer_list<QColor> backgrounds, double contrast) {
    const QColor end = LeastContrast(Qt::white, backgrounds) > LeastContrast(Qt::black, backgrounds)
                           ? Qt::white
                           : Qt::black;
    for (int step = 0; step < 20; ++step) {
        const QColor tried = Mix(color, end, step / 20.0);
        if (LeastContrast(tried, backgrounds) >= contrast) {
            return tried;
        }
    }
    return end;
}

} // namespace Tone

Look LookOf(const Theme& theme) {
    Look look;
    QColor base(theme.card.red(), theme.card.green(), theme.card.blue());
    look.dark = Luminance(theme.card_text) > Luminance(base);
    if (look.dark) {
        while (Tone::Contrast(Qt::white, base) < 9.0) {
            base = Mix(base, Qt::black, 0.06);
        }
    } else {
        // A whole page in a strong color is too loud, and dark texts need a light one
        while (Colorful(base) > 0.4 || Luminance(base) < 0.52) {
            base = Mix(base, Qt::white, 0.06);
        }
    }

    // What is switched on. Some themes have a cursor that nobody would see on a light card.
    const auto accent_on = [&](const QColor& card, const QColor& raised, const QColor& field) {
        const auto own = MakeAccent(theme.accent, {card, raised, field});
        if (own && Colorful(theme.accent) > 0.2) {
            return *own;
        }
        std::optional<Accent> best;
        double least = 0.6;
        double order = 0;
        for (const QColor& color :
             {theme.cursor, Middle(theme.button), Middle(theme.back), theme.cursor_glow}) {
            const auto made = MakeAccent(color, {card, raised, field});
            if (made && Colorful(made->color) > 0.25 && made->shift + order < least) {
                least = made->shift + order;
                best = made;
            }
            order += 0.08;
        }
        if (best) {
            return *best;
        }
        return own ? *own
                   : Accent{look.dark ? QColor(Qt::white) : INK, look.dark ? INK : Qt::white};
    };

    if (look.dark) {
        look.card = base;
        // Not so light that an accent with white texts on it would get lost
        const QColor light = Mix(Middle(theme.back), Qt::white, 0.5);
        for (double part = 0.09; part >= 0.03; part -= 0.01) {
            look.raised = Mix(base, light, part);
            if (Luminance(look.raised) < 0.0265) {
                break;
            }
        }
        look.field = Mix(base, Qt::black, 0.32);
    } else {
        // Light groups lie on a page that has a little more color
        const double light = std::clamp((Luminance(base) - 0.8) / 0.2, 0.0, 1.0);
        look.card = Mix(base, Mix(theme.accent, Middle(theme.back), 0.3), 0.055 * light);
        look.raised = Mix(base, Qt::white, 0.45 + 0.2 * light);
        look.field = Mix(base, Qt::white, 0.86);
    }
    look.text = Tone::Readable(theme.card_text, {look.card, look.raised, look.field}, 7.0);
    look.muted = Tone::Readable(theme.card_muted, {look.card, look.raised, look.field}, 4.6);
    look.disabled = Mix(look.text, look.card, 0.55);
    look.line = Mix(look.card, look.text, look.dark ? 0.17 : 0.14);
    look.edge = Mix(look.card, look.text, look.dark ? 0.34 : 0.32);

    const Accent accent = accent_on(look.card, look.raised, look.field);
    look.accent = accent.color;
    look.on_accent = accent.on;
    // The cursor of the grid, if it can be seen here
    const QColor cursor = Tone::Readable(theme.cursor, {look.card, look.raised, look.field}, 3.0);
    look.focus =
        Distance(cursor, theme.cursor) < 0.25 && Colorful(cursor) > 0.25 ? cursor : look.accent;

    for (double part = 0.24; part >= 0.04; part -= 0.04) {
        look.marked = Mix(look.raised, look.accent, part);
        if (Tone::Contrast(look.text, look.marked) >= 5 &&
            Tone::Contrast(look.marked, look.raised) < (look.dark ? 1.7 : 1.4)) {
            break;
        }
    }

    look.back = theme.back;
    look.back_text = theme.back_text;
    look.back_border = look.line;
    if (const QColor middle = Middle(theme.back);
        Tone::Contrast(middle, look.card) > 2.4 || (!look.dark && Colorful(middle) > 0.45)) {
        // Dozens of them on a page must not shout
        const QColor ground = look.dark ? look.card : QColor(Qt::white);
        look.back = {Mix(ground, middle, look.dark ? 0.42 : 0.05),
                     Mix(ground, middle, look.dark ? 0.26 : 0.17)};
        look.back_border = Mix(look.card, middle, 0.35);
        look.back_text = look.dark ? look.text : Mix(middle, look.text, 0.6);
    }
    Fit(look.back_text, look.back);

    look.button = theme.button;
    look.button_border = theme.button_border;
    look.button_text = theme.button_text;
    if (Loudness(look.button, look.card) < Loudness(look.back, look.card) + 0.2) {
        // The main button has to look like one
        look.button = {Mix(look.accent, Qt::white, look.dark ? 0.06 : 0.1),
                       Mix(look.accent, Qt::black, look.on_accent == INK ? 0.04 : 0.14)};
        look.button_text = look.on_accent;
    }
    Fit(look.button_text, look.button);

    look.danger = Tone::Readable(QColor(0xE0, 0x3A, 0x3A), {look.card, look.raised}, 3.0);
    look.danger_text = Tone::Readable(look.danger, {look.card, look.raised, look.field}, 4.5);
    look.warning = Tone::Readable(QColor(0xE8, 0x9A, 0x1E), {look.card, look.raised}, 3.0);
    return look;
}

QPalette PaletteOf(const Look& look) {
    const QColor button = Middle(look.back);
    QPalette palette(button, look.card);
    palette.setColor(QPalette::Window, look.card);
    palette.setColor(QPalette::WindowText, look.text);
    palette.setColor(QPalette::Base, look.field);
    palette.setColor(QPalette::AlternateBase, Mix(look.field, look.raised, 0.6));
    palette.setColor(QPalette::Text, look.text);
    palette.setColor(QPalette::PlaceholderText, look.muted);
    palette.setColor(QPalette::Button, button);
    palette.setColor(QPalette::ButtonText, look.back_text);
    palette.setColor(QPalette::BrightText, look.danger);
    palette.setColor(QPalette::Highlight, look.accent);
    palette.setColor(QPalette::HighlightedText, look.on_accent);
    const QColor link = Tone::Readable(look.accent, {look.card, look.raised, look.field}, 4.5);
    palette.setColor(QPalette::Link, link);
    palette.setColor(QPalette::LinkVisited, link);
    palette.setColor(QPalette::ToolTipBase, look.card);
    palette.setColor(QPalette::ToolTipText, look.text);
    // Frames of the few things that Qt draws by itself
    palette.setColor(QPalette::Light, Mix(look.card, Qt::white, look.dark ? 0.12 : 0.6));
    palette.setColor(QPalette::Midlight, Mix(look.card, look.text, 0.06));
    palette.setColor(QPalette::Mid, look.line);
    palette.setColor(QPalette::Dark, look.edge);
    palette.setColor(QPalette::Shadow, Mix(look.card, Qt::black, 0.7));
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText,
                            QPalette::ToolTipText, QPalette::PlaceholderText}) {
        palette.setColor(QPalette::Disabled, role, look.disabled);
    }
    palette.setColor(QPalette::Disabled, QPalette::Base, Mix(look.field, look.raised, 0.6));
    palette.setColor(QPalette::Disabled, QPalette::Highlight, look.line);
    palette.setColor(QPalette::Disabled, QPalette::HighlightedText, look.disabled);
    return palette;
}

} // namespace Fusion::Launcher
