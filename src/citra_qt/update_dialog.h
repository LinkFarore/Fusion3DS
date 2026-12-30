// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <QDialog>
#include <QFuture>
#include <QString>
#include <QTimer>
#include "citra_qt/update_work.h"

class QLabel;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

/**
 * Looks for a new version, offers it, and puts it in place. It ends with QDialog::Accepted if that
 * has worked: then the program has to close, and start again if StartsAgain() says so.
 */
class UpdateDialog : public QDialog {
    Q_OBJECT

public:
    /// `found` is what the check at the start has brought. Without it, the page asks itself.
    /// `hindrance` tells why nothing can be replaced right now, or nothing if it can.
    UpdateDialog(QWidget* parent, UpdateWork work, bool include_prereleases,
                 std::function<QString()> hindrance, std::optional<UpdateFound> found = {});
    ~UpdateDialog() override;

    /// Not if the player has closed the whole program while the new version was put in place.
    bool StartsAgain() const {
        return starts_again;
    }
    const Fusion::Update::Place& GetPlace() const {
        return place;
    }

    /// Ends a download too. While files are being replaced, the page stays.
    void reject() override;
    void setVisible(bool visible) override;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    enum class State { Asking, Newest, Offer, Download, Install, Failed, Closed };
    struct Transfer;
    class Sign;

    /// Does it beside the window's thread. `then` gets what comes back, unless the page has been
    /// closed.
    template <typename Work, typename Then>
    QFuture<std::invoke_result_t<Work>> Run(Work what, Then then);

    void Ask();
    void TakeAnswer(const UpdateFound& found);
    void Offer();
    void Download();
    void Install();
    void FailUpdate(Fusion::Update::Problem problem);
    void Fail(const QString& title, const QString& reason);
    void OnMainButton();
    void Tick();
    /// Returns whether something is in the way.
    bool UpdateHindrance();
    static QString TextOf(Fusion::Update::Problem problem);

    void Show(State next, const QString& title, const QString& message);
    /// Without a text, the button is not there.
    void SetButtons(const QString& close_text, const QString& page_text, const QString& main_text);
    void Fit();

    const UpdateWork work;
    const bool include_prereleases;
    const std::function<QString()> hindrance;
    const bool came_by_itself;

    State state = State::Asking;
    std::optional<Fusion::Update::Release> release;
    Fusion::Update::Place place;
    /// Why this program cannot replace itself, empty if it can
    QString only_by_hand;
    std::shared_ptr<Transfer> transfer;
    bool starts_again = true;
    QTimer timer;
    /// The files that are being replaced
    QFuture<Fusion::Update::Problem> installing;

    QScrollArea* area;
    QWidget* column;
    QVBoxLayout* rows;
    Sign* sign;
    QLabel* heading;
    QLabel* text;
    QProgressBar* bar;
    QLabel* note;
    QPushButton* close_button;
    QPushButton* page_button;
    QPushButton* main_button;
};
