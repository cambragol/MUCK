#include "ProEditorDialog.h"
#include "MessageSelectorDialog.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/pro/ProAmmoWidget.h"
#include "ui/widgets/pro/ProArmorWidget.h"
#include "ui/widgets/pro/ProContainerKeyWidget.h"
#include "ui/widgets/pro/ProCritterWidget.h"
#include "ui/widgets/pro/ProDrugWidget.h"
#include "ui/widgets/pro/ProMiscItemWidget.h"
#include "ui/widgets/pro/ProMiscObjectWidget.h"
#include "ui/widgets/pro/ProSceneryWidget.h"
#include "ui/widgets/pro/ProTabWidget.h"
#include "ui/widgets/pro/ProTileWidget.h"
#include "ui/widgets/pro/ProWallWidget.h"
#include "ui/widgets/pro/ProWeaponWidget.h"

#include <QMessageBox>
#include <QTimer>
#include <QFileDialog>
#include <filesystem>
#include <algorithm>
#include <utility>
#include <system_error>
#include <optional>
#include <spdlog/spdlog.h>

#include "writer/pro/ProWriter.h"
#include "resource/GameResources.h"
#include "project/FissionProtoProjectStore.h"
#include "FrmSelectorDialog.h"

#include <util/ProHelper.h>

