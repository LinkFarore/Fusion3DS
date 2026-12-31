// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QThread>
#include <QVBoxLayout>
#include "citra_qt/popups.h"
#include "citra_qt/recompile_dialog.h"
#include "common/file_util.h"
#include "common/logging/log.h"
#include "core/core.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include "fusion/cpu/recomp_store.h"

#ifdef HAVE_SDL2
#include <SDL.h>
#endif

namespace {

/// The generated C and its objects take about this much at most, and they are deleted at the end.
constexpr qint64 SpaceNeeded = 4LL << 30;

#ifdef _WIN32
constexpr QLatin1String ProgramSuffix{".exe"};
#else
constexpr QLatin1String ProgramSuffix{""};
#endif

#ifdef __APPLE__
/// What is no program of its own has to be here, or macOS refuses the application's signature.
constexpr QLatin1String Folder{"/../Resources/recompiler"};
#else
constexpr QLatin1String Folder{"/recompiler"};
#endif

/// The folder next to the application that holds the recompiler and its C compiler.
QDir RecompilerFolder() {
    return QDir{QDir::cleanPath(QCoreApplication::applicationDirPath() + Folder)};
}

QString RecompilerPath() {
    return RecompilerFolder().filePath(QStringLiteral("3dsrecomp") + ProgramSuffix);
}

/// The compiler that comes with Fusion3DS, or nothing to let the recompiler look for one.
QString CompilerPath() {
    const QString path =
        RecompilerFolder().filePath(QStringLiteral("compiler/bin/clang") + ProgramSuffix);
    return QFileInfo::exists(path) ? QDir::toNativeSeparators(path) : QString{};
}

/// The file of the title's installed update, or nothing.
QString UpdatePath(u64 program_id) {
    if ((program_id >> 32) != 0x00040000) {
        return {};
    }
    const std::string path = Service::AM::GetTitleContentPath(
        Service::FS::MediaType::SDMC, 0x0004000E00000000ULL | (program_id & 0xFFFFFFFF));
    return FileUtil::Exists(path) ? QString::fromStdString(path) : QString{};
}

/// How many compilers may run beside a game. Even at a low priority they take memory, caches and
/// the other half of its cores from it. The recompiler takes one digit.
int CompilersWhilePlaying() {
    bool is_number = false;
    const int wanted =
        qEnvironmentVariableIntValue("FUSION3DS_COMPILERS_WHILE_PLAYING", &is_number);
    if (is_number) {
        return std::clamp(wanted, 0, 9);
    }
    const int threads = QThread::idealThreadCount();
    return threads <= 8 ? 1 : std::min(threads / 2, 9);
}

bool IsOnBattery() {
#ifdef HAVE_SDL2
    return SDL_GetPowerInfo(nullptr, nullptr) == SDL_POWERSTATE_ON_BATTERY;
#else
    return false;
#endif
}

} // namespace

RecompileDialog::RecompileDialog(QWidget* parent) : QDialog(parent) {
    setWindowTitle(tr("Recompile"));
    setMinimumWidth(460);

    status = new QLabel(this);
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    progress = new QProgressBar(this);
    details = new QPlainTextEdit(this);
    details->setReadOnly(true);
    details->setMaximumBlockCount(2000);
    details->setVisible(false);
    auto* details_button = new QPushButton(tr("Details"), this);
    details_button->setCheckable(true);
    details_button->setAutoDefault(false);
    stop_button = new QPushButton(tr("Stop"), this);
    stop_button->setAutoDefault(false);
    close_button = new QPushButton(tr("Hide"), this);
    close_button->setDefault(true);

    auto* buttons = new QHBoxLayout;
    buttons->addWidget(details_button);
    buttons->addStretch();
    buttons->addWidget(stop_button);
    buttons->addWidget(close_button);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(status);
    layout->addWidget(progress);
    layout->addWidget(details, 1);
    layout->addLayout(buttons);

    connect(details_button, &QPushButton::toggled, this, [this](bool shown) {
        details->setVisible(shown);
        adjustSize();
    });
    connect(stop_button, &QPushButton::clicked, this, &RecompileDialog::Stop);
    connect(close_button, &QPushButton::clicked, this, &QDialog::hide);

    process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&process, &QProcess::readyReadStandardOutput, this, &RecompileDialog::OnOutput);
    connect(&process, &QProcess::finished, this, &RecompileDialog::OnFinished);
    connect(&process, &QProcess::errorOccurred, this, &RecompileDialog::OnFailedToStart);
}

RecompileDialog::~RecompileDialog() {
    if (IsWorking()) {
        process.disconnect(this);
        // It stops by itself when its input ends.
        process.closeWriteChannel();
        if (!process.waitForFinished(3000)) {
            process.kill();
            process.waitForFinished(1000);
        }
        RemoveWorkFolder();
    }
}

