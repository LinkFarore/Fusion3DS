// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>
#include <QDesktopServices>
#include <QFutureWatcher>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QUrl>
#include <QVBoxLayout>
#include <QtConcurrent>
#include "citra_qt/links.h"
#include "citra_qt/popups.h"
#include "citra_qt/update_dialog.h"
#include "common/logging/log.h"
#include "common/scm_rev.h"
#include "fusion/launcher/draw.h"
#include "fusion/launcher/style.h"
#include "fusion/launcher/style_parts.h"

using Fusion::Launcher::CurrentStyle;
using Fusion::Update::Problem;
namespace Draw = Fusion::Launcher::Draw;

namespace {

constexpr int DOWNLOAD_TICK_MS = 100;
constexpr int OFFER_TICK_MS = 500;

QString ThisVersion() {
    return QString::fromUtf8(Common::g_build_fullname);
}

/// The page of one version, or without a name the one with all of them
void OpenDownloads(const QString& version = {}) {
    QString address = QStringLiteral(FUSION3DS_LINK_RELEASES);
    if (!version.isEmpty()) {
        address += QStringLiteral("/tag/") + QString::fromUtf8(QUrl::toPercentEncoding(version));
    }
    QDesktopServices::openUrl(QUrl(address));
}

int Megabytes(u64 bytes) {
    return static_cast<int>(bytes >> 20);
}

} // Anonymous namespace

/// What the page and the thread that downloads tell each other. Both own it, because a download
/// that hangs can outlive the page.
struct UpdateDialog::Transfer {
    std::atomic<bool> stop{false};
    std::atomic<u64> done{0};
    std::atomic<u64> total{0};
};

/// The round sign above the text
class UpdateDialog::Sign final : public QWidget {
public:
    explicit Sign(QWidget* parent) : QWidget(parent) {}

    void Set(Draw::Glyph new_glyph) {
        glyph = new_glyph;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        const auto* const style = CurrentStyle();
        const QPalette palette = window()->palette();
        const QColor accent = style ? style->GetLook().accent : palette.color(QPalette::Highlight);
        const QColor on_accent =
            style ? style->GetLook().on_accent : palette.color(QPalette::HighlightedText);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent);
        painter.drawEllipse(QRectF(rect()).adjusted(1, 1, -1, -1));
        const double inset = width() * 0.25;
        Draw::Symbol(painter, glyph, QRectF(rect()).adjusted(inset, inset, -inset, -inset),
                     on_accent);
    }

private:
    Draw::Glyph glyph = Draw::Glyph::Download;
};

UpdateDialog::UpdateDialog(QWidget* parent, UpdateWork work_, bool include_prereleases_,
                           std::function<QString()> hindrance_, std::optional<UpdateFound> found)
    : QDialog(parent), work{std::move(work_)}, include_prereleases{include_prereleases_},
      hindrance{std::move(hindrance_)}, came_by_itself{found.has_value()} {
    setWindowTitle(tr("Updates"));

    area = new QScrollArea(this);
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    area->setFocusPolicy(Qt::NoFocus);
    auto* const inside = new QWidget(area);
    column = new QWidget(inside);
    auto* const middle = new QHBoxLayout(inside);
    middle->setContentsMargins({});
    middle->addWidget(column);

    const auto add_label = [this] {
        auto* const label = new QLabel(column);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
        return label;
    };
    sign = new Sign(column);
    heading = add_label();
    text = add_label();
    bar = new QProgressBar(column);
    bar->setTextVisible(false);
    bar->setAccessibleName(tr("Progress"));
    note = add_label();
    rows = new QVBoxLayout(column);
    rows->setContentsMargins({});
    rows->addStretch(1);
    rows->addWidget(sign, 0, Qt::AlignHCenter);
    rows->addWidget(heading);
    rows->addWidget(text);
    rows->addWidget(bar);
    rows->addWidget(note);
    rows->addStretch(2);
    area->setWidget(inside);
    area->viewport()->setAutoFillBackground(false);
    inside->setAutoFillBackground(false);

    // The one that ends the page is away from the others: a double-click on "Update now" must not
    // cancel the download that has just begun
    close_button = new QPushButton(this);
    page_button = new QPushButton(this);
    page_button->setAutoDefault(false);
    page_button->setToolTip(tr("Opens the page with the downloads in your browser."));
    main_button = new QPushButton(this);
    main_button->setDefault(true);
    auto* const buttons = new QHBoxLayout;
    buttons->addWidget(close_button);
    buttons->addStretch();
    buttons->addWidget(page_button);
    buttons->addWidget(main_button);
    auto* const layout = new QVBoxLayout(this);
    layout->addWidget(area, 1);
    layout->addLayout(buttons);
    connect(close_button, &QPushButton::clicked, this, &UpdateDialog::reject);
    connect(page_button, &QPushButton::clicked, this, [this] {
        OpenDownloads(release ? QString::fromStdString(release->version) : QString{});
    });
    connect(main_button, &QPushButton::clicked, this, &UpdateDialog::OnMainButton);
    connect(&timer, &QTimer::timeout, this, &UpdateDialog::Tick);
#ifndef QT_NO_SESSIONMANAGER
    // Windows ends the program right after the answer to this, also between two files
    connect(qApp, &QGuiApplication::commitDataRequest, this, [this] {
        if (state == State::Install) {
            starts_again = false;
            installing.waitForFinished();
        }
    });
#endif
    close_button->installEventFilter(this);
    main_button->installEventFilter(this);

    // For a window of its own. In the main window it is as large as that.
    const int em = fontMetrics().height();
    resize(QSize(em * 38, em * 24).boundedTo(screen()->availableSize() * 17 / 20));
    Fit();
    if (found) {
        TakeAnswer(*found);
    } else {
        Ask();
    }
}