namespace geck {

namespace {

struct ProjectProContext {
    std::filesystem::path savePath;
    QString displayName;
    QString description;
    bool registeredProjectObject = false;
    bool legacyPropertiesNeedMigration = false;
};

std::optional<ProjectProContext> resolveProjectProContext(
    resource::GameResources& resources, const std::shared_ptr<Pro>& pro)
{
    if (!pro || pro->path().empty()) {
        return std::nullopt;
    }

    const auto source = resources.files().sourceInfo(pro->path());
    if (!source || source->kind != resource::MountedSourceInfo::Kind::Directory) {
        return std::nullopt;
    }

    const std::filesystem::path projectRoot = source->sourcePath.lexically_normal();
    std::error_code ec;
    if (!std::filesystem::is_regular_file(projectRoot / "project.muck", ec) || ec) {
        return std::nullopt;
    }

    std::filesystem::path relativePath = pro->path();
    if (relativePath.is_absolute()) {
        relativePath = relativePath.relative_path();
    }
    relativePath = relativePath.lexically_normal();
    if (relativePath.empty() || relativePath.is_absolute()) {
        return std::nullopt;
    }
    for (const auto& component : relativePath) {
        if (component == "..") {
            return std::nullopt;
        }
    }

    const std::filesystem::path savePath = (projectRoot / relativePath).lexically_normal();
    const std::filesystem::path containedPath = savePath.lexically_relative(projectRoot);
    if (containedPath.empty() || containedPath.is_absolute()) {
        return std::nullopt;
    }
    for (const auto& component : containedPath) {
        if (component == "..") {
            return std::nullopt;
        }
    }
    if (!std::filesystem::is_regular_file(savePath, ec) || ec
        || savePath.extension() != ".pro") {
        return std::nullopt;
    }

    // Do not let a symlink inside the project redirect an automatic save outside it.
    ec.clear();
    const std::filesystem::path canonicalRoot = std::filesystem::weakly_canonical(projectRoot, ec);
    if (ec) {
        return std::nullopt;
    }
    ec.clear();
    const std::filesystem::path canonicalSavePath = std::filesystem::weakly_canonical(savePath, ec);
    if (ec) {
        return std::nullopt;
    }
    const std::filesystem::path canonicalRelative = canonicalSavePath.lexically_relative(canonicalRoot);
    if (canonicalRelative.empty() || canonicalRelative.is_absolute()) {
        return std::nullopt;
    }
    for (const auto& component : canonicalRelative) {
        if (component == "..") {
            return std::nullopt;
        }
    }

    ProjectProContext context;
    context.savePath = savePath;

    // Project-managed prototypes keep their display text and generated identity in the
    // project model. Reuse that metadata so this entry point has the same protected fields
    // as Project > Objects.
    std::string error;
    const auto project = project::Project::open(projectRoot, &error);
    if (!project) {
        spdlog::warn("ProEditorDialog: Could not load project metadata for '{}': {}",
            savePath.string(), error);
        return context;
    }

    const auto protoProject = project::FissionProtoProjectStore::load(*project, &error);
    if (!protoProject) {
        spdlog::warn("ProEditorDialog: Could not load project prototypes for '{}': {}",
            savePath.string(), error);
        return context;
    }

    for (const project::FissionProtoDefinition& definition : protoProject->prototypes) {
        const auto projectRelativePath = project::fissionProtoRelativePath(
            definition.type, definition.protoName);
        if (!projectRelativePath
            || (projectRoot / *projectRelativePath).lexically_normal() != savePath) {
            continue;
        }

        context.displayName = QString::fromStdString(definition.displayName);
        context.description = QString::fromStdString(definition.description);
        context.registeredProjectObject = true;
        context.legacyPropertiesNeedMigration = protoProject->needsLegacyMigration
            && (definition.legacyProperties.fid.has_value()
                || definition.legacyProperties.inventoryFid.has_value()
                || definition.legacyProperties.aiPacket.has_value()
                || definition.legacyProperties.script.has_value()
                || definition.legacyProperties.maleFid.has_value()
                || definition.legacyProperties.femaleFid.has_value());
        break;
    }

    return context;
}

} // namespace

ProEditorDialog::ProEditorDialog(resource::GameResources& resources, std::shared_ptr<Pro> pro, QWidget* parent)
    : ProEditorDialog(resources, std::move(pro), {}, {}, {}, parent)
{
    const auto projectContext = resolveProjectProContext(_resources, _pro);
    if (!projectContext) {
        return;
    }

    // A PRO loaded from the active project's own mount is already at its canonical
    // destination. Saving it should never fall back to a filename picker.
    _projectSavePath = projectContext->savePath;
    spdlog::debug("ProEditorDialog: Project-owned PRO will save directly to '{}'",
        _projectSavePath.string());
    if (projectContext->legacyPropertiesNeedMigration) {
        QMessageBox::warning(this, tr("Project Migration Required"),
            tr("This prototype has properties stored in an older MUCK project format. "
               "Open Project > Objects first so MUCK can move those values into the .pro file, "
               "then reopen this editor."));
        QTimer::singleShot(0, this, [this] { reject(); });
        return;
    }
    if (projectContext->registeredProjectObject) {
        _projectObjectMode = true;
        _projectDisplayName = projectContext->displayName;
        _projectDescription = projectContext->description;
        if (_infoPanelWidget) {
            _infoPanelWidget->setProjectObjectMode(true);
        }
        if (auto* tileWidget = qobject_cast<ProTileWidget*>(_typeSpecificWidget)) {
            tileWidget->setFissionProjectMode(true);
        }
        refreshInfoPanel();
    }
}

ProEditorDialog::ProEditorDialog(
    resource::GameResources& resources,
    std::shared_ptr<Pro> pro,
    const std::filesystem::path& projectSavePath,
    const QString& projectDisplayName,
    const QString& projectDescription,
    QWidget* parent)
    : QDialog(parent)
    , _mainLayout(nullptr)
    , _contentLayout(nullptr)
    , _tabWidget(nullptr)
    , _buttonBox(nullptr)
    , _infoPanelWidget(nullptr)
    , _previewPanelWidget(nullptr)
    , _commonTab(nullptr)
    , _commonFieldsWidget(nullptr)
    , _typeSpecificWidget(nullptr)
    , _pro(std::move(pro))
    , _resources(resources)
    , _projectSavePath(projectSavePath)
    , _projectDisplayName(projectDisplayName)
    , _projectDescription(projectDescription)
    , _projectObjectMode(!_projectSavePath.empty()) {

    setWindowTitle(_projectSavePath.empty() ? tr("PRO Editor") : tr("Object Properties"));
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    setModal(true);
    resize(ui::constants::dialog_sizes::PRO_EDITOR_WIDTH, ui::constants::dialog_sizes::PRO_EDITOR_HEIGHT);

    setupUI();

    loadProData();

    setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Minimum);
    adjustSize();
}

