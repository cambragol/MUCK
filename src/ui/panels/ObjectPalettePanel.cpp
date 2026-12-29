#include "ObjectPalettePanel.h"
#include "format/msg/Msg.h"
#include "format/map/Map.h"
#include "format/lst/Lst.h"
#include "format/pro/Pro.h"
#include "fission/FissionIds.h"
#include "resource/GameResources.h"
#include "util/Constants.h"
#include "util/ColorUtils.h"
#include "util/ProHelper.h"
#include "ui/FrmThumbnailGenerator.h"
#include "ui/common/BaseWidget.h"
#include "ui/dragdrop/MimeTypes.h"
#include "ui/theme/ThemeManager.h"
#include "ui/QtDialogs.h"

#include <QPainter>
#include <QStandardItemModel>
#include <QMouseEvent>
#include <QApplication>
#include <QByteArray>
#include <QStyle>
#include <QFileInfo>
#include <QDir>
#include <SFML/Graphics.hpp>
#include <spdlog/spdlog.h>

#include <set>
#include <string_view>

namespace geck {


ObjectPalettePanel::ObjectPalettePanel(resource::GameResources& resources, QWidget* parent)
    : BasePanel("Objects", parent)
    , _resources(resources) {
    setupUI();
    spdlog::debug("ObjectPalettePanel: Created object palette panel");
}

ObjectPalettePanel::~ObjectPalettePanel() {
    // The resource repository manages Pro object lifetime, not us
    spdlog::debug("ObjectPalettePanel: Clearing object lists before destruction");

    _objectsByCategory.clear();

    spdlog::debug("ObjectPalettePanel: Destructor completed");
}

std::vector<std::unique_ptr<ObjectInfo>>& ObjectPalettePanel::getObjectList(ObjectCategory category) {
    return _objectsByCategory[category];
}

const std::vector<std::unique_ptr<ObjectInfo>>& ObjectPalettePanel::getObjectList(ObjectCategory category) const {
    static const std::vector<std::unique_ptr<ObjectInfo>> empty;
    auto it = _objectsByCategory.find(category);
    if (it != _objectsByCategory.end()) {
        return it->second;
    }
    return empty;
}

void ObjectPalettePanel::setupUI() {
    _mainLayout = new QVBoxLayout(this);
    _mainLayout->setSpacing(ui::constants::SPACING_TIGHT);
    _mainLayout->setContentsMargins(ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN, ui::constants::COMPACT_MARGIN);

    setupGamePicker();
    setupCategoryTabs();
    setupSearchControls();
    setupObjectView();

    _statusLabel = new QLabel("No objects loaded", this);
    _statusLabel->setStyleSheet(ui::theme::styles::italicSecondaryText());
    _mainLayout->addWidget(_statusLabel);

    _mainLayout->addStretch();
}

void ObjectPalettePanel::setupGamePicker() {
    auto* row = new QHBoxLayout();
    row->addWidget(new QLabel("Source:", this));
    _gameCombo = new QComboBox(this);
    _gameCombo->setObjectName("sourceScopePicker");
    _gameCombo->addItem("All Mounted Resources", "all");
    _gameCombo->addItem("Project", "project");
    _gameCombo->addItem("Target & Dependencies", "target");
    if (auto* model = qobject_cast<QStandardItemModel*>(_gameCombo->model())) {
        model->item(1)->setEnabled(false);
    }
    _gameCombo->setToolTip("Choose which mounted resource scope supplies objects, matching the Resource Browser.");
    connect(_gameCombo, &QComboBox::currentIndexChanged, this, &ObjectPalettePanel::onSourceChanged);
    row->addWidget(_gameCombo, 1);
    _mainLayout->addLayout(row);

    _gameNote = new QLabel(this);
    _gameNote->setWordWrap(true);
    _gameNote->setStyleSheet(ui::theme::styles::italicSecondaryText());
    _gameNote->setVisible(false);
    _mainLayout->addWidget(_gameNote);
}

void ObjectPalettePanel::onSourceChanged(int index) {
    if (!_gameCombo || index < 0) {
        return;
    }
    const QString scope = _gameCombo->itemData(index).toString();
    if (scope == _sourceScope) {
        return;
    }
    if (scope == QLatin1String("project") && _projectRoot.empty()) {
        const QSignalBlocker blocker(_gameCombo);
        _gameCombo->setCurrentIndex(_gameCombo->findData(_sourceScope));
        return;
    }

    _sourceScope = scope;
    if (scope == QLatin1String("project")) {
        _gameNote->setText("Objects owned by this project. Reference resources are not shown here.");
        _gameNote->setVisible(true);
    } else if (scope == QLatin1String("target")) {
        _gameNote->setText("Target-game resources and mounted dependencies. Project-owned objects are excluded.");
        _gameNote->setVisible(true);
    } else {
        _gameNote->setVisible(false);
    }

    clearObjectSelection();
    _objectsByCategory.clear();
    loadObjects();
}

bool ObjectPalettePanel::isProjectOwnedPath(const std::filesystem::path& path) const {
    if (_projectRoot.empty()) {
        return false;
    }
    const auto source = _resources.files().sourceInfo(path);
    if (!source || source->kind != resource::MountedSourceInfo::Kind::Directory) {
        return false;
    }
    std::error_code leftError;
    std::error_code rightError;
    auto root = std::filesystem::weakly_canonical(_projectRoot, leftError);
    auto mountedRoot = std::filesystem::weakly_canonical(source->sourcePath, rightError);
    if (leftError) root = std::filesystem::absolute(_projectRoot).lexically_normal();
    if (rightError) mountedRoot = std::filesystem::absolute(source->sourcePath).lexically_normal();
    return root == mountedRoot;
}

void ObjectPalettePanel::rebuildTargetResources() {
    _targetResources.reset();
    if (_projectRoot.empty()) {
        return;
    }

    const auto normalizedPath = [](const std::filesystem::path& path) {
        std::error_code ec;
        auto normalized = std::filesystem::weakly_canonical(path, ec);
        return ec ? std::filesystem::absolute(path).lexically_normal() : normalized;
    };
    const auto projectRoot = normalizedPath(_projectRoot);

    auto target = std::make_unique<resource::GameResources>();
    for (const auto& mount : _resources.files().mounts()) {
        if (mount.kind == resource::MountedSourceInfo::Kind::Directory
            && normalizedPath(mount.sourcePath) == projectRoot) {
            continue;
        }
        target->files().addDataPath(mount.sourcePath);
    }
    _targetResources = std::move(target);
}

void ObjectPalettePanel::setOtherGameLayersProvider(GameLayersProvider layers) {
    _gameLayersProvider = std::move(layers);
}

bool ObjectPalettePanel::loadOtherGame(const QString& id, const QString& label) {
    QString error;
    std::vector<std::filesystem::path> layers;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    if (_gameLayersProvider) {
        if (auto gameData = _gameLayersProvider(id, &error)) {
            layers = std::move(gameData->layers);
        }
    }
    auto game = std::make_unique<resource::GameResources>();
    try {
        for (const auto& layer : layers) {
            game->files().addDataPath(layer);
        }
    } catch (const std::exception& e) {
        error = QString("Couldn't open %1's data: %2").arg(label, e.what());
    }
    QApplication::restoreOverrideCursor();

    if (error.isEmpty() && layers.empty()) {
        error = QString("The mod tools gave no data paths for %1.").arg(label);
    }
    if (error.isEmpty() && !game->files().exists("color.pal")) {
        error = QString("%1's data has no color.pal, so its pieces can't be drawn.").arg(label);
    }
    if (!error.isEmpty()) {
        QtDialogs::showWarning(this, "Other Game", error);
        return false;
    }
    spdlog::info("ObjectPalettePanel: loaded {} ({} data paths) for the other-game resource browser", label.toStdString(), layers.size());
    _otherGames[id] = std::move(game);
    _otherGameLayers[id] = std::move(layers);
    return true;
}

resource::GameResources* ObjectPalettePanel::otherGameResources(const QString& id, const QString& label) {
    if (!_otherGames.contains(id) && !loadOtherGame(id, label)) {
        return nullptr;
    }
    return _otherGames.at(id).get();
}

std::vector<std::filesystem::path> ObjectPalettePanel::otherGameLayers(const QString& id) const {
    const auto found = _otherGameLayers.find(id);
    return found != _otherGameLayers.end() ? found->second : std::vector<std::filesystem::path>{};
}

resource::GameResources& ObjectPalettePanel::activeResources() const {
    if (_sourceScope == QLatin1String("target") && _targetResources) {
        return *_targetResources;
    }
    return _resources;
}

void ObjectPalettePanel::releaseOtherGames() {
    for (auto& [id, game] : _otherGames) {
        game->clearCaches(); // textures go while the GL context is still there
    }
    _otherGames.clear();
    _otherGameLayers.clear();
}

void ObjectPalettePanel::setupCategoryTabs() {
    _categoryTabs = new QTabWidget(this);

    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::ITEMS));
    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::SCENERY));
    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::CRITTERS));
    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::WALLS));
    _categoryTabs->addTab(new QWidget(), getCategoryDisplayName(ObjectCategory::MISC));

    connect(_categoryTabs, &QTabWidget::currentChanged, this, &ObjectPalettePanel::onCategoryChanged);

    _mainLayout->addWidget(_categoryTabs);
}