bool RecompileDialog::IsWorking() const {
    return process.state() != QProcess::NotRunning;
}

void RecompileDialog::Start(const QString& game_path, const QString& name, u64 program_id) {
    if (IsWorking()) {
        Popups::Show(this);
        Popups::Information(
            this, windowTitle(),
            tr("'%1' is still being recompiled. Start the next one when it is done.")
                .arg(game_name));
        return;
    }
    if (!QFileInfo::exists(RecompilerPath())) {
        Popups::Critical(parentWidget(), windowTitle(),
                         tr("The recompiler is missing. It belongs here:\n%1")
                             .arg(QDir::toNativeSeparators(RecompilerPath())));
        return;
    }
    if (MakeWorkFolder(program_id).isEmpty()) {
        Popups::Critical(
            parentWidget(), windowTitle(),
            tr("This folder could not be made:\n%1").arg(QDir::toNativeSeparators(work_folder)));
        return;
    }
    QString question =
        tr("Recompile '%1'?\n\nThis turns the game's processor code into a program for this "
           "computer, which leaves more speed to spare than the JIT. It is done once and usually "
           "takes 3 to 25 minutes. You can play in the meantime, and the game changes over to its "
           "new code by itself.")
            .arg(name);
    if (!UpdatePath(program_id).isEmpty()) {
        question += QStringLiteral("\n\n") + tr("The installed update is included.");
    }
    if (const qint64 free = QStorageInfo{work_folder}.bytesAvailable();
        free >= 0 && free < SpaceNeeded) {
        question += QStringLiteral("\n\n") +
                    tr("The drive has little space left. Up to 4 GB may be needed while it works.");
    }
    if (Popups::Question(parentWidget(), windowTitle(), question,
                         QMessageBox::Yes | QMessageBox::No,
                         QMessageBox::Yes) != QMessageBox::Yes) {
        RemoveWorkFolder();
        return;
    }
    by_itself = false;
    Run(game_path, name, program_id);
    Popups::Show(this);
}

void RecompileDialog::StartByItself(const QString& game_path, const QString& name, u64 program_id) {
    if (IsWorking() || !IsAvailable() || IsOnBattery() || MakeWorkFolder(program_id).isEmpty()) {
        return;
    }
    if (const qint64 free = QStorageInfo{work_folder}.bytesAvailable();
        free >= 0 && free < SpaceNeeded) {
        LOG_INFO(Frontend, "Too little space to recompile {}", name.toStdString());
        RemoveWorkFolder();
        return;
    }
    LOG_INFO(Frontend, "Recompiling {} while it is played", name.toStdString());
    by_itself = true;
    Run(game_path, name, program_id);
}

bool RecompileDialog::IsAvailable() {
    return QFileInfo::exists(RecompilerPath());
}

QString RecompileDialog::MakeWorkFolder(u64 program_id) {
    work_folder = QDir{QString::fromStdString(Fusion::Recomp::LibraryDirectory())}.filePath(
        QStringLiteral("work/") +
        QStringLiteral("%1").arg(program_id, 16, 16, QLatin1Char('0')).toUpper());
    return QDir{}.mkpath(work_folder) ? work_folder : QString{};
}

void RecompileDialog::Run(const QString& game_path, const QString& name, u64 program_id) {
    const QString library_folder = QString::fromStdString(Fusion::Recomp::LibraryDirectory());
    const QString update = UpdatePath(program_id);
    QStringList arguments{QStringLiteral("build"),
                          QDir::toNativeSeparators(game_path),
                          QDir::toNativeSeparators(work_folder),
                          QStringLiteral("--install"),
                          QStringLiteral("--library-dir"),
                          QDir::toNativeSeparators(QDir::cleanPath(library_folder)),
                          QStringLiteral("--background"),
                          QStringLiteral("--stop-with-input")};
    if (!update.isEmpty()) {
        arguments << QStringLiteral("--update") << QDir::toNativeSeparators(update);
    }
    auto environment = QProcessEnvironment::systemEnvironment();
    if (const QString compiler = CompilerPath(); !compiler.isEmpty()) {
        environment.insert(QStringLiteral("CC"), compiler);
    }
    process.setProcessEnvironment(environment);

    game_name = name;
    title_id = program_id;
    last_line.clear();
    stopping = false;
    details->clear();
    status->setText(tr("Reading the code of '%1'...").arg(name));
    progress->setRange(0, 0);
    progress->setVisible(true);
    stop_button->setEnabled(true);
    stop_button->setVisible(true);
    close_button->setText(tr("Hide"));
    elapsed.start();
    process.start(RecompilerPath(), arguments);
    HoldBack();
    emit StatusChanged();
}