void ProEditorDialog::setupUI() {
    _mainLayout = new QVBoxLayout(this);

    // Horizontal layout: left info panel | right type-specific fields
    _contentLayout = new QHBoxLayout();

    // === LEFT PANEL: Image + Name + Description + Common Fields ===
    _infoPanelWidget = new ProInfoPanelWidget(this);
    _infoPanelWidget->setFixedWidth(ui::constants::sizes::WIDTH_INFO_PANEL);
    if (_projectObjectMode) {
        // Project objects use stable generated IDs and project-managed text. Keep those
        // implementation details out of the normal object-properties interface.
        _infoPanelWidget->setProjectObjectMode(true);
    }
    _previewPanelWidget = new ProPreviewPanelWidget(_resources, _pro, this);
    _infoPanelWidget->setPreviewWidget(_previewPanelWidget);
    connect(_infoPanelWidget, &ProInfoPanelWidget::editMessageRequested, this, &ProEditorDialog::onEditMessageClicked);
    connect(_infoPanelWidget, &ProInfoPanelWidget::fieldChanged, this, &ProEditorDialog::onFieldChanged);
    connect(_previewPanelWidget, &ProPreviewPanelWidget::inventoryFidSelected, this, [this](int32_t fid) {
        _pro->commonItemData.inventoryFID = fid;
        refreshInfoPanel();
    });
    connect(_previewPanelWidget, &ProPreviewPanelWidget::groundFidSelected, this, [this](int32_t fid) {
        _pro->header.FID = fid;
        refreshInfoPanel();
    });
    connect(_previewPanelWidget, &ProPreviewPanelWidget::objectFidSelected, this, [this](int32_t fid) {
        _pro->header.FID = fid;
        refreshInfoPanel();
    });

    // === RIGHT PANEL: Tabbed Interface ===
    _tabWidget = new QTabWidget(this);
    _tabWidget->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);

    _contentLayout->addWidget(_infoPanelWidget, 0); // Fixed width
    _contentLayout->addWidget(_tabWidget, 1);       // Flexible width

    setupTabs();

    _buttonBox = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(_buttonBox, &QDialogButtonBox::accepted, this, &ProEditorDialog::onAccept);
    connect(_buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);

    _mainLayout->addLayout(_contentLayout);

    _mainLayout->addWidget(_buttonBox);
}

void ProEditorDialog::setupTabs() {
    setupCommonTab();
    setupTypeSpecificTabs();
}

void ProEditorDialog::setupCommonTab() {
    _commonTab = new QWidget();
    QVBoxLayout* layout = new QVBoxLayout(_commonTab);
    layout->setContentsMargins(ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN, ui::constants::GROUP_MARGIN);
    layout->setSpacing(ui::constants::SPACING_FORM);

    _commonFieldsWidget = new ProCommonFieldsWidget(_resources, this);
    layout->addWidget(_commonFieldsWidget);

    connect(_commonFieldsWidget, &ProCommonFieldsWidget::fieldChanged, this, &ProEditorDialog::onFieldChanged);

    _tabWidget->addTab(_commonTab, "Common");
}

void ProEditorDialog::setupTypeSpecificTabs() {
    if (!_pro)
        return;

    if (_pro->type() == Pro::OBJECT_TYPE::MISC) {
        setupMiscTab();
        return;
    }

    _typeSpecificWidget = createTypeSpecificWidget();
    if (_typeSpecificWidget) {
        if (auto* tileWidget = qobject_cast<ProTileWidget*>(_typeSpecificWidget)) {
            tileWidget->setFissionProjectMode(_projectObjectMode);
        }
        registerTypeSpecificWidget(_typeSpecificWidget);
        _tabWidget->addTab(_typeSpecificWidget, _typeSpecificWidget->getTabLabel());
    }
}

void ProEditorDialog::setupMiscTab() {
    if (!_pro || _pro->type() != Pro::OBJECT_TYPE::MISC)
        return;

    _typeSpecificWidget = new ProMiscObjectWidget(_resources, this);
    registerTypeSpecificWidget(_typeSpecificWidget);
    _tabWidget->addTab(_typeSpecificWidget, _typeSpecificWidget->getTabLabel());
}