void ObjectPalettePanel::setupSearchControls() {
    _searchGroup = new QGroupBox("Filter", this);
    auto* searchLayout = new QHBoxLayout(_searchGroup);

    searchLayout->addWidget(new QLabel("Search:", this));
    _searchLineEdit = new QLineEdit(this);
    _searchLineEdit->setPlaceholderText("Enter object name...");
    _searchLineEdit->setClearButtonEnabled(true);
    searchLayout->addWidget(_searchLineEdit, 1);

    connect(_searchLineEdit, &QLineEdit::textChanged, this, &ObjectPalettePanel::onSearchTextChanged);

    _mainLayout->addWidget(_searchGroup);
}

void ObjectPalettePanel::setupObjectView() {
    _model = new ui::PaletteModel(this);
    _model->setIconProvider([this](const ui::PaletteItem& item) {
        const ObjectInfo* info = getObjectInfo(item.engineIndex, _currentCategory);
        return info ? createObjectThumbnail(info, _currentCategory) : QPixmap();
    });
    // The view starts the drag; the model only supplies the payload the map drop handler expects.
    _model->setMimeProvider(ui::mime::GECK_OBJECT, [this](const ui::PaletteItem& item) {
        // No setText(): with no drag pixmap the platform falls back to showing the plain text, which
        // put "geck/object" next to the cursor. The custom type is what the map's drop handler reads.
        auto* payload = new QMimeData; // not `data`: QWidget has a member of that name (MSVC C4458)
        payload->setData(ui::mime::GECK_OBJECT,
            QByteArray::number(item.engineIndex) + "," + QByteArray::number(static_cast<int>(_currentCategory)));
        return payload;
    });

    _filter = new QSortFilterProxyModel(this);
    _filter->setSourceModel(_model);
    _filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
    _filter->setFilterRole(ui::PaletteModel::LabelRole);

    // Caption each icon with the proto's engine name (protoDisplayName), falling back to its .pro
    // filename. Both halves are needed: the model supplies the text, the view the room for it.
    _model->setShowLabels(true);

    _objectView = new ui::PaletteView(OBJECT_SIZE, this);
    _objectView->setShowLabels(true);
    _objectView->setModel(_filter);
    _objectView->setDragEnabled(true);
    _objectView->setDragDropMode(QAbstractItemView::DragOnly);

    connect(_objectView->selectionModel(), &QItemSelectionModel::currentChanged, this,
        [this](const QModelIndex& current, const QModelIndex&) {
            if (current.isValid()) {
                onObjectClicked(current.data(ui::PaletteModel::EngineIndexRole).toInt());
            }
        });

    _mainLayout->addWidget(_objectView, 1);
}