UpdateDialog::~UpdateDialog() = default;

template <typename Work, typename Then>
QFuture<std::invoke_result_t<Work>> UpdateDialog::Run(Work what, Then then) {
    auto* const watcher = new QFutureWatcher<std::invoke_result_t<Work>>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, then] {
        watcher->deleteLater();
        if (state != State::Closed) {
            then(watcher->result());
        }
    });
    watcher->setFuture(QtConcurrent::run(std::move(what)));
    return watcher->future();
}

void UpdateDialog::Ask() {
    Show(State::Asking, tr("Looking for a new version..."), {});
    SetButtons(tr("Cancel"), {}, {});
    bar->setRange(0, 0);
    bar->setVisible(true);
    close_button->setFocus(Qt::OtherFocusReason);
    Run([check = work.check, pre = include_prereleases] { return check(pre); },
        [this](const UpdateFound& found) { TakeAnswer(found); });
}

void UpdateDialog::TakeAnswer(const UpdateFound& found) {
    if (found.problem != Problem::None) {
        Fail(tr("Fusion3DS could not look for a new version"), TextOf(found.problem));
        return;
    }
    if (!found.release) {
        Show(State::Newest, tr("You have the newest version (%1).").arg(ThisVersion()), {});
        SetButtons({}, {}, tr("OK"));
        sign->Set(Draw::Glyph::Check);
        main_button->setFocus(Qt::OtherFocusReason);
        return;
    }
    release = found.release;
    if (const auto* const problem = std::get_if<Problem>(&found.place)) {
        only_by_hand = TextOf(*problem);
    } else if (release->url.empty()) {
        only_by_hand = tr("This version can only be downloaded from its page.");
    } else {
        place = std::get<Fusion::Update::Place>(found.place);
        only_by_hand.clear();
    }
    Offer();
}

void UpdateDialog::Offer() {
    Show(State::Offer, tr("Fusion3DS %1 is here").arg(QString::fromStdString(release->version)),
         tr("You have version %1.").arg(ThisVersion()) + QStringLiteral("\n\n") +
             tr("Your saves, settings and recompiled games stay. Save states do not load in a new "
                "version, so save inside your games first."));
    if (only_by_hand.isEmpty()) {
        SetButtons(tr("Later"), tr("What's new"), tr("Update now"));
    } else {
        SetButtons(tr("Later"), {}, tr("Open downloads"));
    }
    UpdateHindrance();
    timer.start(OFFER_TICK_MS);
    // If it has come by itself, somebody may be about to press a button for something else
    (came_by_itself || !main_button->isEnabled() ? close_button : main_button)
        ->setFocus(Qt::OtherFocusReason);
}

bool UpdateDialog::UpdateHindrance() {
    const QString why = only_by_hand.isEmpty() ? hindrance() : QString{};
    main_button->setEnabled(why.isEmpty());
    note->setText(why + only_by_hand);
    note->setVisible(!note->text().isEmpty());
    return !why.isEmpty();
}

