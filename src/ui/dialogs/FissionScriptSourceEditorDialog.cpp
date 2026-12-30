#include "FissionScriptSourceEditorDialog.h"

#include "project/FissionScriptProject.h"

#include <QByteArray>
#include <QDialogButtonBox>
#include <QFile>
#include <QFontDatabase>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSaveFile>
#include <QTextDocument>
#include <QVBoxLayout>

#include <filesystem>
#include <system_error>
#include <utility>

namespace geck {
namespace {

QString fromUtf8(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

QString pathText(const std::filesystem::path& path)
{
    const auto value = path.u8string();
    return QString::fromUtf8(reinterpret_cast<const char*>(value.data()), static_cast<qsizetype>(value.size()));
}

} // namespace

FissionScriptSourceEditorDialog::FissionScriptSourceEditorDialog(
    const project::Project& project,
    std::string scriptName,
    QWidget* parent)
    : QDialog(parent)
    , _project(project)
    , _scriptName(std::move(scriptName))
{
    setWindowTitle(tr("Edit %1.ssl").arg(fromUtf8(_scriptName)));
    setModal(true);
    resize(900, 680);

    const auto relativePath = project::fissionScriptSourceRelativePath(_scriptName);
    if (relativePath) {
        const auto resolved = _project.workspace().resolveContentPath(*relativePath);
        if (resolved) {
            _sourcePath = *resolved;
        }
    }

    auto* layout = new QVBoxLayout(this);
    auto* note = new QLabel(
        tr("Edit the project's SSL source here. Saving writes the .ssl file; compilation is handled in a later step."),
        this);
    note->setWordWrap(true);
    layout->addWidget(note);

    _statusLabel = new QLabel(this);
    _statusLabel->setObjectName(QStringLiteral("fissionScriptSourcePathLabel"));
    _statusLabel->setText(_sourcePath.empty() ? tr("Invalid script source path") : pathText(_sourcePath));
    _statusLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(_statusLabel);

    _editor = new QPlainTextEdit(this);
    _editor->setObjectName(QStringLiteral("fissionScriptSourceTextEdit"));
    _editor->setLineWrapMode(QPlainTextEdit::NoWrap);
    _editor->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    _editor->setTabStopDistance(_editor->fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4.0);
    layout->addWidget(_editor, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    auto* saveButton = buttons->button(QDialogButtonBox::Save);
    if (saveButton != nullptr) {
        saveButton->setObjectName(QStringLiteral("saveFissionScriptSourceButton"));
        saveButton->setDefault(true);
    }
    connect(buttons, &QDialogButtonBox::accepted, this, &FissionScriptSourceEditorDialog::saveSource);
    connect(buttons, &QDialogButtonBox::rejected, this, &FissionScriptSourceEditorDialog::reject);
    connect(_editor, &QPlainTextEdit::textChanged, this, &FissionScriptSourceEditorDialog::updateModifiedState);
    layout->addWidget(buttons);

    _loadSucceeded = loadSource();
    if (!_loadSucceeded && saveButton != nullptr) {
        saveButton->setEnabled(false);
    }
}

bool FissionScriptSourceEditorDialog::isSafeSourcePath(std::string* error) const
{
    if (_sourcePath.empty() || !_project.workspace().isSafeContentPath(_sourcePath)) {
        if (error != nullptr) {
            *error = "The script source path is not a safe path inside this project workspace.";
        }
        return false;
    }

    std::error_code ec;
    const std::filesystem::file_status status = std::filesystem::symlink_status(_sourcePath, ec);
    if (ec == std::errc::no_such_file_or_directory) {
        return true;
    }
    if (ec) {
        if (error != nullptr) {
            *error = "Could not inspect the script source path: " + ec.message();
        }
        return false;
    }
    if (status.type() == std::filesystem::file_type::not_found) {
        return true;
    }
    if (status.type() != std::filesystem::file_type::regular) {
        if (error != nullptr) {
            *error = "The script source path already exists but is not a regular file.";
        }
        return false;
    }
    return true;
}

bool FissionScriptSourceEditorDialog::loadSource()
{
    std::string error;
    if (!isSafeSourcePath(&error)) {
        QMessageBox::warning(this, tr("Cannot Open Script Source"), fromUtf8(error));
        return false;
    }

    std::error_code ec;
    const auto status = std::filesystem::symlink_status(_sourcePath, ec);
    if (ec == std::errc::no_such_file_or_directory
        || (!ec && status.type() == std::filesystem::file_type::not_found)) {
        _editor->setPlainText(QStringLiteral("// %1.ssl\n// Add FISSION script procedures here.\n\n")
            .arg(fromUtf8(_scriptName)));
        _editor->document()->setModified(false);
        _statusLabel->setText(tr("New source file - it will be created when you save.  %1").arg(pathText(_sourcePath)));
        return true;
    }
    if (ec) {
        QMessageBox::warning(this, tr("Cannot Open Script Source"),
            tr("Could not inspect the source file:\n%1").arg(QString::fromStdString(ec.message())));
        return false;
    }

    QFile input(pathText(_sourcePath));
    if (!input.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, tr("Cannot Open Script Source"),
            tr("Could not read the source file:\n%1\n\n%2")
                .arg(pathText(_sourcePath), input.errorString()));
        return false;
    }

    const QByteArray contents = input.readAll();
    if (input.error() != QFileDevice::NoError) {
        QMessageBox::warning(this, tr("Cannot Read Script Source"),
            tr("Reading the source file failed:\n%1\n\n%2")
                .arg(pathText(_sourcePath), input.errorString()));
        return false;
    }
    _editor->setPlainText(QString::fromUtf8(contents.constData(), contents.size()));
    _editor->document()->setModified(false);
    _statusLabel->setText(pathText(_sourcePath));
    return true;
}


void FissionScriptSourceEditorDialog::reject()
{
    if (_editor != nullptr && _editor->document()->isModified()) {
        const auto choice = QMessageBox::question(this, tr("Discard Script Changes?"),
            tr("The script source has unsaved changes. Discard them?"),
            QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
        if (choice != QMessageBox::Discard) {
            return;
        }
    }
    QDialog::reject();
}

void FissionScriptSourceEditorDialog::updateModifiedState()
{
    if (_editor == nullptr || _statusLabel == nullptr) {
        return;
    }
    const QString path = pathText(_sourcePath);
    _statusLabel->setText(_editor->document()->isModified()
        ? tr("Modified - not saved  %1").arg(path)
        : path);
}

void FissionScriptSourceEditorDialog::saveSource()
{
    if (!_loadSucceeded) {
        return;
    }

    std::string error;
    if (!isSafeSourcePath(&error)) {
        QMessageBox::warning(this, tr("Cannot Save Script Source"), fromUtf8(error));
        return;
    }

    std::error_code ec;
    std::filesystem::create_directories(_sourcePath.parent_path(), ec);
    if (ec) {
        QMessageBox::warning(this, tr("Cannot Save Script Source"),
            tr("Could not create the scripts directory:\n%1\n\n%2")
                .arg(pathText(_sourcePath.parent_path()), QString::fromStdString(ec.message())));
        return;
    }

    QSaveFile output(pathText(_sourcePath));
    if (!output.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, tr("Cannot Save Script Source"),
            tr("Could not write the source file:\n%1\n\n%2")
                .arg(pathText(_sourcePath), output.errorString()));
        return;
    }

    const QByteArray contents = _editor->toPlainText().toUtf8();
    if (output.write(contents) != contents.size()) {
        output.cancelWriting();
        QMessageBox::warning(this, tr("Cannot Save Script Source"),
            tr("Writing the source file failed:\n%1\n\n%2")
                .arg(pathText(_sourcePath), output.errorString()));
        return;
    }
    if (!output.commit()) {
        QMessageBox::warning(this, tr("Cannot Save Script Source"),
            tr("Could not finish saving the source file:\n%1\n\n%2")
                .arg(pathText(_sourcePath), output.errorString()));
        return;
    }

    _editor->document()->setModified(false);
    accept();
}

} // namespace geck