void ObjectPalettePanel::loadObjects() {
    spdlog::debug("ObjectPalettePanel: Loading objects from LST files");

    loadCategoryObjects(_currentCategory);
    rebuildItems();
}

void ObjectPalettePanel::setProjectContext(const std::filesystem::path& projectRoot, const QString& fissionModName) {
    const bool changed = _projectRoot != projectRoot || _fissionProjectModName != fissionModName;
    if (!changed) {
        return;
    }
    _projectRoot = projectRoot;
    _fissionProjectModName = fissionModName;
    rebuildTargetResources();

    if (_gameCombo) {
        const int projectIndex = _gameCombo->findData(QStringLiteral("project"));
        if (auto* model = qobject_cast<QStandardItemModel*>(_gameCombo->model()); model && projectIndex >= 0) {
            model->item(projectIndex)->setEnabled(!_projectRoot.empty());
        }
        if (_projectRoot.empty() && _sourceScope == QLatin1String("project")) {
            const QSignalBlocker blocker(_gameCombo);
            _sourceScope = QStringLiteral("all");
            _gameCombo->setCurrentIndex(_gameCombo->findData(_sourceScope));
        }
    }

    _objectsByCategory.clear();
    clearObjectSelection();
    loadObjects();
}

void ObjectPalettePanel::loadCategoryObjects(ObjectCategory category) {
    const QString categoryPath = getCategoryPath(category);
    const QString lstPath = QString("%1/%2.lst").arg(categoryPath).arg(getCategoryDisplayName(category).toLower());

    spdlog::debug("ObjectPalettePanel: Loading category {} from {}",
        static_cast<int>(category), lstPath.toStdString());

    auto& targetList = getObjectList(category);
    targetList.clear();
    resource::GameResources& resources = activeResources();

    try {
        const auto* lst = resources.repository().find<Lst>(lstPath.toStdString());
        if (!lst) {
            lst = resources.repository().load<Lst>(lstPath.toStdString());
        }

        if (!lst || lst->list().empty()) {
            spdlog::debug("ObjectPalettePanel: No base-game objects found in {}", lstPath.toStdString());
        } else {
            const auto& proFiles = lst->list();
            int loadedCount = 0;

            const int totalObjects = static_cast<int>(proFiles.size());
            for (int i = 0; i < totalObjects; ++i) {
                try {
                    const std::string& proFileName = proFiles[static_cast<std::size_t>(i)];
                    const QString qProFileName = QString::fromStdString(proFileName);
                    auto objectInfo = std::make_unique<ObjectInfo>(qProFileName, i);
                    objectInfo->resources = &resources;
                    const std::string proFilePath = categoryPath.toStdString() + "/" + proFileName;
                    if (_sourceScope == QLatin1String("project") && !isProjectOwnedPath(proFilePath)) {
                        continue;
                    }
                    objectInfo->pro = resources.repository().load<Pro>(proFilePath);

                    if (objectInfo->pro) {
                        objectInfo->displayName = protoDisplayName(*objectInfo->pro, qProFileName);
                        try {
                            const std::string frmPath = resources.frmResolver().resolve(objectInfo->pro->header.FID);
                            objectInfo->frmPath = QString::fromStdString(frmPath);
                        } catch (const std::exception& e) {
                            spdlog::debug("ObjectPalettePanel: Could not resolve FID for {}: {}", proFileName, e.what());
                            objectInfo->frmPath.clear();
                        }
                    } else {
                        objectInfo->displayName = qProFileName;
                        objectInfo->frmPath.clear();
                    }

                    targetList.push_back(std::move(objectInfo));
                    ++loadedCount;
                } catch (const std::exception& e) {
                    spdlog::debug("ObjectPalettePanel: Failed to load PRO {}: {}", proFiles[static_cast<std::size_t>(i)], e.what());
                }
            }

            spdlog::debug("ObjectPalettePanel: Loaded {} objects for category {} from {}",
                loadedCount, getCategoryDisplayName(category).toStdString(), lstPath.toStdString());
        }
    } catch (const std::exception& e) {
        spdlog::error("ObjectPalettePanel: Failed to load category {}: {}",
            getCategoryDisplayName(category).toStdString(), e.what());
    }

    appendProjectObjects(category, targetList, resources);
}