void UpdateDialog::Download() {
    if (UpdateHindrance()) {
        timer.start(OFFER_TICK_MS); // After a failed try it does not run
        return;
    }
    LOG_INFO(Frontend, "Update: {} to {}, {}", Common::g_build_fullname, release->version,
             release->file);
    transfer = std::make_shared<Transfer>();
    transfer->total = release->size;
    Show(State::Download,
         tr("Downloading version %1").arg(QString::fromStdString(release->version)),
         tr("Afterwards, Fusion3DS starts again by itself."));
    SetButtons(tr("Cancel"), {}, {});
    bar->setRange(0, 0); // Until something arrives
    bar->setVisible(true);
    note->setVisible(true);
    close_button->setFocus(Qt::OtherFocusReason);
    Tick();
    timer.start(DOWNLOAD_TICK_MS);
    // One that was canceled while the server said nothing still has the work folder for some
    // seconds
    static QFuture<Problem> last;
    last = Run(
        [before = last, download = work.download, release = *release, place = place,
         transfer = transfer]() mutable {
            before.waitForFinished();
            if (transfer->stop) {
                return Problem::Stopped;
            }
            return download(release, place, [&transfer](u64 done, u64 total) {
                transfer->done = done;
                transfer->total = total;
                return !transfer->stop;
            });
        },
        [this](Problem problem) {
            if (problem != Problem::None) {
                FailUpdate(problem);
            } else if (!hindrance().isEmpty()) {
                Offer(); // Something has begun meanwhile. Nothing is replaced yet.
            } else {
                Install();
            }
        });
}

void UpdateDialog::Install() {
    Show(State::Install,
         tr("Putting version %1 in place").arg(QString::fromStdString(release->version)),
         tr("This takes a moment. Fusion3DS starts again by itself."));
    SetButtons({}, {}, {});
    bar->setRange(0, 0);
    bar->setVisible(true);
    installing = Run([install = work.install, release = *release,
                      place = place] { return install(release, place); },
                     [this](Problem problem) {
                         if (problem != Problem::None) {
                             FailUpdate(problem);
                             return;
                         }
                         LOG_INFO(Frontend, "Update: {} is in place", release->version);
                         state = State::Closed;
                         accept();
                     });
}

void UpdateDialog::FailUpdate(Problem problem) {
    if (problem == Problem::WrongFile || problem == Problem::BadAnswer) {
        release.reset(); // GitHub may have another file by now, so "Try again" asks first
    }
    Fail(tr("The update did not work"),
         problem == Problem::NotBack
             ? TextOf(problem)
             : TextOf(problem) + QStringLiteral("\n\n") +
                   tr("You still have version %1, and it works as before.").arg(ThisVersion()));
}

void UpdateDialog::Fail(const QString& title, const QString& reason) {
    LOG_ERROR(Frontend, "Update: {}", reason.toStdString());
    Show(State::Failed, title, reason);
    SetButtons(tr("Close"), tr("Open downloads"), tr("Try again"));
    sign->Set(Draw::Glyph::Close);
    starts_again = true;
    main_button->setFocus(Qt::OtherFocusReason);
}

void UpdateDialog::OnMainButton() {
    if (state == State::Newest) {
        reject();
    } else if (!release) { // The question itself did not work
        Ask();
    } else if (only_by_hand.isEmpty()) {
        Download();
    } else {
        OpenDownloads(QString::fromStdString(release->version));
        reject();
    }
}

void UpdateDialog::reject() {
    if (state == State::Install) {
        // It must not be interrupted, and takes only a moment. If the player has closed the whole
        // program, it ends then without starting again.
        starts_again &= !Popups::IsClosing();
        return;
    }
    if (transfer) {
        transfer->stop = true;
    }
    timer.stop();
    state = State::Closed;
    QDialog::reject();
}

void UpdateDialog::Tick() {
    if (state == State::Offer || state == State::Failed) {
        UpdateHindrance();
        return;
    }
    const u64 done = transfer->done, total = transfer->total;
    if (done == 0 || total == 0) {
        note->setText(tr("Connecting..."));
    } else if (done >= total) {
        bar->setRange(0, 0);
        note->setText(tr("Checking the file..."));
    } else {
        bar->setRange(0, 1000);
        bar->setValue(static_cast<int>(done * 1000 / total));
        note->setText(tr("%1 of %2 MB").arg(Megabytes(done)).arg(Megabytes(total)));
    }
}