ProTabWidget* ProEditorDialog::createTypeSpecificWidget() {
    if (!_pro) {
        return nullptr;
    }

    switch (_pro->type()) {
        case Pro::OBJECT_TYPE::ITEM:
            switch (_pro->itemType()) {
                case Pro::ITEM_TYPE::ARMOR:
                    return new ProArmorWidget(_resources);
                case Pro::ITEM_TYPE::CONTAINER:
                case Pro::ITEM_TYPE::KEY:
                    return new ProContainerKeyWidget(_resources);
                case Pro::ITEM_TYPE::DRUG:
                    return new ProDrugWidget(_resources);
                case Pro::ITEM_TYPE::WEAPON:
                    return new ProWeaponWidget(_resources);
                case Pro::ITEM_TYPE::AMMO:
                    return new ProAmmoWidget(_resources);
                case Pro::ITEM_TYPE::MISC:
                    return new ProMiscItemWidget(_resources);
                default:
                    break;
            }
            break;
        case Pro::OBJECT_TYPE::CRITTER:
            return new ProCritterWidget(_resources);
        case Pro::OBJECT_TYPE::SCENERY:
            return new ProSceneryWidget(_resources);
        case Pro::OBJECT_TYPE::WALL:
            return new ProWallWidget(_resources);
        case Pro::OBJECT_TYPE::TILE:
            return new ProTileWidget(_resources);
        case Pro::OBJECT_TYPE::MISC:
            break;
        default:
            break;
    }

    return nullptr;
}

void ProEditorDialog::registerTypeSpecificWidget(ProTabWidget* widget) {
    if (!widget) {
        return;
    }

    connect(widget, &ProTabWidget::fieldChanged, this, &ProEditorDialog::onFieldChanged);
    connect(widget, &ProTabWidget::fidLabelSelectorRequested, this,
        [this](QLabel* targetLabel, int32_t* fidStorage, Frm::FRM_TYPE objectType) {
            openFrmSelectorForLabel(targetLabel, fidStorage, objectType);
        });
}

void ProEditorDialog::loadProData() {
    try {
        if (_infoPanelWidget) {
            _infoPanelWidget->setPid(_pro->header.PID);
        }

        if (_commonFieldsWidget) {
            _commonFieldsWidget->loadFromPro(_pro);
            bool isItem = (_pro->type() == Pro::OBJECT_TYPE::ITEM);
            _commonFieldsWidget->setItemFieldsVisible(isItem);
        }

    } catch (const std::exception& e) {
        spdlog::error("ProEditorDialog::loadProData() - exception loading common data: {}", e.what());
        throw;
    }

    if (_typeSpecificWidget) {
        _typeSpecificWidget->loadFromPro(_pro);
    }

    refreshInfoPanel();

    if (_previewPanelWidget) {
        _previewPanelWidget->refresh();
    }
}

void ProEditorDialog::saveProData() {
    if (_infoPanelWidget) {
        _pro->header.PID = _infoPanelWidget->pid();
    }

    if (_commonFieldsWidget) {
        _commonFieldsWidget->saveToPro(_pro);
    }

    if (_typeSpecificWidget) {
        _typeSpecificWidget->saveToPro(_pro);
    }
}