void ObjectPalettePanel::appendProjectObjects(
    ObjectCategory category,
    std::vector<std::unique_ptr<ObjectInfo>>& targetList,
    resource::GameResources& resources)
{
    if (_projectRoot.empty() || _sourceScope == QLatin1String("target")) {
        return;
    }

    std::set<QString> seenNames;
    for (const auto& object : targetList) {
        seenNames.insert(object->proFileName.toLower());
    }

    Pro::OBJECT_TYPE expectedType;
    switch (category) {
        case ObjectCategory::ITEMS: expectedType = Pro::OBJECT_TYPE::ITEM; break;
        case ObjectCategory::SCENERY: expectedType = Pro::OBJECT_TYPE::SCENERY; break;
        case ObjectCategory::CRITTERS: expectedType = Pro::OBJECT_TYPE::CRITTER; break;
        case ObjectCategory::WALLS: expectedType = Pro::OBJECT_TYPE::WALL; break;
        case ObjectCategory::MISC: expectedType = Pro::OBJECT_TYPE::MISC; break;
        default: return;
    }

    // FISSION project prototypes need loadPro(): it applies the registry's generated PID and
    // per-list overrides. Their files are also found by the scan below, so remember their names.
    if (!_fissionProjectModName.isEmpty()) {
        const QByteArray modNameUtf8 = _fissionProjectModName.toUtf8();
        const auto entries = resources.fissionPrototypes(
            std::string_view(modNameUtf8.constData(), static_cast<std::size_t>(modNameUtf8.size())));
        for (const fission::FissionProtoEntry& entry : entries) {
            if (entry.type != expectedType) {
                continue;
            }
            try {
                const auto protoPath = resources.protoPath(entry.pid);
                if (!isProjectOwnedPath(protoPath)) {
                    continue;
                }
                const QString fileName = QString::fromStdString(entry.protoName) + QStringLiteral(".pro");
                Pro* pro = resources.loadPro(entry.pid);
                if (pro == nullptr) {
                    continue;
                }
                seenNames.insert(fileName.toLower());

                auto objectInfo = std::make_unique<ObjectInfo>(fileName, static_cast<int>(targetList.size()));
                objectInfo->resources = &resources;
                objectInfo->pro = pro;
                objectInfo->displayName = protoDisplayName(*pro, fileName);
                try {
                    objectInfo->frmPath = QString::fromStdString(resources.frmResolver().resolve(pro->header.FID));
                } catch (const std::exception& e) {
                    spdlog::debug("ObjectPalettePanel: Could not resolve FISSION artwork for {}: {}", entry.protoName, e.what());
                    objectInfo->frmPath.clear();
                }
                targetList.push_back(std::move(objectInfo));
            } catch (const std::exception& e) {
                spdlog::warn("ObjectPalettePanel: Could not load project object {}: {}", entry.protoName, e.what());
            }
        }
    }

    // Also expose project-owned PRO files that are not represented by a FISSION registry
    // (for example, objects in a total-conversion workspace or imported project resources).
    const QString categoryPath = getCategoryPath(category);
    for (const auto& path : resources.files().list(categoryPath.toStdString() + "/*.pro")) {
        if (!isProjectOwnedPath(path)) {
            continue;
        }
        const QString fileName = QString::fromStdString(path.filename().string());
        if (seenNames.contains(fileName.toLower())) {
            continue;
        }
        try {
            Pro* pro = resources.repository().load<Pro>(path.generic_string());
            if (pro == nullptr) {
                continue;
            }
            auto objectInfo = std::make_unique<ObjectInfo>(fileName, static_cast<int>(targetList.size()));
            objectInfo->resources = &resources;
            objectInfo->pro = pro;
            objectInfo->displayName = protoDisplayName(*pro, fileName);
            try {
                objectInfo->frmPath = QString::fromStdString(resources.frmResolver().resolve(pro->header.FID));
            } catch (const std::exception& e) {
                spdlog::debug("ObjectPalettePanel: Could not resolve project artwork for {}: {}", fileName.toStdString(), e.what());
                objectInfo->frmPath.clear();
            }
            seenNames.insert(fileName.toLower());
            targetList.push_back(std::move(objectInfo));
        } catch (const std::exception& e) {
            spdlog::warn("ObjectPalettePanel: Could not load project PRO {}: {}", path.string(), e.what());
        }
    }
}