void UpdateDialog::Show(State next, const QString& title, const QString& message) {
    state = next;
    timer.stop();
    sign->Set(Draw::Glyph::Download);
    heading->setText(title);
    text->setText(message);
    text->setVisible(!message.isEmpty());
    bar->setVisible(false);
    note->setVisible(false);
}

void UpdateDialog::SetButtons(const QString& close_text, const QString& page_text,
                              const QString& main_text) {
    for (const auto& [button, name] : {std::pair{close_button, close_text},
                                       {page_button, page_text},
                                       {main_button, main_text}}) {
        button->setText(name);
        button->setVisible(!name.isEmpty());
    }
    main_button->setEnabled(true);
    // It keeps the color of the main button while another one has the focus
    setProperty(
        Fusion::Launcher::Parts::MAIN_BUTTON,
        QVariant::fromValue(QPointer<QWidget>(main_text.isEmpty() ? close_button : main_button)));
}

void UpdateDialog::setVisible(bool visible) {
    QDialog::setVisible(visible);
    if (visible && came_by_itself && state == State::Offer) {
        // QDialog can give the focus to the button with the color. The ring shows at once what a
        // controller presses.
        close_button->setFocus(Qt::OtherFocusReason);
        window()->setAttribute(Qt::WA_KeyboardFocusChange);
    }
}

bool UpdateDialog::eventFilter(QObject* watched, QEvent* event) {
    // The key that has begun the download must not cancel it when it is held a little longer
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::KeyRelease) {
        return static_cast<const QKeyEvent*>(event)->isAutoRepeat();
    }
    return QDialog::eventFilter(watched, event);
}

void UpdateDialog::Fit() {
    const int em = fontMetrics().height();
    const bool low = area->height() < em * 16;
    rows->setSpacing(low ? em / 2 : em * 4 / 5);
    column->setMaximumWidth(em * 34);
    sign->setFixedSize(em * 4, em * 4);
    sign->setVisible(!low);
    const double pixels = QFontInfo(font()).pixelSize() * (low ? 1.25 : 1.5);
    QFont large = Draw::Font(pixels, Draw::Weight::Heavy);
    if (!CurrentStyle()) {
        large = font();
        large.setPixelSize(static_cast<int>(std::lround(pixels)));
        large.setBold(true);
    }
    heading->setFont(large);
}

void UpdateDialog::changeEvent(QEvent* event) {
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        Fit();
    }
    QDialog::changeEvent(event);
}

void UpdateDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    Fit();
}

QString UpdateDialog::TextOf(Problem problem) {
    switch (problem) {
    case Problem::NoAnswer:
        return tr("GitHub cannot be reached right now, or the connection broke off. Look at your "
                  "connection, or try again later.");
    case Problem::TooOften:
        return tr("GitHub has been asked too often from your internet connection. Try again in an "
                  "hour.");
    case Problem::WrongFile:
        return tr("The file did not arrive as it should be, so it was not used. Try again.");
    case Problem::NoSpace:
        return tr("The drive with Fusion3DS does not have enough space.");
    case Problem::NotOurs:
        return tr("This copy of Fusion3DS does not come from our downloads, or it was moved or "
                  "changed since, so it cannot replace itself.");
    case Problem::NotWritable:
        return tr("Fusion3DS may not change the folder that it is in, so it cannot replace itself. "
                  "It can in a folder of your own.");
    case Problem::Moved:
        return tr("macOS runs Fusion3DS from a place where it cannot be replaced. Move it to your "
                  "Applications folder and start it there.");
    case Problem::BadPackage:
        return tr("Something is missing in the new version or not as it should be, so it was not "
                  "used.");
    case Problem::CannotReplace:
        return tr("The files could not be replaced, so everything was put back. Another program or "
                  "another window of Fusion3DS may be using them. Wait a moment and try again.");
    case Problem::NotBack:
        return tr("Some files could not be replaced, and could not be put back either. Leave "
                  "Fusion3DS open, wait a moment and try again. If it does not start anymore, "
                  "download it again and put it in the same place. Your saves and settings stay.");
    case Problem::None:
    case Problem::BadAnswer:
    case Problem::Stopped:
        break;
    }
    return tr("GitHub sent something else than expected. Try again later.");
}