bool ProEditorDialog::saveProjectProFile() {
    if (_projectSavePath.empty()) {
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(_projectSavePath.parent_path(), ec);
    if (ec) {
        QMessageBox::critical(this, tr("Save Failed"),
            tr("Could not create the object's project folder: %1").arg(QString::fromStdString(ec.message())));
        return false;
    }

    std::filesystem::path temporaryPath = _projectSavePath;
    temporaryPath += ".tmp";
    std::filesystem::path backupPath = _projectSavePath;
    backupPath += ".bak";
    std::filesystem::remove(temporaryPath, ec);
    ec.clear();

    try {
        {
            ProWriter writer;
            writer.openFile(temporaryPath, true);
            if (!writer.write(*_pro)) {
                std::filesystem::remove(temporaryPath, ec);
                QMessageBox::critical(this, tr("Save Failed"),
                    tr("MUCK could not write the object file."));
                return false;
            }
        }

        const bool hadOriginal = std::filesystem::exists(_projectSavePath, ec);
        if (ec) {
            throw std::filesystem::filesystem_error("Could not inspect object file", _projectSavePath, ec);
        }
        if (hadOriginal) {
            std::filesystem::copy_file(_projectSavePath, backupPath,
                std::filesystem::copy_options::overwrite_existing);
            std::filesystem::remove(_projectSavePath);
        }

        ec.clear();
        std::filesystem::rename(temporaryPath, _projectSavePath, ec);
        if (ec) {
            if (hadOriginal) {
                std::error_code restoreError;
                std::filesystem::rename(backupPath, _projectSavePath, restoreError);
            }
            throw std::filesystem::filesystem_error("Could not replace project object file", temporaryPath, _projectSavePath, ec);
        }

        if (hadOriginal) {
            std::filesystem::remove(backupPath, ec);
        }
        _pro->setPath(_projectSavePath);
        return true;
    } catch (const std::exception& exception) {
        std::filesystem::remove(temporaryPath, ec);
        QMessageBox::critical(this, tr("Save Failed"), QString::fromUtf8(exception.what()));
        spdlog::error("ProEditorDialog: Failed to save project PRO file: {}", exception.what());
        return false;
    }
}

void ProEditorDialog::onAccept() {
    if (auto* miscWidget = qobject_cast<ProMiscObjectWidget*>(_typeSpecificWidget);
        miscWidget != nullptr && !miscWidget->hasValidExtendedFlags()) {
        _tabWidget->setCurrentWidget(miscWidget);
        QMessageBox::warning(this, tr("Invalid Extended Flags"),
            tr("Enter a hexadecimal value using one to eight digits for the MISC extended-flags field."));
        return;
    }

    if (auto* critterWidget = qobject_cast<ProCritterWidget*>(_typeSpecificWidget);
        critterWidget != nullptr && !critterWidget->hasValidExtendedFlags()) {
        _tabWidget->setCurrentWidget(critterWidget);
        QMessageBox::warning(this, tr("Invalid Extended Flags"),
            tr("Enter a hexadecimal value using one to eight digits for the CRITTER extended-flags field."));
        return;
    }

    if (auto* sceneryWidget = qobject_cast<ProSceneryWidget*>(_typeSpecificWidget);
        sceneryWidget != nullptr && !sceneryWidget->hasValidFlags()) {
        _tabWidget->setCurrentWidget(sceneryWidget);
        QMessageBox::warning(this, tr("Invalid Scenery Flags"),
            tr("Enter a hexadecimal value using one to eight digits for the Scenery extended-flags and generic-flags fields."));
        return;
    }

    if (auto* wallWidget = qobject_cast<ProWallWidget*>(_typeSpecificWidget);
        wallWidget != nullptr && !wallWidget->hasValidExtendedFlags()) {
        _tabWidget->setCurrentWidget(wallWidget);
        QMessageBox::warning(this, tr("Invalid Wall Extended Flags"),
            tr("Enter a hexadecimal value using one to eight digits for the WALL extended-flags field."));
        return;
    }

    if (auto* tileWidget = qobject_cast<ProTileWidget*>(_typeSpecificWidget);
        tileWidget != nullptr && !tileWidget->hasValidExtendedFlags()) {
        _tabWidget->setCurrentWidget(tileWidget);
        QMessageBox::warning(this, tr("Invalid Tile Extended Flags"),
            tr("Enter a hexadecimal value using one to eight digits for the TILE extended-flags field."));
        return;
    }

    saveProData();

    if (!_projectSavePath.empty()) {
        if (saveProjectProFile()) {
            accept();
        }
        return;
    }

    QString suggestedName = QString::fromStdString(_pro->path().filename().string());
    QString filePath = QFileDialog::getSaveFileName(
        this,
        "Save PRO File",
        suggestedName,
        "PRO Files (*.pro);;All Files (*)");

    if (filePath.isEmpty()) {
        return;
    }

    std::filesystem::path savePath(filePath.toStdString());
    if (std::filesystem::exists(savePath)) {
        std::filesystem::path backupPath = savePath;
        backupPath += ".bak";

        try {
            std::filesystem::copy_file(savePath, backupPath,
                std::filesystem::copy_options::overwrite_existing);
            spdlog::debug("Created backup: {}", backupPath.string());
        } catch (const std::exception& e) {
            spdlog::warn("Failed to create backup: {}", e.what());
        }
    }

    try {
        ProWriter writer;
        writer.openFile(savePath, true);

        if (writer.write(*_pro)) {
            QMessageBox::information(this, "Success",
                QString("PRO file saved successfully to:\n%1").arg(filePath));
            accept();
        } else {
            QMessageBox::critical(this, "Error",
                "Failed to save PRO file. Check the log for details.");
        }
    } catch (const std::exception& e) {
        QMessageBox::critical(this, "Error",
            QString("Failed to save PRO file:\n%1").arg(e.what()));
        spdlog::error("ProEditorDialog: Failed to save PRO file: {}", e.what());
    }
}

void ProEditorDialog::onFieldChanged() {
    Q_UNUSED(qobject_cast<QWidget*>(QObject::sender()));
    refreshInfoPanel();
}

void ProEditorDialog::onEditMessageClicked() {
    try {
        const auto* msgFile = ProHelper::msgFile(_resources, _pro->type());
        if (!msgFile) {
            QMessageBox::warning(this, "Message Selection",
                "Could not load MSG file for this object type.");
            return;
        }

        MessageSelectorDialog dialog(msgFile, _pro->header.message_id, this);
        if (dialog.exec() == QDialog::Accepted) {
            int selectedMessageId = dialog.getSelectedMessageId();
            if (selectedMessageId >= 0) {
                _pro->header.message_id = selectedMessageId;

                if (_commonFieldsWidget) {
                    _commonFieldsWidget->loadFromPro(_pro);
                }

                refreshInfoPanel();

                spdlog::debug("ProEditorDialog: Message ID changed to {}", selectedMessageId);
            }
        }

    } catch (const std::exception& e) {
        QMessageBox::critical(this, "Message Selection Error",
            QString("Error opening message selector: %1").arg(e.what()));
        spdlog::error("ProEditorDialog::onEditMessageClicked - Error: {}", e.what());
    }
}

void ProEditorDialog::openFrmSelectorForLabel(QLabel* targetLabel, int32_t* fidStorage, Frm::FRM_TYPE objectType) {
    if (!targetLabel || !fidStorage)
        return;

    FrmSelectorDialog dialog(_resources, this);
    dialog.setObjectTypeFilter(objectType);
    dialog.setInitialFrmPid(static_cast<uint32_t>(*fidStorage));

    if (dialog.exec() == QDialog::Accepted) {
        const std::optional<uint32_t> selectedFrmPidOpt = dialog.getSelectedFrmPid();
        if (selectedFrmPidOpt.has_value() && *selectedFrmPidOpt > 0) {
            *fidStorage = static_cast<int32_t>(*selectedFrmPidOpt);
            targetLabel->setText(getFrmFilename(*fidStorage));
        }
    }
}

void ProEditorDialog::refreshInfoPanel() {
    if (!_pro || !_infoPanelWidget) {
        return;
    }

    if (_projectObjectMode) {
        _infoPanelWidget->setPid(_pro->header.PID);
        _infoPanelWidget->setNameAndDescription(_projectDisplayName, _projectDescription);
        _infoPanelWidget->setFilenameText(QString::fromStdString(_projectSavePath.filename().string()));
        setWindowTitle(tr("Object Properties - %1").arg(_projectDisplayName));
    } else {
        _infoPanelWidget->refreshFromPro(_resources, _pro, static_cast<uint32_t>(_infoPanelWidget->pid()));
        setWindowTitle(_infoPanelWidget->windowTitleText());
    }
}

QString ProEditorDialog::getFrmFilename(int32_t fid) {
    if (fid <= 0) {
        return "No FRM";
    }
    std::string frmPath = _resources.frmResolver().resolve(static_cast<unsigned int>(fid));
    if (frmPath.empty()) {
        return QString("Invalid FID (%1)").arg(fid);
    }
    return QString::fromStdString(std::filesystem::path(frmPath).filename().string());
}

} // namespace geck