QString ObjectPalettePanel::protoDisplayName(const Pro& pro, const QString& proFileName) const {
    try {
        if (fission::isModProtoPid(static_cast<uint32_t>(pro.header.PID))) {
            if (const auto message = activeResources().fissionProtoMessage(
                    pro.type(), static_cast<int>(pro.header.message_id));
                message && !message->text.empty()) {
                return QString::fromStdString(message->text);
            }
        }

        // getMessages().find(), not Msg::message(): that one is a map operator[] and inserts a blank
        // entry for a missing id, mutating the shared cached Msg.
        if (const Msg* msg = ProHelper::msgFile(activeResources(), pro.type()); msg != nullptr) {
            const auto& messages = msg->getMessages();
            const auto found = messages.find(static_cast<int>(pro.header.message_id));
            if (found != messages.end() && !found->second.text.empty()) {
                return QString::fromStdString(found->second.text);
            }
        }
    } catch (const std::exception& e) {
        spdlog::debug("ObjectPalettePanel: no engine name for {}: {}", proFileName.toStdString(), e.what());
    }
    return proFileName;
}

void ObjectPalettePanel::rebuildItems() {
    if (_model == nullptr) {
        return;
    }

    const auto& objects = getObjectList(_currentCategory);
    std::vector<ui::PaletteItem> items;
    items.reserve(objects.size());
    // The index is the position in this list, which is what getObjectInfo() and revealProto() use.
    // ObjectInfo::listIndex is the .lst line instead, and the two diverge as soon as a proto fails
    // to load and its entry is skipped - placing then looked up the wrong object, or none.
    for (int position = 0; position < static_cast<int>(objects.size()); ++position) {
        const auto& info = objects[static_cast<size_t>(position)];
        if (!info) {
            continue;
        }
        const QString label = info->displayName.isEmpty() ? info->proFileName : info->displayName;
        const QString tooltip = label == info->proFileName ? label : label + "\n" + info->proFileName;
        items.push_back({ position, label, tooltip });
    }

    _model->setItems(std::move(items));
    updateStatusLabel();
}

