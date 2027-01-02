#include "ui/dialogs/FissionGameContentProjectDialog.h"

#include "fission/FissionIds.h"
#include "fission/FissionArtRegistry.h"
#include "fission/FissionHeadArtSet.h"
#include "fission/FissionGvarReferences.h"
#include "project/FissionGameContentProjectStore.h"
#include "resource/GameResources.h"
#include "resource/ExternalResourceSourceManager.h"
#include "ui/theme/ThemeManager.h"
#include "format/frm/Frm.h"
#include "ui/QtDialogs.h"

#include <QAbstractItemView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QBrush>
#include <QFormLayout>
#include <QGroupBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QImage>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSpinBox>
#include <QSize>
#include <QSizePolicy>
#include <QTabWidget>
#include <QPalette>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <system_error>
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

std::vector<std::pair<std::string, int>> vanillaArtEntries(
    resource::DataFileSystem& files, std::string_view category)
{
    const std::string path = "art/" + std::string(category) + "/" + std::string(category) + ".lst";
    const auto bytes = files.readRawBytes(path);
    if (!bytes) return {};
    const std::string content(bytes->begin(), bytes->end());
    std::vector<std::pair<std::string, int>> result;
    std::size_t start = 0;
    int index = 0;
    while (start <= content.size()) {
        const std::size_t end = content.find('\n', start);
        std::string_view line(content.data() + start,
            (end == std::string::npos ? content.size() : end) - start);
        const auto first = line.find_first_not_of(" \t\r\n\f\v");
        if (first != std::string_view::npos) {
            line.remove_prefix(first);
            const auto last = line.find_last_not_of(" \t\r\n\f\v");
            line = line.substr(0, last + 1);
            const auto delimiter = line.find_first_of(" ,;\t\r\n");
            std::string token(line.substr(0, delimiter));
            if (!token.empty()) {
                const std::size_t dot = token.find_last_of('.');
                if (dot != std::string::npos) token.resize(dot);
                result.emplace_back(std::move(token), index++);
            }
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return result;
}

std::optional<int> vanillaArtIndex(resource::DataFileSystem& files,
    std::string_view category, std::string_view assetName)
{
    const auto entries = vanillaArtEntries(files, category);
    const std::string wanted = lowerAscii(assetName);
    const auto found = std::find_if(entries.begin(), entries.end(), [&](const auto& entry) {
        return lowerAscii(entry.first) == wanted;
    });
    return found == entries.end() ? std::nullopt : std::optional<int>(found->second);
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

class EditHolodiskDialog final : public QDialog {
public:
    EditHolodiskDialog(
        const project::FissionHolodiskDefinition* definition,
        const std::vector<std::tuple<project::FissionGvarReference, int, QString>>& gvars,
        bool isNew,
        QWidget* parent)
        : QDialog(parent)
        , _gvarOptions(gvars)
    {
        setWindowTitle(isNew ? tr("New Holodisk") : tr("Edit Holodisk"));
        setModal(true);
        resize(720, 620);

        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();
        _blockKey = new QLineEdit(this);
        _blockKey->setObjectName(QStringLiteral("fissionHolodiskBlockKey"));
        _blockKey->setMaxLength(63);
        _blockKey->setPlaceholderText(tr("e.g. vault_log_01"));
        _blockKey->setEnabled(isNew);
        form->addRow(tr("Stable message block key:"), _blockKey);

        _gvar = new QComboBox(this);
        _gvar->setObjectName(QStringLiteral("fissionHolodiskGvar"));
        for (std::size_t index = 0; index < _gvarOptions.size(); ++index) {
            _gvar->addItem(std::get<2>(_gvarOptions[index]), static_cast<qulonglong>(index));
        }
        form->addRow(tr("Visibility GVAR:"), _gvar);

        _title = new QLineEdit(this);
        _title->setObjectName(QStringLiteral("fissionHolodiskTitle"));
        _title->setMaxLength(1023);
        form->addRow(tr("Pip-Boy title:"), _title);

        _audio = new QLineEdit(this);
        _audio->setObjectName(QStringLiteral("fissionHolodiskAudio"));
        _audio->setMaxLength(1023);
        form->addRow(tr("Narration audio filename (optional):"), _audio);
        layout->addLayout(form);

        layout->addWidget(new QLabel(tr("Holodisk text:"), this));
        _body = new QPlainTextEdit(this);
        _body->setObjectName(QStringLiteral("fissionHolodiskBody"));
        _body->setPlaceholderText(
            tr("Enter one displayed line per line. Use a blank line between paragraphs.\n\n"
               "MUCK adds FISSION's required end-of-disk marker automatically."));
        layout->addWidget(_body, 1);

        auto* hint = new QLabel(
            tr("The GVAR must become non-zero for the holodisk to appear in the Pip-Boy. "
               "Narration uses a bare filename resolved under sound/pipboy, not a path. "
               "The block key determines the stable message IDs and filename, so it cannot be changed after creation. "
               "Each holodisk uses FISSION's 200-message block; MUCK reserves the title and end marker."), this);
        hint->setWordWrap(true);
        layout->addWidget(hint);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("saveFissionHolodiskDefinitionButton"));
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            const std::string key = utf8String(_blockKey->text().trimmed());
            if (!project::isValidFissionGvarSymbol(key) || key.size() > 63) {
                QtDialogs::showError(this, tr("Invalid Holodisk Block Key"),
                    tr("Use 1-63 ASCII letters, digits or underscores."));
                return;
            }
            if (_gvar->currentIndex() < 0) {
                QtDialogs::showError(this, tr("Visibility GVAR Required"),
                    tr("Select a vanilla, dependency, or project GVAR for this holodisk."));
                return;
            }
            if (_title->text().trimmed().isEmpty()) {
                QtDialogs::showError(this, tr("Holodisk Title Required"), tr("Enter a title for the Pip-Boy list."));
                return;
            }
            if (_body->toPlainText().trimmed().isEmpty()) {
                QtDialogs::showError(this, tr("Holodisk Text Required"), tr("Enter at least one line of holodisk text."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        if (definition != nullptr) {
            _blockKey->setText(qString(definition->blockKey));
            int gvarIndex = -1;
            const std::string wantedKey = project::fissionGvarReferenceKey(definition->gvar);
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
            _title->setText(qString(definition->title));
            _audio->setText(qString(definition->audio));
            _body->setPlainText(qString(definition->body));
        }
    }

    [[nodiscard]] project::FissionHolodiskDefinition definition() const
    {
        project::FissionHolodiskDefinition result;
        result.blockKey = utf8String(_blockKey->text().trimmed());
        const qulonglong optionIndex = _gvar->currentData().toULongLong();
        if (optionIndex < _gvarOptions.size()) {
            result.gvar = std::get<0>(_gvarOptions[static_cast<std::size_t>(optionIndex)]);
        }
        result.title = utf8String(_title->text().trimmed());
        result.audio = utf8String(_audio->text().trimmed());
        result.body = utf8String(_body->toPlainText());
        return result;
    }

private:
    std::vector<std::tuple<project::FissionGvarReference, int, QString>> _gvarOptions;
    QLineEdit* _blockKey = nullptr;
    QComboBox* _gvar = nullptr;
    QLineEdit* _title = nullptr;
    QLineEdit* _audio = nullptr;
    QPlainTextEdit* _body = nullptr;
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

struct ArtResourceChoice {
    std::string assetName;
    QString sourceLabel;
    resource::GameResources* resources = nullptr;
    std::vector<std::filesystem::path> resourcePaths;
    fission::FissionHeadArtSet headSet;
    bool headSetChoice = false;
    bool selectable = true;
    QString status;
};

std::vector<std::string> registeredArtNames(resource::GameResources& resources, std::string_view category)
{
    std::map<std::string, std::string> names;
    for (const auto& entry : vanillaArtEntries(resources.files(), category)) {
        if (project::isValidFissionArtAssetName(entry.first)) {
            names.try_emplace(lowerAscii(entry.first), entry.first);
        }
    }

    fission::FissionArtRegistry registry;
    (void)registry.rebuild(resources.files());
    const fission::ArtType type = category == "heads"
        ? fission::ArtType::HEAD : fission::ArtType::BACKGROUND;
    for (const auto& entry : registry.entriesForType(type)) {
        if (project::isValidFissionArtAssetName(entry.assetBaseName)) {
            names.try_emplace(lowerAscii(entry.assetBaseName), entry.assetBaseName);
        }
    }

    std::vector<std::string> result;
    result.reserve(names.size());
    for (auto& [key, name] : names) {
        (void)key;
        result.push_back(std::move(name));
    }
    return result;
}

QString sourceLabelForPaths(resource::DataFileSystem& files,
    const std::vector<std::filesystem::path>& paths, const QString& fallback = {})
{
    std::set<std::string> labels;
    for (const auto& path : paths) {
        const auto source = files.sourceInfo(path);
        if (source && !source->displayLabel.empty()) {
            labels.insert(source->displayLabel);
        }
    }
    if (labels.empty()) return fallback.isEmpty() ? QObject::tr("Mounted resources") : fallback;
    QStringList display;
    for (const auto& label : labels) display.push_back(qString(label));
    return display.join(QStringLiteral(" + "));
}

QString headArtSetStatus(const fission::FissionHeadArtSet& headSet)
{
    if (!headSet.complete()) {
        QStringList missing;
        for (const auto& suffix : headSet.missingRequiredSuffixes) {
            missing.push_back(qString(suffix));
        }
        return QObject::tr("Incomplete: missing required %1").arg(missing.join(QStringLiteral(", ")));
    }

    QStringList notes;
    if (!headSet.lipSyncAvailable) {
        notes.push_back(QObject::tr("No lip-sync phoneme FRMs (gp, np, bp); use with unvoiced dialogue."));
    }
    if (!headSet.missingFidgetSuffixes.empty()) {
        QStringList gaps;
        for (const auto& suffix : headSet.missingFidgetSuffixes) gaps.push_back(qString(suffix));
        notes.push_back(QObject::tr("Nonconsecutive optional fidget frame(s): %1. Runtime counts use the available consecutive prefix.")
            .arg(gaps.join(QStringLiteral(", "))));
    }
    return notes.join(QStringLiteral("\n"));
}

std::vector<ArtResourceChoice> collectHeadArtChoices(
    resource::GameResources& resources,
    const QString& sourceOverride,
    const std::set<std::string>& excludedNames)
{
    auto& files = resources.files();
    const auto availableFrames = files.list("art/heads/*.frm");
    std::vector<ArtResourceChoice> choices;
    for (const std::string& name : registeredArtNames(resources, "heads")) {
        fission::FissionHeadArtSet set = fission::collectFissionHeadArtSet(name, availableFrames);
        if (set.framePaths.empty()) continue;

        ArtResourceChoice choice;
        choice.assetName = name;
        choice.headSet = std::move(set);
        choice.headSetChoice = true;
        choice.resources = &resources;
        choice.resourcePaths = choice.headSet.framePaths;
        choice.sourceLabel = sourceOverride.isEmpty()
            ? sourceLabelForPaths(files, choice.resourcePaths) : sourceOverride;
        choice.selectable = choice.headSet.complete();
        choice.status = headArtSetStatus(choice.headSet);
        if (excludedNames.contains(lowerAscii(name))) {
            choice.selectable = false;
            choice.status = QObject::tr("Already registered in this project");
        }
        choices.push_back(std::move(choice));
    }
    return choices;
}

std::vector<ArtResourceChoice> collectBackgroundChoices(
    resource::GameResources& resources,
    const QString& sourceOverride,
    const std::set<std::string>& excludedNames)
{
    auto& files = resources.files();
    std::vector<ArtResourceChoice> choices;
    for (const std::string& name : registeredArtNames(resources, "backgrnd")) {
        const std::filesystem::path path = std::filesystem::path("art/backgrnd") / (name + ".frm");
        if (!files.exists(path)) continue;
        ArtResourceChoice choice;
        choice.assetName = name;
        choice.resources = &resources;
        choice.resourcePaths.push_back(path);
        choice.sourceLabel = sourceOverride.isEmpty()
            ? sourceLabelForPaths(files, choice.resourcePaths) : sourceOverride;
        if (excludedNames.contains(lowerAscii(name))) {
            choice.selectable = false;
            choice.status = QObject::tr("Already registered in this project");
        }
        choices.push_back(std::move(choice));
    }
    return choices;
}

std::vector<std::filesystem::path> diskFrmFiles(const std::filesystem::path& folder)
{
    std::vector<std::filesystem::path> result;
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(folder, ec);
    if (ec || status.type() != std::filesystem::file_type::directory) return result;
    for (std::filesystem::directory_iterator it(folder, std::filesystem::directory_options::none, ec), end;
         !ec && it != end; it.increment(ec)) {
        const auto itemStatus = it->symlink_status(ec);
        if (ec) break;
        if (itemStatus.type() != std::filesystem::file_type::regular) continue;
        if (lowerAscii(it->path().extension().string()) == ".frm") {
            result.push_back(it->path());
        }
    }
    std::sort(result.begin(), result.end());
    return result;
}

std::vector<ArtResourceChoice> collectDiskHeadArtChoices(const std::filesystem::path& folder)
{
    const auto availableFrames = diskFrmFiles(folder);
    const auto names = fission::discoverFissionHeadArtSetNames(availableFrames);
    std::vector<ArtResourceChoice> choices;
    for (const auto& name : names) {
        ArtResourceChoice choice;
        choice.assetName = name;
        choice.headSet = fission::collectFissionHeadArtSet(name, availableFrames);
        choice.headSetChoice = true;
        choice.resourcePaths = choice.headSet.framePaths;
        choice.sourceLabel = QObject::tr("Folder: %1").arg(QString::fromStdString(folder.filename().string()));
        choice.selectable = choice.headSet.complete();
        choice.status = headArtSetStatus(choice.headSet);
        choices.push_back(std::move(choice));
    }
    return choices;
}

class FissionArtResourcePickerDialog final : public QDialog {
public:
    FissionArtResourcePickerDialog(
        std::vector<ArtResourceChoice> choices,
        bool headSetMode,
        bool importMode,
        QWidget* parent)
        : QDialog(parent)
        , _choices(std::move(choices))
        , _headSetMode(headSetMode)
    {
        setObjectName(QStringLiteral("fissionArtResourcePicker"));
        setWindowTitle(headSetMode
            ? (importMode ? tr("Import Talking-Head Set") : tr("Select Existing Talking Head"))
            : (importMode ? tr("Import Dialogue Background") : tr("Select Existing Dialogue Background")));
        setModal(true);
        resize(680, 440);
        setMinimumSize(560, 340);

        auto* layout = new QVBoxLayout(this);
        auto* intro = new QLabel(headSetMode
            ? tr("Each row represents one FISSION talking-head art set. Incomplete sets are shown but cannot be selected. Choose the base name; MUCK handles its animation FRMs and fidget counts together.")
            : tr("Select a registered dialogue background by its FISSION art name."), this);
        intro->setWordWrap(true);
        layout->addWidget(intro);

        _search = new QLineEdit(this);
        _search->setObjectName(QStringLiteral("fissionArtResourceSearch"));
        _search->setPlaceholderText(headSetMode ? tr("Search talking-head names...") : tr("Search background names..."));
        layout->addWidget(_search);

        _table = new QTableWidget(this);
        _table->setObjectName(QStringLiteral("fissionArtResourcePickerTable"));
        _table->setColumnCount(headSetMode ? 6 : 3);
        _table->setHorizontalHeaderLabels(headSetMode
            ? QStringList{ tr("Head"), tr("Source"), tr("Good fidgets"), tr("Neutral fidgets"), tr("Bad fidgets"), tr("FRMs") }
            : QStringList{ tr("Background"), tr("Source"), tr("Resource") });
        auto* pickerHeader = _table->horizontalHeader();
        pickerHeader->setSectionResizeMode(QHeaderView::Interactive);
        pickerHeader->setStretchLastSection(false);
        if (headSetMode) {
            _table->setColumnWidth(0, 150);
            _table->setColumnWidth(1, 190);
            _table->setColumnWidth(2, 90);
            _table->setColumnWidth(3, 100);
            _table->setColumnWidth(4, 80);
            _table->setColumnWidth(5, 65);
        } else {
            _table->setColumnWidth(0, 180);
            _table->setColumnWidth(1, 190);
            _table->setColumnWidth(2, 180);
        }
        _table->setSelectionBehavior(QAbstractItemView::SelectRows);
        _table->setSelectionMode(QAbstractItemView::SingleSelection);
        _table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        _table->setAlternatingRowColors(true);
        _table->setRowCount(static_cast<int>(_choices.size()));
        for (std::size_t index = 0; index < _choices.size(); ++index) {
            const auto& choice = _choices[index];
            const int row = static_cast<int>(index);
            auto* name = makeReadOnlyItem(qString(choice.assetName));
            name->setData(Qt::UserRole, static_cast<qulonglong>(index));
            _table->setItem(row, 0, name);
            _table->setItem(row, 1, makeReadOnlyItem(choice.sourceLabel));
            if (headSetMode) {
                _table->setItem(row, 2, makeReadOnlyItem(QString::number(choice.headSet.goodFidgetCount)));
                _table->setItem(row, 3, makeReadOnlyItem(QString::number(choice.headSet.neutralFidgetCount)));
                _table->setItem(row, 4, makeReadOnlyItem(QString::number(choice.headSet.badFidgetCount)));
                _table->setItem(row, 5, makeReadOnlyItem(tr("%1%2")
                    .arg(static_cast<qulonglong>(choice.headSet.framePaths.size()))
                    .arg(choice.headSet.complete() ? QString() : tr(" (incomplete)"))));
            } else {
                _table->setItem(row, 2, makeReadOnlyItem(qString(choice.resourcePaths.front().generic_string())));
            }
            if (!choice.selectable) {
                for (int column = 0; column < _table->columnCount(); ++column) {
                    _table->item(row, column)->setForeground(QBrush(palette().brush(QPalette::Disabled, QPalette::Text)));
                }
            }
        }
        layout->addWidget(_table, 1);

        _details = new QLabel(tr("Select an available resource."), this);
        _details->setObjectName(QStringLiteral("fissionArtResourceDetails"));
        _details->setWordWrap(true);
        layout->addWidget(_details);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
        _selectButton = buttons->addButton(headSetMode
            ? (importMode ? tr("Import Head Set") : tr("Register Head"))
            : (importMode ? tr("Import Background") : tr("Register Background")), QDialogButtonBox::AcceptRole);
        _selectButton->setObjectName(QStringLiteral("selectFissionArtResourceButton"));
        _selectButton->setEnabled(false);
        connect(_selectButton, &QPushButton::clicked, this, [this] {
            const auto selected = selectedIndex();
            if (selected && _choices[*selected].selectable) accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        connect(_search, &QLineEdit::textChanged, this, [this](const QString& text) { filterRows(text); });
        connect(_table, &QTableWidget::itemSelectionChanged, this, [this] { updateDetails(); });
        connect(_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
            if (row >= 0 && row < _table->rowCount()) {
                _table->selectRow(row);
                const auto selected = selectedIndex();
                if (selected && _choices[*selected].selectable) accept();
            }
        });
        if (_table->rowCount() > 0) _table->selectRow(0);
        updateDetails();
    }

    [[nodiscard]] std::optional<ArtResourceChoice> selectedChoice() const
    {
        const auto index = selectedIndex();
        if (!index || !_choices[*index].selectable) return std::nullopt;
        return _choices[*index];
    }

private:
    [[nodiscard]] std::optional<std::size_t> selectedIndex() const
    {
        const int row = _table->currentRow();
        if (row < 0 || row >= _table->rowCount() || _table->isRowHidden(row)) return std::nullopt;
        const qulonglong value = _table->item(row, 0)->data(Qt::UserRole).toULongLong();
        return value < _choices.size() ? std::optional<std::size_t>(static_cast<std::size_t>(value)) : std::nullopt;
    }

    void filterRows(const QString& filter)
    {
        for (int row = 0; row < _table->rowCount(); ++row) {
            const bool match = _table->item(row, 0)->text().contains(filter, Qt::CaseInsensitive)
                || _table->item(row, 1)->text().contains(filter, Qt::CaseInsensitive);
            _table->setRowHidden(row, !match);
        }
        if (_table->currentRow() >= 0 && _table->isRowHidden(_table->currentRow())) {
            _table->clearSelection();
        }
        updateDetails();
    }

    void updateDetails()
    {
        const auto selected = selectedIndex();
        if (!selected) {
            _details->setText(tr("No matching resource is selected."));
            _selectButton->setEnabled(false);
            return;
        }
        const auto& choice = _choices[*selected];
        if (_headSetMode) {
            QStringList files;
            for (const auto& path : choice.headSet.framePaths) files.push_back(qString(path.filename().string()));
            QString summary = tr("%1\n%2 FRM component(s): %3")
                .arg(choice.sourceLabel)
                .arg(static_cast<qulonglong>(choice.headSet.framePaths.size()))
                .arg(files.join(QStringLiteral(", ")));
            if (!choice.headSet.extraFidgetSuffixes.empty()) {
                QStringList extra;
                for (const auto& suffix : choice.headSet.extraFidgetSuffixes) extra.push_back(qString(suffix));
                summary += tr("\nAdditional fidget frames beyond the engine's standard three: %1")
                    .arg(extra.join(QStringLiteral(", ")));
            }
            if (!choice.status.isEmpty()) summary += QStringLiteral("\n") + choice.status;
            _details->setText(summary);
        } else {
            _details->setText(choice.sourceLabel + QStringLiteral("\n") + qString(choice.resourcePaths.front().generic_string()));
        }
        _selectButton->setEnabled(choice.selectable);
    }

    std::vector<ArtResourceChoice> _choices;
    bool _headSetMode = false;
    QLineEdit* _search = nullptr;
    QTableWidget* _table = nullptr;
    QLabel* _details = nullptr;
    QPushButton* _selectButton = nullptr;
};

bool importResourceBytesIntoProject(
    const project::Project& project,
    resource::DataFileSystem& sourceFiles,
    const std::filesystem::path& sourcePath,
    std::string_view relativePath,
    std::string* error)
{
    const auto bytes = sourceFiles.readRawBytes(sourcePath);
    if (!bytes) {
        if (error) *error = "The selected mounted resource could not be read";
        return false;
    }
    const auto destination = project.workspace().resolveContentPath(relativePath);
    if (!destination || !project.workspace().isSafeContentPath(*destination)) {
        if (error) *error = "The destination is not a safe project-content path";
        return false;
    }
    std::error_code ec;
    if (std::filesystem::exists(*destination, ec) || ec) {
        if (error) *error = "A project destination already exists; MUCK will not overwrite it";
        return false;
    }
    std::filesystem::create_directories(destination->parent_path(), ec);
    if (ec || !project.workspace().isSafeContentPath(*destination)) {
        if (error) *error = "Could not create a safe project destination directory";
        return false;
    }
    std::ofstream output(*destination, std::ios::binary | std::ios::out);
    if (!output) {
        if (error) *error = "Could not create the project resource destination";
        return false;
    }
    output.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    output.close();
    if (!output) {
        std::filesystem::remove(*destination, ec);
        if (error) *error = "Could not write the imported project resource";
        return false;
    }
    if (error) error->clear();
    return true;
}

bool importHeadArtSetIntoProject(
    const project::Project& project,
    const ArtResourceChoice& choice,
    std::string* error)
{
    if (!choice.headSetChoice || !choice.headSet.complete() || choice.resources == nullptr) {
        if (error) *error = "The selected talking-head art set is incomplete or has no mounted source";
        return false;
    }

    struct PendingFile {
        std::filesystem::path destination;
        std::vector<std::uint8_t> bytes;
    };
    std::vector<PendingFile> pending;
    pending.reserve(choice.headSet.framePaths.size());
    for (const auto& sourcePath : choice.headSet.framePaths) {
        const std::string relative = "art/heads/" + sourcePath.filename().string();
        const auto destination = project.workspace().resolveContentPath(relative);
        if (!destination || !project.workspace().isSafeContentPath(*destination)) {
            if (error) *error = "A talking-head destination is not a safe project-content path";
            return false;
        }
        std::error_code ec;
        if (std::filesystem::exists(*destination, ec) || ec) {
            if (error) *error = "At least one talking-head FRM already exists in the project; no files were imported";
            return false;
        }
        const auto bytes = choice.resources->files().readRawBytes(sourcePath);
        if (!bytes) {
            if (error) *error = "A talking-head component could not be read from its mounted source";
            return false;
        }
        pending.push_back({ *destination, *bytes });
    }

    if (pending.empty()) {
        if (error) *error = "The selected talking-head set contains no component FRMs";
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(pending.front().destination.parent_path(), ec);
    if (ec || !project.workspace().isSafeContentPath(pending.front().destination)) {
        if (error) *error = "Could not create a safe project talking-head directory";
        return false;
    }
    std::vector<std::filesystem::path> written;
    for (const auto& file : pending) {
        if (!project.workspace().isSafeContentPath(file.destination)
            || std::filesystem::exists(file.destination, ec) || ec) {
            for (const auto& path : written) std::filesystem::remove(path, ec);
            if (error) *error = "The project talking-head destination became unsafe or appeared during import";
            return false;
        }
        std::ofstream output(file.destination, std::ios::binary | std::ios::out);
        if (!output) {
            for (const auto& path : written) std::filesystem::remove(path, ec);
            if (error) *error = "Could not create one of the project talking-head FRMs";
            return false;
        }
        output.write(reinterpret_cast<const char*>(file.bytes.data()), static_cast<std::streamsize>(file.bytes.size()));
        output.close();
        if (!output) {
            std::filesystem::remove(file.destination, ec);
            for (const auto& path : written) std::filesystem::remove(path, ec);
            if (error) *error = "Could not write one of the project talking-head FRMs";
            return false;
        }
        written.push_back(file.destination);
    }
    if (error) error->clear();
    return true;
}

bool importHeadArtSetFromDisk(
    const project::Project& project,
    const ArtResourceChoice& choice,
    std::string* error)
{
    if (!choice.headSetChoice || !choice.headSet.complete() || choice.resources != nullptr) {
        if (error) *error = "The selected disk talking-head set is incomplete";
        return false;
    }
    struct PendingFile { std::filesystem::path destination; std::vector<std::uint8_t> bytes; };
    std::vector<PendingFile> pending;
    for (const auto& sourcePath : choice.headSet.framePaths) {
        std::error_code ec;
        const auto sourceStatus = std::filesystem::symlink_status(sourcePath, ec);
        if (ec || sourceStatus.type() != std::filesystem::file_type::regular) {
            if (error) *error = "Every talking-head component must be a regular file, not a symbolic link";
            return false;
        }
        std::ifstream input(sourcePath, std::ios::binary);
        if (!input) {
            if (error) *error = "Could not read a talking-head component from disk";
            return false;
        }
        std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
        const auto destination = project.workspace().resolveContentPath("art/heads/" + sourcePath.filename().string());
        if (!destination || !project.workspace().isSafeContentPath(*destination)
            || std::filesystem::exists(*destination, ec) || ec) {
            if (error) *error = "A talking-head destination already exists or is not safe; no files were imported";
            return false;
        }
        pending.push_back({ *destination, std::move(bytes) });
    }
    if (pending.empty()) {
        if (error) *error = "The selected disk talking-head set contains no component FRMs";
        return false;
    }
    std::error_code ec;
    std::filesystem::create_directories(pending.front().destination.parent_path(), ec);
    if (ec || !project.workspace().isSafeContentPath(pending.front().destination)) {
        if (error) *error = "Could not create a safe project talking-head directory";
        return false;
    }
    std::vector<std::filesystem::path> written;
    for (const auto& file : pending) {
        if (!project.workspace().isSafeContentPath(file.destination)
            || std::filesystem::exists(file.destination, ec) || ec) {
            for (const auto& path : written) std::filesystem::remove(path, ec);
            if (error) *error = "A project talking-head destination became unsafe or appeared during import";
            return false;
        }
        std::ofstream output(file.destination, std::ios::binary | std::ios::out);
        if (!output) {
            for (const auto& path : written) std::filesystem::remove(path, ec);
            if (error) *error = "Could not create one of the project talking-head FRMs";
            return false;
        }
        output.write(reinterpret_cast<const char*>(file.bytes.data()), static_cast<std::streamsize>(file.bytes.size()));
        output.close();
        if (!output) {
            std::filesystem::remove(file.destination, ec);
            for (const auto& path : written) std::filesystem::remove(path, ec);
            if (error) *error = "Could not write one of the project talking-head FRMs";
            return false;
        }
        written.push_back(file.destination);
    }
    if (error) error->clear();
    return true;
}

class EditFissionHeadDialog final : public QDialog {
public:
    EditFissionHeadDialog(
        const std::string& selectedAssetName,
        const fission::FissionHeadArtSet* availableArtSet,
        const project::FissionHeadDefinition* definition,
        const std::vector<std::tuple<project::FissionGvarReference, int, QString>>& gvars,
        const std::vector<fission::FissionScriptEntry>& scripts,
        const std::vector<std::string>& backgrounds,
        QWidget* parent)
        : QDialog(parent)
        , _gvarOptions(gvars)
    {
        const bool isNew = definition == nullptr;
        setObjectName(QStringLiteral("editFissionHeadDialog"));
        setWindowTitle(isNew ? tr("Register FISSION Head") : tr("Edit FISSION Head"));
        setModal(true);
        resize(640, 420);
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();

        _assetName = new QLineEdit(this);
        _assetName->setObjectName(QStringLiteral("fissionHeadAssetName"));
        _assetName->setMaxLength(31);
        _assetName->setReadOnly(true);
        _assetName->setText(QString::fromStdString(selectedAssetName));
        _assetName->setToolTip(tr("Selected from the available Project + Target & Dependencies talking-head sets."));
        form->addRow(tr("Selected head asset:"), _assetName);

        const int availableGood = availableArtSet != nullptr ? availableArtSet->goodFidgetCount : 0;
        const int availableNeutral = availableArtSet != nullptr ? availableArtSet->neutralFidgetCount : 0;
        const int availableBad = availableArtSet != nullptr ? availableArtSet->badFidgetCount : 0;
        _good = new QSpinBox(this);
        _good->setObjectName(QStringLiteral("fissionHeadGoodFidgets"));
        _good->setRange(0, availableGood);
        _good->setValue(std::clamp(definition != nullptr ? definition->goodFidgetCount : availableGood, 0, availableGood));
        _good->setToolTip(tr("FISSION uses numbered files gf1, gf2 and gf3."));
        form->addRow(tr("Good fidget count:"), _good);
        _neutral = new QSpinBox(this);
        _neutral->setObjectName(QStringLiteral("fissionHeadNeutralFidgets"));
        _neutral->setRange(0, availableNeutral);
        _neutral->setValue(std::clamp(definition != nullptr ? definition->neutralFidgetCount : availableNeutral, 0, availableNeutral));
        _neutral->setToolTip(tr("FISSION uses numbered files nf1, nf2 and nf3."));
        form->addRow(tr("Neutral fidget count:"), _neutral);
        _bad = new QSpinBox(this);
        _bad->setObjectName(QStringLiteral("fissionHeadBadFidgets"));
        _bad->setRange(0, availableBad);
        _bad->setValue(std::clamp(definition != nullptr ? definition->badFidgetCount : availableBad, 0, availableBad));
        _bad->setToolTip(tr("FISSION uses numbered files bf1, bf2 and bf3."));
        form->addRow(tr("Bad fidget count:"), _bad);

        _script = new QComboBox(this);
        _script->setObjectName(QStringLiteral("fissionHeadNpcScript"));
        _script->addItem(tr("No script association"), QString{});
        for (const auto& script : scripts) {
            if (script.programAvailable) {
                _script->addItem(QString::fromStdString(script.name), QString::fromStdString(script.name));
            }
        }
        form->addRow(tr("NPC script:"), _script);

        _backgroundGvar = new QComboBox(this);
        _backgroundGvar->setObjectName(QStringLiteral("fissionHeadBackgroundGvar"));
        _backgroundGvar->addItem(tr("No dynamic background GVAR"), -1);
        for (std::size_t i = 0; i < _gvarOptions.size(); ++i) {
            _backgroundGvar->addItem(std::get<2>(_gvarOptions[i]), static_cast<int>(i));
        }
        form->addRow(tr("Dynamic background GVAR:"), _backgroundGvar);

        _staticBackground = new QComboBox(this);
        _staticBackground->setObjectName(QStringLiteral("fissionHeadStaticBackground"));
        _staticBackground->addItem(tr("No static fallback background"), QString{});
        for (const auto& background : backgrounds) {
            _staticBackground->addItem(QString::fromStdString(background), QString::fromStdString(background));
        }
        form->addRow(tr("Static background fallback:"), _staticBackground);
        layout->addLayout(form);

        auto* note = new QLabel(
            availableArtSet != nullptr
                ? tr("Selected head set: %1 FRM components. The standard reaction transitions (gn, ng, nb, bn) are required. "
                     "Phoneme files (gp, np, bp) must either all be present for lip-sync or all be absent for heads used with unvoiced dialogue. "
                     "The gv/bv extreme-reaction transitions are optional. A frame-zero fidget is needed only when its group has no numbered fidgets; "
                     "otherwise runtime counts use the consecutive files 1-3 (gf1-gf3, nf1-nf3, bf1-bf3). "
                     "Additional numbered frames 4-7 are retained when present.")
                    .arg(static_cast<qulonglong>(availableArtSet->framePaths.size()))
                : tr("Head registrations use FISSION's native heads_<mod>.lst format. Standard reaction transitions are required. Phoneme files gp/np/bp must all be present or all absent; all absent is supported for unvoiced dialogue. gv/bv are optional. Frame-zero fidgets are needed only for groups with no numbered fidgets."), this);
        if (definition != nullptr && (definition->goodFidgetCount > availableGood
            || definition->neutralFidgetCount > availableNeutral || definition->badFidgetCount > availableBad)) {
            note->setText(note->text() + QStringLiteral("\n")
                + tr("One or more saved fidget counts exceeded the available numbered FRMs and have been reduced. Review them before saving."));
        }
        note->setWordWrap(true);
        layout->addWidget(note);

        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
        buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("saveFissionHeadDefinitionButton"));
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            const std::string name = utf8String(_assetName->text().trimmed());
            if (!project::isValidFissionArtAssetName(name)) {
                QtDialogs::showError(this, tr("Invalid Head Name"),
                    tr("Use 1-31 ASCII letters, digits or underscores, without a path or extension."));
                return;
            }
            const bool hasBackgroundGvar = _backgroundGvar->currentData().toInt() != -1;
            const bool hasStaticBackground = !_staticBackground->currentData().toString().isEmpty();
            if (_script->currentData().toString().isEmpty() && (hasBackgroundGvar || hasStaticBackground)) {
                QtDialogs::showError(this, tr("NPC Script Required"),
                    tr("FISSION applies dialogue backgrounds only when this head is associated with an NPC script."));
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        layout->addWidget(buttons);

        if (definition != nullptr) {
            int scriptIndex = _script->findData(QString::fromStdString(definition->npcScript));
            if (scriptIndex < 0 && !definition->npcScript.empty()) {
                _script->addItem(tr("Unresolved script: %1").arg(QString::fromStdString(definition->npcScript)),
                    QString::fromStdString(definition->npcScript));
                scriptIndex = _script->count() - 1;
            }
            if (scriptIndex >= 0) _script->setCurrentIndex(scriptIndex);
            int gvarIndex = -1;
            if (definition->backgroundGvar) {
                const auto key = project::fissionGvarReferenceKey(*definition->backgroundGvar);
                for (std::size_t i = 0; i < _gvarOptions.size(); ++i) {
                    if (project::fissionGvarReferenceKey(std::get<0>(_gvarOptions[i])) == key) {
                        gvarIndex = static_cast<int>(i);
                        break;
                    }
                }
                if (gvarIndex < 0) {
                    _unresolvedGvar = definition->backgroundGvar;
                    _backgroundGvar->addItem(tr("Unresolved GVAR: %1")
                        .arg(QString::fromStdString(definition->backgroundGvar->vanilla
                            ? std::string("vanilla:") + std::to_string(definition->backgroundGvar->vanillaIndex)
                            : definition->backgroundGvar->modName + ":" + definition->backgroundGvar->symbol)), -2);
                    gvarIndex = _backgroundGvar->count() - 1;
                }
            }
            _backgroundGvar->setCurrentIndex(_backgroundGvar->findData(gvarIndex));
            int bgIndex = _staticBackground->findData(QString::fromStdString(definition->staticBackground));
            if (bgIndex < 0 && !definition->staticBackground.empty()) {
                _staticBackground->addItem(tr("Unresolved background: %1").arg(QString::fromStdString(definition->staticBackground)),
                    QString::fromStdString(definition->staticBackground));
                bgIndex = _staticBackground->count() - 1;
            }
            if (bgIndex >= 0) _staticBackground->setCurrentIndex(bgIndex);
        }
    }

    project::FissionHeadDefinition definition() const
    {
        project::FissionHeadDefinition result;
        result.assetName = utf8String(_assetName->text().trimmed());
        result.goodFidgetCount = _good->value();
        result.neutralFidgetCount = _neutral->value();
        result.badFidgetCount = _bad->value();
        result.npcScript = utf8String(_script->currentData().toString());
        const int gvarIndex = _backgroundGvar->currentData().toInt();
        if (gvarIndex >= 0 && static_cast<std::size_t>(gvarIndex) < _gvarOptions.size()) {
            result.backgroundGvar = std::get<0>(_gvarOptions[static_cast<std::size_t>(gvarIndex)]);
        } else if (gvarIndex == -2 && _unresolvedGvar) {
            result.backgroundGvar = _unresolvedGvar;
        }
        result.staticBackground = utf8String(_staticBackground->currentData().toString());
        return result;
    }

private:
    std::vector<std::tuple<project::FissionGvarReference, int, QString>> _gvarOptions;
    QLineEdit* _assetName = nullptr;
    QSpinBox* _good = nullptr;
    QSpinBox* _neutral = nullptr;
    QSpinBox* _bad = nullptr;
    QComboBox* _script = nullptr;
    QComboBox* _backgroundGvar = nullptr;
    QComboBox* _staticBackground = nullptr;
    std::optional<project::FissionGvarReference> _unresolvedGvar;
};

bool importFileIntoProject(const project::Project& project, const std::filesystem::path& source,
    std::string_view relativePath, std::string* error)
{
    namespace fs = std::filesystem;
    const project::ProjectWorkspace& workspace = project.workspace();
    const auto destination = workspace.resolveContentPath(relativePath);
    if (!destination || !workspace.isSafeContentPath(*destination)) {
        if (error) *error = "The destination is not a safe project-content path";
        return false;
    }
    std::error_code ec;
    const auto sourceStatus = fs::symlink_status(source, ec);
    if (ec || sourceStatus.type() != fs::file_type::regular) {
        if (error) *error = "The selected source must be a regular file, not a directory or symbolic link";
        return false;
    }
    if (fs::exists(*destination, ec) || ec) {
        if (error) *error = "The project destination already exists; MUCK will not overwrite it";
        return false;
    }
    fs::create_directories(destination->parent_path(), ec);
    if (ec || !workspace.isSafeContentPath(*destination)) {
        if (error) *error = "Could not create a safe project destination directory";
        return false;
    }
    fs::copy_file(source, *destination, fs::copy_options::none, ec);
    if (ec) {
        if (error) *error = "Could not copy the selected resource: " + ec.message();
        return false;
    }
    if (error) error->clear();
    return true;
}

bool importDirectoryIntoProject(const project::Project& project, const std::filesystem::path& source,
    std::string_view relativeRoot, std::size_t* copiedCount, std::string* error)
{
    namespace fs = std::filesystem;
    const project::ProjectWorkspace& workspace = project.workspace();
    std::error_code ec;
    const auto sourceStatus = fs::symlink_status(source, ec);
    if (ec || sourceStatus.type() != fs::file_type::directory) {
        if (error) *error = "The selected speech source must be a real directory, not a symbolic link";
        return false;
    }

    struct CopyItem { fs::path source; std::string relative; };
    std::vector<CopyItem> files;
    std::set<std::string> normalizedDestinations;
    fs::recursive_directory_iterator it(source, fs::directory_options::none, ec), end;
    if (ec) {
        if (error) *error = "Could not inspect the selected speech directory: " + ec.message();
        return false;
    }
    for (; it != end; it.increment(ec)) {
        if (ec) {
            if (error) *error = "Could not enumerate the selected speech directory: " + ec.message();
            return false;
        }
        const auto status = it->symlink_status(ec);
        if (ec || status.type() == fs::file_type::symlink) {
            if (error) *error = "Speech import does not follow symbolic links";
            return false;
        }
        if (status.type() == fs::file_type::directory) continue;
        if (status.type() != fs::file_type::regular) continue;
        const fs::path relative = it->path().lexically_relative(source);
        const std::string relText = relative.generic_string();
        const std::string filename = lowerAscii(relative.filename().string());
        if (filename == ".ds_store" || filename == "thumbs.db" || filename == "desktop.ini") {
            continue;
        }
        if (relText.empty() || relText.starts_with("../")) {
            if (error) *error = "The speech directory contains an invalid relative path";
            return false;
        }
        std::string destinationRelative = std::string(relativeRoot) + "/" + relText;
        if (!normalizedDestinations.emplace(lowerAscii(destinationRelative)).second) {
            if (error) *error = "Speech import contains filenames that collide on case-insensitive filesystems: " + destinationRelative;
            return false;
        }
        files.push_back({ it->path(), std::move(destinationRelative) });
    }
    if (files.empty()) {
        if (error) *error = "The selected speech directory contains no regular resource files";
        return false;
    }

    for (const auto& file : files) {
        const auto destination = workspace.resolveContentPath(file.relative);
        if (!destination || !workspace.isSafeContentPath(*destination) || fs::exists(*destination, ec) || ec) {
            if (error) *error = "Speech import would overwrite an existing file or leave the project workspace: " + file.relative;
            return false;
        }
    }

    std::vector<fs::path> copied;
    for (const auto& file : files) {
        const auto destination = workspace.resolveContentPath(file.relative);
        if (!destination) continue;
        fs::create_directories(destination->parent_path(), ec);
        if (ec || !workspace.isSafeContentPath(*destination)) {
            for (const auto& path : copied) { std::error_code ignored; fs::remove(path, ignored); }
            if (error) *error = "Could not create a safe speech destination directory";
            return false;
        }
        fs::copy_file(file.source, *destination, fs::copy_options::none, ec);
        if (ec) {
            for (const auto& path : copied) { std::error_code ignored; fs::remove(path, ignored); }
            if (error) *error = "Could not copy speech resources: " + ec.message();
            return false;
        }
        copied.push_back(*destination);
    }
    if (copiedCount) *copiedCount = copied.size();
    if (error) error->clear();
    return true;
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
        tr("Author project GVARs, quests, holodisks, and NPC presentation. MUCK stores symbolic references "
           "and generates FISSION's native runtime registrations when the project is saved."), this);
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

    auto* holodiskPage = new QWidget(_tabs);
    auto* holodiskLayout = new QVBoxLayout(holodiskPage);
    _holodiskTable = new QTableWidget(holodiskPage);
    _holodiskTable->setObjectName(QStringLiteral("fissionHolodiskTable"));
    _holodiskTable->setColumnCount(4);
    _holodiskTable->setHorizontalHeaderLabels({ tr("Block Key"), tr("Visibility GVAR"), tr("GVAR Index"), tr("Title") });
    _holodiskTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    _holodiskTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    _holodiskTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    _holodiskTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    _holodiskTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    _holodiskTable->setSelectionMode(QAbstractItemView::SingleSelection);
    _holodiskTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _holodiskTable->setAlternatingRowColors(true);
    connect(_holodiskTable, &QTableWidget::itemSelectionChanged, this, [this] {
        const bool hasSelection = selectedHolodiskIndex() >= 0;
        _editHolodiskButton->setEnabled(hasSelection);
        _removeHolodiskButton->setEnabled(hasSelection);
    });
    holodiskLayout->addWidget(_holodiskTable, 1);
    auto* holodiskActions = new QHBoxLayout();
    auto* addHolodiskButton = new QPushButton(tr("Add Holodisk"), holodiskPage);
    addHolodiskButton->setObjectName(QStringLiteral("addFissionHolodiskButton"));
    connect(addHolodiskButton, &QPushButton::clicked, this, [this] { addHolodisk(); });
    holodiskActions->addWidget(addHolodiskButton);
    _editHolodiskButton = new QPushButton(tr("Edit"), holodiskPage);
    _editHolodiskButton->setObjectName(QStringLiteral("editFissionHolodiskButton"));
    _editHolodiskButton->setEnabled(false);
    connect(_editHolodiskButton, &QPushButton::clicked, this, [this] { editHolodisk(); });
    holodiskActions->addWidget(_editHolodiskButton);
    _removeHolodiskButton = new QPushButton(tr("Remove"), holodiskPage);
    _removeHolodiskButton->setObjectName(QStringLiteral("removeFissionHolodiskButton"));
    _removeHolodiskButton->setEnabled(false);
    connect(_removeHolodiskButton, &QPushButton::clicked, this, [this] { removeHolodisk(); });
    holodiskActions->addWidget(_removeHolodiskButton);
    holodiskActions->addStretch();
    holodiskLayout->addLayout(holodiskActions);
    _tabs->addTab(holodiskPage, tr("Holodisks"));

    auto* npcPage = new QWidget(_tabs);
    auto* npcLayout = new QVBoxLayout(npcPage);
    auto* npcTabs = new QTabWidget(npcPage);
    npcTabs->setObjectName(QStringLiteral("fissionNpcPresentationTabs"));

    auto* headsPage = new QWidget(npcTabs);
    auto* headsLayout = new QVBoxLayout(headsPage);
    _headTable = new QTableWidget(headsPage);
    _headTable->setObjectName(QStringLiteral("fissionHeadTable"));
    _headTable->setColumnCount(8);
    _headTable->setHorizontalHeaderLabels({ tr("Head"), tr("Art Index"), tr("Good"), tr("Neutral"),
        tr("Bad"), tr("NPC Script"), tr("Background GVAR"), tr("Static Background") });
    auto* headHeader = _headTable->horizontalHeader();
    headHeader->setSectionResizeMode(QHeaderView::Interactive);
    headHeader->setStretchLastSection(false);
    _headTable->setColumnWidth(0, 130);
    _headTable->setColumnWidth(1, 75);
    _headTable->setColumnWidth(2, 55);
    _headTable->setColumnWidth(3, 70);
    _headTable->setColumnWidth(4, 55);
    _headTable->setColumnWidth(5, 130);
    _headTable->setColumnWidth(6, 145);
    _headTable->setColumnWidth(7, 180);
    _headTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    _headTable->setSelectionMode(QAbstractItemView::SingleSelection);
    _headTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _headTable->setAlternatingRowColors(true);
    headsLayout->addWidget(_headTable, 1);
    auto* headActions = new QHBoxLayout();
    auto* addHeadButton = new QPushButton(tr("Register Existing Head..."), headsPage);
    addHeadButton->setObjectName(QStringLiteral("addFissionHeadButton"));
    connect(addHeadButton, &QPushButton::clicked, this, [this] { addHead(); });
    headActions->addWidget(addHeadButton);
    _editHeadButton = new QPushButton(tr("Edit"), headsPage);
    _editHeadButton->setObjectName(QStringLiteral("editFissionHeadButton"));
    _editHeadButton->setEnabled(false);
    connect(_editHeadButton, &QPushButton::clicked, this, [this] { editHead(); });
    headActions->addWidget(_editHeadButton);
    _removeHeadButton = new QPushButton(tr("Remove"), headsPage);
    _removeHeadButton->setObjectName(QStringLiteral("removeFissionHeadButton"));
    _removeHeadButton->setEnabled(false);
    connect(_removeHeadButton, &QPushButton::clicked, this, [this] { removeHead(); });
    headActions->addWidget(_removeHeadButton);
    auto* importHeadButton = new QPushButton(tr("Import Head Set from Mounted Resources..."), headsPage);
    importHeadButton->setObjectName(QStringLiteral("importFissionHeadSetMountedButton"));
    connect(importHeadButton, &QPushButton::clicked, this, [this] { importHeadArt(); });
    headActions->addWidget(importHeadButton);
    auto* importHeadDiskButton = new QPushButton(tr("Import Head Set from Folder..."), headsPage);
    importHeadDiskButton->setObjectName(QStringLiteral("importFissionHeadSetFolderButton"));
    connect(importHeadDiskButton, &QPushButton::clicked, this, [this] { importHeadArtFromDisk(); });
    headActions->addWidget(importHeadDiskButton);
    _importHeadVoiceButton = new QPushButton(tr("Import Speech Folder..."), headsPage);
    _importHeadVoiceButton->setObjectName(QStringLiteral("importFissionHeadSpeechButton"));
    _importHeadVoiceButton->setEnabled(false);
    connect(_importHeadVoiceButton, &QPushButton::clicked, this, [this] { importHeadVoiceFolder(); });
    headActions->addWidget(_importHeadVoiceButton);
    headActions->addStretch();
    headsLayout->addLayout(headActions);
    connect(_headTable, &QTableWidget::itemSelectionChanged, this, [this] {
        const bool selected = selectedHeadIndex() >= 0;
        _editHeadButton->setEnabled(selected);
        _removeHeadButton->setEnabled(selected);
        _importHeadVoiceButton->setEnabled(selected);
    });
    npcTabs->addTab(headsPage, tr("Talking Heads"));

    auto* backgroundsPage = new QWidget(npcTabs);
    auto* backgroundsLayout = new QVBoxLayout(backgroundsPage);
    _backgroundTable = new QTableWidget(backgroundsPage);
    _backgroundTable->setObjectName(QStringLiteral("fissionBackgroundTable"));
    _backgroundTable->setColumnCount(3);
    _backgroundTable->setHorizontalHeaderLabels({ tr("Background"), tr("Art Index"), tr("Source") });
    _backgroundTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    _backgroundTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    _backgroundTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    _backgroundTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    _backgroundTable->setSelectionMode(QAbstractItemView::SingleSelection);
    _backgroundTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _backgroundTable->setAlternatingRowColors(true);
    backgroundsLayout->addWidget(_backgroundTable, 1);
    auto* backgroundActions = new QHBoxLayout();
    auto* addBackgroundButton = new QPushButton(tr("Register Existing Background..."), backgroundsPage);
    addBackgroundButton->setObjectName(QStringLiteral("addFissionBackgroundButton"));
    connect(addBackgroundButton, &QPushButton::clicked, this, [this] { addBackground(); });
    backgroundActions->addWidget(addBackgroundButton);
    _removeBackgroundButton = new QPushButton(tr("Remove"), backgroundsPage);
    _removeBackgroundButton->setObjectName(QStringLiteral("removeFissionBackgroundButton"));
    _removeBackgroundButton->setEnabled(false);
    connect(_removeBackgroundButton, &QPushButton::clicked, this, [this] { removeBackground(); });
    backgroundActions->addWidget(_removeBackgroundButton);
    auto* importBackgroundButton = new QPushButton(tr("Import Background from Mounted Resources..."), backgroundsPage);
    importBackgroundButton->setObjectName(QStringLiteral("importFissionBackgroundMountedButton"));
    connect(importBackgroundButton, &QPushButton::clicked, this, [this] { importBackgroundArt(); });
    backgroundActions->addWidget(importBackgroundButton);
    auto* importBackgroundDiskButton = new QPushButton(tr("Import Background FRM from Disk..."), backgroundsPage);
    importBackgroundDiskButton->setObjectName(QStringLiteral("importFissionBackgroundDiskButton"));
    connect(importBackgroundDiskButton, &QPushButton::clicked, this, [this] { importBackgroundArtFromDisk(); });
    backgroundActions->addWidget(importBackgroundDiskButton);
    backgroundActions->addStretch();
    backgroundsLayout->addLayout(backgroundActions);
    connect(_backgroundTable, &QTableWidget::itemSelectionChanged, this, [this] {
        _removeBackgroundButton->setEnabled(selectedBackgroundIndex() >= 0);
    });
    npcTabs->addTab(backgroundsPage, tr("Dialogue Backgrounds"));

    npcLayout->addWidget(npcTabs, 1);
    auto* npcNote = new QLabel(
        tr("Talking heads are selected as complete FISSION base-name sets; MUCK gathers their animation FRMs and "
           "derives available dialogue fidget counts. Register Existing uses Project + Target & Dependencies. "
           "Import from Mounted Resources copies the entire selected set into this project. Dialogue backgrounds "
           "remain single-FRM assets."), npcPage);
    npcNote->setWordWrap(true);
    npcLayout->addWidget(npcNote);
    _tabs->addTab(npcPage, tr("NPC Presentation"));

    layout->addWidget(_tabs, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("saveFissionGameContentButton"));
    connect(buttons, &QDialogButtonBox::accepted, this, [this] { saveProject(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);

    if (initialPage == Page::Quests) {
        _tabs->setCurrentIndex(1);
    } else if (initialPage == Page::Holodisks) {
        _tabs->setCurrentIndex(2);
    } else if (initialPage == Page::NpcPresentation) {
        _tabs->setCurrentIndex(3);
    }
    refreshGvarOptions();
    refreshGvarTable();
    refreshQuestTable();
    refreshHolodiskTable();
    refreshHeadTable();
    refreshBackgroundTable();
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
    refreshHolodiskTable();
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
        for (project::FissionHolodiskDefinition& holodisk : _workingCopy.holodisks) {
            if (!holodisk.gvar.vanilla
                && lowerAscii(holodisk.gvar.modName) == lowerAscii(_project.descriptor().internalName)
                && lowerAscii(holodisk.gvar.symbol) == lowerAscii(previous.symbol)) {
                holodisk.gvar.symbol = updated.symbol;
            }
        }
    }
    refreshGvarOptions();
    refreshGvarTable();
    refreshQuestTable();
    refreshHolodiskTable();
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
    const bool holodiskReferenced = std::any_of(
        _workingCopy.holodisks.begin(), _workingCopy.holodisks.end(), [&](const auto& holodisk) {
            return !holodisk.gvar.vanilla
                && lowerAscii(holodisk.gvar.modName) == lowerAscii(_project.descriptor().internalName)
                && lowerAscii(holodisk.gvar.symbol) == lowerAscii(symbol);
        });
    if (referenced || holodiskReferenced) {
        QtDialogs::showError(this, tr("GVAR Is In Use"),
            tr("One or more project quests or holodisks reference this GVAR. Change those references before removing it."));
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
    refreshHolodiskTable();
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

void FissionGameContentProjectDialog::refreshHolodiskTable()
{
    _holodiskTable->setRowCount(static_cast<int>(_workingCopy.holodisks.size()));
    for (std::size_t index = 0; index < _workingCopy.holodisks.size(); ++index) {
        const auto& holodisk = _workingCopy.holodisks[index];
        const int row = static_cast<int>(index);
        const auto runtimeIndex = resolveGvar(holodisk.gvar);
        _holodiskTable->setItem(row, 0, makeReadOnlyItem(qString(holodisk.blockKey)));
        _holodiskTable->setItem(row, 1, makeReadOnlyItem(gvarReferenceLabel(holodisk.gvar)));
        _holodiskTable->setItem(row, 2, makeReadOnlyItem(
            runtimeIndex ? QString::number(*runtimeIndex) : tr("Unresolved")));
        _holodiskTable->setItem(row, 3, makeReadOnlyItem(qString(holodisk.title)));
    }
    _editHolodiskButton->setEnabled(selectedHolodiskIndex() >= 0);
    _removeHolodiskButton->setEnabled(selectedHolodiskIndex() >= 0);
}

void FissionGameContentProjectDialog::addHolodisk()
{
    if (_workingCopy.holodisks.size() >= 4500) {
        QtDialogs::showError(this, tr("No Holodisk Blocks Available"),
            tr("This project already uses all 4500 FISSION Pip-Boy message blocks."));
        return;
    }
    if (_gvarOptions.empty()) {
        QtDialogs::showError(this, tr("No GVARs Available"),
            tr("Create a project GVAR or mount a target/dependency containing vanilla or mod GVAR definitions before creating a holodisk."));
        return;
    }

    std::vector<std::tuple<project::FissionGvarReference, int, QString>> options;
    for (const GvarOption& option : _gvarOptions) {
        options.emplace_back(option.reference, option.runtimeIndex, option.label);
    }

    project::FissionHolodiskDefinition initial;
    const std::string ownMod = lowerAscii(_project.descriptor().internalName);
    const auto projectGvar = std::find_if(_gvarOptions.begin(), _gvarOptions.end(), [&](const GvarOption& option) {
        return !option.reference.vanilla && lowerAscii(option.reference.modName) == ownMod;
    });
    initial.gvar = projectGvar != _gvarOptions.end()
        ? projectGvar->reference : _gvarOptions.front().reference;

    EditHolodiskDialog dialog(&initial, options, true, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const project::FissionHolodiskDefinition added = dialog.definition();
    const std::string key = lowerAscii(added.blockKey);
    if (std::any_of(_workingCopy.holodisks.begin(), _workingCopy.holodisks.end(), [&](const auto& holodisk) {
            return lowerAscii(holodisk.blockKey) == key;
        })) {
        QtDialogs::showError(this, tr("Holodisk Block Key Already Used"),
            tr("Each holodisk in this project must have a unique block key."));
        return;
    }
    if (std::any_of(_workingCopy.holodisks.begin(), _workingCopy.holodisks.end(), [&](const auto& holodisk) {
            return project::fissionGvarReferenceKey(holodisk.gvar)
                == project::fissionGvarReferenceKey(added.gvar);
        })) {
        QtDialogs::showError(this, tr("Visibility GVAR Already Used"),
            tr("FISSION uses one holodisk per visibility GVAR within a mod. Choose a different GVAR."));
        return;
    }
    _workingCopy.holodisks.push_back(added);
    refreshHolodiskTable();
}

void FissionGameContentProjectDialog::editHolodisk()
{
    const int index = selectedHolodiskIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.holodisks.size()) {
        return;
    }
    std::vector<std::tuple<project::FissionGvarReference, int, QString>> options;
    for (const GvarOption& option : _gvarOptions) {
        options.emplace_back(option.reference, option.runtimeIndex, option.label);
    }

    const auto previous = _workingCopy.holodisks[static_cast<std::size_t>(index)];
    EditHolodiskDialog dialog(&previous, options, false, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const project::FissionHolodiskDefinition updated = dialog.definition();
    if (std::any_of(_workingCopy.holodisks.begin(), _workingCopy.holodisks.end(), [&](const auto& holodisk) {
            return &holodisk != &_workingCopy.holodisks[static_cast<std::size_t>(index)]
                && lowerAscii(holodisk.blockKey) == lowerAscii(updated.blockKey);
        })) {
        QtDialogs::showError(this, tr("Holodisk Block Key Already Used"),
            tr("Each holodisk in this project must have a unique block key."));
        return;
    }
    if (std::any_of(_workingCopy.holodisks.begin(), _workingCopy.holodisks.end(), [&](const auto& holodisk) {
            return &holodisk != &_workingCopy.holodisks[static_cast<std::size_t>(index)]
                && project::fissionGvarReferenceKey(holodisk.gvar)
                    == project::fissionGvarReferenceKey(updated.gvar);
        })) {
        QtDialogs::showError(this, tr("Visibility GVAR Already Used"),
            tr("FISSION uses one holodisk per visibility GVAR within a mod. Choose a different GVAR."));
        return;
    }
    _workingCopy.holodisks[static_cast<std::size_t>(index)] = updated;
    refreshHolodiskTable();
}

void FissionGameContentProjectDialog::removeHolodisk()
{
    const int index = selectedHolodiskIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.holodisks.size()) {
        return;
    }
    const auto& holodisk = _workingCopy.holodisks[static_cast<std::size_t>(index)];
    if (QMessageBox::question(this, tr("Remove Holodisk"),
            tr("Remove holodisk '%1'? Its generated message file will be removed when the project is saved.")
                .arg(qString(holodisk.blockKey))) != QMessageBox::Yes) {
        return;
    }
    _workingCopy.holodisks.erase(_workingCopy.holodisks.begin() + index);
    refreshHolodiskTable();
}

void FissionGameContentProjectDialog::refreshHeadTable()
{
    if (_headTable == nullptr) return;
    _headTable->setRowCount(static_cast<int>(_workingCopy.heads.size()));
    for (std::size_t index = 0; index < _workingCopy.heads.size(); ++index) {
        const auto& head = _workingCopy.heads[index];
        auto* name = makeReadOnlyItem(qString(head.assetName));
        name->setData(Qt::UserRole, static_cast<qulonglong>(index));
        _headTable->setItem(static_cast<int>(index), 0, name);
        _headTable->setItem(static_cast<int>(index), 1,
            makeReadOnlyItem(QString::number(fission::makeArtIndex(head.assetName))));
        _headTable->setItem(static_cast<int>(index), 2, makeReadOnlyItem(QString::number(head.goodFidgetCount)));
        _headTable->setItem(static_cast<int>(index), 3, makeReadOnlyItem(QString::number(head.neutralFidgetCount)));
        _headTable->setItem(static_cast<int>(index), 4, makeReadOnlyItem(QString::number(head.badFidgetCount)));
        _headTable->setItem(static_cast<int>(index), 5,
            makeReadOnlyItem(head.npcScript.empty() ? tr("-") : qString(head.npcScript)));
        QString gvarLabel = tr("-");
        if (head.backgroundGvar) {
            gvarLabel = gvarReferenceLabel(*head.backgroundGvar);
            const auto runtime = resolveGvar(*head.backgroundGvar);
            if (runtime) gvarLabel += tr(" [%1]").arg(*runtime);
        }
        _headTable->setItem(static_cast<int>(index), 6, makeReadOnlyItem(gvarLabel));
        _headTable->setItem(static_cast<int>(index), 7,
            makeReadOnlyItem(head.staticBackground.empty() ? tr("-") : qString(head.staticBackground)));
    }
    _editHeadButton->setEnabled(selectedHeadIndex() >= 0);
    _removeHeadButton->setEnabled(selectedHeadIndex() >= 0);
    _importHeadVoiceButton->setEnabled(selectedHeadIndex() >= 0);
}

void FissionGameContentProjectDialog::refreshBackgroundTable()
{
    if (_backgroundTable == nullptr) return;
    _backgroundTable->setRowCount(static_cast<int>(_workingCopy.backgrounds.size()));
    for (std::size_t index = 0; index < _workingCopy.backgrounds.size(); ++index) {
        const auto& background = _workingCopy.backgrounds[index];
        auto* name = makeReadOnlyItem(qString(background.assetName));
        name->setData(Qt::UserRole, static_cast<qulonglong>(index));
        _backgroundTable->setItem(static_cast<int>(index), 0, name);
        _backgroundTable->setItem(static_cast<int>(index), 1,
            makeReadOnlyItem(QString::number(fission::makeArtIndex(background.assetName))));
        const auto localPath = _project.workspace().resolveContentPath(
            "art/backgrnd/" + background.assetName + ".frm");
        const bool local = localPath && std::filesystem::is_regular_file(*localPath);
        _backgroundTable->setItem(static_cast<int>(index), 2,
            makeReadOnlyItem(local ? tr("Project") : tr("Mounted resource")));
    }
    _removeBackgroundButton->setEnabled(selectedBackgroundIndex() >= 0);
}

void FissionGameContentProjectDialog::setMountedResourceContext(
    std::shared_ptr<resource::GameResources> activeResources,
    resource::ExternalResourceSourceManager* externalSources)
{
    _resourcesShared = std::move(activeResources);
    _externalResourceSources = externalSources;
}

std::optional<std::string> FissionGameContentProjectDialog::selectExistingArtName(std::string_view category)
{
    resource::GameResources& activeResources = _resourcesShared ? *_resourcesShared : _resources;
    std::set<std::string> excluded;
    if (category == "heads") {
        for (const auto& head : _workingCopy.heads) excluded.insert(lowerAscii(head.assetName));
    } else {
        for (const auto& background : _workingCopy.backgrounds) excluded.insert(lowerAscii(background.assetName));
    }

    const bool headSetMode = category == "heads";
    auto choices = headSetMode
        ? collectHeadArtChoices(activeResources, {}, excluded)
        : collectBackgroundChoices(activeResources, {}, excluded);
    if (choices.empty()) {
        QtDialogs::showInfo(this, headSetMode ? tr("No Existing Talking Heads") : tr("No Existing Dialogue Backgrounds"),
            headSetMode
                ? tr("No registered talking-head art sets were found in the active Project and Target & Dependencies resources.")
                : tr("No registered dialogue background FRMs were found in the active Project and Target & Dependencies resources."));
        return std::nullopt;
    }
    FissionArtResourcePickerDialog picker(std::move(choices), headSetMode, false, this);
    if (picker.exec() != QDialog::Accepted) return std::nullopt;
    const auto selected = picker.selectedChoice();
    return selected ? std::optional<std::string>(selected->assetName) : std::nullopt;
}

std::optional<std::string> FissionGameContentProjectDialog::importMountedArt(std::string_view category)
{
    if (!_resourcesShared) {
        QtDialogs::showError(this, tr("Mounted Resources Unavailable"),
            tr("The active Project resource context was not supplied. Open the NPC Presentation manager from the active Project menu."));
        return std::nullopt;
    }

    const std::string categoryName(category);
    const auto artDirectory = _project.workspace().resolveContentPath("art/" + categoryName);
    if (!artDirectory || !_project.workspace().isSafeContentPath(*artDirectory)) {
        QtDialogs::showError(this, tr("Unsafe Project Art Directory"),
            tr("The project's art/%1 directory is not a safe location inside the project workspace.").arg(qString(category)));
        return std::nullopt;
    }

    std::set<std::string> excluded;
    if (category == "heads") {
        for (const auto& head : _workingCopy.heads) excluded.insert(lowerAscii(head.assetName));
    } else {
        for (const auto& background : _workingCopy.backgrounds) excluded.insert(lowerAscii(background.assetName));
    }

    const bool headSetMode = category == "heads";
    std::vector<ArtResourceChoice> choices = headSetMode
        ? collectHeadArtChoices(*_resourcesShared, tr("Project + Target & Dependencies"), excluded)
        : collectBackgroundChoices(*_resourcesShared, tr("Project + Target & Dependencies"), excluded);
    if (_externalResourceSources != nullptr) {
        for (const auto& source : _externalResourceSources->sources()) {
            if (source.resources == nullptr) continue;
            auto externalChoices = headSetMode
                ? collectHeadArtChoices(*source.resources, qString(source.name), excluded)
                : collectBackgroundChoices(*source.resources, qString(source.name), excluded);
            choices.insert(choices.end(),
                std::make_move_iterator(externalChoices.begin()), std::make_move_iterator(externalChoices.end()));
        }
    }

    // Import is an explicit copy. Disable any choice whose destination would
    // collide with even one existing project file; head sets are all-or-nothing.
    for (auto& choice : choices) {
        for (const auto& sourcePath : choice.resourcePaths) {
            const std::filesystem::path destination = _project.workspace().resolveContentPath(
                "art/" + categoryName + "/" + sourcePath.filename().string()).value_or(std::filesystem::path{});
            std::error_code ec;
            if (destination.empty() || !_project.workspace().isSafeContentPath(destination)
                || std::filesystem::exists(destination, ec) || ec) {
                choice.selectable = false;
                choice.status = tr("One or more destination files already exist or are outside the project workspace");
                break;
            }
        }
    }

    if (choices.empty()) {
        QtDialogs::showInfo(this, tr("No Mounted Art Found"),
            headSetMode
                ? tr("No registered talking-head sets were found in the mounted resources.")
                : tr("No registered dialogue backgrounds were found in the mounted resources."));
        return std::nullopt;
    }
    FissionArtResourcePickerDialog picker(std::move(choices), headSetMode, true, this);
    if (picker.exec() != QDialog::Accepted) return std::nullopt;
    const auto selected = picker.selectedChoice();
    if (!selected) return std::nullopt;

    std::string error;
    bool imported = false;
    if (headSetMode) {
        imported = importHeadArtSetIntoProject(_project, *selected, &error);
    } else if (selected->resources != nullptr && !selected->resourcePaths.empty()) {
        imported = importResourceBytesIntoProject(_project, selected->resources->files(),
            selected->resourcePaths.front(), "art/backgrnd/" + selected->assetName + ".frm", &error);
    }
    if (!imported) {
        QtDialogs::showError(this, tr("Could Not Import Art"), qString(error.empty()
            ? std::string_view("The selected resource could not be imported") : std::string_view(error)));
        return std::nullopt;
    }

    _resourcesShared->files().refresh();
    _resourcesShared->clearCaches();
    return selected->assetName;
}

void FissionGameContentProjectDialog::addHead()
{
    const auto assetName = selectExistingArtName("heads");
    if (!assetName) return;
    resource::GameResources& activeResources = _resourcesShared ? *_resourcesShared : _resources;
    const auto availableFrames = activeResources.files().list("art/heads/*.frm");
    const auto artSet = fission::collectFissionHeadArtSet(*assetName, availableFrames);
    if (!artSet.complete()) {
        QtDialogs::showError(this, tr("Incomplete Talking-Head Art Set"),
            tr("The selected head is missing required animation FRMs. MUCK will not register an incomplete talking head."));
        return;
    }

    std::vector<std::tuple<project::FissionGvarReference, int, QString>> gvars;
    for (const auto& option : _gvarOptions) gvars.emplace_back(option.reference, option.runtimeIndex, option.label);
    std::vector<std::string> backgrounds = registeredArtNames(activeResources, "backgrnd");
    for (const auto& entry : _workingCopy.backgrounds) backgrounds.push_back(entry.assetName);
    std::sort(backgrounds.begin(), backgrounds.end(), [](const auto& a, const auto& b) { return lowerAscii(a) < lowerAscii(b); });
    backgrounds.erase(std::unique(backgrounds.begin(), backgrounds.end(), [](const auto& a, const auto& b) {
        return lowerAscii(a) == lowerAscii(b);
    }), backgrounds.end());

    EditFissionHeadDialog dialog(*assetName, &artSet, nullptr, gvars, activeResources.fissionScripts(), backgrounds, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto added = dialog.definition();
    const auto duplicate = std::find_if(_workingCopy.heads.begin(), _workingCopy.heads.end(), [&](const auto& current) {
        return lowerAscii(current.assetName) == lowerAscii(added.assetName);
    });
    if (duplicate != _workingCopy.heads.end()) {
        QtDialogs::showError(this, tr("Head Already Registered"), tr("This head already has a project registration."));
        return;
    }
    auto candidate = _workingCopy;
    candidate.heads.push_back(added);
    const auto issues = project::validateFissionGameContentProject(_project.descriptor(), candidate);
    if (!issues.empty()) {
        QtDialogs::showError(this, tr("Invalid Head Registration"),
            tr("%1: %2").arg(qString(issues.front().field), qString(issues.front().message)));
        return;
    }
    _workingCopy = std::move(candidate);
    refreshHeadTable();
}

void FissionGameContentProjectDialog::editHead()
{
    const int index = selectedHeadIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.heads.size()) return;
    resource::GameResources& activeResources = _resourcesShared ? *_resourcesShared : _resources;
    const auto availableFrames = activeResources.files().list("art/heads/*.frm");
    const auto previous = _workingCopy.heads[static_cast<std::size_t>(index)];
    const auto artSet = fission::collectFissionHeadArtSet(previous.assetName, availableFrames);
    if (!artSet.complete()) {
        QtDialogs::showError(this, tr("Talking-Head Art Set Unavailable"),
            tr("The registered head '%1' no longer has all required animation FRMs in the active Project and Target resources.")
                .arg(qString(previous.assetName)));
        return;
    }

    std::vector<std::tuple<project::FissionGvarReference, int, QString>> gvars;
    for (const auto& option : _gvarOptions) gvars.emplace_back(option.reference, option.runtimeIndex, option.label);
    std::vector<std::string> backgrounds = registeredArtNames(activeResources, "backgrnd");
    for (const auto& entry : _workingCopy.backgrounds) backgrounds.push_back(entry.assetName);
    std::sort(backgrounds.begin(), backgrounds.end(), [](const auto& a, const auto& b) { return lowerAscii(a) < lowerAscii(b); });
    backgrounds.erase(std::unique(backgrounds.begin(), backgrounds.end(), [](const auto& a, const auto& b) {
        return lowerAscii(a) == lowerAscii(b);
    }), backgrounds.end());

    EditFissionHeadDialog dialog(previous.assetName, &artSet, &previous, gvars,
        activeResources.fissionScripts(), backgrounds, this);
    if (dialog.exec() != QDialog::Accepted) return;
    const auto updated = dialog.definition();
    for (std::size_t i = 0; i < _workingCopy.heads.size(); ++i) {
        if (i != static_cast<std::size_t>(index)
            && lowerAscii(_workingCopy.heads[i].assetName) == lowerAscii(updated.assetName)) {
            QtDialogs::showError(this, tr("Head Already Registered"), tr("Another project registration uses this head name."));
            return;
        }
    }
    auto candidate = _workingCopy;
    candidate.heads[static_cast<std::size_t>(index)] = updated;
    const auto issues = project::validateFissionGameContentProject(_project.descriptor(), candidate);
    if (!issues.empty()) {
        QtDialogs::showError(this, tr("Invalid Head Registration"),
            tr("%1: %2").arg(qString(issues.front().field), qString(issues.front().message)));
        return;
    }
    _workingCopy = std::move(candidate);
    refreshHeadTable();
    _headTable->selectRow(index);
}

void FissionGameContentProjectDialog::removeHead()
{
    const int index = selectedHeadIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.heads.size()) return;
    const auto head = _workingCopy.heads[static_cast<std::size_t>(index)];
    if (QMessageBox::question(this, tr("Remove Head Registration"),
        tr("Remove the FISSION registration for '%1'? The head FRM and speech resources will remain in the project.")
            .arg(qString(head.assetName))) != QMessageBox::Yes) return;
    _workingCopy.heads.erase(_workingCopy.heads.begin() + index);
    refreshHeadTable();
}

void FissionGameContentProjectDialog::importHeadArt()
{
    const auto imported = importMountedArt("heads");
    if (!imported) return;
    resource::GameResources& activeResources = _resourcesShared ? *_resourcesShared : _resources;
    const auto availableFrames = activeResources.files().list("art/heads/*.frm");
    const auto artSet = fission::collectFissionHeadArtSet(*imported, availableFrames);
    if (!artSet.complete()) {
        QtDialogs::showError(this, tr("Imported Talking-Head Set Is Incomplete"),
            tr("The imported component files could not be resolved as a complete FISSION talking-head set."));
        return;
    }
    _workingCopy.heads.push_back({ *imported, artSet.goodFidgetCount, artSet.neutralFidgetCount,
        artSet.badFidgetCount, {}, std::nullopt, {} });
    refreshHeadTable();
    _headTable->selectRow(static_cast<int>(_workingCopy.heads.size() - 1));
}

void FissionGameContentProjectDialog::importHeadArtFromDisk()
{
    const QString folder = QFileDialog::getExistingDirectory(this, tr("Choose Folder Containing Talking-Head Sets"), QString(),
        QFileDialog::ShowDirsOnly);
    if (folder.isEmpty()) return;
    auto choices = collectDiskHeadArtChoices(std::filesystem::path(folder.toStdString()));
    const std::set<std::string> excluded = [&] {
        std::set<std::string> result;
        for (const auto& head : _workingCopy.heads) result.insert(lowerAscii(head.assetName));
        return result;
    }();
    for (auto& choice : choices) {
        if (excluded.contains(lowerAscii(choice.assetName))) {
            choice.selectable = false;
            choice.status = tr("Already registered in this project");
        }
        for (const auto& sourcePath : choice.resourcePaths) {
            const auto destination = _project.workspace().resolveContentPath("art/heads/" + sourcePath.filename().string());
            std::error_code ec;
            if (!destination || !_project.workspace().isSafeContentPath(*destination)
                || std::filesystem::exists(*destination, ec) || ec) {
                choice.selectable = false;
                choice.status = tr("One or more project destination files already exist or are unsafe");
                break;
            }
        }
    }
    if (choices.empty()) {
        QtDialogs::showInfo(this, tr("No Talking-Head Sets Found"),
            tr("The selected folder contains no FISSION talking-head component FRMs."));
        return;
    }
    FissionArtResourcePickerDialog picker(std::move(choices), true, true, this);
    if (picker.exec() != QDialog::Accepted) return;
    const auto selected = picker.selectedChoice();
    if (!selected) return;
    std::string error;
    if (!importHeadArtSetFromDisk(_project, *selected, &error)) {
        QtDialogs::showError(this, tr("Could Not Import Talking-Head Set"), qString(error));
        return;
    }
    if (_resourcesShared) {
        _resourcesShared->files().refresh();
        _resourcesShared->clearCaches();
    }
    _workingCopy.heads.push_back({ selected->assetName,
        selected->headSet.goodFidgetCount, selected->headSet.neutralFidgetCount,
        selected->headSet.badFidgetCount, {}, std::nullopt, {} });
    refreshHeadTable();
    _headTable->selectRow(static_cast<int>(_workingCopy.heads.size() - 1));
}

void FissionGameContentProjectDialog::importHeadVoiceFolder()
{
    const int index = selectedHeadIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.heads.size()) return;
    const auto& head = _workingCopy.heads[static_cast<std::size_t>(index)];
    const QString selected = QFileDialog::getExistingDirectory(this, tr("Import Speech Resources for %1")
        .arg(qString(head.assetName)), QString(), QFileDialog::ShowDirsOnly);
    if (selected.isEmpty()) return;
    std::size_t copied = 0;
    std::string error;
    if (!importDirectoryIntoProject(_project, std::filesystem::path(selected.toStdString()),
        "sound/speech/" + head.assetName, &copied, &error)) {
        QtDialogs::showError(this, tr("Could Not Import Speech Resources"), qString(error));
        return;
    }
    QtDialogs::showInfo(this, tr("Speech Resources Imported"),
        tr("Imported %1 file(s) into sound/speech/%2. Existing files were not overwritten.")
            .arg(static_cast<qulonglong>(copied)).arg(qString(head.assetName)));
}

void FissionGameContentProjectDialog::addBackground()
{
    const auto assetName = selectExistingArtName("backgrnd");
    if (!assetName) return;
    if (std::any_of(_workingCopy.backgrounds.begin(), _workingCopy.backgrounds.end(), [&](const auto& value) {
        return lowerAscii(value.assetName) == lowerAscii(*assetName);
    })) {
        QtDialogs::showError(this, tr("Background Already Registered"), tr("This background already has a project registration."));
        return;
    }
    _workingCopy.backgrounds.push_back({ *assetName });
    refreshBackgroundTable();
}

void FissionGameContentProjectDialog::removeBackground()
{
    const int index = selectedBackgroundIndex();
    if (index < 0 || static_cast<std::size_t>(index) >= _workingCopy.backgrounds.size()) return;
    const auto background = _workingCopy.backgrounds[static_cast<std::size_t>(index)];
    if (QMessageBox::question(this, tr("Remove Background Registration"),
        tr("Remove the registration for '%1'? The background FRM and any head references will remain unchanged.")
            .arg(qString(background.assetName))) != QMessageBox::Yes) return;
    _workingCopy.backgrounds.erase(_workingCopy.backgrounds.begin() + index);
    refreshBackgroundTable();
}

void FissionGameContentProjectDialog::importBackgroundArt()
{
    const auto imported = importMountedArt("backgrnd");
    if (!imported) return;
    _workingCopy.backgrounds.push_back({ *imported });
    refreshBackgroundTable();
    _backgroundTable->selectRow(static_cast<int>(_workingCopy.backgrounds.size() - 1));
}

void FissionGameContentProjectDialog::importBackgroundArtFromDisk()
{
    const QString selected = QFileDialog::getOpenFileName(this, tr("Import Dialogue Background FRM from Disk"), QString(),
        tr("Fallout FRM images (*.frm);;All files (*)"));
    if (selected.isEmpty()) return;
    const QFileInfo sourceInfo(selected);
    if (sourceInfo.suffix().compare(QStringLiteral("frm"), Qt::CaseInsensitive) != 0) {
        QtDialogs::showError(this, tr("Invalid Background Art File"), tr("Select a Fallout FRM resource."));
        return;
    }
    const std::string assetName = utf8String(sourceInfo.completeBaseName());
    if (!project::isValidFissionArtAssetName(assetName)) {
        QtDialogs::showError(this, tr("Invalid Background Filename"),
            tr("The filename must contain 1-31 ASCII letters, digits or underscores."));
        return;
    }
    if (std::any_of(_workingCopy.backgrounds.begin(), _workingCopy.backgrounds.end(), [&](const auto& value) {
        return lowerAscii(value.assetName) == lowerAscii(assetName);
    })) {
        QtDialogs::showError(this, tr("Background Already Registered"), tr("This background already has a project registration."));
        return;
    }
    std::string error;
    if (!importFileIntoProject(_project, std::filesystem::path(selected.toStdString()),
        "art/backgrnd/" + assetName + ".frm", &error)) {
        QtDialogs::showError(this, tr("Could Not Import Background Art"), qString(error));
        return;
    }
    _workingCopy.backgrounds.push_back({ assetName });
    refreshBackgroundTable();
}

bool FissionGameContentProjectDialog::artAssetAvailable(fission::ArtType type, std::string_view assetName) const
{
    if (!project::isValidFissionArtAssetName(assetName)) return false;
    if (type == fission::ArtType::HEAD) {
        const auto names = registeredArtNames(_resources, "heads");
        const bool knownHead = std::any_of(names.begin(), names.end(), [&](const auto& name) {
            return lowerAscii(name) == lowerAscii(assetName);
        }) || std::any_of(_workingCopy.heads.begin(), _workingCopy.heads.end(), [&](const auto& head) {
            return lowerAscii(head.assetName) == lowerAscii(assetName);
        });
        if (!knownHead) return false;

        fission::FissionArtRegistry registry;
        const auto report = registry.rebuild(_resources.files());
        const int index = fission::makeArtIndex(assetName);
        if (std::any_of(report.collisions.begin(), report.collisions.end(), [&](const auto& collision) {
            return collision.type == fission::ArtType::HEAD && collision.index == index;
        })) return false;

        const auto availableFrames = _resources.files().list("art/heads/*.frm");
        const auto headSet = fission::collectFissionHeadArtSet(assetName, availableFrames);
        if (!headSet.complete()) return false;
        for (const auto& framePath : headSet.framePaths) {
            const auto projectPath = _project.workspace().resolveContentPath(framePath.generic_string());
            if (projectPath && std::filesystem::exists(*projectPath)
                && !_project.workspace().isSafeContentPath(*projectPath)) {
                return false;
            }
        }
        return true;
    }

    const std::string path = "art/backgrnd/" + std::string(assetName) + ".frm";
    const auto projectPath = _project.workspace().resolveContentPath(path);
    std::error_code ec;
    if (projectPath && std::filesystem::is_regular_file(*projectPath, ec) && !ec
        && _project.workspace().isSafeContentPath(*projectPath)) return true;
    if (const auto vanillaIndex = vanillaArtIndex(_resources.files(), "backgrnd", assetName)) {
        if (_resources.files().exists(path)) return true;
    }

    fission::FissionArtRegistry art;
    const auto report = art.rebuild(_resources.files());
    const int index = fission::makeArtIndex(assetName);
    if (std::any_of(report.collisions.begin(), report.collisions.end(), [&](const auto& collision) {
        return collision.type == fission::ArtType::BACKGROUND && collision.index == index;
    })) return false;
    const auto entry = art.findByIndex(fission::ArtType::BACKGROUND, index);
    return entry && lowerAscii(entry->assetBaseName) == lowerAscii(assetName)
        && _resources.files().exists(entry->sourceAssetPath);
}

std::optional<int> FissionGameContentProjectDialog::resolveBackgroundIndex(std::string_view assetName) const
{
    if (!project::isValidFissionArtAssetName(assetName)) return std::nullopt;
    if (std::any_of(_workingCopy.backgrounds.begin(), _workingCopy.backgrounds.end(), [&](const auto& background) {
        return lowerAscii(background.assetName) == lowerAscii(assetName);
    })) {
        return fission::makeArtIndex(assetName);
    }
    if (const auto vanillaIndex = vanillaArtIndex(_resources.files(), "backgrnd", assetName)) {
        const std::string path = "art/backgrnd/" + std::string(assetName) + ".frm";
        if (_resources.files().exists(path)) return vanillaIndex;
    }
    fission::FissionArtRegistry art;
    const auto report = art.rebuild(_resources.files());
    const int index = fission::makeArtIndex(assetName);
    if (std::any_of(report.collisions.begin(), report.collisions.end(), [&](const auto& collision) {
        return collision.type == fission::ArtType::BACKGROUND && collision.index == index;
    })) return std::nullopt;
    const auto entry = art.findByIndex(fission::ArtType::BACKGROUND, index);
    if (!entry || lowerAscii(entry->assetBaseName) != lowerAscii(assetName)
        || !_resources.files().exists(entry->sourceAssetPath)) return std::nullopt;
    return entry->index;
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
    resolver.isPipboyBlockAvailable = [this](std::string_view blockKey) {
        const std::string ownMod = lowerAscii(_project.descriptor().internalName);
        const std::string wantedKey = lowerAscii(blockKey);
        const uint32_t baseId = fission::makeMessageBlockBaseId(
            fission::MessageBlockType::PIPBOY, _project.descriptor().internalName, blockKey);
        if (baseId == 0) {
            return false;
        }
        for (const auto& collision : _resources.fissionMessageCollisions()) {
            if (collision.list == fission::FissionMessageList::PIPBOY
                && collision.id >= static_cast<int>(baseId)
                && collision.id < static_cast<int>(baseId + 200U)) {
                return false;
            }
        }
        for (uint32_t offset = 0; offset < 200U; ++offset) {
            const auto entry = _resources.fissionMessage(
                fission::FissionMessageList::PIPBOY, static_cast<int>(baseId + offset));
            if (entry && (lowerAscii(entry->modName) != ownMod || lowerAscii(entry->blockKey) != wantedKey)) {
                return false;
            }
        }
        return true;
    };
    resolver.isScriptAvailable = [this](std::string_view scriptName) {
        const auto script = _resources.fissionScriptByName(scriptName);
        return script.has_value() && script->programAvailable;
    };
    resolver.resolveBackgroundIndex = [this](std::string_view assetName) {
        return resolveBackgroundIndex(assetName);
    };
    resolver.isHeadAssetAvailable = [this](std::string_view assetName) {
        return artAssetAvailable(fission::ArtType::HEAD, assetName);
    };
    resolver.isBackgroundAssetAvailable = [this](std::string_view assetName) {
        return artAssetAvailable(fission::ArtType::BACKGROUND, assetName);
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

    fission::FissionArtRegistry artRegistry;
    const auto artReport = artRegistry.rebuild(_resources.files());
    for (const auto& head : _workingCopy.heads) {
        const int index = fission::makeArtIndex(head.assetName);
        const auto reportedCollision = std::find_if(artReport.collisions.begin(), artReport.collisions.end(), [&](const auto& collision) {
            return collision.type == fission::ArtType::HEAD && collision.index == index;
        });
        if (reportedCollision != artReport.collisions.end()) {
            QtDialogs::showError(this, tr("Head Art Index Collision"),
                tr("Head '%1' hashes to art index %2, which has a collision between '%3' and '%4'. "
                   "Resolve the mounted art collision before saving.")
                    .arg(qString(head.assetName)).arg(index)
                    .arg(qString(reportedCollision->previousAssetName), qString(reportedCollision->replacementAssetName)));
            return;
        }
        const auto occupied = artRegistry.findByIndex(fission::ArtType::HEAD, index);
        if (occupied && lowerAscii(occupied->assetBaseName) != lowerAscii(head.assetName)) {
            QtDialogs::showError(this, tr("Head Art Index Collision"),
                tr("Head '%1' hashes to art index %2, already used by '%3'. Rename the asset or resolve the mounted art collision.")
                    .arg(qString(head.assetName)).arg(index).arg(qString(occupied->assetBaseName)));
            return;
        }
    }
    for (const auto& background : _workingCopy.backgrounds) {
        const int index = fission::makeArtIndex(background.assetName);
        const auto reportedCollision = std::find_if(artReport.collisions.begin(), artReport.collisions.end(), [&](const auto& collision) {
            return collision.type == fission::ArtType::BACKGROUND && collision.index == index;
        });
        if (reportedCollision != artReport.collisions.end()) {
            QtDialogs::showError(this, tr("Background Art Index Collision"),
                tr("Background '%1' hashes to art index %2, which has a collision between '%3' and '%4'. "
                   "Resolve the mounted art collision before saving.")
                    .arg(qString(background.assetName)).arg(index)
                    .arg(qString(reportedCollision->previousAssetName), qString(reportedCollision->replacementAssetName)));
            return;
        }
        const auto occupied = artRegistry.findByIndex(fission::ArtType::BACKGROUND, index);
        if (occupied && lowerAscii(occupied->assetBaseName) != lowerAscii(background.assetName)) {
            QtDialogs::showError(this, tr("Background Art Index Collision"),
                tr("Background '%1' hashes to art index %2, already used by '%3'. Rename the asset or resolve the mounted art collision.")
                    .arg(qString(background.assetName)).arg(index).arg(qString(occupied->assetBaseName)));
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

int FissionGameContentProjectDialog::selectedHolodiskIndex() const
{
    return _holodiskTable->currentRow();
}

int FissionGameContentProjectDialog::selectedHeadIndex() const
{
    return _headTable != nullptr ? _headTable->currentRow() : -1;
}

int FissionGameContentProjectDialog::selectedBackgroundIndex() const
{
    return _backgroundTable != nullptr ? _backgroundTable->currentRow() : -1;
}

} // namespace geck
