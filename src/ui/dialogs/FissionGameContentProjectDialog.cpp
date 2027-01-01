#include "ui/dialogs/FissionGameContentProjectDialog.h"

#include "fission/FissionIds.h"
#include "fission/FissionGvarReferences.h"
#include "project/FissionGameContentProjectStore.h"
#include "resource/GameResources.h"
#include "ui/QtDialogs.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <utility>

namespace geck {
namespace {

QString qString(std::string_view value)
{
    return QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
}

std::string utf8String(const QString& value)
{
    const QByteArray bytes = value.toUtf8();
    return std::string(bytes.constData(), static_cast<std::size_t>(bytes.size()));
}

std::string lowerAscii(std::string_view value)
{
    std::string result;
    result.reserve(value.size());
    for (unsigned char ch : value) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<unsigned char>(ch + ('a' - 'A'));
        }
        result.push_back(static_cast<char>(ch));
    }
    return result;
}

QSpinBox* makeIntSpinBox(QWidget* parent, const QString& objectName, int value)
{
    auto* spin = new QSpinBox(parent);
    spin->setObjectName(objectName);
    spin->setRange(std::numeric_limits<int>::min(), std::numeric_limits<int>::max());
    spin->setValue(value);
    return spin;
}

QTableWidgetItem* makeReadOnlyItem(const QString& text)
{
    auto* item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

class EditGvarDialog final : public QDialog {
public:
    EditGvarDialog(const project::FissionGvarDefinition* definition, QWidget* parent)
        : QDialog(parent)
    {
        setWindowTitle(definition == nullptr ? tr("New GVAR") : tr("Edit GVAR"));
        setModal(true);
        resize(500, 260);

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();
        _symbol = new QLineEdit(this);
        _symbol->setObjectName(QStringLiteral("fissionGvarSymbol"));
        _symbol->setMaxLength(127);
        form->addRow(tr("Symbol:"), _symbol);
        _initialValue = makeIntSpinBox(this, QStringLiteral("fissionGvarInitialValue"), 0);
        form->addRow(tr("Initial value:"), _initialValue);
        _notes = new QLineEdit(this);
        _notes->setObjectName(QStringLiteral("fissionGvarNotes"));
        _notes->setMaxLength(512);
        form->addRow(tr("Author notes:"), _notes);
        layout->addLayout(form);

        auto* hint = new QLabel(
            tr("FISSION calculates this variable's runtime index from the mod name and symbol. "
               "The index is previewed in the manager and is not manually assigned."), this);
        hint->setWordWrap(true);
        layout->addWidget(hint);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("saveFissionGvarDefinitionButton"));
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            const std::string symbol = utf8String(_symbol->text().trimmed());
            if (!project::isValidFissionGvarSymbol(symbol)) {
                QtDialogs::showError(this, tr("Invalid GVAR Symbol"),
                    tr("Use 1-127 ASCII letters, digits or underscores.") );
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        if (definition != nullptr) {
            _symbol->setText(qString(definition->symbol));
            _initialValue->setValue(definition->initialValue);
            _notes->setText(qString(definition->notes));
        }
    }

    [[nodiscard]] project::FissionGvarDefinition definition() const
    {
        return { utf8String(_symbol->text().trimmed()), _initialValue->value(), utf8String(_notes->text()) };
    }

private:
    QLineEdit* _symbol = nullptr;
    QSpinBox* _initialValue = nullptr;
    QLineEdit* _notes = nullptr;
};

class EditQuestDialog final : public QDialog {
public:
    EditQuestDialog(
        const project::FissionQuestDefinition* definition,
        const std::vector<std::pair<std::string, int>>& areas,
        const std::vector<std::tuple<project::FissionGvarReference, int, QString>>& gvars,
        bool allowOffsetEdit,
        QWidget* parent)
        : QDialog(parent)
        , _gvarOptions(gvars)
    {
        setWindowTitle(allowOffsetEdit ? tr("New Quest") : tr("Edit Quest"));
        setModal(true);
        resize(660, 520);

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();
        _offset = new QSpinBox(this);
        _offset->setObjectName(QStringLiteral("fissionQuestOffset"));
        _offset->setRange(0, 99);
        _offset->setEnabled(allowOffsetEdit);
        form->addRow(tr("Stable message offset (0-99):"), _offset);

        _area = new QComboBox(this);
        _area->setObjectName(QStringLiteral("fissionQuestArea"));
        _area->addItem(tr("Select a world-map area..."), QString{});
        for (const auto& [name, areaId] : areas) {
            _area->addItem(QStringLiteral("%1  [area ID %2]").arg(qString(name)).arg(areaId), qString(name));
        }
        form->addRow(tr("World-map area:"), _area);

        _gvar = new QComboBox(this);
        _gvar->setObjectName(QStringLiteral("fissionQuestGvar"));
        for (std::size_t index = 0; index < _gvarOptions.size(); ++index) {
            _gvar->addItem(std::get<2>(_gvarOptions[index]), static_cast<qulonglong>(index));
        }
        form->addRow(tr("Progress GVAR:"), _gvar);

        _displayThreshold = makeIntSpinBox(this, QStringLiteral("fissionQuestDisplayThreshold"), 0);
        form->addRow(tr("Display when GVAR is at least:"), _displayThreshold);
        _completedThreshold = makeIntSpinBox(this, QStringLiteral("fissionQuestCompletedThreshold"), 1);
        form->addRow(tr("Completed when GVAR is at least:"), _completedThreshold);

        _audio = new QLineEdit(this);
        _audio->setObjectName(QStringLiteral("fissionQuestAudio"));
        _audio->setMaxLength(1023);
        form->addRow(tr("Audio identifier (optional):"), _audio);
        layout->addLayout(form);

        layout->addWidget(new QLabel(tr("Pip-Boy description:"), this));
        _description = new QPlainTextEdit(this);
        _description->setObjectName(QStringLiteral("fissionQuestDescription"));
        _description->setPlaceholderText(tr("Describe the quest as it should appear in the Pip-Boy."));
        layout->addWidget(_description, 1);

        auto* hint = new QLabel(
            tr("Quest offsets remain stable after creation. Several quest entries may share one GVAR "
               "to represent successive stages. FISSION derives both the quest slot and message ID."), this);
        hint->setWordWrap(true);
        layout->addWidget(hint);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("saveFissionQuestDefinitionButton"));
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            if (_area->currentData().toString().trimmed().isEmpty()) {
                QtDialogs::showError(this, tr("World-Map Area Required"),
                    tr("Select a FISSION world-map area. Quests with location ID 0 are hidden by the Pip-Boy."));
                return;
            }
            if (_gvar->currentIndex() < 0) {
                QtDialogs::showError(this, tr("GVAR Required"), tr("Select a vanilla, dependency, or project GVAR for this quest."));
                return;
            }
            if (_description->toPlainText().trimmed().isEmpty()) {
                QtDialogs::showError(this, tr("Quest Description Required"), tr("Enter the text to display in the Pip-Boy."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        if (definition != nullptr) {
            _offset->setValue(definition->offset);
            int areaIndex = _area->findData(qString(definition->areaName));
            if (areaIndex < 0 && !definition->areaName.empty()) {
                _area->addItem(tr("Unresolved area - %1").arg(qString(definition->areaName)), qString(definition->areaName));
                areaIndex = _area->count() - 1;
            }
            if (areaIndex >= 0) {
                _area->setCurrentIndex(areaIndex);
            }
            const std::string wantedKey = project::fissionGvarReferenceKey(definition->gvar);
            int gvarIndex = -1;
            for (std::size_t index = 0; index < _gvarOptions.size(); ++index) {
                if (project::fissionGvarReferenceKey(std::get<0>(_gvarOptions[index])) == wantedKey) {
                    gvarIndex = static_cast<int>(index);
                    break;
                }
            }
            if (gvarIndex < 0) {
                const QString unresolvedLabel = definition->gvar.vanilla
                    ? tr("Unresolved vanilla GVAR #%1").arg(definition->gvar.vanillaIndex)
                    : tr("Unresolved %1:%2").arg(qString(definition->gvar.modName), qString(definition->gvar.symbol));
                _gvarOptions.emplace_back(definition->gvar, -1, unresolvedLabel);
                _gvar->addItem(unresolvedLabel, static_cast<qulonglong>(_gvarOptions.size() - 1));
                gvarIndex = _gvar->count() - 1;
            }
            _gvar->setCurrentIndex(gvarIndex);
            _displayThreshold->setValue(definition->displayThreshold);
            _completedThreshold->setValue(definition->completedThreshold);
            _audio->setText(qString(definition->audio));
            _description->setPlainText(qString(definition->description));
        }
    }

    [[nodiscard]] project::FissionQuestDefinition definition() const
    {
        project::FissionQuestDefinition result;
        result.offset = _offset->value();
        result.areaName = utf8String(_area->currentData().toString());
        const qulonglong optionIndex = _gvar->currentData().toULongLong();
        if (optionIndex < _gvarOptions.size()) {
            result.gvar = std::get<0>(_gvarOptions[static_cast<std::size_t>(optionIndex)]);
        }
        result.displayThreshold = _displayThreshold->value();
        result.completedThreshold = _completedThreshold->value();
        result.audio = utf8String(_audio->text().trimmed());
        result.description = utf8String(_description->toPlainText().trimmed());
        return result;
    }

private:
    std::vector<std::tuple<project::FissionGvarReference, int, QString>> _gvarOptions;
    QSpinBox* _offset = nullptr;
    QComboBox* _area = nullptr;
    QComboBox* _gvar = nullptr;
    QSpinBox* _displayThreshold = nullptr;
    QSpinBox* _completedThreshold = nullptr;
    QLineEdit* _audio = nullptr;
    QPlainTextEdit* _description = nullptr;
};

class GvarReferencesDialog final : public QDialog {
public:
    GvarReferencesDialog(
        std::string_view symbol,
        const fission::FissionGvarReferenceReport& report,
        QWidget* parent)
        : QDialog(parent)
    {
        setWindowTitle(tr("GVAR References - %1").arg(qString(symbol)));
        setModal(true);
        resize(900, 560);

        auto* layout = new QVBoxLayout(this);
        QString summary;
        if (!report.scanError.empty()) {
            summary = report.references.empty()
                ? tr("The source scan did not complete, so MUCK cannot determine whether this GVAR is unused.")
                : tr("Found %1 reference line(s) in %2 source file(s) before the scan was interrupted.")
                    .arg(report.references.size()).arg(report.sourceCount);
            summary += tr(" Scan error: %1").arg(qString(report.scanError));
        } else if (!report.sourcesScanned) {
            summary = tr("No mounted SSL or header source files could be scanned. Mount source directories to check references.");
        } else if (report.references.empty()) {
            summary = tr("No references to this GVAR were found in the mounted SSL and header sources.");
        } else {
            summary = tr("Found %1 reference line(s) in %2 source file(s); %3 write(s) use set_global_var().")
                .arg(report.references.size()).arg(report.sourceCount).arg(report.setterCount);
        }
        if (report.truncated) {
            summary += tr(" Results are capped at 400 lines.");
        }
        auto* summaryLabel = new QLabel(summary, this);
        summaryLabel->setWordWrap(true);
        layout->addWidget(summaryLabel);

        auto* table = new QTableWidget(this);
        table->setObjectName(QStringLiteral("fissionGvarReferencesTable"));
        table->setColumnCount(4);
        table->setHorizontalHeaderLabels({ tr("Use"), tr("Source"), tr("Line"), tr("Source Line") });
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setAlternatingRowColors(true);
        table->setRowCount(static_cast<int>(report.references.size()));
        for (std::size_t index = 0; index < report.references.size(); ++index) {
            const auto& reference = report.references[index];
            const int row = static_cast<int>(index);
            const QString kind = reference.kind == fission::FissionGvarReferenceKind::Write
                ? tr("Write") : tr("Read");
            table->setItem(row, 0, makeReadOnlyItem(kind));
            table->setItem(row, 1, makeReadOnlyItem(qString(reference.sourcePath)));
            table->setItem(row, 2, makeReadOnlyItem(QString::number(reference.line)));
            table->setItem(row, 3, makeReadOnlyItem(qString(reference.text)));
        }
        layout->addWidget(table, 1);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
        layout->addWidget(buttons);
    }
};

std::vector<std::pair<std::string, int>> effectiveAreas(resource::GameResources& resources)
{
    std::map<std::string, std::pair<std::string, int>> areasByName;
    for (const fission::FissionCityEntry& entry : resources.fissionCities()) {
        if (entry.area.name.empty()) {
            continue;
        }
        const auto effective = resources.fissionCityByName(entry.area.name);
        if (effective && effective->areaId > 0) {
            areasByName.emplace(lowerAscii(effective->area.name),
                std::make_pair(effective->area.name, effective->areaId));
        }
    }

    std::vector<std::pair<std::string, int>> result;
    result.reserve(areasByName.size());
    for (const auto& [key, area] : areasByName) {
        (void)key;
        result.push_back(area);
    }
    return result;
}

} // namespace

FissionGameContentProjectDialog::FissionGameContentProjectDialog(
    const project::Project& project,
    const project::FissionGameContentProject& content,
    resource::GameResources& resources,
    Page initialPage,
    QWidget* parent)
    : QDialog(parent)
    , _project(project)
    , _resources(resources)
    , _workingCopy(content)
{
    setWindowTitle(tr("FISSION Game Content - %1").arg(qString(project.descriptor().displayName)));
    setModal(true);
    resize(980, 650);

    auto* layout = new QVBoxLayout(this);
    auto* intro = new QLabel(
        tr("Author project GVARs and Pip-Boy quests. MUCK stores symbolic references and generates "
           "FISSION's hashed runtime indices when the project is saved."), this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    _tabs = new QTabWidget(this);
    _tabs->setObjectName(QStringLiteral("fissionGameContentTabs"));

    auto* gvarPage = new QWidget(_tabs);
    auto* gvarLayout = new QVBoxLayout(gvarPage);
    _gvarTable = new QTableWidget(gvarPage);
    _gvarTable->setObjectName(QStringLiteral("fissionGvarTable"));
    _gvarTable->setColumnCount(4);
    _gvarTable->setHorizontalHeaderLabels({ tr("Symbol"), tr("Initial Value"), tr("FISSION Index"), tr("Notes") });
    _gvarTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    _gvarTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    _gvarTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    _gvarTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    _gvarTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    _gvarTable->setSelectionMode(QAbstractItemView::SingleSelection);
    _gvarTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _gvarTable->setAlternatingRowColors(true);
    gvarLayout->addWidget(_gvarTable, 1);
    auto* gvarActions = new QHBoxLayout();
    auto* addGvarButton = new QPushButton(tr("Add GVAR"), gvarPage);
    addGvarButton->setObjectName(QStringLiteral("addFissionGvarButton"));
    connect(addGvarButton, &QPushButton::clicked, this, [this] { addGvar(); });
    gvarActions->addWidget(addGvarButton);
    _editGvarButton = new QPushButton(tr("Edit"), gvarPage);
    _editGvarButton->setObjectName(QStringLiteral("editFissionGvarButton"));
    connect(_editGvarButton, &QPushButton::clicked, this, [this] { editGvar(); });
    gvarActions->addWidget(_editGvarButton);
    _removeGvarButton = new QPushButton(tr("Remove"), gvarPage);
    _removeGvarButton->setObjectName(QStringLiteral("removeFissionGvarButton"));
    connect(_removeGvarButton, &QPushButton::clicked, this, [this] { removeGvar(); });
    gvarActions->addWidget(_removeGvarButton);
    _findGvarReferencesButton = new QPushButton(tr("Find References"), gvarPage);
    _findGvarReferencesButton->setObjectName(QStringLiteral("findFissionGvarReferencesButton"));
    _findGvarReferencesButton->setEnabled(false);
    connect(_findGvarReferencesButton, &QPushButton::clicked, this, [this] { showGvarReferences(); });
    gvarActions->addWidget(_findGvarReferencesButton);
    connect(_gvarTable, &QTableWidget::itemSelectionChanged, this, [this] {
        const bool hasSelection = selectedGvarIndex() >= 0;
        _editGvarButton->setEnabled(hasSelection);
        _removeGvarButton->setEnabled(hasSelection);
        _findGvarReferencesButton->setEnabled(hasSelection);
    });
    gvarActions->addStretch();
    gvarLayout->addLayout(gvarActions);
    _tabs->addTab(gvarPage, tr("GVARs"));

    auto* questPage = new QWidget(_tabs);
    auto* questLayout = new QVBoxLayout(questPage);
    _questTable = new QTableWidget(questPage);
    _questTable->setObjectName(QStringLiteral("fissionQuestTable"));
    _questTable->setColumnCount(7);
    _questTable->setHorizontalHeaderLabels({ tr("Offset"), tr("Quest Slot"), tr("Area"), tr("GVAR"), tr("Display"), tr("Complete"), tr("Description") });
    _questTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    _questTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    _questTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    _questTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    _questTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    _questTable->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    _questTable->horizontalHeader()->setSectionResizeMode(6, QHeaderView::Stretch);
    _questTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    _questTable->setSelectionMode(QAbstractItemView::SingleSelection);
    _questTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _questTable->setAlternatingRowColors(true);
    connect(_questTable, &QTableWidget::itemSelectionChanged, this, [this] {
        _editQuestButton->setEnabled(selectedQuestIndex() >= 0);
        _removeQuestButton->setEnabled(selectedQuestIndex() >= 0);
    });
    questLayout->addWidget(_questTable, 1);
    auto* questActions = new QHBoxLayout();
    auto* addQuestButton = new QPushButton(tr("Add Quest"), questPage);
    addQuestButton->setObjectName(QStringLiteral("addFissionQuestButton"));
    connect(addQuestButton, &QPushButton::clicked, this, [this] { addQuest(); });
    questActions->addWidget(addQuestButton);
    _editQuestButton = new QPushButton(tr("Edit"), questPage);
    _editQuestButton->setObjectName(QStringLiteral("editFissionQuestButton"));
    connect(_editQuestButton, &QPushButton::clicked, this, [this] { editQuest(); });
    questActions->addWidget(_editQuestButton);
    _removeQuestButton = new QPushButton(tr("Remove"), questPage);
    _removeQuestButton->setObjectName(QStringLiteral("removeFissionQuestButton"));
    connect(_removeQuestButton, &QPushButton::clicked, this, [this] { removeQuest(); });
    questActions->addWidget(_removeQuestButton);
    questActions->addStretch();
    questLayout->addLayout(questActions);
    _tabs->addTab(questPage, tr("Quests"));

    layout->addWidget(_tabs, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("saveFissionGameContentButton"));
    connect(buttons, &QDialogButtonBox::accepted, this, [this] { saveProject(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    if (initialPage == Page::Quests) {
        _tabs->setCurrentIndex(1);
    }
    refreshGvarOptions();
    refreshGvarTable();
    refreshQuestTable();
}

void FissionGameContentProjectDialog::refreshGvarOptions()
{
    _gvarOptions.clear();
    const auto& descriptor = _project.descriptor();
    const auto mounted = _resources.fissionGvars();
    std::set<std::string> seen;
    for (const fission::FissionGvarEntry& entry : mounted) {
        if (!entry.vanilla) {
            const std::string owner = lowerAscii(entry.modName);
            const bool own = owner == lowerAscii(descriptor.internalName);
            const bool dependency = std::any_of(descriptor.dependencies.begin(), descriptor.dependencies.end(),
                [&](const std::string& name) { return lowerAscii(name) == owner; });
            if (!own && !dependency) {
                continue;
            }
            if (own && std::none_of(_workingCopy.gvars.begin(), _workingCopy.gvars.end(), [&](const auto& definition) {
                    return lowerAscii(definition.symbol) == lowerAscii(entry.symbol);
                })) {
                continue;
            }
        }
        project::FissionGvarReference reference;
        reference.vanilla = entry.vanilla;
        reference.vanillaIndex = entry.vanilla ? entry.index : -1;
        reference.modName = entry.vanilla ? std::string{} : entry.modName;
        reference.symbol = entry.symbol;
        const std::string key = project::fissionGvarReferenceKey(reference);
        if (!seen.emplace(key).second) {
            continue;
        }
        const QString source = entry.vanilla ? tr("Vanilla")
            : lowerAscii(entry.modName) == lowerAscii(descriptor.internalName) ? tr("Project") : qString(entry.modName);
        const QString symbol = entry.symbol.empty()
            ? tr("GVAR #%1").arg(entry.index) : qString(entry.symbol);
        const QString label = QStringLiteral("%1 · %2  [%3]").arg(source, symbol).arg(entry.index);
        _gvarOptions.push_back({ std::move(reference), entry.index, label });
    }

    // The project may contain newly authored GVARs which are not in the
    // mounted registry until the first successful save/refresh.
    for (const project::FissionGvarDefinition& definition : _workingCopy.gvars) {
        project::FissionGvarReference reference;
        reference.modName = descriptor.internalName;
        reference.symbol = definition.symbol;
        const std::string key = project::fissionGvarReferenceKey(reference);
        if (!seen.emplace(key).second) {
            continue;
        }
        const int index = static_cast<int>(fission::makeGvarIndex(descriptor.internalName, definition.symbol));
        _gvarOptions.push_back({ std::move(reference), index,
            QStringLiteral("Project · %1  [%2]").arg(qString(definition.symbol)).arg(index) });
    }

    std::sort(_gvarOptions.begin(), _gvarOptions.end(), [](const GvarOption& left, const GvarOption& right) {
        return left.label.compare(right.label, Qt::CaseInsensitive) < 0;
    });
}

void FissionGameContentProjectDialog::refreshGvarTable()
{
    _gvarTable->setRowCount(static_cast<int>(_workingCopy.gvars.size()));
    for (std::size_t index = 0; index < _workingCopy.gvars.size(); ++index) {
        const auto& definition = _workingCopy.gvars[index];
        const int row = static_cast<int>(index);
        const int runtimeIndex = static_cast<int>(fission::makeGvarIndex(_project.descriptor().internalName, definition.symbol));
        _gvarTable->setItem(row, 0, makeReadOnlyItem(qString(definition.symbol)));
        _gvarTable->setItem(row, 1, makeReadOnlyItem(QString::number(definition.initialValue)));
        _gvarTable->setItem(row, 2, makeReadOnlyItem(QString::number(runtimeIndex)));
        _gvarTable->setItem(row, 3, makeReadOnlyItem(qString(definition.notes)));
    }
    _editGvarButton->setEnabled(selectedGvarIndex() >= 0);
    _removeGvarButton->setEnabled(selectedGvarIndex() >= 0);
    _findGvarReferencesButton->setEnabled(selectedGvarIndex() >= 0);
}

void FissionGameContentProjectDialog::refreshQuestTable()
{
    _questTable->setRowCount(static_cast<int>(_workingCopy.quests.size()));
    for (std::size_t index = 0; index < _workingCopy.quests.size(); ++index) {
        const auto& quest = _workingCopy.quests[index];
        const int row = static_cast<int>(index);
        const int slot = static_cast<int>(fission::makeQuestSlot(_project.descriptor().internalName, quest.offset));
        _questTable->setItem(row, 0, makeReadOnlyItem(QString::number(quest.offset)));
        _questTable->setItem(row, 1, makeReadOnlyItem(QString::number(slot)));
        _questTable->setItem(row, 2, makeReadOnlyItem(quest.areaName.empty() ? tr("(none)") : qString(quest.areaName)));
        _questTable->setItem(row, 3, makeReadOnlyItem(gvarReferenceLabel(quest.gvar)));
        _questTable->setItem(row, 4, makeReadOnlyItem(QString::number(quest.displayThreshold)));
        _questTable->setItem(row, 5, makeReadOnlyItem(QString::number(quest.completedThreshold)));
        _questTable->setItem(row, 6, makeReadOnlyItem(qString(quest.description)));
    }
    _editQuestButton->setEnabled(selectedQuestIndex() >= 0);
    _removeQuestButton->setEnabled(selectedQuestIndex() >= 0);
}

void FissionGameContentProjectDialog::addGvar()
{
    EditGvarDialog dialog(nullptr, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    _workingCopy.gvars.push_back(dialog.definition());
    refreshGvarOptions();
    refreshGvarTable();
    refreshQuestTable();
}

void FissionGameContentProjectDialog::editGvar()
{
    const int index = selectedGvarIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.gvars.size()) {
        return;
    }
    const project::FissionGvarDefinition previous = _workingCopy.gvars[static_cast<std::size_t>(index)];
    EditGvarDialog dialog(&previous, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const project::FissionGvarDefinition updated = dialog.definition();
    if (previous.symbol != updated.symbol) {
        const auto references = fission::findFissionGvarReferences(_resources.files(), previous.symbol);
        QString warning;
        if (!references.references.empty()) {
            warning = tr("The symbol '%1' appears in %2 source line(s) across %3 file(s). "
                          "MUCK will not rewrite SSL or header source files. Update those references before renaming.\n\n")
                .arg(qString(previous.symbol)).arg(references.references.size()).arg(references.sourceCount);
            const std::size_t shown = std::min<std::size_t>(references.references.size(), 8);
            for (std::size_t referenceIndex = 0; referenceIndex < shown; ++referenceIndex) {
                const auto& reference = references.references[referenceIndex];
                warning += QStringLiteral("%1:%2  %3\n")
                    .arg(qString(reference.sourcePath)).arg(reference.line).arg(qString(reference.text));
            }
            if (references.truncated || references.references.size() > shown) {
                warning += tr("...additional references omitted.\n");
            }
        }
        if (!references.scanError.empty()) {
            warning += tr("The source scan was incomplete: %1\n").arg(qString(references.scanError));
        } else if (!references.sourcesScanned) {
            warning += tr("No mounted SSL or header sources were available, so MUCK could not check references.\n");
        }
        if (!warning.isEmpty()
            && QMessageBox::warning(this, tr("GVAR Source References"), warning,
                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
            return;
        }
    }
    _workingCopy.gvars[static_cast<std::size_t>(index)] = updated;
    if (previous.symbol != updated.symbol) {
        for (project::FissionQuestDefinition& quest : _workingCopy.quests) {
            if (!quest.gvar.vanilla
                && lowerAscii(quest.gvar.modName) == lowerAscii(_project.descriptor().internalName)
                && lowerAscii(quest.gvar.symbol) == lowerAscii(previous.symbol)) {
                quest.gvar.symbol = updated.symbol;
            }
        }
    }
    refreshGvarOptions();
    refreshGvarTable();
    refreshQuestTable();
}

void FissionGameContentProjectDialog::removeGvar()
{
    const int index = selectedGvarIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.gvars.size()) {
        return;
    }
    const std::string symbol = _workingCopy.gvars[static_cast<std::size_t>(index)].symbol;
    const bool referenced = std::any_of(_workingCopy.quests.begin(), _workingCopy.quests.end(), [&](const auto& quest) {
        return !quest.gvar.vanilla
            && lowerAscii(quest.gvar.modName) == lowerAscii(_project.descriptor().internalName)
            && lowerAscii(quest.gvar.symbol) == lowerAscii(symbol);
    });
    if (referenced) {
        QtDialogs::showError(this, tr("GVAR Is In Use"),
            tr("One or more project quests reference this GVAR. Change those quest references before removing it."));
        return;
    }
    const auto sourceReferences = fission::findFissionGvarReferences(_resources.files(), symbol);
    if (!sourceReferences.references.empty()) {
        QString details = tr("This GVAR is referenced by %1 source line(s) across %2 file(s). "
                             "Update those scripts or headers before removing it.")
            .arg(sourceReferences.references.size()).arg(sourceReferences.sourceCount);
        if (!sourceReferences.scanError.empty()) {
            details += tr("\n\nThe source scan was also interrupted: %1").arg(qString(sourceReferences.scanError));
        }
        QtDialogs::showError(this, tr("GVAR Is In Use"), details);
        return;
    }
    if (!sourceReferences.scanError.empty()) {
        QtDialogs::showError(this, tr("GVAR References Could Not Be Checked"),
            tr("MUCK could not complete the source scan, so it cannot safely remove this GVAR.\n\n%1")
                .arg(qString(sourceReferences.scanError)));
        return;
    }
    QString confirmation = tr("Remove project GVAR '%1'?").arg(qString(symbol));
    if (!sourceReferences.sourcesScanned) {
        confirmation += tr("\n\nNo mounted SSL or header sources were available, so MUCK could not check script references.");
    }
    if (QMessageBox::question(this, tr("Remove GVAR"), confirmation,
            QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    _workingCopy.gvars.erase(_workingCopy.gvars.begin() + index);
    refreshGvarOptions();
    refreshGvarTable();
    refreshQuestTable();
}

void FissionGameContentProjectDialog::showGvarReferences()
{
    const int index = selectedGvarIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.gvars.size()) {
        return;
    }
    const std::string& symbol = _workingCopy.gvars[static_cast<std::size_t>(index)].symbol;
    const auto report = fission::findFissionGvarReferences(_resources.files(), symbol);
    GvarReferencesDialog dialog(symbol, report, this);
    dialog.exec();
}

void FissionGameContentProjectDialog::addQuest()
{
    if (_workingCopy.quests.size() >= 100) {
        QtDialogs::showError(this, tr("No Quest Offsets Available"),
            tr("This project already uses all 100 FISSION quest offsets (0-99)."));
        return;
    }
    if (_gvarOptions.empty()) {
        QtDialogs::showError(this, tr("No GVARs Available"),
            tr("Create a project GVAR or mount a target/dependency containing vanilla or mod GVAR definitions before creating a quest."));
        return;
    }
    const std::vector<std::pair<std::string, int>> areas = effectiveAreas(_resources);
    if (areas.empty()) {
        QtDialogs::showError(this, tr("No World-Map Areas Available"),
            tr("Create or mount a FISSION world-map area before creating a Pip-Boy quest."));
        return;
    }
    std::vector<std::tuple<project::FissionGvarReference, int, QString>> options;
    for (const GvarOption& option : _gvarOptions) {
        options.emplace_back(option.reference, option.runtimeIndex, option.label);
    }

    project::FissionQuestDefinition initial;
    std::set<int> used;
    for (const auto& quest : _workingCopy.quests) {
        used.insert(quest.offset);
    }
    for (int offset = 0; offset < 100; ++offset) {
        if (!used.contains(offset)) {
            initial.offset = offset;
            break;
        }
    }
    const std::string ownMod = lowerAscii(_project.descriptor().internalName);
    const auto projectGvar = std::find_if(_gvarOptions.begin(), _gvarOptions.end(), [&](const GvarOption& option) {
        return !option.reference.vanilla && lowerAscii(option.reference.modName) == ownMod;
    });
    initial.gvar = projectGvar != _gvarOptions.end()
        ? projectGvar->reference : _gvarOptions.front().reference;
    EditQuestDialog dialog(&initial, areas, options, true, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const project::FissionQuestDefinition added = dialog.definition();
    if (std::any_of(_workingCopy.quests.begin(), _workingCopy.quests.end(), [&](const auto& quest) {
            return quest.offset == added.offset;
        })) {
        QtDialogs::showError(this, tr("Quest Offset Already Used"),
            tr("Each project quest must have a unique stable message offset."));
        return;
    }
    _workingCopy.quests.push_back(added);
    refreshQuestTable();
}

void FissionGameContentProjectDialog::editQuest()
{
    const int index = selectedQuestIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.quests.size()) {
        return;
    }
    const std::vector<std::pair<std::string, int>> areas = effectiveAreas(_resources);
    std::vector<std::tuple<project::FissionGvarReference, int, QString>> options;
    for (const GvarOption& option : _gvarOptions) {
        options.emplace_back(option.reference, option.runtimeIndex, option.label);
    }
    const auto& previous = _workingCopy.quests[static_cast<std::size_t>(index)];
    EditQuestDialog dialog(&previous, areas, options, false, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    _workingCopy.quests[static_cast<std::size_t>(index)] = dialog.definition();
    refreshQuestTable();
}

void FissionGameContentProjectDialog::removeQuest()
{
    const int index = selectedQuestIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.quests.size()) {
        return;
    }
    const auto& quest = _workingCopy.quests[static_cast<std::size_t>(index)];
    if (QMessageBox::question(this, tr("Remove Quest"),
            tr("Remove quest offset %1?").arg(quest.offset)) != QMessageBox::Yes) {
        return;
    }
    _workingCopy.quests.erase(_workingCopy.quests.begin() + index);
    refreshQuestTable();
}

project::FissionGameContentResolveContext FissionGameContentProjectDialog::makeResolver() const
{
    project::FissionGameContentResolveContext resolver;
    resolver.resolveGvarIndex = [this](const project::FissionGvarReference& reference) {
        return resolveGvar(reference);
    };
    resolver.resolveAreaId = [this](std::string_view areaName) {
        return resolveArea(areaName);
    };
    return resolver;
}

std::optional<int> FissionGameContentProjectDialog::resolveGvar(
    const project::FissionGvarReference& reference) const
{
    if (reference.vanilla) {
        const auto entry = _resources.fissionGvar(reference.vanillaIndex);
        if (!entry || !entry->vanilla) {
            return std::nullopt;
        }
        return entry->index;
    }

    const std::string owner = lowerAscii(reference.modName);
    const std::string ownMod = lowerAscii(_project.descriptor().internalName);
    if (owner == ownMod) {
        const auto definition = std::find_if(_workingCopy.gvars.begin(), _workingCopy.gvars.end(), [&](const auto& gvar) {
            return lowerAscii(gvar.symbol) == lowerAscii(reference.symbol);
        });
        if (definition == _workingCopy.gvars.end()) {
            return std::nullopt;
        }
        const int index = static_cast<int>(fission::makeGvarIndex(_project.descriptor().internalName, definition->symbol));
        const auto occupied = _resources.fissionGvar(index);
        if (occupied && (occupied->vanilla || lowerAscii(occupied->modName) != ownMod)) {
            return std::nullopt;
        }
        return index;
    }

    const bool dependency = std::any_of(_project.descriptor().dependencies.begin(), _project.descriptor().dependencies.end(),
        [&](const std::string& name) { return lowerAscii(name) == owner; });
    if (!dependency) {
        return std::nullopt;
    }
    const auto entry = _resources.fissionGvarByName(reference.modName, reference.symbol);
    if (!entry || entry->vanilla) {
        return std::nullopt;
    }
    return entry->index;
}

std::optional<int> FissionGameContentProjectDialog::resolveArea(std::string_view areaName) const
{
    if (areaName.empty()) {
        return 0;
    }
    const auto area = _resources.fissionCityByName(areaName);
    if (!area || area->areaId <= 0) {
        return std::nullopt;
    }
    return area->areaId;
}

void FissionGameContentProjectDialog::saveProject()
{
    const auto issues = project::validateFissionGameContentProject(_project.descriptor(), _workingCopy);
    if (!issues.empty()) {
        QtDialogs::showError(this, tr("Cannot Save FISSION Game Content"),
            tr("%1: %2").arg(qString(issues.front().field), qString(issues.front().message)));
        return;
    }

    const std::string ownMod = lowerAscii(_project.descriptor().internalName);
    const auto gvarCollisions = _resources.fissionGvarCollisions();
    for (const project::FissionGvarDefinition& definition : _workingCopy.gvars) {
        const int index = static_cast<int>(fission::makeGvarIndex(_project.descriptor().internalName, definition.symbol));
        const auto collision = std::find_if(gvarCollisions.begin(), gvarCollisions.end(), [&](const auto& entry) {
            if (entry.index != index) {
                return false;
            }
            const std::string existing = lowerAscii(entry.existingModName);
            const std::string rejected = lowerAscii(entry.rejectedModName);
            return (existing == ownMod && rejected != ownMod)
                || (rejected == ownMod && existing != ownMod);
        });
        if (collision != gvarCollisions.end()) {
            const std::string otherMod = lowerAscii(collision->existingModName) == ownMod
                ? collision->rejectedModName : collision->existingModName;
            QtDialogs::showError(this, tr("GVAR Hash Collision"),
                tr("Project GVAR '%1' hashes to index %2, which collides with a definition from mod '%3'. "
                   "Rename the GVAR symbol or resolve the conflicting dependency.")
                    .arg(qString(definition.symbol)).arg(index).arg(qString(otherMod)));
            return;
        }
    }

    const auto questCollisions = _resources.fissionQuestCollisions();
    const auto quests = _resources.fissionQuests();
    for (const project::FissionQuestDefinition& quest : _workingCopy.quests) {
        const int slot = static_cast<int>(fission::makeQuestSlot(_project.descriptor().internalName, quest.offset));
        const auto reportedCollision = std::find_if(questCollisions.begin(), questCollisions.end(), [&](const auto& entry) {
            if (entry.slot != slot) {
                return false;
            }
            const std::string existing = lowerAscii(entry.existingModName);
            const std::string rejected = lowerAscii(entry.rejectedModName);
            return (existing == ownMod && rejected != ownMod)
                || (rejected == ownMod && existing != ownMod);
        });
        const auto visibleCollision = std::find_if(quests.begin(), quests.end(), [&](const fission::FissionQuestEntry& entry) {
            return entry.slot == slot && entry.location != 0 && lowerAscii(entry.modName) != ownMod;
        });
        if (reportedCollision != questCollisions.end() || visibleCollision != quests.end()) {
            const std::string otherMod = reportedCollision != questCollisions.end()
                ? (lowerAscii(reportedCollision->existingModName) == ownMod
                    ? reportedCollision->rejectedModName : reportedCollision->existingModName)
                : visibleCollision->modName;
            QtDialogs::showError(this, tr("Quest Slot Collision"),
                tr("Quest offset %1 hashes to slot %2, already used by mod '%3'. Rename the mod or change the stable offset.")
                    .arg(quest.offset).arg(slot).arg(qString(otherMod)));
            return;
        }
    }

    const uint32_t questMessageBase = fission::makeMessageBlockBaseId(
        fission::MessageBlockType::QUESTS, _project.descriptor().internalName, "quests");
    if (questMessageBase == 0) {
        QtDialogs::showError(this, tr("Quest Message Allocation Failed"),
            tr("FISSION could not calculate this mod's quest message block."));
        return;
    }
    const auto messageCollisions = _resources.fissionMessageCollisions();
    for (const project::FissionQuestDefinition& quest : _workingCopy.quests) {
        const int messageId = static_cast<int>(questMessageBase + static_cast<uint32_t>(quest.offset));
        const auto reportedCollision = std::find_if(messageCollisions.begin(), messageCollisions.end(), [&](const auto& entry) {
            if (entry.list != fission::FissionMessageList::QUESTS || entry.id != messageId) {
                return false;
            }
            const std::string previous = lowerAscii(entry.previousModName);
            const std::string replacement = lowerAscii(entry.replacementModName);
            return (previous == ownMod && replacement != ownMod)
                || (replacement == ownMod && previous != ownMod);
        });
        const auto visibleCollision = _resources.fissionMessage(fission::FissionMessageList::QUESTS, messageId);
        if (reportedCollision != messageCollisions.end()
            || (visibleCollision && lowerAscii(visibleCollision->modName) != ownMod)) {
            const std::string otherMod = reportedCollision != messageCollisions.end()
                ? (lowerAscii(reportedCollision->previousModName) == ownMod
                    ? reportedCollision->replacementModName : reportedCollision->previousModName)
                : visibleCollision->modName;
            QtDialogs::showError(this, tr("Quest Message ID Collision"),
                tr("Quest offset %1 uses message ID %2, already supplied by mod '%3'. "
                   "Rename the mod or remove the conflicting message block before generating this quest.")
                    .arg(quest.offset).arg(messageId).arg(qString(otherMod)));
            return;
        }
    }

    std::string error;
    if (!project::FissionGameContentProjectStore::save(_project, _workingCopy, makeResolver(), &error)) {
        QtDialogs::showError(this, tr("Could Not Save FISSION Game Content"), qString(error));
        return;
    }
    _changed = true;
    accept();
}

QString FissionGameContentProjectDialog::gvarReferenceLabel(
    const project::FissionGvarReference& reference) const
{
    const auto found = std::find_if(_gvarOptions.begin(), _gvarOptions.end(), [&](const GvarOption& option) {
        return project::fissionGvarReferenceKey(option.reference) == project::fissionGvarReferenceKey(reference);
    });
    if (found != _gvarOptions.end()) {
        return found->label;
    }
    if (reference.vanilla) {
        return tr("Unresolved vanilla GVAR #%1").arg(reference.vanillaIndex);
    }
    return tr("Unresolved %1:%2").arg(qString(reference.modName), qString(reference.symbol));
}

int FissionGameContentProjectDialog::selectedGvarIndex() const
{
    return _gvarTable->currentRow();
}

int FissionGameContentProjectDialog::selectedQuestIndex() const
{
    return _questTable->currentRow();
}

} // namespace geck