void ObjectPalettePanel::updateStatusLabel() {
    if (_statusLabel == nullptr || _filter == nullptr) {
        return;
    }
    const int shown = _filter->rowCount();
    const int total = _model ? _model->rowCount() : 0;
    _statusLabel->setText(shown == total ? QString("%1 objects").arg(total)
                                         : QString("%1 of %2 objects").arg(shown).arg(total));
}

void ObjectPalettePanel::selectRowForObject(int objectIndex) {
    if (_objectView == nullptr || _model == nullptr || objectIndex < 0) {
        return;
    }
    const int row = _model->rowForEngineIndex(objectIndex);
    if (row < 0) {
        return;
    }
    const QModelIndex mapped = _filter->mapFromSource(_model->index(row, 0));
    if (!mapped.isValid()) {
        return;
    }
    QSignalBlocker blocker(_objectView->selectionModel());
    _objectView->setCurrentIndex(mapped);
    _objectView->scrollTo(mapped, QAbstractItemView::PositionAtCenter);
}

QPixmap ObjectPalettePanel::createObjectThumbnail(const ObjectInfo* objectInfo, ObjectCategory category) {
    QPixmap thumbnail(OBJECT_SIZE, OBJECT_SIZE);

    if (objectInfo && !objectInfo->frmPath.isEmpty()) {
        try {
            thumbnail = FrmThumbnailGenerator::fromFrmPath(objectInfo->resources ? *objectInfo->resources : _resources,
                objectInfo->frmPath.toStdString(),
                QSize(OBJECT_SIZE, OBJECT_SIZE));
            if (!thumbnail.isNull()) {
                return thumbnail;
            }
        } catch (const std::exception& e) {
            spdlog::debug("ObjectPalettePanel: Failed to load FRM for {}: {}",
                objectInfo->frmPath.toStdString(), e.what());
            // Fall through to placeholder generation
        }
    }

    // No FRM available: render a category-colored placeholder.
    QColor categoryColor;
    QString categoryText;

    switch (category) {
        case ObjectCategory::ITEMS:
            categoryColor = ui::theme::colors::categoryItems();
            categoryText = "ITEM";
            break;
        case ObjectCategory::SCENERY:
            categoryColor = ui::theme::colors::categoryScenery();
            categoryText = "SCEN";
            break;
        case ObjectCategory::CRITTERS:
            categoryColor = ui::theme::colors::categoryCritters();
            categoryText = "CRIT";
            break;
        case ObjectCategory::WALLS:
            categoryColor = ui::theme::colors::categoryWalls();
            categoryText = "WALL";
            break;
        case ObjectCategory::MISC:
            categoryColor = ui::theme::colors::categoryMisc();
            categoryText = "MISC";
            break;
    }

    thumbnail.fill(categoryColor);

    QPainter painter(&thumbnail);
    painter.setPen(ui::theme::colors::textDark());
    painter.setFont(ui::theme::fonts::compactBold());

    painter.drawText(QRect(0, 2, OBJECT_SIZE, 12),
        Qt::AlignCenter, categoryText);

    painter.setFont(ui::theme::fonts::tiny());
    QString displayText;
    if (objectInfo) {
        displayText = objectInfo->displayName.isEmpty() ? objectInfo->proFileName.left(10) : objectInfo->displayName.left(10);
    } else {
        displayText = "Unknown";
    }

    painter.drawText(QRect(2, OBJECT_SIZE / 2, OBJECT_SIZE - 4, OBJECT_SIZE / 2 - 2),
        Qt::AlignCenter | Qt::TextWordWrap, displayText);

    return thumbnail;
}