void RecompileDialog::SetGameRunning(bool running) {
    game_running = running;
    HoldBack();
}

void RecompileDialog::HoldBack() {
    // One the player waits for uses what there is
    if (IsWorking() && by_itself) {
        process.write(QByteArray::number(game_running ? CompilersWhilePlaying() : 0));
    }
}

QString RecompileDialog::ShortStatus() const {
    if (!IsWorking()) {
        return {};
    }
    if (progress->maximum() <= 0) {
        return tr("Recompiling...");
    }
    return tr("Recompiling: %1%").arg(100 * progress->value() / progress->maximum());
}

bool RecompileDialog::ConfirmStop() {
    if (!IsWorking()) {
        return true;
    }
    return Popups::Question(
               parentWidget(), windowTitle(),
               tr("'%1' is still being recompiled. Closing Fusion3DS stops that, and it has to "
                  "start over next time. Close anyway?")
                   .arg(game_name),
               QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

void RecompileDialog::reject() {
    hide();
}

void RecompileDialog::Stop() {
    stopping = true;
    stop_button->setEnabled(false);
    progress->setRange(0, 0);
    status->setText(tr("Stopping..."));
    process.closeWriteChannel();
}

void RecompileDialog::OnOutput() {
    while (process.canReadLine()) {
        OnLine(QString::fromUtf8(process.readLine()).trimmed());
    }
}

void RecompileDialog::OnLine(const QString& line) {
    if (line.isEmpty()) {
        return;
    }
    details->appendPlainText(line);
    last_line = line;
    if (stopping) {
        return;
    }
    static const QRegularExpression compiled{QStringLiteral("^compiled (\\d+) of (\\d+)$")};
    if (const auto match = compiled.match(line); match.hasMatch()) {
        const int done = match.captured(1).toInt();
        const int total = match.captured(2).toInt();
        progress->setRange(0, total);
        progress->setValue(done);
        status->setText(done == total ? tr("Putting '%1' together...").arg(game_name)
                                      : tr("Compiling '%1'...").arg(game_name));
        emit StatusChanged();
    } else if (line.startsWith(QStringLiteral("wrote "))) {
        status->setText(tr("Compiling '%1'...").arg(game_name));
    }
}

void RecompileDialog::OnFinished(int exit_code, QProcess::ExitStatus exit_status) {
    OnOutput();
    OnLine(QString::fromUtf8(process.readAll()).trimmed());
    RemoveWorkFolder();
    if (stopping) {
        if (by_itself) {
            Fusion::Recomp::LeaveToPlayer(title_id);
        }
        ShowEnd(tr("Stopped. '%1' was not recompiled.").arg(game_name));
    } else if (exit_status == QProcess::NormalExit && exit_code == 0) {
        LOG_INFO(Frontend, "Recompiled {} in {} seconds", game_name.toStdString(),
                 elapsed.elapsed() / 1000);
        // One that is being played goes on with the new code
        ShowEnd((Core::System::GetInstance().UseNewRecompiledCode(title_id)
                     ? tr("'%1' is recompiled. It now changes over to its new code, and you can go "
                          "on playing.")
                     : tr("'%1' is recompiled. It uses its new code the next time it starts."))
                    .arg(game_name));
        emit Recompiled();
    } else {
        LOG_ERROR(Frontend, "Could not recompile {}: {}", game_name.toStdString(),
                  last_line.toStdString());
        if (by_itself) {
            Fusion::Recomp::LeaveToPlayer(title_id);
        }
        ShowEnd(tr("'%1' could not be recompiled:\n%2").arg(game_name, last_line));
    }
}

void RecompileDialog::OnFailedToStart(QProcess::ProcessError error) {
    if (error != QProcess::FailedToStart) {
        return;
    }
    RemoveWorkFolder();
    ShowEnd(tr("The recompiler could not be started:\n%1").arg(process.errorString()));
}

void RecompileDialog::ShowEnd(const QString& text) {
    status->setText(text);
    progress->setVisible(false);
    stop_button->setVisible(false);
    close_button->setFocus();
    close_button->setText(tr("Close"));
    emit StatusChanged();
    if (!by_itself) {
        Popups::ShowLater(this);
    }
}

void RecompileDialog::RemoveWorkFolder() {
    if (!work_folder.isEmpty()) {
        QDir{work_folder}.removeRecursively();
        // The folder around it goes too, unless it holds something else.
        QDir{}.rmdir(QFileInfo{work_folder}.path());
        work_folder.clear();
    }
}
