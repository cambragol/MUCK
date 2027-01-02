#include "FissionScriptProjectDialog.h"

#include "ui/FissionScriptCompiler.h"

#include "FissionScriptSourceEditorDialog.h"

#include "project/FissionScriptProject.h"

#include "fission/FissionIds.h"

#include <QAbstractItemView>
#include <QByteArray>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSpinBox>
#include <QStringList>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include "ui/FissionScriptDiagnosticsDialog.h"

namespace geck {
namespace {

constexpr int kScriptIndexRole = Qt::UserRole + 1;

QString fromUtf8(const std::string& value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

std::string toUtf8(const QString& value)
{
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

bool sameName(const std::string& left, const std::string& right)
{
    if (left.size() != right.size()) {
        return false;
    }
    return std::equal(left.begin(), left.end(), right.begin(), [](unsigned char a, unsigned char b) {
        if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b + ('a' - 'A'));
        return a == b;
    });
}

class ScriptPropertiesDialog final : public QDialog {
public:
    ScriptPropertiesDialog(
        const project::FissionScriptDefinition* existing,
        QWidget* parent)
        : QDialog(parent)
        , _existing(existing != nullptr ? std::optional<project::FissionScriptDefinition>(*existing) : std::nullopt)
    {
        setWindowTitle(existing ? tr("Script Properties") : tr("New FISSION Script"));
        setModal(true);
        resize(480, 250);

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

        _name = new QLineEdit(this);
        _name->setObjectName(QStringLiteral("fissionScriptNameEdit"));
        _name->setMaxLength(13);
        _name->setValidator(new QRegularExpressionValidator(
            QRegularExpression(QStringLiteral("[A-Za-z0-9_]{1,13}")), _name));
        _name->setPlaceholderText(tr("example_script"));
        _name->setToolTip(tr("Use 1-13 letters, numbers or underscores. Do not include .ssl or .int."));
        form->addRow(tr("Script name:"), _name);

        _description = new QLineEdit(this);
        _description->setObjectName(QStringLiteral("fissionScriptDescriptionEdit"));
        _description->setMaxLength(1023);
        _description->setPlaceholderText(tr("A short description for other modders"));
        form->addRow(tr("Description:"), _description);

        _localVars = new QSpinBox(this);
        _localVars->setObjectName(QStringLiteral("fissionScriptLocalVarsSpin"));
        _localVars->setRange(0, std::numeric_limits<int>::max());
        form->addRow(tr("Local variables:"), _localVars);

        if (existing != nullptr) {
            _name->setText(fromUtf8(existing->name));
            _name->setReadOnly(true);
            _name->setToolTip(tr("The script name is fixed after creation because it determines the runtime script index and source filename."));
            _description->setText(fromUtf8(existing->description));
            _localVars->setValue(existing->localVarsCount);
            if (!existing->sourceAvailable) {
                _localVars->setEnabled(false);
                _localVars->setToolTip(tr("The local variable count belongs to the imported compiled program and cannot be changed without its SSL source."));
            }
        }

        layout->addLayout(form);
        const QString noteText = existing != nullptr && !existing->sourceAvailable
            ? tr("This is an imported compiled .int dependency. Its SSL source is unavailable, so its local variable count is fixed. You can still edit its description.")
            : tr("MUCK creates a starter .ssl source file when you save the project. Use Compile or Compile All to generate .int programs once the source files are available.");
        auto* note = new QLabel(noteText, this);
        note->setWordWrap(true);
        layout->addWidget(note);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        auto* saveButton = buttons->button(QDialogButtonBox::Save);
        if (saveButton != nullptr) {
            saveButton->setObjectName(QStringLiteral("saveFissionScriptPropertiesButton"));
        }
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            if (_name->text().trimmed().isEmpty()) {
                QMessageBox::warning(this, tr("Script Name Required"),
                    tr("Enter a script name using letters, numbers or underscores."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);
    }

    [[nodiscard]] project::FissionScriptDefinition definition() const
    {
        project::FissionScriptDefinition result = _existing.value_or(project::FissionScriptDefinition{});
        result.name = toUtf8(_name->text().trimmed());
        result.description = toUtf8(_description->text().trimmed());
        result.localVarsCount = _localVars->value();
        return result;
    }

private:
    std::optional<project::FissionScriptDefinition> _existing;
    QLineEdit* _name = nullptr;
    QLineEdit* _description = nullptr;
    QSpinBox* _localVars = nullptr;
};

} // namespace

FissionScriptProjectDialog::FissionScriptProjectDialog(
    const project::Project& project,
    project::FissionScriptProject scriptProject,
    std::optional<int> vanillaScriptCount,
    QWidget* parent)
    : QDialog(parent)
    , _project(project)
    , _workingCopy(std::move(scriptProject))
    , _vanillaScriptCount(vanillaScriptCount)
{
    setupUi();
    refreshScriptList(_workingCopy.scripts.empty() ? -1 : 0);
    resize(880, 480);
}

std::optional<project::FissionScriptProject> FissionScriptProjectDialog::takeUpdatedProject()
{
    return std::move(_updatedProject);
}

void FissionScriptProjectDialog::setupUi()
{
    setWindowTitle(tr("Scripts in This Mod"));
    setModal(true);

    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(
        tr("Manage scripts registered by this FISSION mod. Target-game and mounted dependency scripts are not registered here; browse those in Project > Dialogue Studio. Script names determine mod-script source filenames and runtime indices, so names cannot be changed after creation."),
        this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    _scriptTree = new QTreeWidget(this);
    _scriptTree->setObjectName(QStringLiteral("fissionScriptProjectTree"));
    _scriptTree->setColumnCount(6);
    _scriptTree->setHeaderLabels({ tr("Script"), tr("Program index"), tr("Description"), tr("Local vars"), tr("Source"), tr("Compiled") });
    _scriptTree->setRootIsDecorated(false);
    _scriptTree->setAlternatingRowColors(true);
    _scriptTree->setSelectionMode(QAbstractItemView::SingleSelection);
    _scriptTree->setSortingEnabled(false);
    _scriptTree->header()->setStretchLastSection(false);
    _scriptTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    _scriptTree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    _scriptTree->header()->setSectionResizeMode(2, QHeaderView::Stretch);
    _scriptTree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    _scriptTree->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    _scriptTree->header()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    layout->addWidget(_scriptTree, 1);

    auto* actions = new QHBoxLayout();
    auto* newButton = new QPushButton(tr("New Script..."), this);
    newButton->setObjectName(QStringLiteral("newFissionScriptButton"));
    _editButton = new QPushButton(tr("Edit Properties..."), this);
    _editButton->setObjectName(QStringLiteral("editFissionScriptPropertiesButton"));
    _editSourceButton = new QPushButton(tr("Edit Source..."), this);
    _editSourceButton->setObjectName(QStringLiteral("editFissionScriptSourceButton"));
    _compileAllButton = new QPushButton(tr("Compile All"), this);
    _compileAllButton->setObjectName(QStringLiteral("compileAllFissionScriptsButton"));
    _removeButton = new QPushButton(tr("Remove Script"), this);
    _removeButton->setObjectName(QStringLiteral("removeFissionScriptButton"));
    actions->addWidget(newButton);
    actions->addWidget(_editButton);
    actions->addWidget(_editSourceButton);
    actions->addWidget(_compileAllButton);
    actions->addWidget(_removeButton);
    actions->addStretch(1);
    layout->addLayout(actions);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    auto* saveButton = buttons->button(QDialogButtonBox::Save);
    if (saveButton != nullptr) {
        saveButton->setObjectName(QStringLiteral("saveFissionScriptProjectButton"));
        saveButton->setDefault(true);
    }
    connect(_scriptTree, &QTreeWidget::currentItemChanged, this,
        [this] { updateSelection(); });
    connect(newButton, &QPushButton::clicked, this, &FissionScriptProjectDialog::createScript);
    connect(_editButton, &QPushButton::clicked, this, &FissionScriptProjectDialog::editSelectedScript);
    connect(_editSourceButton, &QPushButton::clicked, this, &FissionScriptProjectDialog::editSelectedSource);
    connect(_compileAllButton, &QPushButton::clicked, this, &FissionScriptProjectDialog::compileAllScripts);
    connect(_removeButton, &QPushButton::clicked, this, &FissionScriptProjectDialog::removeSelectedScript);
    connect(buttons, &QDialogButtonBox::accepted, this, &FissionScriptProjectDialog::acceptChanges);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
    updateSelection();
}

void FissionScriptProjectDialog::refreshScriptList(int selectedIndex)
{
    _scriptTree->clear();
    for (std::size_t index = 0; index < _workingCopy.scripts.size(); ++index) {
        const auto& script = _workingCopy.scripts[index];
        auto* item = new QTreeWidgetItem(_scriptTree);
        item->setData(0, kScriptIndexRole, static_cast<int>(index));
        item->setText(0, fromUtf8(script.name));
        std::optional<int> programIndex;
        if (_vanillaScriptCount) {
            programIndex = project::fissionScriptIndex(script.name, *_vanillaScriptCount);
        }
        item->setText(1, programIndex ? QString::number(*programIndex) : tr("Unavailable"));
        item->setText(2, fromUtf8(script.description));
        item->setText(3, QString::number(script.localVarsCount));

        const auto sourceRelative = project::fissionScriptSourceRelativePath(script.name);
        const auto programRelative = project::fissionScriptProgramRelativePath(script.name);
        bool sourcePresent = false;
        bool programPresent = false;
        if (sourceRelative) {
            const auto path = _project.workspace().resolveContentPath(*sourceRelative);
            if (path && _project.workspace().isSafeContentPath(*path)) {
                std::error_code ec;
                sourcePresent = std::filesystem::is_regular_file(*path, ec) && !ec;
            }
            if (path) {
                item->setToolTip(4, QString::fromStdString(path->string()));
            }
        }
        if (programRelative) {
            const auto path = _project.workspace().resolveContentPath(*programRelative);
            if (path && _project.workspace().isSafeContentPath(*path)) {
                std::error_code ec;
                programPresent = std::filesystem::is_regular_file(*path, ec) && !ec;
            }
            if (path) {
                item->setToolTip(5, QString::fromStdString(path->string()));
            }
        }
        const bool pendingSource = std::any_of(_pendingSourceNames.begin(), _pendingSourceNames.end(),
            [&script](const std::string& name) { return sameName(name, script.name); });
        item->setText(4, !script.sourceAvailable ? tr("Imported INT only")
            : sourcePresent ? tr("Present") : pendingSource ? tr("Created on Save") : tr("Missing"));
        item->setText(5, programPresent ? tr("Available") : tr("Not built"));
    }

    if (selectedIndex >= 0 && selectedIndex < _scriptTree->topLevelItemCount()) {
        _scriptTree->setCurrentItem(_scriptTree->topLevelItem(selectedIndex));
    } else if (_scriptTree->topLevelItemCount() > 0) {
        _scriptTree->setCurrentItem(_scriptTree->topLevelItem(0));
    }
    updateSelection();
}

int FissionScriptProjectDialog::selectedScriptIndex() const
{
    const QTreeWidgetItem* item = _scriptTree->currentItem();
    return item == nullptr ? -1 : item->data(0, kScriptIndexRole).toInt();
}

void FissionScriptProjectDialog::updateSelection()
{
    const int index = selectedScriptIndex();
    const bool selected = index >= 0 && static_cast<std::size_t>(index) < _workingCopy.scripts.size();
    const bool sourceAvailable = selected && _workingCopy.scripts[static_cast<std::size_t>(index)].sourceAvailable;
    if (_editButton != nullptr) _editButton->setEnabled(selected);
    if (_editSourceButton != nullptr) {
        _editSourceButton->setEnabled(sourceAvailable);
        _editSourceButton->setToolTip(selected && !sourceAvailable
            ? tr("This dependency was imported as a compiled .int program and has no editable SSL source.")
            : QString());
    }
    if (_compileAllButton != nullptr) {
        _compileAllButton->setEnabled(!_workingCopy.scripts.empty());
        _compileAllButton->setToolTip(_workingCopy.scripts.empty()
            ? tr("Add a script before compiling.")
            : tr("Compile registered scripts that have editable SSL source. Imported compiled-only dependencies are retained and skipped."));
    }
    const bool removable = selected && sourceAvailable;
    if (_removeButton != nullptr) {
        _removeButton->setEnabled(removable);
        _removeButton->setToolTip(selected && !sourceAvailable
            ? tr("This compiled dependency is required by an adopted prototype and cannot be removed independently.")
            : QString());
    }
}

void FissionScriptProjectDialog::createScript()
{
    ScriptPropertiesDialog dialog(nullptr, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    project::FissionScriptProject candidate = _workingCopy;
    candidate.scripts.push_back(dialog.definition());
    const auto issues = project::validateFissionScriptProject(_project.descriptor(), candidate, _vanillaScriptCount);
    if (!issues.empty()) {
        QMessageBox::warning(this, tr("Invalid FISSION Script"),
            fromUtf8(issues.front().field + ": " + issues.front().message));
        return;
    }

    _workingCopy = std::move(candidate);
    _pendingSourceNames.push_back(_workingCopy.scripts.back().name);
    _changed = true;
    refreshScriptList(static_cast<int>(_workingCopy.scripts.size() - 1));
}

void FissionScriptProjectDialog::editSelectedScript()
{
    const int index = selectedScriptIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.scripts.size()) {
        return;
    }

    ScriptPropertiesDialog dialog(&_workingCopy.scripts[static_cast<std::size_t>(index)], this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const project::FissionScriptDefinition updated = dialog.definition();
    project::FissionScriptProject candidate = _workingCopy;
    candidate.scripts[static_cast<std::size_t>(index)] = updated;
    const auto issues = project::validateFissionScriptProject(_project.descriptor(), candidate, _vanillaScriptCount);
    if (!issues.empty()) {
        QMessageBox::warning(this, tr("Invalid FISSION Script"),
            fromUtf8(issues.front().field + ": " + issues.front().message));
        return;
    }

    _workingCopy = std::move(candidate);
    _changed = true;
    refreshScriptList(index);
}


void FissionScriptProjectDialog::editSelectedSource()
{
    const int index = selectedScriptIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.scripts.size()) {
        return;
    }

    const auto& script = _workingCopy.scripts[static_cast<std::size_t>(index)];
    if (!script.sourceAvailable) {
        QMessageBox::information(this, tr("Source Not Available"),
            tr("This dependency was imported as a compiled .int program. MUCK does not have its SSL source to edit."));
        return;
    }
    const std::string scriptName = script.name;
    FissionScriptSourceEditorDialog dialog(_project, scriptName, this);
    connect(&dialog, &FissionScriptSourceEditorDialog::compiledOutputChanged,
        this, &FissionScriptProjectDialog::compiledOutputsChanged);
    if (dialog.exec() == QDialog::Accepted) {
        refreshScriptList(index);
    }
}

void FissionScriptProjectDialog::compileAllScripts()
{
    if (_workingCopy.scripts.empty()) {
        QMessageBox::information(this, tr("Compile FISSION Scripts"), tr("This mod has no registered scripts."));
        return;
    }

    int succeeded = 0;
    int failed = 0;
    int skipped = 0;
    std::vector<FissionScriptDiagnostic> diagnostics;
    QStringList compilerOutput;
    for (const auto& script : _workingCopy.scripts) {
        if (!script.sourceAvailable) {
            ++skipped;
            FissionScriptDiagnostic diagnostic;
            diagnostic.severity = FissionScriptDiagnosticSeverity::Message;
            diagnostic.scriptName = script.name;
            diagnostic.file = script.name + ".int";
            diagnostic.message = "Skipped: imported compiled-only dependency has no editable SSL source.";
            diagnostics.push_back(std::move(diagnostic));
            compilerOutput.push_back(QStringLiteral("%1: %2")
                .arg(fromUtf8(script.name), tr("Skipped (compiled .int dependency)")));
            continue;
        }

        const auto result = FissionScriptCompiler::compile(_project, script.name);
        if (result.success) {
            ++succeeded;
        } else {
            ++failed;
        }

        diagnostics.insert(diagnostics.end(), result.diagnostics.begin(), result.diagnostics.end());
        QString output = QStringLiteral("%1: %2")
            .arg(fromUtf8(script.name), result.success ? tr("Compiled") : tr("Failed"));
        if (!result.error.empty()) {
            output += QStringLiteral("\n") + QString::fromUtf8(
                result.error.data(), static_cast<qsizetype>(result.error.size()));
        }
        if (!result.output.empty()) {
            output += QStringLiteral("\n") + QString::fromUtf8(
                result.output.data(), static_cast<qsizetype>(result.output.size()));
        }
        compilerOutput.push_back(output);
    }

    refreshScriptList(selectedScriptIndex());
    if (succeeded > 0) {
        Q_EMIT compiledOutputsChanged();
    }

    const int warningCount = static_cast<int>(std::count_if(diagnostics.begin(), diagnostics.end(),
        [](const FissionScriptDiagnostic& diagnostic) {
            return diagnostic.severity == FissionScriptDiagnosticSeverity::Warning;
        }));
    const QString summary = tr("Compilation finished: %1 succeeded, %2 failed, %3 skipped, %4 warnings.")
        .arg(succeeded).arg(failed).arg(skipped).arg(warningCount);
    FissionScriptDiagnosticsDialog dialog(summary, diagnostics,
        compilerOutput.join(QStringLiteral("\n\n")), this);
    dialog.exec();
}

void FissionScriptProjectDialog::removeSelectedScript()
{
    const int index = selectedScriptIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.scripts.size()) {
        return;
    }

    const auto& script = _workingCopy.scripts[static_cast<std::size_t>(index)];
    if (!script.sourceAvailable) {
        QMessageBox::information(this, tr("Imported Dependency"),
            tr("This compiled dependency is required by an adopted prototype. It cannot be removed independently."));
        return;
    }
    const QString retainedFile = tr("Its .ssl source file will be kept in the project folder.");
    const QString prompt = tr("Remove '%1' from this mod's script registrations?\n\n%2")
        .arg(fromUtf8(script.name), retainedFile);
    if (QMessageBox::question(this, tr("Remove FISSION Script"), prompt,
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }

    const std::string removedName = _workingCopy.scripts[static_cast<std::size_t>(index)].name;
    _workingCopy.scripts.erase(_workingCopy.scripts.begin() + index);
    _pendingSourceNames.erase(std::remove_if(_pendingSourceNames.begin(), _pendingSourceNames.end(),
        [&removedName](const std::string& name) { return sameName(name, removedName); }), _pendingSourceNames.end());
    _changed = true;
    refreshScriptList(std::min(index, static_cast<int>(_workingCopy.scripts.size()) - 1));
}

void FissionScriptProjectDialog::acceptChanges()
{
    const auto issues = project::validateFissionScriptProject(_project.descriptor(), _workingCopy, _vanillaScriptCount);
    if (!issues.empty()) {
        QMessageBox::warning(this, tr("Invalid FISSION Script Project"),
            fromUtf8(issues.front().field + ": " + issues.front().message));
        return;
    }
    _updatedProject = _workingCopy;
    accept();
}

} // namespace geck