QString ObjectPalettePanel::getCategoryPath(ObjectCategory category) const {
    switch (category) {
        case ObjectCategory::ITEMS:
            return "proto/items";
        case ObjectCategory::SCENERY:
            return "proto/scenery";
        case ObjectCategory::CRITTERS:
            return "proto/critters";
        case ObjectCategory::WALLS:
            return "proto/walls";
        case ObjectCategory::MISC:
            return "proto/misc";
    }
    return "";
}

QString ObjectPalettePanel::getCategoryDisplayName(ObjectCategory category) const {
    switch (category) {
        case ObjectCategory::ITEMS:
            return "Items";
        case ObjectCategory::SCENERY:
            return "Scenery";
        case ObjectCategory::CRITTERS:
            return "Critters";
        case ObjectCategory::WALLS:
            return "Walls";
        case ObjectCategory::MISC:
            return "Misc";
    }
    return "Unknown";
}

void ObjectPalettePanel::onObjectClicked(int objectIndex) {
    // No selectRowForObject() here: this runs from the view's own currentChanged, so the row is
    // already current, and re-applying it would scrollTo(PositionAtCenter) and recentre the grid
    // under the still-pressed cursor - the click then landed on whatever item the scroll brought
    // under the mouse. Programmatic callers (revealProto, the search filter) sync the view
    // themselves.
    _selectedObjectIndex = objectIndex;

    Q_EMIT objectSelected(objectIndex, _currentCategory);

    spdlog::debug("ObjectPalettePanel: Selected object {} in category {}",
        objectIndex, static_cast<int>(_currentCategory));
}

void ObjectPalettePanel::onCategoryChanged(int tabIndex) {
    _currentCategory = static_cast<ObjectCategory>(tabIndex);

    spdlog::debug("ObjectPalettePanel: Changed to category {}", static_cast<int>(_currentCategory));

    loadCategoryObjects(_currentCategory);
    rebuildItems();
}

void ObjectPalettePanel::onSearchTextChanged(const QString& text) {
    _filter->setFilterFixedString(text.trimmed());
    selectRowForObject(_selectedObjectIndex);
    updateStatusLabel();
}

void ObjectPalettePanel::clearObjectSelection() {
    if (_objectView != nullptr) {
        QSignalBlocker blocker(_objectView->selectionModel());
        _objectView->clearSelection();
        _objectView->setCurrentIndex({});
    }
    _selectedObjectIndex = -1;
}

std::optional<std::pair<int, ObjectCategory>> ObjectPalettePanel::revealProto(uint32_t pid) {
    // A map object's PID resolves through the active runtime mounts, not a filtered source scope.
    if (_gameCombo && _sourceScope != QLatin1String("all")) {
        _gameCombo->setCurrentIndex(_gameCombo->findData(QStringLiteral("all")));
    }
    ObjectCategory category;
    switch (Pro::typeOfPid(pid)) {
        case Pro::OBJECT_TYPE::ITEM:
            category = ObjectCategory::ITEMS;
            break;
        case Pro::OBJECT_TYPE::CRITTER:
            category = ObjectCategory::CRITTERS;
            break;
        case Pro::OBJECT_TYPE::SCENERY:
            category = ObjectCategory::SCENERY;
            break;
        case Pro::OBJECT_TYPE::WALL:
            category = ObjectCategory::WALLS;
            break;
        case Pro::OBJECT_TYPE::MISC:
            category = ObjectCategory::MISC;
            break;
        default:
            return std::nullopt; // TILE / unknown types are not shown in this palette
    }

    // Resolve the proto's .pro filename so we match the exact palette entry without re-deriving the
    // PID<->filename off-by-one; the LST-sourced ObjectInfo::proFileName is the same basename.
    // basePath() throws on an out-of-range PID (corrupt map / mismatched resources) — treat that as
    // "not in this palette" rather than letting it terminate the app.
    QString fileName;
    try {
        const std::filesystem::path protoPath = fission::isModProtoPid(pid)
            ? _resources.protoPath(pid)
            : std::filesystem::path(ProHelper::basePath(_resources, pid));
        fileName = QString::fromStdString(protoPath.filename().string());
    } catch (const std::exception& e) {
        spdlog::warn("ObjectPalettePanel::revealProto: cannot resolve PID {}: {}", pid, e.what());
        return std::nullopt;
    }
    if (fileName.isEmpty()) {
        return std::nullopt;
    }

    // Categories are loaded lazily when their tab is first opened, so the eyedropper may target one
    // the user has never viewed (e.g. a critter while the Items tab is showing). Populate it first.
    if (getObjectList(category).empty()) {
        loadCategoryObjects(category);
    }

    // Locate the entry in the category's full list (robust: independent of which page is materialised).
    // This index is what getObjectInfo()/the ghost builder expect.
    const auto& objectList = getObjectList(category);
    int index = -1;
    for (int i = 0; i < static_cast<int>(objectList.size()); ++i) {
        if (!objectList[i]) {
            continue;
        }
        if (fission::isModProtoPid(pid)) {
            if (objectList[i]->pro
                && static_cast<uint32_t>(objectList[i]->pro->header.PID) == pid) {
                index = i;
                break;
            }
        } else if (objectList[i]->proFileName.compare(fileName, Qt::CaseInsensitive) == 0) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        return std::nullopt;
    }

    // Filter by the visible label, not the filename: the palette model searches labels.
    const QString filterText = objectList[static_cast<size_t>(index)]->displayName.isEmpty()
        ? objectList[static_cast<size_t>(index)]->proFileName
        : objectList[static_cast<size_t>(index)]->displayName;

    // Switch to the proto's category and filter to it so it is revealed and selected in the palette.
    _categoryTabs->setCurrentIndex(static_cast<int>(category));
    if (_searchLineEdit) {
        _searchLineEdit->setText(filterText);
    }
    clearObjectSelection();
    _selectedObjectIndex = index;
    selectRowForObject(index);
    Q_EMIT objectSelected(index, _currentCategory);
    return std::make_pair(index, category);
}

const ObjectInfo* ObjectPalettePanel::getObjectInfo(int objectIndex, ObjectCategory category) const {
    const auto& categoryList = getObjectList(category);

    if (objectIndex < 0 || objectIndex >= static_cast<int>(categoryList.size())) {
        return nullptr;
    }

    return categoryList[objectIndex].get();
}

} // namespace geck
