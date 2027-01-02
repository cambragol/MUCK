#define QT_NO_EMIT
#include "MainWindow.h"
#include "Application.h"
#include "version.h"
#include "EditorWidget.h"
#include "format/map/MapScript.h"
#include "util/GameDataPathResolver.h"
#include "util/Utf8Path.h"
#include "ui/widgets/LoadingWidget.h"
#include "ui/widgets/WelcomeWidget.h"
#include "ui/worldmap/WorldMapWidget.h"
#include "ui/widgets/SFMLWidget.h"
#include "ui/panels/SelectionPanel.h"
#include "ui/panels/MapInfoPanel.h"
#include "ui/panels/ScriptsPanel.h"
#include "ui/panels/TilePalettePanel.h"
#include "ui/panels/ObjectPalettePanel.h"
#include "ui/panels/FileBrowserPanel.h"
#include "ui/panels/LogPanel.h"
#include "ui/panels/CompletenessView.h"
#include "resource/MapCompleteness.h"
#include "resource/ExternalResourceSourceManager.h"
#include "project/ExternalResourceSourceStore.h"
#include "ui/rendering/ThumbnailPrewarmer.h"
#ifdef GECK_SCRIPTING_ENABLED
#include "ui/panels/ScriptConsoleWidget.h"
#include "scripting/LuaScriptRuntime.h" // ScriptResult
#endif
#include "ui/tiles/TilePlacementManager.h"
#include "ui/tools/ExitGridPlacementManager.h"
#include "ui/tools/BlackEdgeTool.h"
#include "ui/tools/EraseTilesTool.h"
#include "ui/tools/EraserBrushTool.h"
#include "ui/tools/FillBrushTool.h"
#include "ui/tools/RoadBrushTool.h"
#include "ui/tools/SprayTool.h"
#include "util/Constants.h"
#include "ui/dialogs/SettingsDialog.h"
#include "ui/dialogs/NewProjectDialog.h"
#include "ui/dialogs/TargetInstallationDialog.h"
#include "ui/dialogs/NewFissionMapDialog.h"
#include "ui/dialogs/FissionMapProjectDialog.h"
#include "ui/dialogs/FissionPrototypeProjectDialog.h"
#include "ui/dialogs/FissionScriptProjectDialog.h"
#include "ui/dialogs/FissionGameContentProjectDialog.h"
#include "ui/dialogs/ProjectPropertiesDialog.h"
#include "ui/dialogs/AboutDialog.h"
#include "ui/dialogs/FillDialog.h"
#include "ui/dialogs/SpatialScriptDialog.h"
#include "ui/dialogs/ScriptSelectorDialog.h"
#include "ui/dialogs/MapBrowserDialog.h"
#include "ui/dialogs/PatternBrowserDialog.h"
#include "ui/dialogs/AddSceneryDialog.h"
#include "ui/dialogs/CutBuildingDialog.h"
#include "ui/dialogs/MakeTilesDialog.h"
#include "ui/dialogs/TownLabelDialog.h"
#include "ui/dialogs/MakeCritterDialog.h"
#include "ui/dialogs/MakeTalkingHeadDialog.h"
#include "ui/dialogs/DialogueEditorDialog.h"
#include "ui/dialogs/FissionDialogueEditorDialog.h"
#include "ui/assets/ModAssetAction.h"
#include "ui/assets/ModToolsRunner.h"
#include "ui/theme/ThemeManager.h"
#include "resource/DataFileSystem.h"
#include "resource/GameResources.h"
#include "state/loader/MapLoader.h"
#include "state/loader/DataPathLoader.h"
#include "state/GameLauncher.h"
#include "selection/SelectionState.h"
#include "selection/SelectionManager.h"
#include "pattern/PatternBuilder.h"
#include "pattern/PatternLibrary.h"
#include "pattern/PatternSerializer.h"
#include "format/map/Map.h"
#include "project/FissionMapProjectStore.h"
#include "project/FissionProtoProjectStore.h"
#include "project/FissionScriptProjectStore.h"
#include "project/FissionGameContentProjectStore.h"
#include "project/TargetInstallation.h"
#include "project/FissionProtoProject.h"
#include "project/FissionProjectResourcePolicy.h"
#include "fission/FissionIds.h"
#include "fission/FissionScriptDependencyAnalyzer.h"
#include "fission/FissionScriptDependencyCompatibility.h"
#include "fission/FissionScriptDependencyImportPlan.h"
#include "resource/CritterFrmResolver.h"
#include "writer/pro/ProWriter.h"
#include "format/frm/Frm.h"
#include "state/MapSaveService.h"
#include "util/Types.h"
#include "ui/Settings.h"
#include "ui/QtDialogs.h"
#include "ui/ExternalEditorLauncher.h"
#include "ui/ScriptSourceService.h"
#include "ui/FissionScriptCompiler.h"
#include "ui/FissionScriptDependencyImporter.h"
#include "reader/lst/LstReader.h"
#include "format/lst/Lst.h"
#include "format/msg/Msg.h"
#include "format/pro/Pro.h"
#include "resource/ResourcePaths.h"
#include "resource/TargetInstallationValidator.h"
#include "resource/ScriptSourceLocator.h"
#include "util/ProHelper.h"
#include "format/map/MapObject.h"
#include "editor/Object.h"
#include "ui/IconHelper.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <iterator>
#include <sstream>
#include <map>
#include <set>
#include <functional>
#include <stdexcept>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <unordered_set>

#include <QApplication>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QMenuBar>
#include <QToolBar>
#include <QDockWidget>
#include <QStringList>
#include <QTabBar>
#include <QLabel>
#include <QCloseEvent>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QKeyEvent>
#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QToolButton>
#include <QIcon>
#include <QSignalBlocker>
#include <QTabWidget>
#include <QFileDialog>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonObject>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QSpinBox>
#include <QSaveFile>
#include <SFML/Window/Event.hpp>
#include <spdlog/spdlog.h>

namespace geck {

namespace {
    std::string lowerAscii(std::string value) {
        std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        return value;
    }

    bool relativePathWithin(const std::filesystem::path& root,
        const std::filesystem::path& path, std::filesystem::path& relative) {
        relative = path.lexically_relative(root);
        if (relative.empty() || relative.is_absolute()) {
            return false;
        }
        for (const auto& part : relative) {
            if (part == "..") {
                return false;
            }
        }
        return true;
    }

    std::optional<std::filesystem::path> mountedVfsPathForFile(
        const resource::DataFileSystem& files, const std::filesystem::path& filePath) {
        const auto mounts = files.mounts();
        for (auto it = mounts.rbegin(); it != mounts.rend(); ++it) {
            if (it->kind != resource::MountedSourceInfo::Kind::Directory) {
                continue;
            }
            std::filesystem::path relative;
            if (relativePathWithin(it->sourcePath, filePath, relative)) {
                std::error_code ec;
                if (std::filesystem::is_regular_file(filePath, ec)) {
                    return relative;
                }
            }
        }
        return std::nullopt;
    }

    // The four operations the unified Add/Remove Blocker toolbar dropdown offers, shared by
    // setupToolModeActions (builds the menu), applyBlockerTool (activates the chosen one) and
    // syncToolModeActions (mirrors the active tool back into the button/menu state).
    struct BlockerOp {
        QString label;
        QString icon;
        std::string_view toolId;
        bool checkedByDefault;
    };

    const std::array<BlockerOp, 4>& blockerOps() {
        static const std::array<BlockerOp, 4> ops{ {
            { "Add Wall Blocker", ":/icons/actions/add-wall-blocker.svg", BlockerTools::ADD_WALL_ID, true },
            { "Remove Wall Blocker", ":/icons/actions/remove-wall-blocker.svg", BlockerTools::REMOVE_WALL_ID, false },
            { "Add Scroll Blocker", ":/icons/actions/add-wall-blocker.svg", BlockerTools::ADD_SCROLL_ID, false },
            { "Remove Scroll Blocker", ":/icons/actions/remove-wall-blocker.svg", BlockerTools::REMOVE_SCROLL_ID, false },
        } };
        return ops;
    }
} // namespace

MainWindow::MainWindow(std::shared_ptr<resource::GameResources> resources, std::shared_ptr<Settings> settings, QWidget* parent)
    : QMainWindow(parent)
    , _centralStack(nullptr)
    , _gameLoopTimer(new QTimer(this))
    , _resourcesShared(std::move(resources))
    , _settings(std::move(settings))
    , _externalResourceSources(std::make_shared<resource::ExternalResourceSourceManager>())
    , _currentEditorWidget(nullptr)
    , _welcomeWidget(nullptr)
    , _menuBar(nullptr)
    , _fileMenu(nullptr)
    , _editMenu(nullptr)
    , _viewMenu(nullptr)
    , _panelsMenu(nullptr)
    , _elevationMenu(nullptr)
    , _mainToolBar(nullptr)
    , _mapInfoDock(nullptr)
    , _scriptsDock(nullptr)
    , _selectionDock(nullptr)
    , _tilePaletteDock(nullptr)
    , _objectPaletteDock(nullptr)
    , _fileBrowserDock(nullptr)
    , _selectionPanel(nullptr)
    , _mapInfoPanel(nullptr)
    , _scriptsPanel(nullptr)
    , _tilePalettePanel(nullptr)
    , _objectPalettePanel(nullptr)
    , _fileBrowserPanel(nullptr)
    , _mapInfoPanelAction(nullptr)
    , _scriptsPanelAction(nullptr)
    , _selectionPanelAction(nullptr)
    , _tilePalettePanelAction(nullptr)
    , _objectPalettePanelAction(nullptr)
    , _fileBrowserPanelAction(nullptr)
    , _isRunning(false) {

    setWindowTitle(QStringLiteral("%1 - %2").arg(geck::version::displayName, geck::version::fullName));
    setMinimumSize(ui::constants::dialog_sizes::MAIN_WINDOW_MIN_WIDTH, ui::constants::dialog_sizes::MAIN_WINDOW_MIN_HEIGHT);

    setDockOptions(QMainWindow::AllowTabbedDocks | QMainWindow::AllowNestedDocks | QMainWindow::AnimatedDocks);
    setDockNestingEnabled(true);

    setTabPosition(Qt::AllDockWidgetAreas, QTabWidget::North);

    setupUI();

    // The unique_ptr owns the launcher, so it has no QObject parent (it still
    // parents its own QProcess children). `this` is only the dialog parent.
    _gameLauncher = std::make_unique<GameLauncher>(*_resourcesShared, _settings, this, [this](const QString& message) { showStatusMessage(message); }, nullptr);

    _externalEditorLauncher = std::make_unique<ExternalEditorLauncher>(*_resourcesShared, _settings, this);

    if (_settings) {
        const std::filesystem::path configured = _settings->getModToolsRoot();
        const std::filesystem::path modTools = ModToolsRunner::resolveRoot(configured);
        const std::u8string shown = modTools.u8string();
        spdlog::info("Mod tools: {}", modTools.empty() ? std::string("not set up (Tools menu explains)")
                                                      : std::string(reinterpret_cast<const char*>(shown.data()), shown.size())
                    + (ModToolsRunner::isModToolsRoot(configured) ? " (Preferences)" : " (found above MUCK.exe)"));
    }
    _scriptSourceService = std::make_unique<ScriptSourceService>(*_resourcesShared, _settings, *_externalEditorLauncher, this);

    restoreDockWidgetState();

    // restoreDockWidgetState() seeded _restoredDockState with the working layout; hide the panels
    // until a map is loaded (welcome screen). showPanelsForMap() re-applies the layout on map open.
    hidePanelsForNoMap();

    // Reflect actual visibility once restoration settles
    QTimer::singleShot(200, this, &MainWindow::updatePanelMenuActions);

    connect(_gameLoopTimer, &QTimer::timeout, this, &MainWindow::updateAndRender);
}

MainWindow::~MainWindow() {
    if (_thumbnailPrewarmer) {
        _thumbnailPrewarmer->requestStop(); // its destructor (QObject child) waits for the thread
    }
    saveDockWidgetState();
    stopGameLoop();
}

void MainWindow::setEditorWidget(std::unique_ptr<EditorWidget> editorWidget) {
    if (_currentEditorWidget) {
        _centralStack->removeWidget(_currentEditorWidget);
        _currentEditorWidget->deleteLater();
    }

    // Reset toolbar toggle states when switching maps
    deselectMarkExitsMode();

    _currentEditorWidget = editorWidget.release();
    _centralStack->addWidget(_currentEditorWidget);
    _centralStack->setCurrentWidget(_currentEditorWidget);
    clearWorldMapAction(); // the map replaced whatever page was showing, world map included

    _currentEditorWidget->setMainWindow(this);
    {
        const auto initStart = std::chrono::steady_clock::now();
        _currentEditorWidget->init();
        spdlog::info("EditorWidget::init (map view build) took {}ms",
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - initStart).count());
    }

    connectToEditorWidget();
    connect(_currentEditorWidget, &EditorWidget::undoStackChanged, this, &MainWindow::updateUndoRedoActions);
    // Any edit (or undo/redo) marks the map dirty for the close/title prompts.
    connect(_currentEditorWidget, &EditorWidget::undoStackChanged, this, [this]() { setMapModified(true); });
    // Non-undoable Console-script mutations (newMap/setPlayerStart) flag the map dirty too.
    // A script/fill can reference new protos or tiles wholesale, so re-check completeness as well.
    connect(_currentEditorWidget, &EditorWidget::mapModifiedByScript, this, [this]() {
        setMapModified(true);
        refreshCompleteness();
    });

    syncMenuStateToEditorWidget();

    if (_currentEditorWidget->getMap()) {
        updateMapInfo(_currentEditorWidget->getMap());
        showPanelsForMap();
    } else {
        hidePanelsForNoMap();
    }

    // A freshly loaded/created map starts clean; show its name in the title bar.
    _mapModified = false;
    updateWindowTitle();

    // Installing a map must (re)start the render loop, which closeCurrentMap() stops. startGameLoop()
    // is idempotent, so this is a no-op when it is already running.
    startGameLoop();

    QTimer::singleShot(50, this, &MainWindow::updatePanelMenuActions);
    updateUndoRedoActions();
    updateMapActions();
    updateFillSelectionAction();
    refreshCompleteness();
}

void MainWindow::setupUI() {
    _centralStack = new QStackedWidget(this);
    setCentralWidget(_centralStack);

    // Welcome widget is shown when no map is loaded; its buttons reuse the File-menu handlers.
    _welcomeWidget = new WelcomeWidget(this);
    connect(_welcomeWidget, &WelcomeWidget::newProjectRequested, this, &MainWindow::newProjectRequested);
    connect(_welcomeWidget, &WelcomeWidget::openProjectRequested, this, &MainWindow::showOpenProjectDialog);
    connect(_welcomeWidget, &WelcomeWidget::lastProjectRequested, this, &MainWindow::openLastProject);
    connect(_welcomeWidget, &WelcomeWidget::newMapRequested, this, &MainWindow::newMapRequested);
    connect(_welcomeWidget, &WelcomeWidget::browseMapsRequested, this, &MainWindow::showMapBrowserDialog);
    // Go through the menu action rather than toggleWorldMap() directly, so its checked state keeps
    // matching what is on screen.
    connect(_welcomeWidget, &WelcomeWidget::worldMapRequested, this, [this] {
        if (_worldMapAction != nullptr) {
            _worldMapAction->setChecked(true);
        }
    });
    connect(_welcomeWidget, &WelcomeWidget::preferencesRequested, this, &MainWindow::showPreferences);
    _centralStack->addWidget(_welcomeWidget);
    _centralStack->setCurrentWidget(_welcomeWidget);

    setupMenuBar();
    setupToolBar();
    setupDockWidgets();
    setupPanelsMenu();
    setupStatusBar();
    connectMenuSignals();
    refreshLastProject();
}

void MainWindow::connectMenuSignals() {
    // MainWindow menu signals - these work regardless of EditorWidget state
    connect(this, &MainWindow::newProjectRequested, this, &MainWindow::showNewProjectDialog);
    connect(this, &MainWindow::newMapRequested, [this]() {
        if (!maybeSaveChanges()) {
            return; // user cancelled — keep the current map
        }
        if (_activeProject && _activeProject->isFissionMod()) {
            createFissionProjectMap();
            return;
        }
        // Building the editor loads essential art, which is missing when Fallout 2 data isn't configured.
        // Surface that as a "Missing Game Files" dialog rather than letting the exception abort the app.
        try {
            if (_currentEditorWidget) {
                _currentEditorWidget->createNewMap();
            } else {
                // Create an EditorWidget with an empty map, then populate it
                auto editorWidget = std::make_unique<EditorWidget>(*_resourcesShared, nullptr);
                setEditorWidget(std::move(editorWidget));
                _currentEditorWidget->createNewMap();
            }
            updateMapActions();
            // The new map is clean; refresh the title to its name.
            _mapModified = false;
            updateWindowTitle();
            // setEditorWidget scanned before createNewMap populated the map; re-check now.
            refreshCompleteness();
        } catch (const std::exception& e) {
            spdlog::error("Failed to create a new map: {}", e.what());
            const QString setupHint = _activeProject
                ? tr("Check Project > Properties and verify this project's Base Game Installation.")
                : tr("Configure Default Game Data Sources in Preferences and try again.");
            QtDialogs::showError(this, "Missing Game Files",
                QString("Could not create a new map:\n%1\n\n%2").arg(QString::fromUtf8(e.what()), setupHint));
        }
    });
    connect(this, &MainWindow::openMapRequested, [this]() {
        if (_currentEditorWidget) {
            _currentEditorWidget->openMap();
        } else {
            // No editor yet: handle the open directly
            QString mapPath = QtDialogs::openMapFile(this, "Choose map to load");
            if (!mapPath.isEmpty()) {
                handleMapLoadRequest(mapPath.toStdString(), true); // Force filesystem for File menu
            }
        }
    });
    connect(this, &MainWindow::saveMapRequested, [this]() {
        if (_currentEditorWidget && _currentEditorWidget->saveMap(writableMapsDir())) {
            handleMapSaved();
        }
    });
    connect(this, &MainWindow::saveMapAsRequested, [this]() {
        if (_currentEditorWidget && _currentEditorWidget->saveMapAs(writableMapsDir())) {
            handleMapSaved();
        }
    });
    connect(this, &MainWindow::closeMapRequested, [this]() {
        if (!hasActiveMap()) {
            return; // nothing open — the welcome screen is already showing
        }
        if (!maybeSaveChanges()) {
            return; // user cancelled the close to keep their unsaved map
        }
        closeCurrentMap();
    });
    connect(this, &MainWindow::selectAllRequested, [this]() {
        if (_currentEditorWidget) {
            _currentEditorWidget->selectAll();
        }
    });
    connect(this, &MainWindow::deselectAllRequested, [this]() {
        if (_currentEditorWidget) {
            _currentEditorWidget->clearSelection();
        }
        if (_selectionPanel) {
            _selectionPanel->clearSelection();
        }
    });

    updateUndoRedoActions();
}

QAction* MainWindow::addPanelToggleAction(const QString& label, QDockWidget* dock, QAction*& actionRef) {
    auto showDock = [this](QDockWidget* targetDock, bool visible) {
        if (!targetDock) {
            return;
        }

        if (visible) {
            targetDock->show();
            if (!targetDock->isFloating() && dockWidgetArea(targetDock) != Qt::NoDockWidgetArea) {
                targetDock->raise();
            }
            return;
        }

        targetDock->hide();
    };

    actionRef = _panelsMenu->addAction(label);
    actionRef->setCheckable(true);
    actionRef->setChecked(true);
    QAction* action = actionRef;

    connect(action, &QAction::toggled, this, [this, dock, showDock](bool visible) {
        if (_suppressDockStateSave) {
            return;
        }

        spdlog::debug("{} action toggled: {}", dock->windowTitle().toStdString(), visible);
        // showDock() flips the dock, which fires QDockWidget::visibilityChanged below; that handler
        // persists the new layout, so there's nothing to save here.
        showDock(dock, visible);
    });

    connect(dock, &QDockWidget::visibilityChanged, this, [this, dock, action](bool visible) {
        if (!visible && !dock->isHidden()) {
            return;
        }

        spdlog::debug("{} visibility changed: {}", dock->windowTitle().toStdString(), visible);
        const bool dockVisible = dock->toggleViewAction()->isChecked();
        if (action && action->isChecked() != dockVisible) {
            QSignalBlocker blocker(*action);
            action->setChecked(dockVisible);
        }
        // A genuine user show/hide persists the dock layout immediately, so it survives a non-clean exit.
        // saveDockWidgetState() is a no-op during programmatic relayout or with no map open.
        if (!_suppressDockStateSave) {
            if (_currentEditorWidget && _currentEditorWidget->getMap()) {
                saveDockWidgetState();
            } else {
                // The welcome screen temporarily hides most docks. Keep the user's latest
                // visibility choices in the snapshot that is restored when a map opens.
                _restoredDockState = saveState();
            }
        }
    });

    return action;
}

std::array<QDockWidget*, 6> MainWindow::managedDocks() const {
    return { _mapInfoDock, _scriptsDock, _selectionDock, _tilePaletteDock, _objectPaletteDock, _fileBrowserDock };
}

std::array<MainWindow::DockActionPair, 6> MainWindow::managedDockActionPairs() const {
    return { {
        { _mapInfoDock, _mapInfoPanelAction },
        { _scriptsDock, _scriptsPanelAction },
        { _selectionDock, _selectionPanelAction },
        { _tilePaletteDock, _tilePalettePanelAction },
        { _objectPaletteDock, _objectPalettePanelAction },
        { _fileBrowserDock, _fileBrowserPanelAction },
    } };
}

void MainWindow::applyDefaultDockPlacements() {
    for (QDockWidget* dock : managedDocks()) {
        if (dock) {
            removeDockWidget(dock);
        }
    }

    struct DockPlacement {
        QDockWidget* dock;
        Qt::DockWidgetArea area;
    };

    const std::array<DockPlacement, 6> placements = { {
        { _mapInfoDock, Qt::RightDockWidgetArea },
        { _scriptsDock, Qt::RightDockWidgetArea },
        { _selectionDock, Qt::RightDockWidgetArea },
        { _tilePaletteDock, Qt::LeftDockWidgetArea },
        { _objectPaletteDock, Qt::LeftDockWidgetArea },
        { _fileBrowserDock, Qt::LeftDockWidgetArea },
    } };

    for (const DockPlacement& placement : placements) {
        if (placement.dock) {
            addDockWidget(placement.area, placement.dock);
        }
    }
}

void MainWindow::applyDefaultPanelDockLayout() {
    if (_mapInfoDock && _selectionDock) {
        splitDockWidget(_mapInfoDock, _selectionDock, Qt::Vertical);
    }
    // Tab the Scripts panel behind Map Info; keep Map Info the visible tab by default.
    if (_mapInfoDock && _scriptsDock) {
        tabifyDockWidget(_mapInfoDock, _scriptsDock);
        _mapInfoDock->raise();
    }
    if (_tilePaletteDock && _objectPaletteDock) {
        tabifyDockWidget(_tilePaletteDock, _objectPaletteDock);
    }
    if (_objectPaletteDock && _fileBrowserDock) {
        tabifyDockWidget(_objectPaletteDock, _fileBrowserDock);
    }
    if (_tilePaletteDock) {
        _tilePaletteDock->raise();
    }

    // Enough width for each dock column to show its panel without a horizontal scrollbar. Default
    // layout only - a restored layout keeps the user's widths.
    const int preferredWidth = ui::constants::sizes::PANEL_PREFERRED_WIDTH;
    resizeDocks({ _mapInfoDock, _tilePaletteDock }, { preferredWidth, preferredWidth }, Qt::Horizontal);
}

void MainWindow::setupMenuBar() {
    _menuBar = menuBar();

    auto addMenuAction = [this](QMenu* menu, const QString& iconPath, const QString& text, auto slot, const QKeySequence& shortcut = QKeySequence(), const QString& statusTip = QString()) {
        QAction* action = menu->addAction(createIcon(iconPath), text);
        if (!shortcut.isEmpty()) {
            action->setShortcut(shortcut);
        }
        if (!statusTip.isEmpty()) {
            action->setStatusTip(statusTip);
        }
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    auto addViewToggleAction = [this](QAction*& actionRef, const QString& iconPath, const QString& text, bool checked, auto signal, const QString& statusTip = QString(), const QKeySequence& shortcut = QKeySequence()) {
        actionRef = _viewMenu->addAction(createIcon(iconPath), text);
        actionRef->setCheckable(true);
        actionRef->setChecked(checked);
        if (!statusTip.isEmpty()) {
            actionRef->setStatusTip(statusTip);
        }
        if (!shortcut.isEmpty()) {
            actionRef->setShortcut(shortcut);
        }
        connect(actionRef, &QAction::toggled, this, signal);
    };

    _fileMenu = _menuBar->addMenu("&File");
    addMenuAction(_fileMenu, ":/icons/actions/new.svg", "New &Project...", &MainWindow::newProjectRequested, QKeySequence("Ctrl+Shift+N"), "Create a new MUCK project");
    addMenuAction(_fileMenu, ":/icons/actions/open.svg", "&Open Project...", &MainWindow::showOpenProjectDialog, QKeySequence("Ctrl+Shift+O"), "Open an existing MUCK project");
    _openLastProjectAction = addMenuAction(_fileMenu, ":/icons/actions/open.svg", "Open Last Project", &MainWindow::openLastProject, QKeySequence(), "Reopen the most recently used project");
    _closeProjectAction = addMenuAction(_fileMenu, ":/icons/actions/close.svg", "&Close Project", &MainWindow::closeActiveProject, QKeySequence(), "Close the active MUCK project");
    _closeProjectAction->setEnabled(false);
    _fileMenu->addSeparator();
    addMenuAction(_fileMenu, ":/icons/actions/new.svg", "New &Map", &MainWindow::newMapRequested, QKeySequence::New, "Create a new map");
    addMenuAction(_fileMenu, ":/icons/actions/open.svg", "&Open Map", &MainWindow::openMapRequested, QKeySequence::Open, "Open an existing map");
    addMenuAction(_fileMenu, ":/icons/actions/open.svg", "&Browse Maps...", &MainWindow::showMapBrowserDialog, QKeySequence("Ctrl+B"), "Browse available maps as thumbnails");
    _saveMapAction = addMenuAction(_fileMenu, ":/icons/actions/save.svg", "&Save Map", &MainWindow::saveMapRequested, QKeySequence::Save, "Save current map");
    _saveMapAsAction = addMenuAction(_fileMenu, ":/icons/actions/save.svg", "Save Map &As...", &MainWindow::saveMapAsRequested, QKeySequence::SaveAs, "Save the current map to a chosen file");
    _closeMapAction = addMenuAction(_fileMenu, ":/icons/actions/close.svg", "&Close Map", &MainWindow::closeMapRequested, QKeySequence::Close, "Close the current map and return to the welcome screen");
    updateMapActions();

    _fileMenu->addSeparator();
    addMenuAction(_fileMenu, ":/icons/actions/settings.svg", "&Preferences...", &MainWindow::showPreferences, QKeySequence::Preferences, "Open application preferences");

    _fileMenu->addSeparator();
    addMenuAction(_fileMenu, ":/icons/actions/quit.svg", "&Quit", &QWidget::close, QKeySequence::Quit, "Exit the application");

    _projectMenu = _menuBar->addMenu("&Project");
    _projectPropertiesAction = addMenuAction(
        _projectMenu, ":/icons/actions/settings.svg", "&Properties...",
        &MainWindow::showProjectPropertiesDialog, QKeySequence(),
        "Edit the active project's metadata and FISSION dependencies");
    _projectPropertiesAction->setEnabled(false);
    _fissionMapProjectAction = addMenuAction(
        _projectMenu, ":/icons/actions/world-map.svg", "&Maps and World Map...",
        &MainWindow::showFissionMapProjectDialog, QKeySequence(),
        "View and edit the active FISSION project's maps, world-map areas and entrances");
    _fissionMapProjectAction->setEnabled(false);
    _fissionProtoProjectAction = addMenuAction(
        _projectMenu, ":/icons/actions/properties.svg", "&Objects...",
        &MainWindow::showFissionPrototypeProjectDialog, QKeySequence(),
        "Create and edit the objects used by this FISSION mod");
    _fissionProtoProjectAction->setEnabled(false);
    _fissionScriptProjectAction = addMenuAction(
        _projectMenu, ":/icons/actions/properties.svg", "&Scripts...",
        &MainWindow::showFissionScriptProjectDialog, QKeySequence(),
        "Create and manage scripts registered by this FISSION mod");
    _fissionScriptProjectAction->setEnabled(false);
    _fissionDialogueProjectAction = addMenuAction(
        _projectMenu, ":/icons/actions/properties.svg", "Dialogue &Studio...",
        &MainWindow::showFissionDialogueStudioDialog, QKeySequence(),
        "Browse project and active target scripts; import mounted SSL sources for visual dialogue authoring");
    _fissionDialogueProjectAction->setEnabled(false);
    _fissionGvarProjectAction = addMenuAction(
        _projectMenu, ":/icons/actions/properties.svg", "&GVARs...",
        &MainWindow::showFissionGvarProjectDialog, QKeySequence(),
        "Create and manage symbolic FISSION global variables for this project");
    _fissionGvarProjectAction->setEnabled(false);
    _fissionQuestProjectAction = addMenuAction(
        _projectMenu, ":/icons/actions/properties.svg", "&Quests...",
        &MainWindow::showFissionQuestProjectDialog, QKeySequence(),
        "Create and manage FISSION Pip-Boy quests for this project");
    _fissionQuestProjectAction->setEnabled(false);
    _fissionHolodiskProjectAction = addMenuAction(
        _projectMenu, ":/icons/actions/properties.svg", "&Holodisks...",
        &MainWindow::showFissionHolodiskProjectDialog, QKeySequence(),
        "Create and manage FISSION Pip-Boy holodisks for this project");
    _fissionHolodiskProjectAction->setEnabled(false);
    _fissionNpcPresentationProjectAction = addMenuAction(
        _projectMenu, ":/icons/actions/properties.svg", "NPC &Heads and Backgrounds...",
        &MainWindow::showFissionNpcPresentationProjectDialog, QKeySequence(),
        "Register FISSION talking heads, NPC script associations, dialogue backgrounds and speech resources");
    _fissionNpcPresentationProjectAction->setEnabled(false);

    _editMenu = _menuBar->addMenu("&Edit");
    addMenuAction(_editMenu, ":/icons/actions/select-all.svg", "Select &All", &MainWindow::selectAllRequested, QKeySequence("Ctrl+A"), "Select all items of current type");
    addMenuAction(_editMenu, ":/icons/actions/deselect.svg", "&Deselect All", &MainWindow::deselectAllRequested, QKeySequence("Ctrl+D"), "Clear all selections");

    _editMenu->addSeparator();
    addMenuAction(_editMenu, ":/icons/actions/scroll-blocker.svg", "Scroll &Blocker Rectangle", &MainWindow::toggleScrollBlockerRectangleMode, QKeySequence("B"), "Draw rectangle and place scroll blockers on borders");
    addMenuAction(_editMenu, ":/icons/actions/save.svg", "Save Selection as &Pattern...", &MainWindow::showSavePatternDialog, QKeySequence(), "Save the current selection as a reusable prefab pattern");
    addMenuAction(_editMenu, ":/icons/actions/open.svg", "S&tamp Pattern...", &MainWindow::showStampPatternDialog, QKeySequence(), "Load a prefab pattern and click to place it");
#ifdef GECK_SCRIPTING_ENABLED
    // Fill is driven entirely by Luau fill scripts, so it is offered only when scripting is built in.
    // Every use of _fillSelectionAction below is null-guarded, so leaving it null disables the feature.
    _fillSelectionAction = addMenuAction(_editMenu, ":/icons/actions/paint.svg", "&Fill Selection...", &MainWindow::showFillDialog, QKeySequence(), "Fill the selected area with a Luau fill script");
#endif
    // Empty every selected square of one layer at once (drag-select an area, then erase it).
    const auto addEraseSelected = [this, &addMenuAction](const QString& text, bool roof) {
        QAction* action = addMenuAction(_editMenu, ":/icons/actions/eraser.svg", text, [this, roof]() {
            if (_currentEditorWidget) {
                _currentEditorWidget->eraseSelectedTiles(roof);
            }
        }, QKeySequence(), roof ? "Empty the roof of every selected square (one undo step)" : "Empty the floor of every selected square (one undo step)");
        action->setEnabled(false);
        return action;
    };
    _eraseSelectedFloorAction = addEraseSelected("Erase Selected F&loor", false);
    _eraseSelectedRoofAction = addEraseSelected("Erase Selected Roo&f", true);

    // Draw order, also on the viewport's right-click menu. The keys are handled by InputHandler while
    // the viewport has focus, not as window shortcuts, so palette lists keep Home/End/PgUp/PgDown;
    // the text after the tab only shows them in the menu.
    _editMenu->addSeparator();
    const auto addReorderAction = [this, &addMenuAction](const QString& text, object_order::Step step, const QString& statusTip) {
        addMenuAction(_editMenu, QString(), text, [this, step]() {
            if (_currentEditorWidget) {
                _currentEditorWidget->reorderSelectedObjects(step);
            }
        }, QKeySequence(), statusTip);
    };
    addReorderAction("Bring to &Front\tHome", object_order::Step::BringToFront, "Draw the selected objects over everything else");
    addReorderAction("Bring F&orward\tPgUp", object_order::Step::BringForward, "Draw the selected objects over the next object they overlap");
    addReorderAction("Send &Backward\tPgDown", object_order::Step::SendBackward, "Draw the selected objects under the next object they overlap");
    addReorderAction("Send to Bac&k\tEnd", object_order::Step::SendToBack, "Draw the selected objects under everything else");

    _editMenu->addSeparator();

    _undoAction = _editMenu->addAction("&Undo");
    _undoAction->setShortcut(QKeySequence::Undo);
    _undoAction->setStatusTip("Undo last edit");
    connect(_undoAction, &QAction::triggered, [this]() {
        if (_currentEditorWidget) {
            _currentEditorWidget->undoLastEdit();
            updateUndoRedoActions();
            if (_selectionPanel)
                _selectionPanel->refresh();
            refreshScriptsPanel();  // an undone spatial add/edit/delete must re-appear in the panel
            refreshMapEdgesPanel(); // and an undone edge edit must re-sync the Map Edges group
        }
    });

    _redoAction = _editMenu->addAction("&Redo");
    _redoAction->setShortcut(QKeySequence::Redo);
    _redoAction->setStatusTip("Redo last edit");
    connect(_redoAction, &QAction::triggered, [this]() {
        if (_currentEditorWidget) {
            _currentEditorWidget->redoLastEdit();
            updateUndoRedoActions();
            if (_selectionPanel)
                _selectionPanel->refresh();
            refreshScriptsPanel();  // keep the panel in step with a redone spatial add/edit/delete
            refreshMapEdgesPanel(); // and with a redone edge edit
        }
    });

    _editMenu->addSeparator();

    // The map view handles Ctrl+X/C/V itself (InputHandler) while it has focus, so these shortcuts are
    // WidgetShortcut: listed in the menu, but never a window-wide shortcut that would take Ctrl+C away
    // from a text field or the Log panel.
    const auto addClipboardAction = [this](const QString& text, QKeySequence::StandardKey key,
                                        const QString& statusTip, void (EditorWidget::*handler)()) {
        QAction* action = _editMenu->addAction(text);
        action->setShortcut(key);
        action->setShortcutContext(Qt::WidgetShortcut);
        action->setStatusTip(statusTip);
        connect(action, &QAction::triggered, this, [this, handler]() {
            if (_currentEditorWidget) {
                (_currentEditorWidget->*handler)();
            }
        });
    };
    addClipboardAction("Cu&t", QKeySequence::Cut, "Copy the selection, then delete its objects", &EditorWidget::cutSelection);
    addClipboardAction("&Copy", QKeySequence::Copy, "Copy the selected floor, roof and objects", &EditorWidget::copySelection);
    addClipboardAction("&Paste", QKeySequence::Paste, "Click the map to place copies of what was copied", &EditorWidget::beginPaste);

    updateUndoRedoActions();
    updateFillSelectionAction();

    _viewMenu = _menuBar->addMenu("&View");

    // The world map is a whole screen rather than a per-map toggle, so it leads the menu and is
    // separated from the rendering switches below. It needs mounted game data, not an open map.
    _worldMapAction = _viewMenu->addAction(createIcon(":/icons/actions/world-map.svg"), "&World Map");
    _worldMapAction->setCheckable(true);
    _worldMapAction->setShortcut(QKeySequence("Ctrl+Shift+M"));
    _worldMapAction->setStatusTip("Show the Fallout 2 world map with its area markers");
    connect(_worldMapAction, &QAction::toggled, this, &MainWindow::toggleWorldMap);
    _viewMenu->addSeparator();

    struct ViewToggleSpec {
        QAction** actionRef;
        const char* iconPath;
        const char* text;
        bool checked;
        void (MainWindow::*signal)(bool);
        QString statusTip;
        QKeySequence shortcut;
    };

    const std::array<ViewToggleSpec, 12> viewToggleSpecs = { {
        { &_showObjectsAction, ":/icons/actions/view-objects.svg", "Show &Objects", UI::DEFAULT_SHOW_OBJECTS, &MainWindow::showObjectsToggled, {}, {} },
        { &_showCrittersAction, ":/icons/actions/view-critters.svg", "Show &Critters", UI::DEFAULT_SHOW_CRITTERS, &MainWindow::showCrittersToggled, {}, {} },
        { &_showWallsAction, ":/icons/actions/view-walls.svg", "Show &Walls", UI::DEFAULT_SHOW_WALLS, &MainWindow::showWallsToggled, {}, {} },
        { &_showRoofsAction, ":/icons/actions/view-roofs.svg", "Show &Roofs", UI::DEFAULT_SHOW_ROOF, &MainWindow::showRoofsToggled, {}, {} },
        { &_showScrollBlockersAction, ":/icons/actions/view-scroll-blockers.svg", "Show Scroll &Blockers", UI::DEFAULT_SHOW_SCROLL_BLK, &MainWindow::showScrollBlockersToggled, {}, {} },
        { &_showWallBlockersAction, ":/icons/actions/view-wall-blockers.svg", "Show &Wall Blockers", UI::DEFAULT_SHOW_WALL_BLK, &MainWindow::showWallBlockersToggled, {}, {} },
        { &_showHexGridAction, ":/icons/actions/view-grid.svg", "Show &Hex Grid", UI::DEFAULT_SHOW_HEX_GRID, &MainWindow::showHexGridToggled, {}, {} },
        { &_showLightOverlaysAction, ":/icons/actions/view-light.svg", "Show &Light Overlays", false, &MainWindow::showLightOverlaysToggled, {}, {} },
        { &_showExitGridsAction, ":/icons/actions/view-exits.svg", "Show &Exit Grids", false, &MainWindow::showExitGridsToggled, "Show exit grid markers", QKeySequence("Ctrl+E") },
        { &_showSpatialScriptsAction, ":/icons/actions/target-arrow.svg", "Show Spatial &Scripts", false, &MainWindow::showSpatialScriptsToggled, "Show spatial-script trigger markers and their radius", {} },
        { &_showMapEdgesAction, ":/icons/actions/map-edges.svg", "Show Map &Edges", false, &MainWindow::showMapEdgesToggled, "Show the .edg scroll-boundary zones and clip rect", {} },
        { &_showUnreachableAction, ":/icons/actions/view-unreachable.svg", "Highlight &Unreachable Areas", false, &MainWindow::showUnreachableToggled, "Shade walkable hexes cut off from the player start and every exit grid", {} },
    } };

    for (const ViewToggleSpec& spec : viewToggleSpecs) {
        addViewToggleAction(*spec.actionRef, spec.iconPath, spec.text, spec.checked, spec.signal, spec.statusTip, spec.shortcut);
    }

    _viewMenu->addSeparator();

    _mergeOutlinesAction = _viewMenu->addAction("&Merge Adjacent Selection Outlines");
    _mergeOutlinesAction->setCheckable(true);
    _mergeOutlinesAction->setChecked(_settings ? _settings->getMergeSelectionOutlines() : true);
    _mergeOutlinesAction->setStatusTip("Merge touching selected objects of the same type into a single outline");
    connect(_mergeOutlinesAction, &QAction::toggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setMergeSelectionOutlines(enabled);
        if (_settings) {
            _settings->setMergeSelectionOutlines(enabled);
            _settings->save();
        }
    });

    _edgeScrollAction = _viewMenu->addAction("&Edge Scrolling");
    _edgeScrollAction->setCheckable(true);
    _edgeScrollAction->setChecked(_settings ? _settings->getEdgeScrollEnabled() : true);
    _edgeScrollAction->setStatusTip("Auto-scroll the map when the cursor rests near a viewport edge");
    connect(_edgeScrollAction, &QAction::toggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setEdgeScrollEnabled(enabled);
        if (_settings) {
            _settings->setEdgeScrollEnabled(enabled);
            _settings->save();
        }
    });

    _viewMenu->addSeparator();

    _panelsMenu = _viewMenu->addMenu("&Panels");

    _viewMenu->addSeparator();

    QMenu* dockLayoutMenu = _viewMenu->addMenu("&Dock Layout");
    QAction* resetLayoutAction = dockLayoutMenu->addAction("&Reset to Default Layout");
    resetLayoutAction->setStatusTip("Reset all panels to their default positions");
    connect(resetLayoutAction, &QAction::triggered, this, &MainWindow::restoreDefaultLayout);

    QAction* redockAllAction = dockLayoutMenu->addAction("Re-&dock All Floating Panels");
    redockAllAction->setStatusTip("Dock all floating panels back to the main window");
    connect(redockAllAction, &QAction::triggered, [this]() {
        // managedDocks() is the single source of truth for the dock set, so this can't drift as panels
        // are added, and it tolerates any not-yet-created dock.
        for (QDockWidget* dock : managedDocks()) {
            if (dock != nullptr && dock->isFloating()) {
                dock->setFloating(false);
            }
        }
        spdlog::debug("Re-docked all floating panels");
    });

    dockLayoutMenu->addSeparator();

    QActionGroup* layoutGroup = new QActionGroup(this);

    auto addDockLayoutAction = [this, dockLayoutMenu, layoutGroup](const QString& text, const QString& statusTip, bool checked, auto applyLayout) {
        QAction* action = dockLayoutMenu->addAction(text);
        action->setCheckable(true);
        action->setChecked(checked);
        action->setStatusTip(statusTip);
        layoutGroup->addAction(action);
        connect(action, &QAction::triggered, this, applyLayout);
        return action;
    };

    struct DockLayoutSpec {
        const char* text;
        const char* statusTip;
        bool checked;
        std::function<void()> applyLayout;
    };

    const std::array<DockLayoutSpec, 4> dockLayoutSpecs = { {
        { "&Vertical Stack (Right Side)", "Stack Map Info and Selection panels vertically on the right", true, [this]() {
             addDockWidget(Qt::RightDockWidgetArea, _mapInfoDock);
             addDockWidget(Qt::RightDockWidgetArea, _selectionDock);
             splitDockWidget(_mapInfoDock, _selectionDock, Qt::Vertical);
         } },
        { "&Horizontal Stack (Right Side)", "Stack Map Info and Selection panels horizontally on the right", false, [this]() {
             addDockWidget(Qt::RightDockWidgetArea, _mapInfoDock);
             addDockWidget(Qt::RightDockWidgetArea, _selectionDock);
             splitDockWidget(_mapInfoDock, _selectionDock, Qt::Horizontal);
         } },
        { "&Tabbed Layout (Right Side)", "Tab Map Info and Selection panels together on the right", false, [this]() {
             addDockWidget(Qt::RightDockWidgetArea, _mapInfoDock);
             addDockWidget(Qt::RightDockWidgetArea, _selectionDock);
             tabifyDockWidget(_mapInfoDock, _selectionDock);
             _mapInfoDock->raise();
         } },
        { "&Bottom Dock", "Move Map Info and Selection panels to the bottom area", false, [this]() {
             addDockWidget(Qt::BottomDockWidgetArea, _mapInfoDock);
             addDockWidget(Qt::BottomDockWidgetArea, _selectionDock);
             splitDockWidget(_mapInfoDock, _selectionDock, Qt::Horizontal);
         } },
    } };

    for (const DockLayoutSpec& spec : dockLayoutSpecs) {
        addDockLayoutAction(spec.text, spec.statusTip, spec.checked, spec.applyLayout);
    }

    _viewMenu->addSeparator();

    _elevationMenu = _viewMenu->addMenu("&Elevation");
    QActionGroup* elevationGroup = new QActionGroup(this);

    struct ElevationActionSpec {
        QAction** actionRef;
        const char* text;
        int elevation;
        bool checked;
    };

    const std::array<ElevationActionSpec, 3> elevationSpecs = { {
        { &_elevation1Action, "Elevation &1", ELEVATION_1, true },
        { &_elevation2Action, "Elevation &2", ELEVATION_2, false },
        { &_elevation3Action, "Elevation &3", ELEVATION_3, false },
    } };

    for (const ElevationActionSpec& spec : elevationSpecs) {
        QAction* action = _elevationMenu->addAction(spec.text);
        action->setCheckable(true);
        action->setChecked(spec.checked);
        action->setData(spec.elevation);
        action->setDisabled(true);
        elevationGroup->addAction(action);
        connect(action, &QAction::triggered, this, [this, elevation = spec.elevation]() { elevationChanged(elevation); });
        *spec.actionRef = action;
    }

    // New art through the mod's own tools (Preferences > Mod Tools); see ui/assets/ModToolsRunner.h.
    _toolsMenu = _menuBar->addMenu("&Tools");
    addMenuAction(_toolsMenu, QString(), "Add &Scenery from Picture...", &MainWindow::showAddSceneryDialog,
        QKeySequence(), "Turn a render or photo into a new scenery piece");
    addMenuAction(_toolsMenu, QString(), "Cut &Building into Walls...", &MainWindow::showCutBuildingDialog,
        QKeySequence(), "Cut a building render into wall pieces, one per hex, and a stamp that lays them down");
    addMenuAction(_toolsMenu, QString(), "Make &Tiles from Picture...", &MainWindow::showMakeTilesDialog,
        QKeySequence(), "Turn a top-down picture of a surface into new floor or roof tiles, and a stamp that lays a patch");
    addMenuAction(_toolsMenu, QString(), "Make &Critter from 3D Model...", &MainWindow::showMakeCritterDialog,
        QKeySequence(), "Turn a 3D model of a person into a critter with every animation, on the mod's 3D rigging");
    addMenuAction(_toolsMenu, QString(), "Make Talking &Head from 3D Model...", &MainWindow::showMakeTalkingHeadDialog,
        QKeySequence(), "Turn a 3D model of a head into a talking head with its moods and mouths, and give it voiced lines");
    addMenuAction(_toolsMenu, QString(), "Make &World Map from Picture...", &MainWindow::showMapMaker,
        QKeySequence(),
        "Open the Fallout Map Maker: a picture of a map painted as a Fallout world map, with towns, craters and "
        "the game's circles set by clicking, saved as a picture and as the game's worldmap tiles");
    addMenuAction(_toolsMenu, QString(), "Make Town &Label...", &MainWindow::showTownLabelDialog, QKeySequence(),
        "Set a place's name as a world map town list label, in the letters of Fallout 2's own labels");
    addMenuAction(_toolsMenu, QString(), "&Apply New Art...", &MainWindow::applyNewArt, QKeySequence(),
        "Save the map, close M.U.C.K., deploy the mod with the new art, and open it again on this map");
    _toolsMenu->addSeparator();
    addMenuAction(_toolsMenu, ":/icons/actions/settings.svg", "Mod Tools &Setup...", &MainWindow::showPreferences,
        QKeySequence(), "Where the mod's tools are (Preferences > Mod Tools)");

    _helpMenu = _menuBar->addMenu("&Help");
    QAction* aboutAction = _helpMenu->addAction("&About M.U.C.K...");
    aboutAction->setStatusTip("Show information about the application");
    connect(aboutAction, &QAction::triggered, this, &MainWindow::showAbout);
}

void MainWindow::applySelectionLayersFromMenu() {
    if (!_currentEditorWidget || !_floorLayerAction) {
        return;
    }

    SelectionLayers layers;
    layers.floorTiles = _floorLayerAction->isChecked();
    layers.roofTiles = _roofLayerAction->isChecked();
    layers.objects = _objectsLayerAction->isChecked();

    // A layer combination is exclusive with the special tools below the separator.
    for (QAction* menuAction : _selectionModeMenu->actions()) {
        if (menuAction->data().isValid()) {
            menuAction->setChecked(false);
        }
    }

    _currentEditorWidget->setActiveSelectionLayers(layers);

    QStringList parts;
    if (layers.floorTiles) {
        parts << "Floor";
    }
    if (layers.roofTiles) {
        parts << "Roof";
    }
    if (layers.objects) {
        parts << "Objects";
    }
    _selectionModeAction->setText(layers.all() ? "All" : (parts.isEmpty() ? "None" : parts.join(" + ")));
}

void MainWindow::setupToolBar() {
    _mainToolBar = addToolBar("Main");
    _mainToolBar->setObjectName("MainToolBar");
    _mainToolBar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);

    auto addToolAction = [this](const QString& iconPath, const QString& text, auto slot, const QString& statusTip = QString(), const QKeySequence& shortcut = QKeySequence()) {
        QAction* action = _mainToolBar->addAction(createIcon(iconPath), text);
        if (!statusTip.isEmpty()) {
            action->setStatusTip(statusTip);
        }
        if (!shortcut.isEmpty()) {
            action->setShortcut(shortcut);
        }
        connect(action, &QAction::triggered, this, slot);
        return action;
    };

    struct ToolbarActionSpec {
        const char* iconPath;
        const char* text;
        const char* statusTip;
        QKeySequence shortcut;
        std::function<void()> trigger;
    };

    const std::array<ToolbarActionSpec, 4> primaryToolbarActions = { {
        { ":/icons/actions/new.svg", "New", "Create a new map", {}, [this]() { newMapRequested(); } },
        { ":/icons/actions/open.svg", "Browse Maps", "Browse available maps as thumbnails", {}, [this]() { showMapBrowserDialog(); } },
        { ":/icons/actions/save.svg", "Save", "Save the current map", {}, [this]() { saveMapRequested(); } },
        { ":/icons/actions/play.svg", "Play", "Save and play the current map in Fallout 2", QKeySequence("F5"), [this]() { onPlayGame(); } },
    } };

    for (const ToolbarActionSpec& spec : primaryToolbarActions) {
        QAction* action = _mainToolBar->addAction(createIcon(spec.iconPath), spec.text);
        action->setStatusTip(spec.statusTip);
        if (!spec.shortcut.isEmpty()) {
            action->setShortcut(spec.shortcut);
        }
        connect(action, &QAction::triggered, this, [trigger = spec.trigger]() { trigger(); });
    }

    _mainToolBar->addSeparator();

    // Selection mode action with dropdown menu. The three layers (floor / roof / objects) are
    // combinable checkboxes; the tools below them are exclusive single modes.
    _selectionModeAction = _mainToolBar->addAction(createIcon(":/icons/actions/select.svg"), "All");
    _selectionModeAction->setToolTip("Choose which layers to select (combine floor / roof / objects)");

    _selectionModeMenu = new QMenu(this);

    // Combinable layer checkboxes (non-exclusive). Default: all on, i.e. classic "All".
    auto addLayerAction = [this](const QString& label) {
        QAction* action = _selectionModeMenu->addAction(label);
        action->setCheckable(true);
        action->setChecked(true);
        connect(action, &QAction::toggled, this, [this](bool) { applySelectionLayersFromMenu(); });
        return action;
    };
    _floorLayerAction = addLayerAction("Floor Tiles");
    _roofLayerAction = addLayerAction("Roof Tiles");
    _objectsLayerAction = addLayerAction("Objects");

    _selectionModeMenu->addSeparator();

    // Exclusive special tools — picking one clears the layer checkboxes (and the other tools).
    for (SelectionMode mode : { SelectionMode::ROOF_TILES_ALL, SelectionMode::HEXES, SelectionMode::SCROLL_BLOCKER_RECTANGLE }) {
        QAction* action = _selectionModeMenu->addAction(selectionModeToString(mode));
        action->setData(static_cast<int>(mode));
        action->setCheckable(true);
        connect(action, &QAction::triggered, this, [this, mode]() {
            if (!_currentEditorWidget) {
                return;
            }
            _currentEditorWidget->setSelectionMode(mode);
            for (QAction* layer : { _floorLayerAction, _roofLayerAction, _objectsLayerAction }) {
                const QSignalBlocker block(layer); // don't re-run applySelectionLayersFromMenu
                layer->setChecked(false);
            }
            for (QAction* menuAction : _selectionModeMenu->actions()) {
                if (menuAction->data().isValid()) {
                    menuAction->setChecked(menuAction->data().toInt() == static_cast<int>(mode));
                }
            }
            _selectionModeAction->setText(selectionModeToString(mode));
        });
    }

    connect(_selectionModeAction, &QAction::triggered, this, [this]() {
        QWidget* actionWidget = _mainToolBar->widgetForAction(_selectionModeAction);
        if (actionWidget) {
            // Position the dropdown directly below the toolbar button
            QPoint menuPos = actionWidget->mapToGlobal(QPoint(0, actionWidget->height()));
            _selectionModeMenu->exec(menuPos);
        }
    });

    _mainToolBar->addSeparator();

    // Stored so it can be disabled while stamping a pattern — otherwise its "R" shortcut
    // swallows the key before it reaches the viewport, where R cycles pattern variants.
    _rotateAction = addToolAction(":/icons/actions/rotate.svg", "Rotate", &MainWindow::rotateObjectRequested, "Rotate selected object", QKeySequence("R"));

    _mainToolBar->addSeparator();

    setupToolModeActions();

    // "Fill Selection…" (the Edit-menu action) also on the toolbar, beside the tool modes.
    if (_fillSelectionAction) {
        _mainToolBar->addAction(_fillSelectionAction);
    }

    _mainToolBar->addSeparator();

    // Layer visibility toggles (reuse View menu actions)
    const std::array<QAction*, 9> layerVisibilityActions = {
        _showObjectsAction,
        _showCrittersAction,
        _showWallsAction,
        _showRoofsAction,
        _showHexGridAction,
        _showScrollBlockersAction,
        _showWallBlockersAction,
        _showLightOverlaysAction,
        _showExitGridsAction,
    };

    for (QAction* action : layerVisibilityActions) {
        _mainToolBar->addAction(action);
    }
}

void MainWindow::setupToolModeActions() {
    // Tool-mode group (mutually exclusive; kept in sync with the active EditorMode).
    _selectToolAction = _mainToolBar->addAction(createIcon(":/icons/actions/select.svg"), "Select");
    _selectToolAction->setStatusTip("Select and move objects (exits any active tool)");
    _selectToolAction->setCheckable(true);
    _selectToolAction->setChecked(true); // Select is the default mode
    connect(_selectToolAction, &QAction::triggered, this, [this](bool) {
        if (_currentEditorWidget) {
            _currentEditorWidget->setMode(EditorMode::Select);
        }
    });

    // Unified Exit-Grids tool: one checkable button plus a dropdown choosing the sub-mode
    // ("Place single hex" vs "Draw edge"), mirroring the selection-mode dropdown above.
    _exitGridsAction = _mainToolBar->addAction(createIcon(":/icons/actions/door-exit.svg"), "Exit Grids");
    _exitGridsAction->setStatusTip("Place exit-grid markers (single hex) or draw an edge line along the map border");
    _exitGridsAction->setCheckable(true);

    _exitGridsMenu = new QMenu(this);
    auto addExitGridMode = [this](const QString& label, EditorMode mode, bool checked) {
        QAction* action = _exitGridsMenu->addAction(label);
        action->setCheckable(true);
        action->setChecked(checked);
        action->setData(static_cast<int>(mode));
        connect(action, &QAction::triggered, this, [this, mode]() {
            // Exclusive: tick the chosen sub-mode, untick the other, and (re)activate the tool.
            for (QAction* item : _exitGridsMenu->actions()) {
                const QSignalBlocker block(item);
                item->setChecked(item->data().toInt() == static_cast<int>(mode));
            }
            const QSignalBlocker buttonBlock(_exitGridsAction);
            _exitGridsAction->setChecked(true);
            applyExitGridsTool(true);
        });
        return action;
    };
    _exitGridDrawRegionAction = addExitGridMode("Draw edge", EditorMode::MarkExits, true);
    _exitGridPlaceHexAction = addExitGridMode("Place single hex", EditorMode::PlaceExitGrid, false);

    // Attach the sub-mode dropdown to the button's menu-indicator arrow (MenuButtonPopup): the main
    // button is a plain on/off toggle, while the small arrow opens the dropdown to switch sub-mode.
    _exitGridsAction->setMenu(_exitGridsMenu);
    if (auto* toolButton = qobject_cast<QToolButton*>(_mainToolBar->widgetForAction(_exitGridsAction))) {
        toolButton->setPopupMode(QToolButton::MenuButtonPopup);
    }

    // Toggling the button on activates the chosen sub-mode; off returns to Select.
    connect(_exitGridsAction, &QAction::triggered, this, [this](bool checked) {
        applyExitGridsTool(checked);
    });

    // Freehand fill brush: drag-to-paint the tile palette's selection; one stroke = one undo
    // entry. Runs as a registered tool (EditorMode::PluginTool + ToolRegistry).
    _fillBrushAction = _mainToolBar->addAction(createIcon(":/icons/actions/paint.svg"), "Fill Brush");
    _fillBrushAction->setStatusTip("Paint the selected palette tile by dragging (one stroke is one undo step)");
    _fillBrushAction->setCheckable(true);
    connect(_fillBrushAction, &QAction::triggered, this, [this](bool checked) {
        applyFillBrushTool(checked);
    });

    // Erase Tiles: click or drag to empty the floor (or roof) of the squares crossed; the dropdown
    // picks the layer, like the Blocker button below.
    _eraseTilesAction = _mainToolBar->addAction(createIcon(":/icons/actions/eraser.svg"), "Erase Floor");
    _eraseTilesAction->setStatusTip("Click or drag over squares to empty their floor or roof (one stroke is one undo step)");
    _eraseTilesAction->setCheckable(true);
    _eraseTilesMenu = new QMenu(this);
    for (const bool roof : { false, true }) {
        QAction* action = _eraseTilesMenu->addAction(createIcon(":/icons/actions/eraser.svg"), roof ? "Erase Roof" : "Erase Floor");
        action->setCheckable(true);
        action->setChecked(!roof);
        action->setData(roof);
        connect(action, &QAction::triggered, this, [this, action]() {
            for (QAction* item : _eraseTilesMenu->actions()) {
                const QSignalBlocker block(item);
                item->setChecked(item == action);
            }
            const QSignalBlocker buttonBlock(_eraseTilesAction);
            _eraseTilesAction->setChecked(true);
            applyEraseTilesTool(true);
        });
    }
    _eraseTilesAction->setMenu(_eraseTilesMenu);
    if (auto* toolButton = qobject_cast<QToolButton*>(_mainToolBar->widgetForAction(_eraseTilesAction))) {
        toolButton->setPopupMode(QToolButton::MenuButtonPopup);
    }
    connect(_eraseTilesAction, &QAction::triggered, this, [this](bool checked) {
        applyEraseTilesTool(checked);
    });

    // Brushes, after the FOnline mapper's: Road lays Fallout 2's road and joins it to road already there,
    // Spray scatters the object palette's piece, Eraser removes what is shown under it. [ and ] size them.
    _brushAction = _mainToolBar->addAction(createIcon(":/icons/actions/paint.svg"), "Road Brush");
    _brushAction->setStatusTip("Drag to lay road, spray the palette's piece, or erase what is shown (one stroke is one undo step)");
    _brushAction->setCheckable(true);
    _brushMenu = new QMenu(this);
    const std::array<std::pair<const char*, std::string_view>, 3> brushes = { {
        { "Road Brush", RoadBrushTool::ID },
        { "Spray", SprayTool::ID },
        { "Eraser Brush", EraserBrushTool::ID },
    } };
    for (const auto& [label, toolId] : brushes) {
        QAction* action = _brushMenu->addAction(
            createIcon(toolId == EraserBrushTool::ID ? ":/icons/actions/eraser.svg" : ":/icons/actions/paint.svg"), label);
        action->setCheckable(true);
        action->setChecked(toolId == RoadBrushTool::ID);
        action->setData(QString::fromUtf8(toolId.data(), static_cast<qsizetype>(toolId.size())));
        connect(action, &QAction::triggered, this, [this, action]() {
            for (QAction* item : _brushMenu->actions()) {
                const QSignalBlocker block(item);
                item->setChecked(item == action);
            }
            const QSignalBlocker buttonBlock(_brushAction);
            _brushAction->setChecked(true);
            applyBrushTool(true);
        });
    }
    _brushAction->setMenu(_brushMenu);
    if (auto* toolButton = qobject_cast<QToolButton*>(_mainToolBar->widgetForAction(_brushAction))) {
        toolButton->setPopupMode(QToolButton::MenuButtonPopup);
    }
    connect(_brushAction, &QAction::triggered, this, [this](bool checked) {
        applyBrushTool(checked);
    });

    // Unified Add/Remove Blocker tool: one checkable button plus a dropdown choosing which of
    // the four registered blocker tools it activates, mirroring the Exit-Grids button above.
    _blockerAction = _mainToolBar->addAction(createIcon(":/icons/actions/add-wall-blocker.svg"), "Add Wall Blocker");
    _blockerAction->setStatusTip("Click or drag over hexes to place/remove blockers (one stroke is one undo step)");
    _blockerAction->setCheckable(true);

    _blockerMenu = new QMenu(this);
    for (const BlockerOp& op : blockerOps()) {
        QAction* action = _blockerMenu->addAction(createIcon(op.icon), op.label);
        action->setCheckable(true);
        action->setChecked(op.checkedByDefault);
        action->setData(QString::fromUtf8(op.toolId.data(), static_cast<int>(op.toolId.size())));
        connect(action, &QAction::triggered, this, [this]() {
            // Exclusive: tick the chosen op, untick the others, and (re)activate the tool —
            // live-switching kind if the button is already on, same as Exit-Grids sub-modes.
            auto* chosen = qobject_cast<QAction*>(sender());
            for (QAction* item : _blockerMenu->actions()) {
                const QSignalBlocker block(item);
                item->setChecked(item == chosen);
            }
            const QSignalBlocker buttonBlock(_blockerAction);
            _blockerAction->setChecked(true);
            applyBlockerTool(true);
        });
    }

    _blockerAction->setMenu(_blockerMenu);
    if (auto* toolButton = qobject_cast<QToolButton*>(_mainToolBar->widgetForAction(_blockerAction))) {
        toolButton->setPopupMode(QToolButton::MenuButtonPopup);
    }

    connect(_blockerAction, &QAction::triggered, this, [this](bool checked) {
        applyBlockerTool(checked);
    });

    // Black edge: draw Fallout 2's black edge wall pieces as a line, like the exit grids' Draw edge.
    _blackEdgeAction = _mainToolBar->addAction(createIcon(":/icons/actions/black-edge.svg"), "Black Edge");
    _blackEdgeAction->setStatusTip("Click corners to line the map edge with black wall pieces (one line is one undo step)");
    _blackEdgeAction->setCheckable(true);
    connect(_blackEdgeAction, &QAction::triggered, this, [this](bool checked) {
        if (!_currentEditorWidget) {
            return;
        }
        if (!checked) {
            _currentEditorWidget->setMode(EditorMode::Select);
            return;
        }
        if (!_currentEditorWidget->activateBlackEdgeTool()) {
            const QSignalBlocker blocker(_blackEdgeAction);
            _blackEdgeAction->setChecked(false);
            return;
        }
        updateModeDisplay("Mode: Black edge", ":/icons/actions/black-edge.svg");
    });
}

void MainWindow::applyFillBrushTool(bool checked) {
    if (!_currentEditorWidget) {
        return;
    }
    if (!checked) {
        _currentEditorWidget->setMode(EditorMode::Select);
        return;
    }
    const bool hasTile = _tilePalettePanel && _tilePalettePanel->hasSelectedTile();
    if (!hasTile || !_currentEditorWidget->activateFillBrush(_tilePalettePanel->getSelectedTileIndex(), _tilePalettePanel->isRoofMode())) {
        // No tile loaded: don't enter a brush that can't paint. Revert the toggle and say why.
        const QSignalBlocker blocker(_fillBrushAction);
        _fillBrushAction->setChecked(false);
        showStatusMessage("Fill brush: select a tile in the Tiles palette first");
        return;
    }
    updateModeDisplay("Mode: Fill brush", ":/icons/actions/paint.svg");
}

void MainWindow::applyEraseTilesTool(bool checked) {
    if (!_currentEditorWidget) {
        return;
    }
    if (!checked) {
        _currentEditorWidget->setMode(EditorMode::Select);
        return;
    }
    bool roof = false;
    for (const QAction* item : _eraseTilesMenu->actions()) {
        if (item->isChecked()) {
            roof = item->data().toBool();
            break;
        }
    }
    if (!_currentEditorWidget->activateEraseTilesTool(roof)) {
        const QSignalBlocker blocker(_eraseTilesAction);
        _eraseTilesAction->setChecked(false);
        return;
    }
    _eraseTilesAction->setText(roof ? "Erase Roof" : "Erase Floor");
    updateModeDisplay(roof ? "Mode: Erase roof" : "Mode: Erase floor", ":/icons/actions/eraser.svg");
}

void MainWindow::applyBrushTool(bool checked) {
    if (!_currentEditorWidget) {
        return;
    }
    if (!checked) {
        _currentEditorWidget->setMode(EditorMode::Select);
        return;
    }
    QString toolId = QString::fromUtf8(RoadBrushTool::ID.data(), static_cast<qsizetype>(RoadBrushTool::ID.size()));
    QString label = QStringLiteral("Road Brush");
    for (const QAction* item : _brushMenu->actions()) {
        if (item->isChecked()) {
            toolId = item->data().toString();
            label = item->text();
            break;
        }
    }
    bool ok = false;
    if (toolId == QLatin1String(SprayTool::ID.data(), static_cast<qsizetype>(SprayTool::ID.size()))) {
        // the object palette's piece; another game's piece comes into the mod first, by placing one
        const ObjectInfo* info = _objectPalettePanel && _objectPalettePanel->hasSelectedObject()
            ? _objectPalettePanel->getObjectInfo(_objectPalettePanel->getSelectedObjectIndex(), _objectPalettePanel->getCurrentCategory())
            : nullptr;
        if (!info || !info->pro) {
            statusBar()->showMessage(QStringLiteral("Spray: pick a piece in the Object Palette first"), 6000);
        } else if (info->requiresProjectAdoption) {
            statusBar()->showMessage(QStringLiteral("Spray: drop this piece on the map once to adopt it into the project, then spray the project copy"), 8000);
        } else if (!info->sourceGame.isEmpty()) {
            statusBar()->showMessage(QStringLiteral("Spray: that piece is another game's. Drop one on the map to bring it in, then spray it"), 8000);
        } else {
            ok = _currentEditorWidget->activateSprayTool(static_cast<uint32_t>(info->pro->header.PID));
        }
    } else if (toolId == QLatin1String(EraserBrushTool::ID.data(), static_cast<qsizetype>(EraserBrushTool::ID.size()))) {
        ok = _currentEditorWidget->activateEraserBrush();
    } else {
        ok = _currentEditorWidget->activateRoadBrush();
    }
    if (!ok) {
        const QSignalBlocker blocker(_brushAction);
        _brushAction->setChecked(false);
        return;
    }
    _brushAction->setText(label);
    updateModeDisplay(QStringLiteral("Mode: ") + label,
        toolId == QLatin1String(EraserBrushTool::ID.data(), static_cast<qsizetype>(EraserBrushTool::ID.size()))
            ? ":/icons/actions/eraser.svg"
            : ":/icons/actions/paint.svg");
}

void MainWindow::applyBlockerTool(bool checked) {
    if (!_currentEditorWidget) {
        return;
    }
    if (!checked) {
        _currentEditorWidget->setMode(EditorMode::Select);
        return;
    }

    // Find the checked menu item; default to the first op if none is checked yet (first-ever
    // activation before the user has touched the dropdown).
    const BlockerOp* chosen = &blockerOps().front();
    for (QAction* item : _blockerMenu->actions()) {
        if (item->isChecked()) {
            const std::string toolId = item->data().toString().toStdString();
            for (const BlockerOp& op : blockerOps()) {
                if (op.toolId == toolId) {
                    chosen = &op;
                    break;
                }
            }
            break;
        }
    }

    bool activated = false;
    if (chosen->toolId == BlockerTools::ADD_WALL_ID) {
        activated = _currentEditorWidget->activateAddWallBlockerTool();
    } else if (chosen->toolId == BlockerTools::REMOVE_WALL_ID) {
        activated = _currentEditorWidget->activateRemoveWallBlockerTool();
    } else if (chosen->toolId == BlockerTools::ADD_SCROLL_ID) {
        activated = _currentEditorWidget->activateAddScrollBlockerTool();
    } else if (chosen->toolId == BlockerTools::REMOVE_SCROLL_ID) {
        activated = _currentEditorWidget->activateRemoveScrollBlockerTool();
    }

    if (!activated) {
        const QSignalBlocker blocker(_blockerAction);
        _blockerAction->setChecked(false);
        return;
    }
    _blockerAction->setText(chosen->label);
    _blockerAction->setIcon(createIcon(chosen->icon));
    updateModeDisplay("Mode: " + chosen->label, chosen->icon);
}

void MainWindow::applyExitGridsTool(bool checked) {
    if (!_currentEditorWidget) {
        return;
    }
    if (!checked) {
        _currentEditorWidget->setMode(EditorMode::Select);
        return;
    }
    // Activate whichever sub-mode is ticked in the dropdown (default: Draw edge).
    EditorMode mode = EditorMode::MarkExits;
    for (const QAction* item : _exitGridsMenu->actions()) {
        if (item->isChecked()) {
            mode = static_cast<EditorMode>(item->data().toInt());
            break;
        }
    }
    _currentEditorWidget->setMode(mode);
    _exitGridsAction->setText(mode == EditorMode::PlaceExitGrid ? "Place Hex" : "Draw Edge");
}

void MainWindow::syncToolModeActions(EditorMode mode) {
    const auto sync = [mode](QAction* action, EditorMode actionMode) {
        if (action) {
            QSignalBlocker blocker(action);
            action->setChecked(mode == actionMode);
        }
    };
    sync(_selectToolAction, EditorMode::Select);

    // The brush button tracks its specific registered tool, not PluginTool as a whole —
    // object placement also runs as PluginTool and must not light the brush up.
    if (_fillBrushAction) {
        const QSignalBlocker blocker(_fillBrushAction);
        _fillBrushAction->setChecked(mode == EditorMode::PluginTool && _currentEditorWidget
            && _currentEditorWidget->activeToolId() == FillBrushTool::ID);
    }
    if (_blackEdgeAction) {
        const QSignalBlocker blocker(_blackEdgeAction);
        _blackEdgeAction->setChecked(mode == EditorMode::PluginTool && _currentEditorWidget
            && _currentEditorWidget->activeToolId() == BlackEdgeTool::ID);
    }
    // The Erase Tiles button is checked while either eraser runs; its text and dropdown show which.
    if (_eraseTilesAction) {
        const std::string activeId = (mode == EditorMode::PluginTool && _currentEditorWidget)
            ? _currentEditorWidget->activeToolId()
            : std::string();
        const bool floor = activeId == EraseTilesTool::FLOOR_ID;
        const bool roof = activeId == EraseTilesTool::ROOF_ID;
        const QSignalBlocker blocker(_eraseTilesAction);
        _eraseTilesAction->setChecked(floor || roof);
        if (floor || roof) {
            _eraseTilesAction->setText(roof ? "Erase Roof" : "Erase Floor");
            for (QAction* item : _eraseTilesMenu->actions()) {
                const QSignalBlocker itemBlocker(item);
                item->setChecked(item->data().toBool() == roof);
            }
        }
    }
    // The Brushes button is checked while any of its three brushes runs; its text and dropdown show which.
    if (_brushAction) {
        const QString activeId = (mode == EditorMode::PluginTool && _currentEditorWidget)
            ? QString::fromStdString(_currentEditorWidget->activeToolId())
            : QString();
        QAction* shown = nullptr;
        for (QAction* item : _brushMenu->actions()) {
            if (!activeId.isEmpty() && item->data().toString() == activeId) {
                shown = item;
            }
        }
        const QSignalBlocker blocker(_brushAction);
        _brushAction->setChecked(shown != nullptr);
        if (shown) {
            _brushAction->setText(shown->text());
            for (QAction* item : _brushMenu->actions()) {
                const QSignalBlocker itemBlocker(item);
                item->setChecked(item == shown);
            }
        }
    }
    // The unified Blocker button is checked while any of its four tools is active; the dropdown
    // shows which one, and the button label/icon track it — same pattern as Exit-Grids below.
    if (_blockerAction) {
        const std::string activeId = (mode == EditorMode::PluginTool && _currentEditorWidget)
            ? _currentEditorWidget->activeToolId()
            : std::string();
        const BlockerOp* active = nullptr;
        for (const BlockerOp& op : blockerOps()) {
            if (op.toolId == activeId) {
                active = &op;
                break;
            }
        }

        const QSignalBlocker blocker(_blockerAction);
        _blockerAction->setChecked(active != nullptr);
        if (active) {
            _blockerAction->setText(active->label);
            _blockerAction->setIcon(createIcon(active->icon));
            for (QAction* item : _blockerMenu->actions()) {
                const QSignalBlocker itemBlocker(item);
                item->setChecked(item->data().toString().toStdString() == active->toolId);
            }
        }
    }

    // Unified Exit-Grids button is checked while in either sub-mode; the dropdown shows which one,
    // and the button label tracks the active sub-mode.
    const bool inExitGridMode = (mode == EditorMode::PlaceExitGrid || mode == EditorMode::MarkExits);
    if (_exitGridsAction) {
        QSignalBlocker blocker(_exitGridsAction);
        _exitGridsAction->setChecked(inExitGridMode);
        if (mode == EditorMode::PlaceExitGrid) {
            _exitGridsAction->setText("Place Hex");
        } else if (mode == EditorMode::MarkExits) {
            _exitGridsAction->setText("Draw Edge");
        } else {
            _exitGridsAction->setText("Exit Grids");
        }
    }
    if (_exitGridsMenu && inExitGridMode) {
        for (QAction* item : _exitGridsMenu->actions()) {
            const QSignalBlocker block(item);
            item->setChecked(item->data().toInt() == static_cast<int>(mode));
        }
    }

    // Free up "R" for the viewport while stamping or while a registered tool runs (object
    // placement); otherwise the toolbar shortcut would swallow the key before it reaches the editor.
    if (_rotateAction) {
        _rotateAction->setEnabled(mode != EditorMode::StampPattern && mode != EditorMode::PluginTool);
    }
}

#ifdef GECK_SCRIPTING_ENABLED
void MainWindow::wireScriptConsole() {
    connect(_scriptConsole, &ScriptConsoleWidget::runRequested, this, [this](const QString& source) {
        if (!_currentEditorWidget) {
            _scriptConsole->showResult(false, QString(), tr("Open a map before running a script."));
            return;
        }
        const ScriptResult result = _currentEditorWidget->runScript(source.toStdString(), projectForCurrentMap());
        _scriptConsole->showResult(result.ok, QString::fromStdString(result.output), QString::fromStdString(result.error));
    });
}
#endif

void MainWindow::setLogModel(LogModel* model) {
    if (_logPanel) {
        _logPanel->setModel(model);
    }
}

QMenu* MainWindow::ensurePluginMenu() {
    if (!_pluginMenu && _menuBar) {
        // Keep Help rightmost, per platform convention: insert Plugins before it.
        _pluginMenu = new QMenu(tr("&Plugins"), _menuBar);
        if (_helpMenu) {
            _menuBar->insertMenu(_helpMenu->menuAction(), _pluginMenu);
        } else {
            _menuBar->addMenu(_pluginMenu);
        }
    }
    return _pluginMenu;
}

QAction* MainWindow::addPluginMenuItem(const QString& id, const QString& text) {
    // Validate before ensurePluginMenu() so a rejected registration can't leave an empty
    // Plugins menu in the menu bar.
    if (id.isEmpty() || text.isEmpty() || _pluginUi.contains(id)) {
        return nullptr;
    }
    QMenu* menu = ensurePluginMenu();
    if (!menu) {
        return nullptr;
    }

    QAction* action = menu->addAction(text);
    menu->menuAction()->setVisible(true);
    _pluginUi.insert(id, PluginUiRegistration{
                             .kind = PluginUiRegistration::Kind::MenuAction,
                             .action = action,
                             .menu = menu,
                         });
    return action;
}

QAction* MainWindow::addPluginToolButton(const QString& id, const QString& text, const QIcon& icon) {
    if (id.isEmpty() || text.isEmpty() || !_mainToolBar || _pluginUi.contains(id)) {
        return nullptr;
    }

    QAction* action = icon.isNull() ? _mainToolBar->addAction(text) : _mainToolBar->addAction(icon, text);
    _pluginUi.insert(id, PluginUiRegistration{
                             .kind = PluginUiRegistration::Kind::ToolBarAction,
                             .action = action,
                         });
    return action;
}

QDockWidget* MainWindow::addPluginDock(const QString& id, const QString& title, QWidget* widget,
    Qt::DockWidgetArea area) {
    if (id.isEmpty() || title.isEmpty() || !widget || _pluginUi.contains(id)) {
        return nullptr;
    }

    QDockWidget* dock = new QDockWidget(title, this);
    dock->setObjectName(QStringLiteral("PluginDock_%1").arg(id));
    dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::BottomDockWidgetArea);
    dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetFloatable);
    dock->setWidget(widget);
    addDockWidget(area, dock);
    dock->hide();

    QAction* toggleAction = dock->toggleViewAction();
    toggleAction->setText(title);
    if (_viewMenu) {
        _viewMenu->addAction(toggleAction);
    }
    connect(dock, &QDockWidget::visibilityChanged, this, [this](bool) {
        if (!_suppressDockStateSave) {
            saveDockWidgetState();
        }
    });

    _pluginUi.insert(id, PluginUiRegistration{
                             .kind = PluginUiRegistration::Kind::Dock,
                             .action = toggleAction,
                             .dock = dock,
                         });
    return dock;
}

void MainWindow::removePluginUi(const QString& id) {
    const auto it = _pluginUi.find(id);
    if (it == _pluginUi.end()) {
        return;
    }

    const PluginUiRegistration registration = it.value();
    _pluginUi.erase(it);

    switch (registration.kind) {
        case PluginUiRegistration::Kind::MenuAction:
            if (registration.menu && registration.action) {
                registration.menu->removeAction(registration.action);
            }
            if (registration.action) {
                registration.action->deleteLater();
            }
            // An empty Plugins menu is just noise in the menu bar; hide it until the next
            // registration (the QMenu itself stays alive so pointers remain stable).
            if (_pluginMenu && _pluginMenu->isEmpty()) {
                _pluginMenu->menuAction()->setVisible(false);
            }
            break;
        case PluginUiRegistration::Kind::ToolBarAction:
            if (_mainToolBar && registration.action) {
                _mainToolBar->removeAction(registration.action);
            }
            if (registration.action) {
                registration.action->deleteLater();
            }
            break;
        case PluginUiRegistration::Kind::Dock:
            if (_viewMenu && registration.action) {
                _viewMenu->removeAction(registration.action);
            }
            if (registration.dock) {
                removeDockWidget(registration.dock);
                registration.dock->deleteLater();
            }
            break;
    }
}

void MainWindow::startThumbnailPrewarm() {
    if (_thumbnailPrewarmer) {
        _thumbnailPrewarmer->requestStop();
        _thumbnailPrewarmer->wait();
        _thumbnailPrewarmer->deleteLater();
        _thumbnailPrewarmer = nullptr;
    }

    auto dataPaths = baseGameDataPathsForCurrentContext();
    util::ensureFallbackDataPath(dataPaths, Application::getResourcesPath());
    const auto projectPaths = activeProjectResourcePaths();
    dataPaths.insert(dataPaths.end(), projectPaths.begin(), projectPaths.end());
    if (dataPaths.empty()) {
        return;
    }

    _thumbnailPrewarmer = new ThumbnailPrewarmer(std::move(dataPaths), 128, this);
    _thumbnailPrewarmer->start(QThread::LowestPriority);
}

void MainWindow::refreshCompleteness() {
    if (!_completenessView) {
        return;
    }

    Map* map = _currentEditorWidget ? _currentEditorWidget->getMap() : nullptr;
    if (!map) {
        _completenessView->clearReport();
        return;
    }

    const auto report = resource::scanMapCompleteness(*_resourcesShared, *map);
    _completenessView->setReport(report, QString::fromStdString(map->filename()));

    // A one-line total in the Log tab (and on stderr) so the gaps are noticed even when the
    // Map tab isn't the one showing; the tab holds the per-entry breakdown.
    if (!report.complete()) {
        spdlog::warn("Map completeness: {} references {} unresolved resource(s) — {} tile(s), "
                     "{} object sprite(s), {} script(s); see the Log panel's Map tab",
            map->filename(), report.missingCount(), report.missingTiles.size(),
            report.missingObjectArt.size(), report.unresolvedScripts.size());
    }
    noticeMissingArt(report, QString::fromStdString(map->filename()));
}

void MainWindow::noticeMissingArt(const resource::MapCompletenessReport& report, const QString& mapName) {
    // Said once a session for each map: the art it uses that this game lacks shows as nothing (or, on plain
    // Fallout 2, as red UNUSED ART boxes where the Restoration Project restored it).
    if (report.missingTiles.empty() && report.missingObjectArt.empty()) {
        return;
    }
    if (!report.tilesLstMounted) {
        return; // no game read at all: the data paths are the trouble, and the Log's Map tab says so
    }
    if (mapName.isEmpty() || _missingArtNoticed.contains(mapName)) {
        return;
    }
    _missingArtNoticed.insert(mapName);
    QString text = QString("%1 uses art this game doesn't have: %2 floor or roof tile(s) and %3 kind(s) of object "
                           "art. They don't draw.")
                       .arg(mapName)
                       .arg(report.missingTiles.size())
                       .arg(report.missingObjectArt.size());
    if (!resource::restorationProjectMounted(report.mounts)) {
        text += "\n\nThe map was probably made with the Restoration Project Unofficial, which isn't installed in "
                "the game M.U.C.K. reads. Without it, its tiles and pieces are missing, and some of Fallout 2's own "
                "art shows as red UNUSED ART boxes. Install it into your Fallout 2 folder to see the map as it was "
                "made: https://github.com/BGforgeNet/Fallout2_Restoration_Project";
    }
    text += "\n\nThe Log panel's Map tab (View > Log) lists every missing piece.";
    auto* box = new QMessageBox(QMessageBox::Warning, "Art this game doesn't have", text, QMessageBox::Ok, this);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setTextInteractionFlags(Qt::TextBrowserInteraction);
    box->setObjectName("missingArtNotice");
    box->setWindowModality(Qt::NonModal); // the map is there to look at (and edit) behind it
    box->show();
}

void MainWindow::setupDockWidgets() {
    auto createDock = [this](const QString& title, const char* objectName, QWidget* panel, Qt::DockWidgetArea area, QSizePolicy::Policy verticalPolicy, int minHeight) {
        QDockWidget* dock = new QDockWidget(title, this);
        dock->setObjectName(objectName);
        dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea | Qt::BottomDockWidgetArea);
        dock->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetFloatable);
        panel->setSizePolicy(QSizePolicy(QSizePolicy::Preferred, verticalPolicy));
        dock->setWidget(panel);
        addDockWidget(area, dock);
        dock->setMinimumSize(ui::constants::dock::MIN_WIDTH, minHeight);
        dock->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        return dock;
    };

    _mapInfoPanel = new MapInfoPanel(*_resourcesShared, _settings);
    _mapInfoPanel->setProjectWorkspace(
        _activeProject ? _activeProject->workspace().rootPath() : std::filesystem::path{},
        _activeProject && _activeProject->isFissionMod());
    _mapInfoDock = createDock("Map Information", "MapInfoDock", _mapInfoPanel, Qt::RightDockWidgetArea, QSizePolicy::Preferred, ui::constants::dock::MIN_HEIGHT_SMALL);

    _selectionPanel = new SelectionPanel(*_resourcesShared);
    _selectionDock = createDock("Selection", "SelectionDock", _selectionPanel, Qt::RightDockWidgetArea, QSizePolicy::Preferred, ui::constants::dock::MIN_HEIGHT_SMALL);

    _scriptsPanel = new ScriptsPanel(*_resourcesShared);
    _scriptsDock = createDock("Scripts", "ScriptsDock", _scriptsPanel, Qt::RightDockWidgetArea, QSizePolicy::Preferred, ui::constants::dock::MIN_HEIGHT_SMALL);

    _tilePalettePanel = new TilePalettePanel(*_resourcesShared);
    _tilePaletteDock = createDock("Tile Palette", "TilePaletteDock", _tilePalettePanel, Qt::LeftDockWidgetArea, QSizePolicy::Expanding, ui::constants::dock::MIN_HEIGHT_LARGE);

    _objectPalettePanel = new ObjectPalettePanel(*_resourcesShared);
    _objectPalettePanel->setProjectContext(
        _activeProject ? _activeProject->workspace().rootPath() : std::filesystem::path{},
        _activeProject && _activeProject->isFissionMod()
            ? QString::fromStdString(_activeProject->descriptor().internalName) : QString());
    _objectPalettePanel->setExternalResourceSourceManager(_externalResourceSources.get());
    _objectPaletteDock = createDock("Object Palette", "ObjectPaletteDock", _objectPalettePanel, Qt::LeftDockWidgetArea, QSizePolicy::Expanding, ui::constants::dock::MIN_HEIGHT_LARGE);

    _fileBrowserPanel = new FileBrowserPanel(_resourcesShared, _settings);
    _fileBrowserPanel->setProjectContext(
        _activeProject ? _activeProject->workspace().rootPath() : std::filesystem::path{},
        _activeProject ? _activeProject->descriptor().dependencies : std::vector<std::string>{},
        _activeProject && _activeProject->isFissionMod(),
        baseGameDataPathsForCurrentContext());
    _fileBrowserPanel->setExternalResourceSourceManager(_externalResourceSources.get());
    _fileBrowserDock = createDock("Virtual File System Browser", "FileBrowserDock", _fileBrowserPanel, Qt::LeftDockWidgetArea, QSizePolicy::Expanding, ui::constants::dock::MIN_HEIGHT_LARGE);
    // The VFB is tabified with the palettes. Do not let its wide filter controls impose
    // their size hint on the entire shared dock group.
    _fileBrowserPanel->setMinimumWidth(0);
    _fileBrowserPanel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
    _fileBrowserDock->setMinimumWidth(190);
    connectFileBrowserSignals();
    connectPanelSignals();

#ifdef GECK_SCRIPTING_ENABLED
    // Script console (Luau): a separate bottom dock, hidden until opened from the View menu. It is
    // not one of the managed palette docks, so it stays out of the layout-persistence machinery.
    _scriptConsole = new ScriptConsoleWidget();
    _scriptConsoleDock = createDock("Script Console", "ScriptConsoleDock", _scriptConsole, Qt::BottomDockWidgetArea, QSizePolicy::Expanding, ui::constants::dock::MIN_HEIGHT_SMALL);
    _scriptConsoleDock->hide();
    wireScriptConsole();
#endif

    // Log & diagnostics: like the script console, a bottom dock outside the managed layout
    // persistence. Two tabs: the raw record stream and the per-map completeness summary.
    _logPanel = new LogPanel();
    _completenessView = new CompletenessView();
    connect(_completenessView, &CompletenessView::refreshRequested, this, &MainWindow::refreshCompleteness);
    auto* logTabs = new QTabWidget();
    logTabs->setDocumentMode(true);
    logTabs->addTab(_logPanel, tr("Log"));
    logTabs->addTab(_completenessView, tr("Map"));
    _logDock = createDock("Log", "LogDock", logTabs, Qt::BottomDockWidgetArea, QSizePolicy::Expanding, ui::constants::dock::MIN_HEIGHT_SMALL);
    _logDock->hide();

    if (_viewMenu) {
        _viewMenu->addSeparator();
#ifdef GECK_SCRIPTING_ENABLED
        QAction* consoleAction = _scriptConsoleDock->toggleViewAction();
        consoleAction->setText(tr("Script &Console"));
        _viewMenu->addAction(consoleAction);
#endif
        QAction* logAction = _logDock->toggleViewAction();
        logAction->setText(tr("&Log"));
        _viewMenu->addAction(logAction);
    }

    // MainWindow signals → current editor widget (connected once; both sender
    // and receiver are MainWindow, so these survive for the lifetime of the window)
    connect(this, &MainWindow::showObjectsToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowObjects(enabled);
    });
    connect(this, &MainWindow::showCrittersToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowCritters(enabled);
    });
    connect(this, &MainWindow::showWallsToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowWalls(enabled);
    });
    connect(this, &MainWindow::showRoofsToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowRoof(enabled);
    });
    connect(this, &MainWindow::showScrollBlockersToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowScrollBlk(enabled);
    });
    connect(this, &MainWindow::showWallBlockersToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowWallBlockers(enabled);
    });
    connect(this, &MainWindow::showHexGridToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowHexGrid(enabled);
    });
    connect(this, &MainWindow::showLightOverlaysToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowLightOverlays(enabled);
    });
    connect(this, &MainWindow::showExitGridsToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowExitGrids(enabled);
    });
    connect(this, &MainWindow::showSpatialScriptsToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowSpatialScripts(enabled);
    });
    connect(this, &MainWindow::showUnreachableToggled, this, [this](bool enabled) {
        if (_currentEditorWidget)
            _currentEditorWidget->setShowUnreachableAreas(enabled);
    });
    connect(this, &MainWindow::showMapEdgesToggled, this, [this](bool enabled) {
        if (_currentEditorWidget) {
            _currentEditorWidget->setShowMapEdges(enabled);
            // Hiding the overlay drops the edge-zone selection, so re-sync the panel's button state.
            refreshMapEdgesPanel();
        }
    });
    connect(this, &MainWindow::elevationChanged, this, [this](int elevation) {
        if (_currentEditorWidget) {
            _currentEditorWidget->changeElevation(elevation);
            refreshMapEdgesPanel(); // edge zones/clip are per-elevation, so re-sync the panel
        }
    });
    connect(this, &MainWindow::rotateObjectRequested, this, [this]() {
        if (_currentEditorWidget)
            _currentEditorWidget->rotateSelectedObject();
    });
    connect(this, &MainWindow::toggleScrollBlockerRectangleMode, this, [this]() {
        if (_currentEditorWidget)
            _currentEditorWidget->toggleScrollBlockerRectangleMode();
    });

    applyDefaultPanelDockLayout();

    // Give the shared dock tabs some breathing room. Restrict this to tab bars whose
    // labels belong to managed docks so embedded tabs (for example palette categories)
    // keep their own compact styling.
    for (QTabBar* tabBar : findChildren<QTabBar*>()) {
        bool isDockTabBar = false;
        for (QDockWidget* dock : managedDocks()) {
            if (!dock) {
                continue;
            }
            for (int i = 0; i < tabBar->count(); ++i) {
                if (tabBar->tabText(i) == dock->windowTitle()) {
                    isDockTabBar = true;
                    break;
                }
            }
            if (isDockTabBar) {
                break;
            }
        }
        if (isDockTabBar) {
            tabBar->setStyleSheet(QStringLiteral(
                "QTabBar::tab { margin: 7px 0px; padding: 5px 12px; }"));
        }
    }

    // Let Qt handle initial dock sizing; explicit resizeDocks() calls would interfere with user resizes
    spdlog::debug("Dock widget setup completed with flexible sizing and state monitoring");

    // Qt already renders dock widgets above the central SFML widget, avoiding redraw issues
    spdlog::debug("Dock widgets configured with proper z-order and panel features");
}

void MainWindow::mountExternalResourceSource(const QString& sourcePath) {
    if (sourcePath.isEmpty()) {
        return;
    }
    if (!_activeProject) {
        QtDialogs::showWarning(this, tr("No Active Project"),
            tr("Open or create a project before mounting external reference resources."));
        return;
    }
    if (!_externalResourceSources) {
        _externalResourceSources = std::make_shared<resource::ExternalResourceSourceManager>();
    }

    const std::filesystem::path selectedPath(sourcePath.toStdU16String());
    std::string error;
    const auto mounted = _externalResourceSources->mount(
        selectedPath, project::generateProjectId(), std::string{}, &error);
    if (!mounted) {
        QtDialogs::showWarning(this, tr("External Resources Not Mounted"),
            tr("MUCK could not mount this folder or DAT archive as an independent reference source:\n%1\n\n%2")
                .arg(sourcePath, QString::fromStdString(error)));
        return;
    }

    const auto samePath = [&mounted](const project::ExternalResourceSourceDefinition& definition) {
        std::error_code ec;
        const auto left = std::filesystem::weakly_canonical(definition.path, ec);
        ec.clear();
        const auto right = std::filesystem::weakly_canonical(mounted->selectedPath, ec);
        return !ec && left == right;
    };
    const bool alreadyPersisted = std::any_of(
        _externalResourceSourceDefinitions.begin(), _externalResourceSourceDefinitions.end(), samePath);
    if (!alreadyPersisted) {
        auto updatedDefinitions = _externalResourceSourceDefinitions;
        updatedDefinitions.push_back({ mounted->id, mounted->name, mounted->selectedPath });
        if (!project::ExternalResourceSourceStore::save(*_activeProject, updatedDefinitions, &error)) {
            (void)_externalResourceSources->unmount(mounted->id);
            QtDialogs::showWarning(this, tr("Could Not Save Reference Source"),
                tr("The source was mounted temporarily, but MUCK could not save its reference in the project.\n\n%1")
                    .arg(QString::fromStdString(error)));
            return;
        }
        _externalResourceSourceDefinitions = std::move(updatedDefinitions);
    }

    if (_objectPalettePanel) {
        _objectPalettePanel->refreshObjects();
    }
    if (_fileBrowserPanel) {
        _fileBrowserPanel->refreshFileList();
    }
    showStatusMessage(tr("Mounted %1 as an independent reference source. It does not change the active game's load order.")
        .arg(QString::fromStdString(mounted->name)));
}

void MainWindow::unmountExternalResourceSource(const QString& sourceId) {
    if (sourceId.isEmpty() || !_activeProject || !_externalResourceSources) {
        return;
    }

    const auto source = _externalResourceSources->find(sourceId.toStdString());
    if (!source) {
        return;
    }

    auto updatedDefinitions = _externalResourceSourceDefinitions;
    updatedDefinitions.erase(std::remove_if(updatedDefinitions.begin(), updatedDefinitions.end(),
        [&sourceId](const project::ExternalResourceSourceDefinition& definition) {
            return definition.id == sourceId.toStdString();
        }), updatedDefinitions.end());

    std::string error;
    if (!project::ExternalResourceSourceStore::save(*_activeProject, updatedDefinitions, &error)) {
        QtDialogs::showWarning(this, tr("Could Not Unmount Reference Source"),
            tr("MUCK could not update the project's reference-source list. The source remains mounted.\n\n%1")
                .arg(QString::fromStdString(error)));
        return;
    }

    // ObjectInfo keeps pointers into each source's ResourceRepository. Detach and clear
    // the palette before releasing that GameResources instance, then reconnect it to the
    // same manager after the source has been removed.
    if (_objectPalettePanel) {
        _objectPalettePanel->setExternalResourceSourceManager(nullptr);
    }
    if (_fileBrowserPanel) {
        _fileBrowserPanel->setExternalResourceSourceManager(nullptr);
    }
    if (!_externalResourceSources->unmount(sourceId.toStdString())) {
        // The persisted list is already updated; this should only occur if the manager was
        // changed re-entrantly. Reload the manager from the committed project metadata.
        restoreExternalResourceSourcesForActiveProject();
        if (_objectPalettePanel) {
            _objectPalettePanel->setExternalResourceSourceManager(_externalResourceSources.get());
        }
        if (_fileBrowserPanel) {
            _fileBrowserPanel->setExternalResourceSourceManager(_externalResourceSources.get());
            _fileBrowserPanel->refreshFileList();
        }
        return;
    }

    _externalResourceSourceDefinitions = std::move(updatedDefinitions);
    if (_objectPalettePanel) {
        _objectPalettePanel->setExternalResourceSourceManager(_externalResourceSources.get());
    }
    if (_fileBrowserPanel) {
        _fileBrowserPanel->setExternalResourceSourceManager(_externalResourceSources.get());
        _fileBrowserPanel->refreshFileList();
    }
    showStatusMessage(tr("Unmounted reference source %1.").arg(QString::fromStdString(source->name)));
}

void MainWindow::restoreExternalResourceSourcesForActiveProject() {
    // Detach existing panels before releasing the GameResources instances they reference.
    if (_objectPalettePanel) {
        _objectPalettePanel->setExternalResourceSourceManager(nullptr);
    }
    if (_fileBrowserPanel) {
        _fileBrowserPanel->setExternalResourceSourceManager(nullptr);
    }
    if (!_externalResourceSources) {
        _externalResourceSources = std::make_shared<resource::ExternalResourceSourceManager>();
    }
    _externalResourceSources->clear();
    _externalResourceSourceDefinitions.clear();

    if (!_activeProject) {
        return;
    }

    std::string error;
    const auto definitions = project::ExternalResourceSourceStore::load(*_activeProject, &error);
    if (!definitions) {
        spdlog::warn("MainWindow: could not load project external reference sources: {}", error);
        QtDialogs::showWarning(this, tr("Reference Sources Not Restored"),
            tr("MUCK could not read this project's external reference-source list.\n\n%1")
                .arg(QString::fromStdString(error)));
        return;
    }

    _externalResourceSourceDefinitions = *definitions;
    for (const auto& definition : _externalResourceSourceDefinitions) {
        std::string mountError;
        const auto source = _externalResourceSources->mount(
            definition.path, definition.id, definition.name, &mountError);
        if (!source) {
            spdlog::warn("MainWindow: could not restore external reference source '{}' from '{}': {}",
                definition.name, definition.path.string(), mountError);
        }
    }
}

void MainWindow::connectFileBrowserSignals() {
    if (!_fileBrowserPanel) {
        return;
    }

    connect(_fileBrowserPanel, &FileBrowserPanel::statusMessageRequested,
        this, [this](const QString& location) { showStatusMessage(location); });
    connect(_fileBrowserPanel, &FileBrowserPanel::externalResourceMountRequested,
        this, [this](const QString& sourcePath) { mountExternalResourceSource(sourcePath); });
    connect(_fileBrowserPanel, &FileBrowserPanel::externalResourceUnmountRequested,
        this, [this](const QString& sourceId) { unmountExternalResourceSource(sourceId); });
    connect(_fileBrowserPanel, &FileBrowserPanel::projectResourceImported, this,
        [this](const QString& relativePath) {
            if (_resourcesShared) {
                _resourcesShared->repository().forget(relativePath.toStdString());
                if (relativePath.endsWith(QStringLiteral(".lst"), Qt::CaseInsensitive)
                    || relativePath.endsWith(QStringLiteral(".pro"), Qt::CaseInsensitive)) {
                    (void)_resourcesShared->rebuildFissionProtoRegistry();
                } else if (relativePath.endsWith(QStringLiteral(".msg"), Qt::CaseInsensitive)) {
                    (void)_resourcesShared->rebuildFissionMessageRegistry();
                } else if (relativePath.endsWith(QStringLiteral(".frm"), Qt::CaseInsensitive)
                    || relativePath.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) {
                    (void)_resourcesShared->rebuildFissionArtRegistry();
                }
            }
            if (_objectPalettePanel) {
                _objectPalettePanel->loadObjects();
            }
        });

    connect(_fileBrowserPanel, &FileBrowserPanel::fileDoubleClicked, this, [this](const QString& filePath) {
        if (filePath.endsWith(".map", Qt::CaseInsensitive)) {
            spdlog::debug("MainWindow: Opening map from file browser: {}", filePath.toStdString());
            handleMapLoadRequest(filePath.toStdString(), false);
        } else if (ExternalEditorLauncher::isTextFile(filePath)) {
            spdlog::debug("MainWindow: Opening text file from file browser: {}", filePath.toStdString());
            _externalEditorLauncher->openFile(filePath);
        } else {
            spdlog::debug("MainWindow: Unsupported file type double-clicked: {}", filePath.toStdString());
            QtDialogs::showInfo(this, "File Type Not Supported",
                QString("File type not supported for opening: %1\n\nYou can export the file using the right-click context menu.").arg(filePath));
        }
    });

#ifdef GECK_SCRIPTING_ENABLED
    // "Execute script" in the file browser loads the .luau source into the Script Console and
    // reveals it, ready to Run. (The console dock only exists in a scripting-enabled build.)
    connect(_fileBrowserPanel, &FileBrowserPanel::executeScriptRequested, this, [this](const QString& source) {
        if (!_scriptConsole || !_scriptConsoleDock) {
            return;
        }
        _scriptConsole->setSource(source);
        _scriptConsoleDock->show();
        _scriptConsoleDock->raise();
    });
#endif
}

void MainWindow::replaceDockPanelWidget(QDockWidget* dock, QWidget* panel, QSizePolicy::Policy verticalPolicy) {
    if (!dock || !panel) {
        return;
    }

    panel->setSizePolicy(QSizePolicy(QSizePolicy::Preferred, verticalPolicy));

    if (QWidget* oldWidget = dock->widget()) {
        oldWidget->hide();
        oldWidget->setParent(nullptr);
        // deleteLater, not delete: the old panel may still be on the call stack (FileBrowserPanel pumps
        // the event loop mid-chunk), and a synchronous delete would free an object that resumes.
        oldWidget->deleteLater();
    }

    dock->setWidget(panel);
}

void MainWindow::rebuildResourcePanels() {
    _mapInfoPanel = new MapInfoPanel(*_resourcesShared, _settings);
    _mapInfoPanel->setProjectWorkspace(
        _activeProject ? _activeProject->workspace().rootPath() : std::filesystem::path{},
        _activeProject && _activeProject->isFissionMod());
    replaceDockPanelWidget(_mapInfoDock, _mapInfoPanel, QSizePolicy::Preferred);

    _scriptsPanel = new ScriptsPanel(*_resourcesShared);
    replaceDockPanelWidget(_scriptsDock, _scriptsPanel, QSizePolicy::Preferred);

    _selectionPanel = new SelectionPanel(*_resourcesShared);
    replaceDockPanelWidget(_selectionDock, _selectionPanel, QSizePolicy::Preferred);

    _tilePalettePanel = new TilePalettePanel(*_resourcesShared);
    replaceDockPanelWidget(_tilePaletteDock, _tilePalettePanel, QSizePolicy::Expanding);

    _objectPalettePanel = new ObjectPalettePanel(*_resourcesShared);
    _objectPalettePanel->setProjectContext(
        _activeProject ? _activeProject->workspace().rootPath() : std::filesystem::path{},
        _activeProject && _activeProject->isFissionMod()
            ? QString::fromStdString(_activeProject->descriptor().internalName) : QString());
    _objectPalettePanel->setExternalResourceSourceManager(_externalResourceSources.get());
    replaceDockPanelWidget(_objectPaletteDock, _objectPalettePanel, QSizePolicy::Expanding);

    _fileBrowserPanel = new FileBrowserPanel(_resourcesShared, _settings);
    _fileBrowserPanel->setProjectContext(
        _activeProject ? _activeProject->workspace().rootPath() : std::filesystem::path{},
        _activeProject ? _activeProject->descriptor().dependencies : std::vector<std::string>{},
        _activeProject && _activeProject->isFissionMod(),
        baseGameDataPathsForCurrentContext());
    _fileBrowserPanel->setExternalResourceSourceManager(_externalResourceSources.get());
    replaceDockPanelWidget(_fileBrowserDock, _fileBrowserPanel, QSizePolicy::Expanding);
    connectFileBrowserSignals();
    connectPanelSignals();

    // Re-wire per-widget connections since the old panels were destroyed
    if (_currentEditorWidget) {
        connectToEditorWidget();
    }
}

void MainWindow::offerToReadWorkingCopy(const std::filesystem::path& root) {
    if (!_settings || _settings->isBrowsingAnotherGame() || _activeProject) {
        return; // project target resources are isolated from the global Mod Tools working copy
    }
    const std::vector<std::filesystem::path> paths = ModToolsRunner::workingCopyDataPaths(root);
    if (paths.empty() || paths == _settings->getDataPaths()) {
        return;
    }

    QMessageBox ask(this);
    ask.setIcon(QMessageBox::Question);
    ask.setWindowTitle("Working Copy of Fallout 2");
    ask.setText("The working copy is made. M.U.C.K. can read Fallout 2 from it from now on, the way your mod's game "
                "has it: with the Restoration Project if it is installed, and what Apply New Art deploys on top.");
    ask.setInformativeText(QString("Its data paths replace the %1 in File > Preferences > General. Switching now "
                                   "reloads the game data: the map is closed (you're asked to save any changes) and "
                                   "opened again.")
                               .arg(_settings->getDataPaths().size() == 1 ? "one" : "ones"));
    auto* now = ask.addButton("Switch Now", QMessageBox::AcceptRole);
    auto* later = ask.addButton("At Next Start", QMessageBox::ActionRole);
    ask.addButton("Keep My Data Paths", QMessageBox::RejectRole);
    ask.setDefaultButton(now);
    ask.exec();
    if (ask.clickedButton() != now && ask.clickedButton() != later) {
        return;
    }

    _settings->setDataPaths(paths);
    _settings->save();
    spdlog::info("Data paths set to the mod tools' working copy ({} paths)", paths.size());
    if (ask.clickedButton() == later) {
        return;
    }

    std::string reopen;
    if (hasActiveMap()) {
        const std::filesystem::path path = _currentEditorWidget->getMap()->path();
        std::error_code ec;
        if (path.is_absolute() && std::filesystem::exists(path, ec)) {
            reopen = QString::fromStdU16String(path.u16string()).toStdString(); // UTF-8, as File > Open passes it
        }
    }
    rebuildGameResourcesFromSettings();
    if (!reopen.empty() && !hasActiveMap()) {
        handleMapLoadRequest(reopen, true);
    }
}

void MainWindow::rebuildGameResourcesFromSettings() {
    // Rebuilding resources closes the current map, so honour the same unsaved-changes prompt as
    // New/Open/Quit. Cancelling keeps the map; the data-path change waits for the next rebuild.
    if (hasActiveMap() && !maybeSaveChanges()) {
        return;
    }

    auto dataPaths = baseGameDataPathsForCurrentContext();
    // Bundled MUCK art remains the lowest-priority fallback in both standalone and project sessions.
    util::ensureFallbackDataPath(dataPaths, Application::getResourcesPath());
    // Global Mod Tools deployments belong only to the standalone Preferences environment.
    // A project must never inherit a different target's deployed mod or working-copy overlay.
    if (!_activeProject) {
        dataPaths = ModToolsRunner::withToolsData(std::move(dataPaths),
            ModToolsRunner::resolveRoot(_settings->getModToolsRoot()), _settings->isBrowsingAnotherGame());
    }

    if (hasActiveMap()) {
        closeCurrentMap();
    }

    auto newResources = std::make_shared<resource::GameResources>();
    auto loadingWidget = std::make_unique<LoadingWidget>(this);
    loadingWidget->setWindowTitle("Reloading Game Data");

    const auto projectPaths = activeProjectResourcePaths();
    const bool requireEssentialLists = _activeProject.has_value() || util::providesGameData(dataPaths);
    auto loader = std::make_unique<DataPathLoader>(newResources, dataPaths, projectPaths, requireEssentialLists);
    DataPathLoader* loaderPtr = loader.get();
    loadingWidget->addLoader(std::move(loader));
    loadingWidget->exec();

    const bool loaderHadErrors = loaderPtr && loaderPtr->hasError();
    const std::string loaderErrorMessage = loaderPtr ? loaderPtr->errorMessage() : std::string();

    _resourcesShared = std::move(newResources);
    // ScriptSourceService outlives individual resource reloads. Keep its catalogue lookup pointed
    // at the active target/dependency/project resource stack rather than the startup instance.
    if (_scriptSourceService) {
        _scriptSourceService->setResources(*_resourcesShared);
        _scriptSourceService->setProject(
            _activeProject && _activeProject->isFissionMod() ? &*_activeProject : nullptr);
    }
    // The world map holds art and city.txt from the old resources; drop it so the next Show rebuilds
    // it against the new mounts (and so nothing keeps the retired GameResources alive).
    if (_worldMapWidget != nullptr) {
        if (_worldMapAction != nullptr) {
            _worldMapAction->setChecked(false);
        }
        _centralStack->removeWidget(_worldMapWidget);
        _worldMapWidget->deleteLater();
        _worldMapWidget = nullptr;
        _pageBeforeWorldMap = nullptr;
    }
    rebuildResourcePanels();
    startThumbnailPrewarm(); // new mounts can mean new maps and new source identities
    refreshFileBrowser();
    showFileBrowserPanel();
    updatePanelMenuActions();

    if (loaderHadErrors) {
        QtDialogs::showWarning(this, "Game Data Reloaded With Errors",
            QString::fromStdString(loaderErrorMessage.empty() ? "Some data paths failed to load." : loaderErrorMessage));
    }
}

void MainWindow::setupStatusBar() {
    _statusBar = statusBar();

    // Create main status label for messages
    _statusLabel = new QLabel("Ready");
    _statusLabel->setMinimumWidth(ui::constants::sizes::WIDTH_STATUS_LABEL);
    _statusBar->addWidget(_statusLabel, 1); // Stretch to take available space

    // Permanent contextual key-hint. A permanent widget so transient _statusLabel messages
    // (showStatusMessage) don't clobber it; EditorWidget::hintChanged drives its text.
    _hintLabel = new QLabel();
    _statusBar->addPermanentWidget(_hintLabel);

    // Create hex index label
    _hexIndexLabel = new QLabel("Hex: N/A");
    _hexIndexLabel->setMinimumWidth(ui::constants::sizes::WIDTH_HEX_LABEL);
    _statusBar->addPermanentWidget(_hexIndexLabel);
}

void MainWindow::updateHexIndexDisplay(int hexIndex) {
    if (hexIndex >= 0) {
        _hexIndexLabel->setText(QString("Hex: %1").arg(hexIndex));
    } else {
        _hexIndexLabel->setText("Hex: N/A");
    }
}

void MainWindow::updateModeDisplay(const QString& modeText, const QString& iconPath) {
    // Update action text and icon for special modes like tile painting
    if (_selectionModeAction) {
        _selectionModeAction->setText(modeText);
        _selectionModeAction->setIcon(themedIcon(iconPath));
    }
    updateUndoRedoActions();
}

void MainWindow::startGameLoop() {
    if (!_isRunning) {
        _isRunning = true;
        _gameLoopTimer->start(16); // ~60 FPS
        spdlog::debug("Qt6 game loop started");
    }
}

void MainWindow::stopGameLoop() {
    if (_isRunning) {
        _isRunning = false;
        _gameLoopTimer->stop();
        spdlog::debug("Qt6 game loop stopped");
    }
}

void MainWindow::updateAndRender() {
    if (_currentEditorWidget && _isRunning) {
        // Update and render current editor widget
        SFMLWidget* sfmlWidget = _currentEditorWidget->getSFMLWidget();
        if (sfmlWidget) {
            sfmlWidget->updateAndRender();
        }
    }
}

void MainWindow::updateWindowTitle() {
    QString base = QStringLiteral("%1 - Fallout 2 Map Editor").arg(geck::version::displayName);
    if (_activeProject) {
        base = QStringLiteral("%1 - %2").arg(QString::fromStdString(_activeProject->descriptor().displayName), base);
    }
    const Map* map = _currentEditorWidget ? _currentEditorWidget->getMap() : nullptr;
    if (map && !map->filename().empty()) {
        // Use a literal "*" so the modified marker is visible on every platform (Qt's "[*]" +
        // setWindowModified shows nothing in the title text on macOS — only a close-button dot).
        const QString modifiedMark = _mapModified ? QStringLiteral("*") : QString();
        setWindowTitle(QStringLiteral("%1%2 - %3").arg(QString::fromStdString(map->filename()), modifiedMark, base));
    } else {
        setWindowTitle(base);
    }
    setWindowModified(_mapModified); // also drive the native indicator (e.g. macOS close-button dot)
}

void MainWindow::setMapModified(bool modified) {
    if (_mapModified == modified) {
        return;
    }
    _mapModified = modified;
    updateWindowTitle(); // refresh the "*" in the title (and the native marker)
}

std::vector<std::filesystem::path> MainWindow::baseGameDataPathsForCurrentContext() const
{
    if (_activeProject) {
        return _activeProjectTargetDataPaths;
    }
    return _settings ? _settings->getDataPaths() : std::vector<std::filesystem::path>{};
}

bool MainWindow::ensureProjectTargetInstallation(
    project::Project& candidate,
    std::vector<std::filesystem::path>& dataPaths)
{
    const project::TargetProfile& profile = candidate.targetProfile();
    std::string loadError;
    auto existing = project::TargetInstallationStore::load(candidate.workspace(), &loadError);

    if (existing && existing->game == profile.baseGame) {
        const auto report = resource::validateTargetInstallation(existing->rootPath, profile);
        if (report.valid) {
            existing->rootPath = report.rootPath;
            dataPaths = report.dataPaths;
            return true;
        }
        spdlog::warn("Project '{}' target installation needs attention: {}",
            candidate.descriptor().displayName, report.error);
    } else if (existing) {
        loadError = "The saved base-game identity does not match the project's selected target profile";
    }

    TargetInstallationDialog dialog(candidate.descriptor().target, existing, this);
    if (dialog.exec() != QDialog::Accepted) {
        return false;
    }
    auto selected = dialog.takeInstallation();
    if (!selected || selected->game != profile.baseGame) {
        QtDialogs::showError(this, tr("Invalid Project Target"),
            tr("The selected installation identity does not match this project's target profile."));
        return false;
    }

    const auto report = resource::validateTargetInstallation(selected->rootPath, profile);
    if (!report.valid) {
        QtDialogs::showError(this, tr("Invalid Target Installation"), QString::fromStdString(report.error));
        return false;
    }
    selected->rootPath = report.rootPath;
    std::string saveError;
    if (!project::TargetInstallationStore::save(candidate.workspace(), *selected, &saveError)) {
        QtDialogs::showError(this, tr("Could Not Save Target Installation"), QString::fromStdString(saveError));
        return false;
    }
    dataPaths = report.dataPaths;
    return true;
}

std::vector<std::filesystem::path> MainWindow::activeProjectResourcePaths() const {
    std::vector<std::filesystem::path> paths;
    if (!_activeProject) {
        return paths;
    }
    // Mount the workspace root once. Mounting art/, data/, MAPS/, etc. separately strips
    // those directory names from VFS paths (maps/foo.map becomes foo.map), creating
    // duplicate identities and breaking project-relative load/save resolution.
    paths.push_back(_activeProject->workspace().rootPath());
    return paths;
}

bool MainWindow::prepareForProjectSwitch() {
    if (hasActiveMap() && !maybeSaveChanges()) {
        return false;
    }
    if (hasActiveMap()) {
        closeCurrentMap();
    }
    return true;
}

void MainWindow::updateMapActions() {
    const bool enabled = hasActiveMap() && _currentEditorWidget->getMap() != nullptr;
    if (_saveMapAction) {
        _saveMapAction->setEnabled(enabled);
    }
    if (_saveMapAsAction) {
        _saveMapAsAction->setEnabled(enabled);
    }
    if (_closeMapAction) {
        _closeMapAction->setEnabled(enabled);
    }
}

std::filesystem::path MainWindow::writableMapsDir() const {
    if (!_activeProject && !_settings) {
        return {};
    }
    std::filesystem::path mapsDir;
    if (_activeProject) {
        const char* mapsDirectory = _activeProject->isFissionMod() ? "MAPS" : "maps";
        mapsDir = _activeProject->workspace().rootPath() / mapsDirectory;
    } else {
        const auto root = _settings->resolveWritableDataPath();
        if (!root) {
            return {}; // no writable Data Path -> the save dialog falls back to its last-used directory
        }
        mapsDir = *root / "maps";
    }
    std::error_code ec;
    std::filesystem::create_directories(mapsDir, ec); // so the save dialog can default into it
    if (!std::filesystem::is_directory(mapsDir, ec)) {
        return {}; // couldn't create/use maps/ (permissions, or it's a file) -> fall back to last-used dir
    }
    return mapsDir;
}

void MainWindow::handleMapSaved() {
    if (_mapInfoPanel) {
        _mapInfoPanel->persistMapNames(); // flush any edited Map name / Lookup name alongside the .map
        _mapInfoPanel->persistMapVars();  // flush any edited global variable values to the map's .gam
    }
    _mapModified = false;
    updateWindowTitle(); // clear the "[*]" and reflect any Save As rename
}

bool MainWindow::maybeSaveChanges() {
    if (!_mapModified || !_currentEditorWidget || !_currentEditorWidget->getMap()) {
        return true; // nothing unsaved to lose
    }
    const QString name = QString::fromStdString(_currentEditorWidget->getMap()->filename());
    const QMessageBox::StandardButton choice = QMessageBox::warning(this, tr("Unsaved Changes"),
        tr("\"%1\" has unsaved changes.\n\nSave them before continuing?").arg(name),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);

    if (choice == QMessageBox::Save) {
        if (_currentEditorWidget->saveMap(writableMapsDir())) {
            handleMapSaved();
            return true;
        }
        return false; // save cancelled or failed — abort rather than discard
    }
    return choice == QMessageBox::Discard; // Discard proceeds; Cancel (or closed) aborts
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!maybeSaveChanges()) {
        event->ignore(); // user cancelled the quit to keep their unsaved map
        return;
    }
    // Persist the layout on a normal quit; the destructor runs too late/unreliably (skipped entirely
    // when the process is killed). saveDockWidgetState() no-ops when no map is open (welcome screen).
    saveDockWidgetState();
    _suppressDockStateSave = true; // teardown: closing docks must not rewrite the saved layout
    stopGameLoop();
    event->accept();
}

void MainWindow::raiseObjectPalette() {
    if (_objectPaletteDock) {
        _objectPaletteDock->show();
        _objectPaletteDock->raise();
    }
}

void MainWindow::raiseTilePalette() {
    if (_tilePaletteDock) {
        _tilePaletteDock->show();
        _tilePaletteDock->raise();
    }
}

void MainWindow::keyPressEvent(QKeyEvent* event) {
    // Viewport shortcuts (the "P" eyedropper, ...) are handled by InputHandler on the forwarded SFML
    // key stream: a focused child consumes key events before this override. This only forwards.
    if (_currentEditorWidget) {
        SFMLWidget* sfmlWidget = _currentEditorWidget->getSFMLWidget();
        if (sfmlWidget) {
            sfmlWidget->updateModifierState(event->modifiers());
            sf::Event sfmlEvent{ sf::Event::KeyPressed{ sf::Keyboard::Key::Unknown } };
            convertQtEventToSFML(event, sfmlEvent, true);
            sfmlWidget->handleSFMLEvent(sfmlEvent);
        }
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::keyReleaseEvent(QKeyEvent* event) {
    if (_currentEditorWidget) {
        SFMLWidget* sfmlWidget = _currentEditorWidget->getSFMLWidget();
        if (sfmlWidget) {
            sfmlWidget->updateModifierState(event->modifiers());
            sf::Event sfmlEvent{ sf::Event::KeyReleased{ sf::Keyboard::Key::Unknown } };
            convertQtEventToSFML(event, sfmlEvent, false);
            sfmlWidget->handleSFMLEvent(sfmlEvent);
        }
    }
    QMainWindow::keyReleaseEvent(event);
}

void MainWindow::convertQtEventToSFML(QKeyEvent* qtEvent, sf::Event& sfmlEvent, bool pressed) {
    sf::Keyboard::Key key = sf::Keyboard::Key::Unknown;
    switch (qtEvent->key()) {
        case Qt::Key_Escape:
            key = sf::Keyboard::Key::Escape;
            break;
        case Qt::Key_Left:
            key = sf::Keyboard::Key::Left;
            break;
        case Qt::Key_Right:
            key = sf::Keyboard::Key::Right;
            break;
        case Qt::Key_Up:
            key = sf::Keyboard::Key::Up;
            break;
        case Qt::Key_Down:
            key = sf::Keyboard::Key::Down;
            break;
        case Qt::Key_N:
            key = sf::Keyboard::Key::N;
            break;
        case Qt::Key_O:
            key = sf::Keyboard::Key::O;
            break;
        case Qt::Key_S:
            key = sf::Keyboard::Key::S;
            break;
        case Qt::Key_Q:
            key = sf::Keyboard::Key::Q;
            break;
        case Qt::Key_R:
            key = sf::Keyboard::Key::R;
            break;
        case Qt::Key_M:
            key = sf::Keyboard::Key::M;
            break;
        case Qt::Key_B:
            key = sf::Keyboard::Key::B;
            break;
        default:
            key = sf::Keyboard::Key::Unknown;
            break;
    }

    if (pressed) {
        sf::Event::KeyPressed keyPressed{ key };
        keyPressed.alt = qtEvent->modifiers().testFlag(Qt::AltModifier);
        keyPressed.control = qtEvent->modifiers().testFlag(Qt::ControlModifier);
        keyPressed.shift = qtEvent->modifiers().testFlag(Qt::ShiftModifier);
        keyPressed.system = qtEvent->modifiers().testFlag(Qt::MetaModifier);
        sfmlEvent = keyPressed;
    } else {
        sfmlEvent = sf::Event::KeyReleased{ key };
    }
}

void MainWindow::connectPanelSignals() {
    // Panel signals to lambdas that resolve _currentEditorWidget at call time. Called from
    // setupDockWidgets() and rebuildResourcePanels(); panel recreation drops old connections.

    connectOtherGames();

    // SelectionPanel signals → MainWindow / current editor widget
    if (_selectionPanel) {
        connect(_selectionPanel, &SelectionPanel::objectFrmChanged,
            this, [this](std::shared_ptr<Object> object, uint32_t newFrmPid) {
                if (_currentEditorWidget)
                    _currentEditorWidget->onObjectFrmChanged(object, newFrmPid);
            });
        connect(_selectionPanel, &SelectionPanel::objectFrmPathChanged,
            this, [this](std::shared_ptr<Object> object, const std::string& newFrmPath) {
                if (_currentEditorWidget)
                    _currentEditorWidget->onObjectFrmPathChanged(object, newFrmPath);
            });
        connect(_selectionPanel, &SelectionPanel::statusMessage, this, &MainWindow::showStatusMessage);
        connect(_selectionPanel, &SelectionPanel::requestExitGridEditor,
            this, [this](std::shared_ptr<Object> object) {
                if (!_currentEditorWidget || !object || !object->hasMapObject())
                    return;
                auto* exitGridManager = _currentEditorWidget->getExitGridPlacementManager();
                if (exitGridManager) {
                    auto mapObjectPtr = object->getMapObjectPtr();
                    if (mapObjectPtr && mapObjectPtr->isExitGridMarker()) {
                        exitGridManager->editExitGridProperties(mapObjectPtr);
                    }
                }
            });
        connect(_selectionPanel, &SelectionPanel::requestInstanceEdit,
            this, [this](std::shared_ptr<Object> object, MapObjectInstanceState before, MapObjectInstanceState after, QString description) {
                if (!_currentEditorWidget || !object || !object->hasMapObject())
                    return;
                _currentEditorWidget->registerInstanceEdit(object->getMapObjectPtr(),
                    before, after, description.toStdString());
            });
        connect(_selectionPanel, &SelectionPanel::requestInventoryEdit,
            this, [this](std::shared_ptr<MapObject> container, std::vector<std::shared_ptr<MapObject>> before, std::vector<std::shared_ptr<MapObject>> after) {
                if (_currentEditorWidget && container)
                    _currentEditorWidget->registerInventoryEdit(container, std::move(before), std::move(after));
            });
        connect(_selectionPanel, &SelectionPanel::requestAttachScript,
            this, [this](std::shared_ptr<MapObject> object, int scriptType, uint32_t programIndex) {
                if (_currentEditorWidget && object)
                    _currentEditorWidget->attachScript(object, scriptType, programIndex);
            });
        connect(_selectionPanel, &SelectionPanel::requestDetachScript,
            this, [this](std::shared_ptr<MapObject> object) {
                if (_currentEditorWidget && object)
                    _currentEditorWidget->detachScript(object);
            });
        // "Edit Source..." on an object's attached script: same flow as the map-script one.
        connect(_selectionPanel, &SelectionPanel::requestEditScriptSource, this, [this](int programIndex) {
            if (_scriptSourceService)
                _scriptSourceService->editScriptSource(programIndex);
        });
        connect(_selectionPanel, &SelectionPanel::requestObjectHighlight,
            this, [this](std::shared_ptr<Object> object) {
                if (!_currentEditorWidget || !object)
                    return;
                auto* selectionManager = _currentEditorWidget->getSelectionManager();
                auto& selectionState = selectionManager->getMutableSelection();

                selection::SelectedItem item;
                item.type = selection::SelectionType::OBJECT;
                item.data = object;
                if (!selectionState.hasItem(item)) {
                    selectionState.addItem(item);
                }

                _currentEditorWidget->selectionChanged(selectionState, _currentEditorWidget->getCurrentElevation());
                if (_currentEditorWidget->getSFMLWidget()) {
                    _currentEditorWidget->getSFMLWidget()->update();
                    _currentEditorWidget->getSFMLWidget()->repaint();
                }
            });
    }

    // TilePalettePanel signals → current editor widget
    if (_objectPalettePanel) {
        // picking another piece while the spray runs sprays that one
        connect(_objectPalettePanel, &ObjectPalettePanel::objectSelected, this, [this](int objectIndex, ObjectCategory category) {
            const ObjectInfo* info = _objectPalettePanel->getObjectInfo(objectIndex, category);
            if (info) {
                const QString objectName = info->displayName.isEmpty() ? info->proFileName : info->displayName;
                const QString marker = info->projectOwned ? QStringLiteral("* ") : QString();
                const QString source = info->sourcePath.isEmpty() ? info->proFileName : info->sourcePath;
                showStatusMessage(QString("%1%2 | Source: %3").arg(marker, objectName, source));
            }
            if (!_currentEditorWidget || _currentEditorWidget->activeToolId() != SprayTool::ID) {
                return;
            }
            if (info && info->requiresProjectAdoption) {
                showStatusMessage(tr("Drop this piece on the map once to adopt it into the project before spraying it."));
            } else if (info && info->pro && info->sourceGame.isEmpty()) {
                _currentEditorWidget->activateSprayTool(static_cast<uint32_t>(info->pro->header.PID));
            }
        });
    }
    if (_tilePalettePanel) {
        connect(_tilePalettePanel, &TilePalettePanel::tileSelected,
            this, [this](int tileIndex, bool isRoof) {
                if (!_currentEditorWidget)
                    return;
                if (tileIndex >= 0) {
                    // Picking a tile while the fill brush is active re-loads the brush in
                    // place instead of yanking the user back to click-painting.
                    if (_currentEditorWidget->activeToolId() == FillBrushTool::ID) {
                        _currentEditorWidget->activateFillBrush(tileIndex, isRoof);
                        return;
                    }
                    _currentEditorWidget->setTilePlacementMode(true, tileIndex, isRoof);
                    updateModeDisplay("Mode: Tile painting", ":/icons/actions/paint.svg");
                } else {
                    _currentEditorWidget->setTilePlacementMode(false);
                    updateModeDisplay("Mode: All", ":/icons/actions/select.svg");
                }
            });
        connect(_tilePalettePanel, &TilePalettePanel::placementModeChanged,
            this, [this]([[maybe_unused]] TilePalettePanel::PlacementMode mode) {
                if (!_currentEditorWidget)
                    return;
                _currentEditorWidget->setTilePlacementAreaFill(true);
                _currentEditorWidget->setTilePlacementReplaceMode(false);
                spdlog::debug("Set unified tile placement mode");
            });
        connect(_tilePalettePanel, &TilePalettePanel::replaceSelectedTiles,
            this, [this](int newTileIndex) {
                if (_currentEditorWidget)
                    _currentEditorWidget->replaceSelectedTiles(newTileIndex);
            });
    }

    // MapInfoPanel signals → current editor widget
    if (_mapInfoPanel) {
        connect(_mapInfoPanel, &MapInfoPanel::selectPlayerPositionRequested,
            this, [this]() {
                if (_currentEditorWidget)
                    _currentEditorWidget->enterPlayerPositionSelectionMode();
            });
        connect(_mapInfoPanel, &MapInfoPanel::centerViewOnPlayerPositionRequested,
            this, [this]() {
                if (_currentEditorWidget)
                    _currentEditorWidget->centerViewOnPlayerPosition();
            });
        connect(_mapInfoPanel, &MapInfoPanel::elevationAdded,
            this, [this](int elevation) {
                if (!_currentEditorWidget)
                    return;
                setMapModified(true);
                updateElevationMenu(_currentEditorWidget->getMap());
                if (_currentEditorWidget->getCurrentElevation() == elevation) {
                    _currentEditorWidget->loadTileSprites();
                    spdlog::debug("MainWindow: Reloaded sprites for newly added elevation {}", elevation);
                }
            });
        connect(_mapInfoPanel, &MapInfoPanel::elevationRemoved,
            this, [this](int elevation) {
                if (!_currentEditorWidget)
                    return;
                setMapModified(true);
                updateElevationMenu(_currentEditorWidget->getMap());
                if (_currentEditorWidget->getCurrentElevation() == elevation) {
                    auto* map = _currentEditorWidget->getMap();
                    if (map) {
                        uint32_t flags = map->getMapFile().header.flags;
                        if ((flags & 0x2) == 0)
                            elevationChanged(ELEVATION_1);
                        else if ((flags & 0x4) == 0)
                            elevationChanged(ELEVATION_2);
                        else if ((flags & 0x8) == 0)
                            elevationChanged(ELEVATION_3);
                    }
                    spdlog::debug("MainWindow: Switched away from removed elevation {}", elevation);
                }
            });
        connect(_mapInfoPanel, &MapInfoPanel::clearElevationRequested,
            this, [this](int elevation) {
                if (_currentEditorWidget)
                    _currentEditorWidget->clearElevationObjects(elevation);
            });
        connect(_mapInfoPanel, &MapInfoPanel::copyElevationRequested,
            this, [this](int from, int to) {
                if (_currentEditorWidget)
                    _currentEditorWidget->copyElevation(from, to);
            });
        connect(_mapInfoPanel, &MapInfoPanel::addSpatialScriptRequested,
            this, [this]() { openSpatialScriptDialog(std::nullopt); });

        // Map-edge (.edg) editing routed to the editor's EdgeEditService (undoable).
        connect(_mapInfoPanel, &MapInfoPanel::addEdgeZoneRequested, this, [this]() {
            if (!_currentEditorWidget) {
                return;
            }
            // Make the overlay visible so the new zone and its drag handles can be seen and shaped.
            if (_showMapEdgesAction && !_showMapEdgesAction->isChecked()) {
                _showMapEdgesAction->setChecked(true); // cascades to setShowMapEdges
            }
            _currentEditorWidget->addEdgeZone();
        });
        connect(_mapInfoPanel, &MapInfoPanel::deleteEdgeZoneRequested, this, [this]() {
            if (_currentEditorWidget) {
                _currentEditorWidget->deleteSelectedEdgeZone();
            }
        });
        connect(_mapInfoPanel, &MapInfoPanel::upgradeEdgeVersion2Requested, this, [this]() {
            if (_currentEditorWidget) {
                _currentEditorWidget->upgradeMapEdgeToVersion2();
            }
        });
        connect(_mapInfoPanel, &MapInfoPanel::edgeClipToggled, this, [this](int side) {
            if (_currentEditorWidget) {
                _currentEditorWidget->toggleEdgeClipSide(side);
            }
        });
        connect(_mapInfoPanel, &MapInfoPanel::resetEdgeSquareRequested, this, [this]() {
            if (_currentEditorWidget) {
                _currentEditorWidget->resetMapEdgeSquare();
            }
        });

        // Header edits write straight to the map with no undo command, so flag it modified here. They
        // also fire while populating from a fresh map, but the callers clear the flag right after.
        connect(_mapInfoPanel, &MapInfoPanel::playerPositionChanged, this, [this](int) { setMapModified(true); });
        connect(_mapInfoPanel, &MapInfoPanel::playerElevationChanged, this, [this](int) { setMapModified(true); });
        connect(_mapInfoPanel, &MapInfoPanel::playerOrientationChanged, this, [this](int) { setMapModified(true); });
        connect(_mapInfoPanel, &MapInfoPanel::mapScriptIdChanged, this, [this](int) { setMapModified(true); });
        connect(_mapInfoPanel, &MapInfoPanel::darknessChanged, this, [this](int) { setMapModified(true); });
        connect(_mapInfoPanel, &MapInfoPanel::timestampChanged, this, [this](int) { setMapModified(true); });
        // Editing a Map name / Lookup name marks the map modified; the value is written to the writable
        // copy when the map is saved (see the saveMap handlers, which call persistMapNames()).
        connect(_mapInfoPanel, &MapInfoPanel::mapNamesChanged, this, [this]() { setMapModified(true); });
        // Editing a global variable value edits the map's .gam (MAP_GLOBAL_VARS); flag the map modified
        // so persistMapVars() writes the .gam alongside the .map on save (see the saveMap handlers).
        connect(_mapInfoPanel, &MapInfoPanel::mapVariablesChanged, this, [this]() { setMapModified(true); });
        // "Edit Source..." next to the map-script row opens the header script's .ssl.
        connect(_mapInfoPanel, &MapInfoPanel::mapScriptSourceEditRequested, this, [this](int programIndex) {
            if (_scriptSourceService) {
                _scriptSourceService->editScriptSource(programIndex);
            }
        });
    }

    // ScriptsPanel signals → current editor widget. Double-clicking an object-owned script row jumps to
    // (selects + centers on) the owning object; ownerless rows report that there's no object to reveal.
    if (_scriptsPanel) {
        connect(_scriptsPanel, &ScriptsPanel::scriptObjectActivated,
            this, [this](int sid) {
                if (!_currentEditorWidget) {
                    return;
                }
                if (_currentEditorWidget->revealScriptObject(sid)) {
                    // The reveal may have switched elevation directly; re-sync the elevation menu.
                    updateElevationMenu(_currentEditorWidget->getMap());
                } else {
                    showStatusMessage("Script has no object on the map");
                }
            });

        // Selecting a spatial-script row drives the shared selection (highlights its marker on the map).
        connect(_scriptsPanel, &ScriptsPanel::spatialScriptSelected, this, [this](uint32_t sid) {
            if (_currentEditorWidget) {
                _currentEditorWidget->setSelectedSpatialScript(sid);
            }
        });
        // Edit / delete requested from the panel (context menu or double-click).
        connect(_scriptsPanel, &ScriptsPanel::spatialScriptEditRequested, this,
            [this](uint32_t sid) { openSpatialScriptDialog(sid); });
        connect(_scriptsPanel, &ScriptsPanel::spatialScriptDeleteRequested, this, [this](uint32_t sid) {
            if (_currentEditorWidget) {
                _currentEditorWidget->deleteSpatialScript(sid);
            }
        });
        // "Edit Script Source..." on any row: open the .ssl behind the row's program index.
        connect(_scriptsPanel, &ScriptsPanel::scriptSourceEditRequested, this, [this](int programIndex) {
            if (_scriptSourceService) {
                _scriptSourceService->editScriptSource(programIndex);
            }
        });
    }
}

void MainWindow::connectToEditorWidget() {
    if (!_currentEditorWidget) {
        return;
    }

    // Per-widget connections (sender is _currentEditorWidget) are auto-cleaned when
    // the old EditorWidget is destroyed.
    if (_selectionPanel) {
        _selectionPanel->setMap(_currentEditorWidget->getMap());
        connect(_currentEditorWidget, &EditorWidget::selectionChanged,
            _selectionPanel, &SelectionPanel::handleSelectionChanged);
    }

    // Keep "Fill Selection…" enabled in step with the selection (it needs a fillable layer).
    connect(_currentEditorWidget, &EditorWidget::selectionChanged, this,
        [this](const selection::SelectionState&, int) {
            updateFillSelectionAction();
            updateEraseSelectionActions();
        });
    updateFillSelectionAction();
    updateEraseSelectionActions();

    if (_tilePalettePanel) {
        _tilePalettePanel->setMap(_currentEditorWidget->getMap());
        _tilePalettePanel->setSelectionManager(_currentEditorWidget->getSelectionManager());
    }

    connect(_currentEditorWidget, &EditorWidget::statusMessageRequested, this, &MainWindow::showStatusMessage);
    connect(_currentEditorWidget, &EditorWidget::statusMessageClearRequested, this, &MainWindow::clearStatusMessage);
    _currentEditorWidget->setModToolsAvailable(modToolsConfigured());
    connect(_currentEditorWidget, &EditorWidget::modAssetActionRequested, this, &MainWindow::onModAssetAction);
    connect(_currentEditorWidget, &EditorWidget::critterPropertiesRequested, this,
        [this](const std::shared_ptr<Object>& critter) {
            if (_selectionPanel) {
                _selectionPanel->editCritterInstance(critter);
            }
        });
    connect(_currentEditorWidget, &EditorWidget::dialogueRequested, this, &MainWindow::showDialogueEditor);
    // Keep the checkable tool-mode toolbar actions in sync with the active mode
    // (entering any mode exits the others via EditorWidget::setMode).
    connect(_currentEditorWidget, &EditorWidget::editorModeChanged, this, [this](EditorMode mode) {
        syncToolModeActions(mode);
    });
    // Contextual key-hint: the editor emits hintChanged whenever the mode or selection
    // changes; show it on the permanent status-bar label (never clobbered by transient messages).
    connect(_currentEditorWidget, &EditorWidget::hintChanged, this, [this](const QString& hint) {
        if (_hintLabel) {
            _hintLabel->setText(hint);
        }
    });
    // The editor widget doesn't emit editorModeChanged on connect, so seed the
    // toolbar state from its current mode (e.g. after switching maps).
    syncToolModeActions(_currentEditorWidget->currentMode());
    // Likewise seed the hint once, since hintChanged isn't emitted on connect either.
    if (_hintLabel) {
        _hintLabel->setText(_currentEditorWidget->currentHintText());
    }
    connect(_currentEditorWidget, &EditorWidget::hexHoverChanged, this, &MainWindow::updateHexIndexDisplay);
    connect(_currentEditorWidget, &EditorWidget::mapLoadRequested, this, [this](const std::string& mapPath) {
        handleMapLoadRequest(mapPath, true);
    });

    // Spatial-script selection/editing sync (map <-> Scripts panel). The panel mirrors the map-side
    // selection; a map double-click opens the editor; add/edit/delete repopulate the panel.
    connect(_currentEditorWidget, &EditorWidget::spatialScriptSelectionChanged, this, [this](uint32_t sid) {
        if (_scriptsPanel) {
            _scriptsPanel->selectSpatialScriptRow(sid);
        }
    });
    connect(_currentEditorWidget, &EditorWidget::spatialScriptEditActivated, this,
        [this](uint32_t sid) { openSpatialScriptDialog(sid); });
    connect(_currentEditorWidget, &EditorWidget::mapScriptsChanged, this,
        [this]() { refreshScriptsPanel(); });
    connect(_currentEditorWidget, &EditorWidget::mapEdgeChanged, this,
        [this]() { refreshMapEdgesPanel(); });

    if (_mapInfoPanel) {
        connect(_currentEditorWidget, &EditorWidget::playerPositionSelected,
            this, [this](int hexPosition) {
                if (_mapInfoPanel && _currentEditorWidget) {
                    _mapInfoPanel->setPlayerPosition(hexPosition, _currentEditorWidget->getCurrentElevation());
                }
            });
    }

    applySelectionColorsToEditor();

    spdlog::debug("Connected EditorWidget instance signals");
}

void MainWindow::openSpatialScriptDialog(std::optional<uint32_t> editSid) {
    if (!_currentEditorWidget) {
        return;
    }

    // Editing needs the target script to still exist.
    std::optional<EditorWidget::SpatialScriptInfo> info;
    if (editSid.has_value()) {
        info = _currentEditorWidget->spatialScriptInfo(*editSid);
        if (!info) {
            showStatusMessage("Spatial script no longer exists");
            return;
        }
    }

    // One dialog at a time: re-focus an open one rather than stacking a second.
    if (_spatialScriptDialog) {
        _spatialScriptDialog->raise();
        _spatialScriptDialog->activateWindow();
        return;
    }

    // Non-modal (like the player-position pick) so the map stays clickable for "Pick on map".
    auto* dialog = new SpatialScriptDialog(ScriptSelectorDialog::buildEntries(*_resourcesShared), this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    _spatialScriptDialog = dialog;
    _editingSpatialSid = editSid.value_or(MapScript::NONE);

    if (info) {
        dialog->setWindowTitle("Edit Spatial Script");
        dialog->setProgramIndex(static_cast<int>(info->programIndex));
        dialog->setTile(info->tile);
        dialog->setElevation(info->elevation);
        dialog->setRadius(info->radius);
    }

    dialog->setSourceEditRequester([this](int programIndex) {
        if (_scriptSourceService) {
            _scriptSourceService->editScriptSource(programIndex);
        }
    });
    connect(dialog, &SpatialScriptDialog::pickPositionRequested, this, &MainWindow::pickSpatialScriptPosition);
    connect(dialog, &QDialog::accepted, this, &MainWindow::applySpatialScriptDialog);
    connect(dialog, &QObject::destroyed, this, [this]() { _spatialScriptDialog = nullptr; });
    dialog->show();
}

void MainWindow::pickSpatialScriptPosition() {
    if (!_currentEditorWidget || !_spatialScriptDialog) {
        return;
    }
    _spatialScriptDialog->hide(); // step aside; the map is clickable because the dialog is non-modal
    _currentEditorWidget->beginHexPick(
        [this](std::optional<int> hex) {
            if (!_spatialScriptDialog) {
                return; // dialog was closed while picking
            }
            if (hex.has_value() && _currentEditorWidget) {
                _spatialScriptDialog->setTile(*hex);
                // The clicked hex lives on the current elevation, so match it.
                _spatialScriptDialog->setElevation(_currentEditorWidget->getCurrentElevation());
            }
            _spatialScriptDialog->show();
            _spatialScriptDialog->raise();
            _spatialScriptDialog->activateWindow();
        },
        "Click a hex for the spatial-script position (Esc to cancel)");
}

void MainWindow::applySpatialScriptDialog() {
    if (!_currentEditorWidget || !_spatialScriptDialog) {
        return;
    }
    const SpatialScriptDialog* dialog = _spatialScriptDialog;
    if (dialog->programIndex() < 0) {
        return; // OK is disabled without a chosen script, but guard anyway
    }
    if (_editingSpatialSid == MapScript::NONE) {
        _currentEditorWidget->addSpatialScript(static_cast<uint32_t>(dialog->programIndex()),
            dialog->tile(), dialog->elevation(), dialog->radius());
    } else {
        _currentEditorWidget->editSpatialScript(_editingSpatialSid,
            static_cast<uint32_t>(dialog->programIndex()), dialog->tile(), dialog->elevation(), dialog->radius());
    }
}

void MainWindow::refreshScriptsPanel() {
    if (_scriptsPanel && _currentEditorWidget) {
        _scriptsPanel->setMap(_currentEditorWidget->getMap());
        // populate() drops the selection; re-assert the shared spatial selection so the row stays lit.
        _scriptsPanel->selectSpatialScriptRow(_currentEditorWidget->selectedSpatialScript());
    }
}

void MainWindow::refreshMapEdgesPanel() {
    if (!_mapInfoPanel) {
        return;
    }
    if (!_currentEditorWidget) {
        _mapInfoPanel->setMapEdgeState(false, 0, 0, false, { false, false, false, false });
        return;
    }

    const bool hasMap = _currentEditorWidget->getMap() != nullptr;
    const int elevation = _currentEditorWidget->currentElevation();
    const auto& edge = _currentEditorWidget->mapEdge();

    int version = 0;
    int zoneCount = 0;
    std::array<bool, 4> clip{ false, false, false, false };
    if (edge.has_value() && elevation >= 0 && elevation < MapEdge::ELEVATION_COUNT) {
        version = edge->version;
        const auto& elev = edge->elevations[elevation];
        zoneCount = static_cast<int>(elev.zones.size());
        clip = { elev.clipSides.left, elev.clipSides.top, elev.clipSides.right, elev.clipSides.bottom };
    }
    const int selected = _currentEditorWidget->selectedEdgeZone();
    const bool hasSelectedZone = selected >= 0 && selected < zoneCount;

    _mapInfoPanel->setMapEdgeState(hasMap, version, zoneCount, hasSelectedZone, clip);
}

void MainWindow::applySelectionColorsToEditor() {
    if (!_currentEditorWidget || !_settings) {
        return;
    }

    const auto toQ = [](const sf::Color& c) { return QColor(c.r, c.g, c.b); };
    const auto toSf = [](const QColor& c) {
        return sf::Color(static_cast<std::uint8_t>(c.red()),
            static_cast<std::uint8_t>(c.green()),
            static_cast<std::uint8_t>(c.blue()));
    };

    RenderingEngine::SelectionPalette palette; // renderer defaults; settings only override
    palette.object = toSf(_settings->getSelectionColor("object", toQ(palette.object)));
    palette.wall = toSf(_settings->getSelectionColor("wall", toQ(palette.wall)));
    palette.critter = toSf(_settings->getSelectionColor("critter", toQ(palette.critter)));
    palette.tile = toSf(_settings->getSelectionColor("tile", toQ(palette.tile)));

    _currentEditorWidget->setSelectionColors(palette);
}

void MainWindow::syncMenuStateToEditorWidget() {
    if (!_currentEditorWidget) {
        return;
    }

    // Sync visibility toggle states from menu to EditorWidget
    _currentEditorWidget->setShowObjects(_showObjectsAction->isChecked());
    _currentEditorWidget->setShowCritters(_showCrittersAction->isChecked());
    _currentEditorWidget->setShowWalls(_showWallsAction->isChecked());
    _currentEditorWidget->setShowRoof(_showRoofsAction->isChecked());
    _currentEditorWidget->setShowScrollBlk(_showScrollBlockersAction->isChecked());
    _currentEditorWidget->setShowWallBlockers(_showWallBlockersAction->isChecked());
    _currentEditorWidget->setShowHexGrid(_showHexGridAction->isChecked());
    _currentEditorWidget->setShowLightOverlays(_showLightOverlaysAction->isChecked());
    _currentEditorWidget->setShowExitGrids(_showExitGridsAction->isChecked());
    _currentEditorWidget->setShowSpatialScripts(_showSpatialScriptsAction->isChecked());
    _currentEditorWidget->setShowMapEdges(_showMapEdgesAction->isChecked());
    _currentEditorWidget->setShowUnreachableAreas(_showUnreachableAction->isChecked());
    _currentEditorWidget->setMergeSelectionOutlines(_mergeOutlinesAction->isChecked());
    _currentEditorWidget->setEdgeScrollEnabled(_edgeScrollAction->isChecked());
    updateUndoRedoActions();

    // Reset selection to the default: all layers on (classic "All"), no special tool active.
    if (_currentEditorWidget && _floorLayerAction) {
        for (QAction* layer : { _floorLayerAction, _roofLayerAction, _objectsLayerAction }) {
            const QSignalBlocker block(layer); // apply once, below, rather than per toggle
            layer->setChecked(true);
        }
        applySelectionLayersFromMenu();
    }
}

void MainWindow::updateMapInfo(Map* map) {
    if (_mapInfoPanel) {
        _mapInfoPanel->setMap(map);
        refreshMapEdgesPanel(); // setMap resets the edge group; re-fill it from the loaded map's .edg
    }

    if (_scriptsPanel) {
        _scriptsPanel->setMap(map);
    }

    // The selection panel needs the live map for tile info; otherwise it keeps the (often null) map
    // from connect time and every tile selection reads "No tile selected".
    if (_selectionPanel) {
        _selectionPanel->setMap(map);
    }

    updateElevationMenu(map);

    if (_tilePalettePanel && map) {
        try {
            const auto* tileList = _resourcesShared->repository().find<Lst>("art/tiles/tiles.lst");

            if (tileList) {
                _tilePalettePanel->loadTiles(tileList);
                spdlog::debug("Loaded tiles.lst into palette: {} tiles", tileList->list().size());
            } else {
                spdlog::error("Failed to get tiles.lst from the resource repository");
            }
        } catch (const std::exception& e) {
            spdlog::error("Failed to load tile list for palette: {}", e.what());
        }
    }

    if (_objectPalettePanel) {
        try {
            _objectPalettePanel->setMap(map);
            _objectPalettePanel->loadObjects();
            spdlog::debug("Loaded objects into ObjectPalettePanel");
        } catch (const std::exception& e) {
            spdlog::error("Failed to load objects for palette: {}", e.what());
        }
    }
}

void MainWindow::updateElevationMenu(Map* map) {
    if (!map) {
        _elevation1Action->setDisabled(true);
        _elevation2Action->setDisabled(true);
        _elevation3Action->setDisabled(true);
        return;
    }

    // MAP header flag bits 0x2/0x4/0x8: a set bit means that elevation is DISABLED
    uint32_t map_flags = map->getMapFile().header.flags;
    bool hasElevation1 = ((map_flags & 0x2) == 0);
    bool hasElevation2 = ((map_flags & 0x4) == 0);
    bool hasElevation3 = ((map_flags & 0x8) == 0);

    _elevation1Action->setEnabled(hasElevation1);
    _elevation2Action->setEnabled(hasElevation2);
    _elevation3Action->setEnabled(hasElevation3);

    // Select the first available elevation
    if (hasElevation1) {
        _elevation1Action->setChecked(true);
    } else if (hasElevation2) {
        _elevation2Action->setChecked(true);
    } else if (hasElevation3) {
        _elevation3Action->setChecked(true);
    }

    spdlog::debug("Updated elevation menu: E1={}, E2={}, E3={}",
        hasElevation1, hasElevation2, hasElevation3);
}

void MainWindow::openMapFile(const std::filesystem::path& mapPath)
{
    const std::u8string utf8 = mapPath.u8string();
    handleMapLoadRequest(std::string(utf8.begin(), utf8.end()), true);
}

void MainWindow::handleMapLoadRequest(const std::string& requestedPath, bool forceFilesystem) {
    std::string mapPath = requestedPath;

    // A map chosen from inside a project carries enough information to identify its owner.
    // Activate that project before loading so project resources and save destinations are active.
    if (forceFilesystem) {
        std::error_code ec;
        const std::filesystem::path selectedPath = std::filesystem::absolute(
            std::filesystem::path(requestedPath), ec).lexically_normal();
        if (!ec && std::filesystem::is_regular_file(selectedPath, ec)) {
            std::filesystem::path relativeProjectMap;
            const auto projectRoot = project::ProjectWorkspace::rootContainingMap(selectedPath, relativeProjectMap);
            if (projectRoot) {
                const std::filesystem::path normalizedRoot = std::filesystem::absolute(*projectRoot).lexically_normal();
                const bool alreadyActive = _activeProject
                    && _activeProject->workspace().rootPath().lexically_normal() == normalizedRoot;
                if (!alreadyActive) {
                    std::string error;
                    auto opened = project::Project::open(normalizedRoot, &error);
                    if (!opened) {
                        QtDialogs::showWarning(this, tr("Could Not Open Project"),
                            QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
                        return;
                    }
                    std::vector<std::filesystem::path> targetDataPaths;
                    if (!ensureProjectTargetInstallation(*opened, targetDataPaths)) {
                        return;
                    }
                    if (!prepareForProjectSwitch()) {
                        return;
                    }
                    const QString projectName = QString::fromStdString(opened->descriptor().displayName);
                    _activeProject = std::move(opened);
                    _activeProjectTargetDataPaths = std::move(targetDataPaths);
                    restoreExternalResourceSourcesForActiveProject();
                    rebuildGameResourcesFromSettings();
                    updateProjectActions();
                    updateWindowTitle();
                    recordLastProject(*_activeProject);
                    showStatusMessage(tr("Opened project '%1'.").arg(projectName));
                }

                if (_activeProject && _activeProject->isFissionMod()) {
                    relativeProjectMap = project::canonicalFissionMapResourcePath(relativeProjectMap);
                }
                mapPath = relativeProjectMap.generic_string();
                forceFilesystem = false;
            }
        }
    }

    if (_activeProject && _activeProject->isFissionMod() && !forceFilesystem) {
        const std::filesystem::path virtualMapPath(mapPath);
        if (!virtualMapPath.is_absolute()) {
            mapPath = project::canonicalFissionMapResourcePath(virtualMapPath).generic_string();
        }
    }

    // When a project is active, an absolute path selected from a mounted game-data folder
    // must be resolved through the VFS. That lets a project override win and prevents Save
    // from writing back into the read-only base-game installation.
    if (forceFilesystem && _activeProject) {
        std::error_code ec;
        const std::filesystem::path selectedPath = std::filesystem::absolute(
            std::filesystem::path(requestedPath), ec).lexically_normal();
        if (!ec) {
            if (auto vfsPath = mountedVfsPathForFile(_resourcesShared->files(), selectedPath)) {
                mapPath = vfsPath->generic_string();
                forceFilesystem = false;
            }
        }
    }

    if (!maybeSaveChanges()) {
        return; // user cancelled — keep the current map instead of loading over it
    }

    if (_activeProject && !forceFilesystem) {
        const auto source = _resourcesShared->files().sourceInfo(mapPath);
        const std::filesystem::path projectRoot = _activeProject->workspace().rootPath().lexically_normal();
        const bool alreadyProjectOwned = source
            && source->kind == resource::MountedSourceInfo::Kind::Directory
            && std::filesystem::absolute(source->sourcePath).lexically_normal() == projectRoot;
        if (!alreadyProjectOwned) {
            std::filesystem::path relativePath(mapPath);
            if (relativePath.has_root_path()) {
                relativePath = relativePath.relative_path();
            }
            relativePath = relativePath.lexically_normal();
            if (_activeProject && _activeProject->isFissionMod()) {
                relativePath = project::canonicalFissionMapResourcePath(relativePath);
                mapPath = relativePath.generic_string();
            }
            if (!relativePath.empty() && !relativePath.is_absolute() && *relativePath.begin() != "..") {
                const std::filesystem::path destination = projectRoot / relativePath;
                std::error_code ec;
                std::filesystem::create_directories(destination.parent_path(), ec);
                if (ec) {
                    QtDialogs::showError(this, tr("Could Not Import Resource"),
                        QString::fromStdString(ec.message()));
                    return;
                }
                if (!std::filesystem::exists(destination, ec)) {
                    const auto bytes = _resourcesShared->files().readRawBytes(mapPath);
                    if (!bytes) {
                        QtDialogs::showError(this, tr("Could Not Import Resource"),
                            tr("MUCK could not read the selected map from its mounted source."));
                        return;
                    }
                    QFile output(QString::fromStdString(destination.string()));
                    if (!output.open(QIODevice::WriteOnly)
                        || output.write(reinterpret_cast<const char*>(bytes->data()),
                            static_cast<qint64>(bytes->size())) != static_cast<qint64>(bytes->size())) {
                        output.close();
                        QFile::remove(QString::fromStdString(destination.string()));
                        QtDialogs::showError(this, tr("Could Not Import Resource"),
                            tr("MUCK could not write the project copy of the selected map."));
                        return;
                    }
                    output.close();
                    _resourcesShared->files().refresh();
                    showStatusMessage(tr("Resource added to Project: %1")
                        .arg(QString::fromStdString(destination.string())));
                }
            }
        }
    }

    // Preserve the pre-project writable-data override for ordinary editing sessions. In a
    // project session the VFS overlay itself selects the winning project copy instead.
    if (!_activeProject) {
        if (const auto saveMapsDir = writableMapsDir(); !saveMapsDir.empty()) {
            std::error_code ec;
            const std::filesystem::path requested(requestedPath);
            const std::filesystem::path saveCopy = saveMapsDir / requested.filename();
            if (std::filesystem::is_regular_file(saveCopy, ec)) {
                std::error_code equivalentError;
                if (!std::filesystem::equivalent(requested, saveCopy, equivalentError)) {
                    mapPath = saveCopy.string();
                    forceFilesystem = true;
                }
            }
        }
    }

    spdlog::debug("MainWindow: Handling request to load map: {} (filesystem: {})", mapPath, forceFilesystem);

    auto loadingWidget = std::make_unique<LoadingWidget>(this);
    loadingWidget->setWindowTitle("Loading Map");

    // MapLoader is Qt-free; LoadingWidget owns it once added, so the callback uses
    // a handle to read its error message and present it here on the main thread.
    auto loaderHandle = std::make_shared<MapLoader*>(nullptr);
    auto mapLoader = std::make_unique<MapLoader>(_resourcesShared, mapPath, -1, forceFilesystem, [this, loaderHandle, mapPath, forceFilesystem](auto map) {
        if (map) {
            if (_activeProject && !forceFilesystem) {
                if (const auto source = _resourcesShared->files().sourceInfo(mapPath);
                    source && source->kind == resource::MountedSourceInfo::Kind::Directory) {
                    const std::filesystem::path projectRoot = _activeProject->workspace().rootPath().lexically_normal();
                    if (std::filesystem::absolute(source->sourcePath).lexically_normal() == projectRoot) {
                        std::filesystem::path relativePath(mapPath);
                        if (relativePath.has_root_directory()) {
                            relativePath = relativePath.relative_path();
                        }
                        const std::filesystem::path projectFile = (projectRoot / relativePath).lexically_normal();
                        std::error_code ec;
                        if (std::filesystem::is_regular_file(projectFile, ec)) {
                            map->setPath(projectFile);
                        }
                    }
                }
            }
            auto editorWidget = std::make_unique<EditorWidget>(*_resourcesShared, std::move(map));
            setEditorWidget(std::move(editorWidget));
        } else if (*loaderHandle && (*loaderHandle)->hasError()) {
            QtDialogs::showError(this, "Missing Game Files",
                QString::fromStdString((*loaderHandle)->errorMessage()));
        }
    });
    *loaderHandle = mapLoader.get();
    loadingWidget->addLoader(std::move(mapLoader));

    loadingWidget->exec();

    spdlog::debug("Map loading completed from MainWindow");
}

void MainWindow::setupPanelsMenu() {
    struct PanelToggleSpec {
        const char* label;
        QDockWidget* dock;
        QAction** actionRef;
    };

    const std::array<PanelToggleSpec, 6> panelToggleSpecs = { {
        { "Map &Information", _mapInfoDock, &_mapInfoPanelAction },
        { "Scri&pts", _scriptsDock, &_scriptsPanelAction },
        { "&Selection", _selectionDock, &_selectionPanelAction },
        { "&Tile Palette", _tilePaletteDock, &_tilePalettePanelAction },
        { "&Object Palette", _objectPaletteDock, &_objectPalettePanelAction },
        { "&Virtual File System Browser", _fileBrowserDock, &_fileBrowserPanelAction },
    } };

    for (const PanelToggleSpec& spec : panelToggleSpecs) {
        addPanelToggleAction(spec.label, spec.dock, *spec.actionRef);
    }
}

void MainWindow::saveDockWidgetState() {
    // The saved state is the user's layout with a map open. While none is open the panels are
    // transiently hidden, so neither case may overwrite it.
    if (_suppressDockStateSave || !_currentEditorWidget || !_currentEditorWidget->getMap()) {
        return;
    }

    auto& settings = *_settings;
    const QByteArray state = saveState();
    _restoredDockState = state; // re-shown verbatim by showPanelsForMap() when the next map opens
    settings.setDockState(state);
    settings.setWindowGeometry(saveGeometry());
    settings.setWindowMaximized(isMaximized());

    for (QDockWidget* dock : managedDocks()) {
        if (dock && dock->isFloating()) {
            settings.setFloatingDockGeometry(dock->objectName(), dock->saveGeometry());
        }
    }

    settings.save();
    spdlog::debug("Saved dock widget state, window geometry, and floating dock geometries");
}

void MainWindow::restoreDockWidgetState() {
    auto& settings = *_settings;

    // Restore window geometry first
    QByteArray geometry = settings.getWindowGeometry();
    if (!geometry.isEmpty()) {
        restoreGeometry(geometry);
    }

    if (settings.getWindowMaximized()) {
        setWindowState(Qt::WindowMaximized);
    }

    QByteArray state = settings.getDockState();
    if (!state.isEmpty()) {
        restoreState(state);
        _restoredDockState = state; // the layout to re-show once a map opens (see showPanelsForMap)

        // Restore individual floating dock widget geometries after a short delay
        // This ensures the dock widgets are fully initialized first
        QTimer::singleShot(100, this, [this]() {
            auto& timerSettings = *_settings;

            for (QDockWidget* dock : managedDocks()) {
                if (!dock || !dock->isFloating()) {
                    continue;
                }

                const QByteArray geometry = timerSettings.getFloatingDockGeometry(dock->objectName());
                if (!geometry.isEmpty()) {
                    dock->restoreGeometry(geometry);
                }
            }

            spdlog::debug("Restored floating dock widget geometries");
        });

        spdlog::debug("Restored dock widget state and window geometry");
    } else {
        restoreDefaultLayout();
        _restoredDockState = saveState(); // no saved layout: remember the default to re-show on map open
        spdlog::debug("No saved state found, using default dock widget layout");
    }
}

void MainWindow::restoreDefaultLayout() {
    applyDefaultDockPlacements();
    applyDefaultPanelDockLayout();

    spdlog::debug("Restored default dock widget layout");
}

void MainWindow::setDockVisibility(QDockWidget* dock, QAction* action, bool visible) {
    if (!dock) {
        return;
    }

    const bool previousSuppression = _suppressDockStateSave;
    _suppressDockStateSave = true; // programmatic show/hide is not a user layout change

    if (action) {
        QSignalBlocker blocker(*action);
        action->setChecked(visible);
    }

    dock->setVisible(visible);

    _suppressDockStateSave = previousSuppression;
}

void MainWindow::showPanelsForMap() {
    // Re-apply the persisted dock layout (visibility + geometry) that was hidden for the welcome
    // screen. Suppress saving so re-applying it isn't mistaken for a user change.
    const bool previousSuppression = _suppressDockStateSave;
    _suppressDockStateSave = true;
    if (!_restoredDockState.isEmpty()) {
        restoreState(_restoredDockState);
    }
    _suppressDockStateSave = previousSuppression;

    updatePanelMenuActions();
}

void MainWindow::hidePanelsForNoMap() {
    const bool previousSuppression = _suppressDockStateSave;
    _suppressDockStateSave = true; // hiding for the welcome screen must not overwrite the saved layout

    for (const auto& [dock, action] : managedDockActionPairs()) {
        setDockVisibility(dock, action, dock == _fileBrowserDock);
    }

    if (_fileBrowserDock) {
        _fileBrowserDock->raise();
    }

    _suppressDockStateSave = previousSuppression;
}

void MainWindow::updatePanelMenuActions() {
    spdlog::debug("Updating panel menu actions to reflect actual visibility states");

    for (const auto& [dock, action] : managedDockActionPairs()) {
        if (!dock || !action) {
            continue;
        }

        const bool visible = !dock->isHidden();
        QSignalBlocker blocker(*action);
        action->setChecked(visible);
        spdlog::debug("{}: visible={}, hidden={}", dock->windowTitle().toStdString(), visible, dock->isHidden());
    }

    updateUndoRedoActions();

    spdlog::debug("Panel menu action sync completed");
}

void MainWindow::updateUndoRedoActions() {
    if (!_undoAction || !_redoAction) {
        return;
    }
    if (_currentEditorWidget) {
        const auto& stack = _currentEditorWidget->getUndoStack();
        bool canUndo = stack.canUndo();
        bool canRedo = stack.canRedo();
        std::string undoLabel = stack.lastUndoLabel();
        std::string redoLabel = stack.lastRedoLabel();
        _undoAction->setEnabled(canUndo);
        _redoAction->setEnabled(canRedo);
        _undoAction->setText(undoLabel.empty() ? "&Undo" : QString("Undo %1").arg(QString::fromStdString(undoLabel)));
        _redoAction->setText(redoLabel.empty() ? "&Redo" : QString("Redo %1").arg(QString::fromStdString(redoLabel)));
    } else {
        _undoAction->setEnabled(false);
        _redoAction->setEnabled(false);
        _undoAction->setText("&Undo");
        _redoAction->setText("&Redo");
    }
}

QIcon MainWindow::themedIcon(const QString& iconPath) const {
    QIcon baseIcon(iconPath);
    QPixmap pixmap = baseIcon.pixmap(24, 24);
    QPainter painter(&pixmap);
    painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
    painter.fillRect(pixmap.rect(), palette().color(QPalette::WindowText));
    painter.end();
    return QIcon(pixmap);
}

void MainWindow::refreshFileBrowser() {
    std::filesystem::path projectRoot;
    std::vector<std::string> dependencies;
    QString fissionModName;
    if (_activeProject) {
        projectRoot = _activeProject->workspace().rootPath();
        dependencies = _activeProject->descriptor().dependencies;
        if (_activeProject->isFissionMod()) {
            fissionModName = QString::fromStdString(_activeProject->descriptor().internalName);
        }
    }
    if (_objectPalettePanel) {
        _objectPalettePanel->setProjectContext(projectRoot, fissionModName);
    }
    if (_fileBrowserPanel) {
        _fileBrowserPanel->setProjectContext(projectRoot, dependencies, _activeProject && _activeProject->isFissionMod(),
            baseGameDataPathsForCurrentContext());
        spdlog::debug("Refreshing file browser after data loading");
        _fileBrowserPanel->refreshFileList();
    }
    updateUndoRedoActions();
}

void MainWindow::showFileBrowserPanel() {
    _fileBrowserDock->show();
    _fileBrowserDock->raise();

    // File browser is tabified with the tile/object palettes; focusing it makes it the active tab
    _fileBrowserDock->widget()->setFocus();

    spdlog::debug("File browser panel shown and raised");
}

void MainWindow::closeCurrentMap() {
    if (!_currentEditorWidget) {
        return;
    }

    spdlog::debug("Closing current map");

    stopGameLoop();

    _centralStack->removeWidget(_currentEditorWidget);
    _currentEditorWidget->deleteLater();
    _currentEditorWidget = nullptr;

    _centralStack->setCurrentWidget(_welcomeWidget);
    clearWorldMapAction(); // the welcome screen is showing now, not the world map

    // No map is open now: clear the dirty flag and reset the title off the closed map, otherwise the
    // title bar keeps the closed map's name (and a stale "*") while the welcome screen is shown.
    _mapModified = false;
    updateWindowTitle();

    // The editor and its Map are gone; clear the panels' borrowed map pointers (Map Info, Scripts,
    // Selection) so they don't dangle before the next map opens.
    updateMapInfo(nullptr);

    hidePanelsForNoMap();

    spdlog::debug("Current map closed successfully");
    updateUndoRedoActions();
    updateMapActions();
    refreshCompleteness();
}

bool MainWindow::hasActiveMap() const {
    return _currentEditorWidget != nullptr;
}

const project::Project* MainWindow::projectForCurrentMap() const {
    if (!_activeProject || !_currentEditorWidget || !_currentEditorWidget->getMap()) {
        return nullptr;
    }
    const std::filesystem::path authoredMapPath = _currentEditorWidget->getMap()->path();
    // A new, not-yet-saved document starts with this sentinel path. While a project is
    // active it is still being authored for that project, so keep its Pattern Library,
    // script stamps and fill previews project-scoped before the first save.
    if (authoredMapPath == std::filesystem::path("newmap.map")) {
        return &*_activeProject;
    }

    std::error_code ec;
    const auto mapPath = std::filesystem::weakly_canonical(authoredMapPath, ec);
    if (ec || !_activeProject->workspace().isSafeContentPath(mapPath)) {
        return nullptr;
    }
    ec.clear();
    const auto projectRoot = std::filesystem::canonical(_activeProject->workspace().rootPath(), ec);
    if (ec) {
        return nullptr;
    }
    std::filesystem::path relativeMap;
    if (!relativePathWithin(projectRoot, mapPath, relativeMap)) {
        return nullptr;
    }
    const auto first = relativeMap.begin();
    if (first == relativeMap.end() || lowerAscii(first->generic_string()) != "maps") {
        return nullptr;
    }
    return &*_activeProject;
}

void MainWindow::createFissionProjectMap() {
    if (!_activeProject || !_activeProject->isFissionMod()) {
        return;
    }

    std::string error;
    const auto existing = project::FissionMapProjectStore::load(*_activeProject, &error);
    if (!existing) {
        QtDialogs::showError(this, "Project Map Metadata", QString::fromStdString(error));
        return;
    }

    NewFissionMapDialog dialog(_activeProject->descriptor(), *existing, this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const auto request = dialog.takeRequest();
    if (!request) {
        return;
    }

    project::FissionMapProject updatedMapProject = *existing;
    updatedMapProject.maps.push_back(request->map);
    if (request->newArea) {
        updatedMapProject.areas.push_back(*request->newArea);
    } else if (request->existingAreaIndex && request->entrance
        && *request->existingAreaIndex < updatedMapProject.areas.size()) {
        updatedMapProject.areas[*request->existingAreaIndex].entrances.push_back(*request->entrance);
    }

    const auto issues = project::validateFissionMapProject(_activeProject->descriptor(), updatedMapProject);
    if (!issues.empty()) {
        QtDialogs::showError(this, "Invalid FISSION Map",
            QString::fromStdString(issues.front().field + ": " + issues.front().message));
        return;
    }

    const auto relativeMapPath = project::fissionMapRelativePath(request->map.mapName);
    if (!relativeMapPath) {
        QtDialogs::showError(this, "Invalid Map Filename", "The map filename is not valid for FISSION.");
        return;
    }
    const auto destination = _activeProject->workspace().resolveContentPath(*relativeMapPath);
    if (!destination || !_activeProject->workspace().isSafeContentPath(*destination)) {
        QtDialogs::showError(this, "Invalid Project Path",
            "The map destination resolves outside the project workspace. Check the project folder for symlinks.");
        return;
    }

    std::error_code ec;
    std::filesystem::create_directories(destination->parent_path(), ec);
    if (ec) {
        QtDialogs::showError(this, "Create Map Failed",
            QString("Could not create the project map directory:\n%1").arg(QString::fromStdString(ec.message())));
        return;
    }
    if (std::filesystem::exists(*destination, ec) || ec) {
        QtDialogs::showError(this, "Map Already Exists",
            QString("A map file already exists at:\n%1").arg(QString::fromStdString(destination->string())));
        return;
    }

    project::Project originalProject = *_activeProject;
    project::Project updatedProject = originalProject;
    updatedProject.lockInternalName();
    if (!updatedProject.save(&error)) {
        QtDialogs::showError(this, "Project Save Failed", QString::fromStdString(error));
        return;
    }

    bool registrationFilesWritten = false;
    try {
        if (_currentEditorWidget == nullptr) {
            auto editorWidget = std::make_unique<EditorWidget>(*_resourcesShared, nullptr);
            setEditorWidget(std::move(editorWidget));
        }
        _currentEditorWidget->createNewMap();
        Map* map = _currentEditorWidget->getMap();
        if (map == nullptr) {
            throw std::runtime_error("The editor did not create a map document");
        }

        std::string mapHeaderName = request->map.mapName;
        std::transform(mapHeaderName.begin(), mapHeaderName.end(), mapHeaderName.begin(), [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        });
        map->getMapFile().header.filename = mapHeaderName + ".MAP";

        const auto bytesWritten = saveMapToFile(*_resourcesShared, map->getMapFile(), *destination);
        if (!bytesWritten) {
            throw std::runtime_error("The map writer reported that the file could not be saved");
        }
        map->setPath(*destination);

        if (!project::FissionMapProjectStore::save(updatedProject, updatedMapProject, &error)) {
            throw std::runtime_error(error.empty() ? "Could not write FISSION map files" : error);
        }
        registrationFilesWritten = true;

        updateMapInfo(map);
        showPanelsForMap();
        _mapModified = false;
        updateWindowTitle();
        updateMapActions();
        refreshCompleteness();
        _statusLabel->setText(tr("Created project map %1 and updated its FISSION settings")
            .arg(QString::fromStdString(request->map.mapName)));
        *_activeProject = std::move(updatedProject);
        refreshFileBrowser();
    } catch (const std::exception& exception) {
        if (registrationFilesWritten) {
            std::string registrationRollbackError;
            if (!project::FissionMapProjectStore::save(*_activeProject, *existing, &registrationRollbackError)) {
                error = std::string(exception.what()) + "; additionally, the previous FISSION map settings could not be restored: " + registrationRollbackError;
            }
        }
        {
            std::error_code removeError;
            std::filesystem::remove(*destination, removeError);
        }
        *_activeProject = originalProject;
        std::string rollbackError;
        if (!originalProject.save(&rollbackError)) {
            if (!error.empty()) {
                error += "; ";
            } else {
                error = exception.what();
            }
            error += "Additionally, the previous project descriptor could not be restored: " + rollbackError;
        } else if (error.empty()) {
            error = exception.what();
        } else {
            error = std::string(exception.what()) + "; " + error;
        }
        closeCurrentMap();
        QtDialogs::showError(this, "Create FISSION Map Failed", QString::fromStdString(error));
    }
}

void MainWindow::showNewProjectDialog() {
    NewProjectDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    std::optional<project::Project> created = dialog.takeCreatedProject();
    if (!created) {
        return;
    }

    std::vector<std::filesystem::path> targetDataPaths;
    if (!ensureProjectTargetInstallation(*created, targetDataPaths)) {
        return;
    }
    if (!prepareForProjectSwitch()) {
        return;
    }
    _activeProject = std::move(created);
    _activeProjectTargetDataPaths = std::move(targetDataPaths);
    restoreExternalResourceSourcesForActiveProject();
    rebuildGameResourcesFromSettings();
    updateProjectActions();
    updateWindowTitle();
    recordLastProject(*_activeProject);
    const std::u8string path = _activeProject->workspace().rootPath().u8string();
    showStatusMessage(QStringLiteral("Created project '%1' at %2")
        .arg(QString::fromStdString(_activeProject->descriptor().displayName),
             QString::fromUtf8(reinterpret_cast<const char*>(path.data()), static_cast<qsizetype>(path.size()))));
}

void MainWindow::showOpenProjectDialog() {
    QString startDirectory = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if (startDirectory.isEmpty()) {
        startDirectory = QDir::homePath();
    }
    if (!_lastProjectRoot.isEmpty() && QDir(_lastProjectRoot).exists()) {
        startDirectory = _lastProjectRoot;
    }

    const QString descriptorFile = QFileDialog::getOpenFileName(
        this,
        tr("Open MUCK Project"),
        startDirectory,
        tr("MUCK project descriptor (project.muck)"));
    if (!descriptorFile.isEmpty()) {
        openProjectAtPath(descriptorFile);
    }
}

void MainWindow::openLastProject() {
    if (_lastProjectRoot.isEmpty()) {
        showOpenProjectDialog();
        return;
    }
    openProjectAtPath(_lastProjectRoot);
}

void MainWindow::openProjectAtPath(const QString& selectedPath) {
    if (selectedPath.isEmpty()) {
        return;
    }

    const QByteArray utf8Path = selectedPath.toUtf8();
    std::filesystem::path path = util::pathFromUtf8(
        std::string_view(utf8Path.constData(), static_cast<std::size_t>(utf8Path.size())));
    std::error_code ec;
    std::filesystem::path workspaceRoot;
    if (std::filesystem::is_directory(path, ec) && !ec) {
        workspaceRoot = path;
    } else if (path.filename() == "project.muck") {
        workspaceRoot = path.parent_path();
    } else {
        QMessageBox::warning(this, tr("Invalid Project File"),
            tr("Select the project's project.muck file."));
        return;
    }

    std::string error;
    std::optional<project::Project> opened = project::Project::open(workspaceRoot, &error);
    if (!opened) {
        QMessageBox::warning(this, tr("Could Not Open Project"),
            QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
        return;
    }

    std::error_code activeError;
    const auto activeRoot = _activeProject
        ? std::filesystem::weakly_canonical(_activeProject->workspace().rootPath(), activeError)
        : std::filesystem::path{};
    activeError.clear();
    const auto openedRoot = std::filesystem::weakly_canonical(opened->workspace().rootPath(), activeError);
    if (_activeProject && !activeError && !activeRoot.empty() && activeRoot == openedRoot) {
        showStatusMessage(tr("Project '%1' is already open.")
            .arg(QString::fromStdString(opened->descriptor().displayName)));
        recordLastProject(*_activeProject);
        return;
    }

    std::vector<std::filesystem::path> targetDataPaths;
    if (!ensureProjectTargetInstallation(*opened, targetDataPaths)) {
        return;
    }
    if (!prepareForProjectSwitch()) {
        return;
    }
    const QString projectName = QString::fromStdString(opened->descriptor().displayName);
    const std::u8string pathUtf8 = opened->workspace().rootPath().u8string();
    _activeProject = std::move(opened);
    _activeProjectTargetDataPaths = std::move(targetDataPaths);
    restoreExternalResourceSourcesForActiveProject();
    rebuildGameResourcesFromSettings();
    updateProjectActions();
    updateWindowTitle();
    recordLastProject(*_activeProject);
    showStatusMessage(tr("Opened project '%1' at %2")
        .arg(projectName,
             QString::fromUtf8(reinterpret_cast<const char*>(pathUtf8.data()), static_cast<qsizetype>(pathUtf8.size()))));
}

void MainWindow::recordLastProject(const project::Project& project) {
    std::filesystem::path root = project.workspace().rootPath();
    std::error_code ec;
    const auto canonical = std::filesystem::weakly_canonical(root, ec);
    if (!ec && !canonical.empty()) {
        root = canonical;
    } else {
        root = std::filesystem::absolute(root, ec).lexically_normal();
    }

    const std::u8string rootUtf8 = root.u8string();
    const QString rootString = QString::fromUtf8(
        reinterpret_cast<const char*>(rootUtf8.data()), static_cast<qsizetype>(rootUtf8.size()));
    QSettings settings;
    settings.setValue(QStringLiteral("projects/last"), rootString);
    settings.remove(QStringLiteral("projects/recent"));
    refreshLastProject();
}

void MainWindow::refreshLastProject() {
    QSettings settings;
    QString storedRoot = settings.value(QStringLiteral("projects/last")).toString();

    // Migrate the previous recent-project list once, retaining only its most recent entry.
    if (storedRoot.isEmpty()) {
        const QStringList oldRecentProjects = settings.value(QStringLiteral("projects/recent")).toStringList();
        if (!oldRecentProjects.isEmpty()) {
            storedRoot = oldRecentProjects.front();
            settings.setValue(QStringLiteral("projects/last"), storedRoot);
        }
    }
    settings.remove(QStringLiteral("projects/recent"));

    _lastProjectRoot.clear();
    _lastProjectName.clear();
    if (!storedRoot.isEmpty()) {
        const QByteArray utf8Path = storedRoot.toUtf8();
        const auto root = util::pathFromUtf8(
            std::string_view(utf8Path.constData(), static_cast<std::size_t>(utf8Path.size())));
        std::string error;
        const auto opened = project::Project::open(root, &error);
        if (opened) {
            std::error_code ec;
            auto normalizedRoot = std::filesystem::weakly_canonical(opened->workspace().rootPath(), ec);
            if (ec || normalizedRoot.empty()) {
                normalizedRoot = opened->workspace().rootPath().lexically_normal();
            }
            const std::u8string normalizedUtf8 = normalizedRoot.u8string();
            _lastProjectRoot = QString::fromUtf8(
                reinterpret_cast<const char*>(normalizedUtf8.data()), static_cast<qsizetype>(normalizedUtf8.size()));
            _lastProjectName = QString::fromStdString(opened->descriptor().displayName);
            settings.setValue(QStringLiteral("projects/last"), _lastProjectRoot);
        } else {
            settings.remove(QStringLiteral("projects/last"));
        }
    }

    const bool hasLastProject = !_lastProjectRoot.isEmpty();
    if (_openLastProjectAction != nullptr) {
        _openLastProjectAction->setEnabled(hasLastProject);
        _openLastProjectAction->setToolTip(hasLastProject
            ? tr("Reopen %1").arg(_lastProjectName)
            : tr("No previously opened project is available"));
    }
    if (_welcomeWidget != nullptr) {
        _welcomeWidget->setLastProject(_lastProjectName, hasLastProject);
    }
}

void MainWindow::showFissionMapProjectDialog() {
    if (!_activeProject || !_activeProject->isFissionMod()) {
        return;
    }

    std::string error;
    const auto existing = project::FissionMapProjectStore::load(*_activeProject, &error);
    if (!existing) {
        QtDialogs::showError(this, "Project Maps", QString::fromStdString(error));
        return;
    }

    FissionMapProjectDialog dialog(_activeProject->descriptor(), *existing, _activeProject->workspace().rootPath(), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const auto updated = dialog.takeUpdatedProject();
    if (!updated) {
        return;
    }

    if (!project::FissionMapProjectStore::save(*_activeProject, *updated, &error)) {
        QtDialogs::showError(this, "Could Not Save Project Maps", QString::fromStdString(error));
        return;
    }

    refreshFileBrowser();
    showStatusMessage(tr("Saved FISSION map and world-map settings for '%1'.")
        .arg(QString::fromStdString(_activeProject->descriptor().displayName)));
}

void MainWindow::showFissionPrototypeProjectDialog() {
    if (!_activeProject || !_activeProject->isFissionMod() || !_resourcesShared) {
        return;
    }

    std::string error;
    const auto existing = project::FissionProtoProjectStore::load(*_activeProject, &error);
    if (!existing) {
        QtDialogs::showError(this, tr("Project Objects"), QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
        return;
    }

    FissionPrototypeProjectDialog dialog(*_activeProject, *existing, *_resourcesShared, this);
    dialog.exec();
    if (dialog.changed()) {
        _resourcesShared->files().refresh();
        (void)_resourcesShared->rebuildFissionProtoRegistry();
        (void)_resourcesShared->rebuildFissionMessageRegistry();
        if (_objectPalettePanel) {
            _objectPalettePanel->loadObjects();
        }
        refreshFileBrowser();
        showStatusMessage(tr("Updated objects for '%1'.")
            .arg(QString::fromStdString(_activeProject->descriptor().displayName)));
    }
}

void MainWindow::showFissionScriptProjectDialog() {
    if (!_activeProject || !_activeProject->isFissionMod()) {
        return;
    }

    std::string error;
    const auto existing = project::FissionScriptProjectStore::load(*_activeProject, &error);
    if (!existing) {
        QtDialogs::showError(this, tr("Project Scripts"), QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
        return;
    }

    std::optional<int> vanillaScriptCount;
    if (_resourcesShared) {
        const auto report = _resourcesShared->rebuildFissionScriptRegistry();
        if (report.vanillaListFound && report.vanillaListValid) {
            vanillaScriptCount = report.vanillaScriptCount;
        }
    }

    FissionScriptProjectDialog dialog(*_activeProject, *existing, vanillaScriptCount, this);
    connect(&dialog, &FissionScriptProjectDialog::compiledOutputsChanged, this, [this] {
        if (_fileBrowserPanel != nullptr) {
            _fileBrowserPanel->refreshFileList();
        }
    });
    if (dialog.exec() != QDialog::Accepted || !dialog.changed()) {
        return;
    }

    const auto updated = dialog.takeUpdatedProject();
    if (!updated) {
        return;
    }

    namespace fs = std::filesystem;
    std::vector<fs::path> createdSourceFiles;
    const auto removeCreatedSources = [&createdSourceFiles]() {
        for (const fs::path& path : createdSourceFiles) {
            std::error_code removeError;
            fs::remove(path, removeError);
        }
    };

    for (const project::FissionScriptDefinition& script : updated->scripts) {
        const bool existedInProject = std::any_of(existing->scripts.begin(), existing->scripts.end(),
            [&script](const project::FissionScriptDefinition& previous) {
                return previous.name.size() == script.name.size()
                    && std::equal(previous.name.begin(), previous.name.end(), script.name.begin(),
                        [](unsigned char left, unsigned char right) {
                            if (left >= 'A' && left <= 'Z') left = static_cast<unsigned char>(left + ('a' - 'A'));
                            if (right >= 'A' && right <= 'Z') right = static_cast<unsigned char>(right + ('a' - 'A'));
                            return left == right;
                        });
            });
        if (existedInProject) {
            continue;
        }

        const auto relativePath = project::fissionScriptSourceRelativePath(script.name);
        if (!relativePath) {
            removeCreatedSources();
            QtDialogs::showError(this, tr("Invalid Script Name"), tr("Could not determine the source file path for '%1'.")
                .arg(QString::fromStdString(script.name)));
            return;
        }
        const auto destination = _activeProject->workspace().resolveContentPath(*relativePath);
        if (!destination || !_activeProject->workspace().isSafeContentPath(*destination)) {
            removeCreatedSources();
            QtDialogs::showError(this, tr("Invalid Script Path"), tr("The source file path for '%1' is not safe inside the project workspace.")
                .arg(QString::fromStdString(script.name)));
            return;
        }

        std::error_code ec;
        fs::file_status destinationStatus = fs::symlink_status(*destination, ec);
        if (ec == std::errc::no_such_file_or_directory) {
            ec.clear();
            destinationStatus = fs::file_status(fs::file_type::not_found);
        }
        if (ec) {
            removeCreatedSources();
            QtDialogs::showError(this, tr("Create Script Source Failed"),
                QString::fromStdString("Could not inspect " + destination->string() + ": " + ec.message()));
            return;
        }
        if (destinationStatus.type() == fs::file_type::regular) {
            continue; // Reuse an existing unregistered source file without overwriting it.
        }
        if (destinationStatus.type() != fs::file_type::not_found) {
            removeCreatedSources();
            QtDialogs::showError(this, tr("Invalid Script Source"),
                tr("A non-regular file already occupies the script source path:\n%1")
                    .arg(QString::fromStdString(destination->string())));
            return;
        }

        fs::create_directories(destination->parent_path(), ec);
        if (ec) {
            removeCreatedSources();
            QtDialogs::showError(this, tr("Create Script Source Failed"),
                QString::fromStdString("Could not create the scripts directory: " + ec.message()));
            return;
        }

        std::ofstream source(*destination, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!source) {
            removeCreatedSources();
            QtDialogs::showError(this, tr("Create Script Source Failed"),
                tr("Could not create the source file:\n%1").arg(QString::fromStdString(destination->string())));
            return;
        }
        source << "// " << script.name << ".ssl\n"
               << "// Add FISSION script procedures here.\n";
        source.close();
        if (!source) {
            std::error_code removeError;
            fs::remove(*destination, removeError);
            removeCreatedSources();
            QtDialogs::showError(this, tr("Create Script Source Failed"),
                tr("Could not write the source file:\n%1").arg(QString::fromStdString(destination->string())));
            return;
        }
        createdSourceFiles.push_back(*destination);
    }

    if (!project::FissionScriptProjectStore::save(*_activeProject, *updated, &error)) {
        removeCreatedSources();
        QtDialogs::showError(this, tr("Could Not Save FISSION Scripts"),
            QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
        return;
    }

    if (_resourcesShared) {
        _resourcesShared->files().refresh();
        (void)_resourcesShared->rebuildFissionScriptRegistry();
    }
    refreshFileBrowser();
    showStatusMessage(tr("Saved script registrations for '%1'.")
        .arg(QString::fromStdString(_activeProject->descriptor().displayName)));
}

void MainWindow::showFissionGvarProjectDialog() {
    if (!_activeProject || !_activeProject->isFissionMod() || !_resourcesShared) {
        return;
    }

    (void)_resourcesShared->rebuildFissionGvarRegistry();
    (void)_resourcesShared->rebuildFissionCityRegistry();
    (void)_resourcesShared->rebuildFissionPipboyRegistry();
    std::string error;
    const auto existing = project::FissionGameContentProjectStore::load(*_activeProject, &error);
    if (!existing) {
        QtDialogs::showError(this, tr("Project GVARs"), QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
        return;
    }

    FissionGameContentProjectDialog dialog(
        *_activeProject, *existing, *_resourcesShared,
        FissionGameContentProjectDialog::Page::Gvars, this);
    if (dialog.exec() != QDialog::Accepted || !dialog.changed()) {
        return;
    }

    _resourcesShared->files().refresh();
    (void)_resourcesShared->rebuildFissionGvarRegistry();
    (void)_resourcesShared->rebuildFissionCityRegistry();
    (void)_resourcesShared->rebuildFissionPipboyRegistry();
    refreshFileBrowser();
    showStatusMessage(tr("Saved FISSION game content for '%1'.")
        .arg(QString::fromStdString(_activeProject->descriptor().displayName)));
}

void MainWindow::showFissionQuestProjectDialog() {
    if (!_activeProject || !_activeProject->isFissionMod() || !_resourcesShared) {
        return;
    }

    (void)_resourcesShared->rebuildFissionGvarRegistry();
    (void)_resourcesShared->rebuildFissionCityRegistry();
    (void)_resourcesShared->rebuildFissionPipboyRegistry();
    std::string error;
    const auto existing = project::FissionGameContentProjectStore::load(*_activeProject, &error);
    if (!existing) {
        QtDialogs::showError(this, tr("Project Quests"), QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
        return;
    }

    FissionGameContentProjectDialog dialog(
        *_activeProject, *existing, *_resourcesShared,
        FissionGameContentProjectDialog::Page::Quests, this);
    if (dialog.exec() != QDialog::Accepted || !dialog.changed()) {
        return;
    }

    _resourcesShared->files().refresh();
    (void)_resourcesShared->rebuildFissionGvarRegistry();
    (void)_resourcesShared->rebuildFissionCityRegistry();
    (void)_resourcesShared->rebuildFissionPipboyRegistry();
    refreshFileBrowser();
    showStatusMessage(tr("Saved FISSION game content for '%1'.")
        .arg(QString::fromStdString(_activeProject->descriptor().displayName)));
}

void MainWindow::showFissionHolodiskProjectDialog() {
    if (!_activeProject || !_activeProject->isFissionMod() || !_resourcesShared) {
        return;
    }

    (void)_resourcesShared->rebuildFissionGvarRegistry();
    (void)_resourcesShared->rebuildFissionCityRegistry();
    (void)_resourcesShared->rebuildFissionPipboyRegistry();
    std::string error;
    const auto existing = project::FissionGameContentProjectStore::load(*_activeProject, &error);
    if (!existing) {
        QtDialogs::showError(this, tr("Project Holodisks"), QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
        return;
    }

    FissionGameContentProjectDialog dialog(
        *_activeProject, *existing, *_resourcesShared,
        FissionGameContentProjectDialog::Page::Holodisks, this);
    if (dialog.exec() != QDialog::Accepted || !dialog.changed()) {
        return;
    }

    _resourcesShared->files().refresh();
    (void)_resourcesShared->rebuildFissionGvarRegistry();
    (void)_resourcesShared->rebuildFissionCityRegistry();
    (void)_resourcesShared->rebuildFissionPipboyRegistry();
    refreshFileBrowser();
    showStatusMessage(tr("Saved FISSION Pip-Boy content for '%1'.")
        .arg(QString::fromStdString(_activeProject->descriptor().displayName)));
}

void MainWindow::showFissionDialogueStudioDialog() {
    if (!_activeProject || !_activeProject->isFissionMod() || !_resourcesShared) {
        return;
    }

    namespace fs = std::filesystem;
    struct ScriptChoice {
        enum class Kind { ProjectSource, TargetRuntimeSource, ExternalSslSource, CompiledOnly, ReadOnlyDependency };
        QString label;
        QString displayName;
        std::string scriptName;
        Kind kind = Kind::CompiledOnly;
        resource::GameResources* sourceResources = nullptr;
        fs::path sourceVfsPath;
        fs::path sourceDiskPath;
        fs::path sourceRootPath;
        QString sourceLabel;
    };

    std::string error;
    const auto scriptProject = project::FissionScriptProjectStore::load(*_activeProject, &error);
    if (!scriptProject) {
        QtDialogs::showError(this, tr("FISSION Dialogue Studio"),
            QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
        return;
    }

    const auto sourcePathInProject = [this](const std::string& scriptName) -> std::optional<fs::path> {
        const auto relative = project::fissionScriptSourceRelativePath(scriptName);
        if (!relative) return std::nullopt;
        const auto path = _activeProject->workspace().resolveContentPath(*relative);
        if (!path || !_activeProject->workspace().isSafeContentPath(*path)) return std::nullopt;
        std::error_code ec;
        const auto status = fs::symlink_status(*path, ec);
        if (ec || status.type() != fs::file_type::regular) return std::nullopt;
        return path;
    };
    const auto projectDefinition = [&scriptProject](const std::string& name)
        -> const project::FissionScriptDefinition* {
        const auto found = std::find_if(scriptProject->scripts.begin(), scriptProject->scripts.end(),
            [&name](const auto& entry) {
                return entry.name.size() == name.size()
                    && std::equal(entry.name.begin(), entry.name.end(), name.begin(), [](unsigned char a, unsigned char b) {
                        if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a + ('a' - 'A'));
                        if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b + ('a' - 'A'));
                        return a == b;
                    });
            });
        return found == scriptProject->scripts.end() ? nullptr : &*found;
    };

    // Opening the catalogue must not refresh every mounted native directory. A
    // refresh rebuilds all VFS mounts and can take a long time for full game installs.
    // The active resource context is refreshed when mounts or project outputs change.
    const auto registryReport = _resourcesShared->rebuildFissionScriptRegistry();
    if (!registryReport.vanillaListFound || !registryReport.vanillaListValid
        || !registryReport.error.empty() || registryReport.malformedEntries != 0
        || !registryReport.collisions.empty()) {
        const std::string reason = !registryReport.error.empty()
            ? registryReport.error : "scripts.lst is missing, malformed, or contains script-index collisions";
        QtDialogs::showError(this, tr("FISSION Dialogue Studio"),
            tr("The active target's FISSION script catalogue could not be read: %1")
                .arg(QString::fromStdString(reason)));
        return;
    }

    const auto targetEntries = _resourcesShared->fissionScripts();
    std::vector<std::string> targetScriptNames;
    targetScriptNames.reserve(targetEntries.size());
    for (const auto& entry : targetEntries) targetScriptNames.push_back(entry.name);
    // Build one target SSL index. Searching the complete VFS once per scripts.lst
    // entry made the old picker quadratic on large installations.
    const auto targetSourceIndex = resource::indexScriptSources(
        _resourcesShared->files(), targetScriptNames);

    std::vector<ScriptChoice> scriptChoices;
    std::unordered_set<std::string> seenTargetNames;
    const auto addTargetScript = [&](const fission::FissionScriptEntry& entry) {
        const std::string foldedName = lowerAscii(entry.name);
        if (!seenTargetNames.insert(foldedName).second) return;

        ScriptChoice choice;
        choice.scriptName = entry.name;
        choice.displayName = QString::fromStdString(entry.name);
        if (const auto* definition = projectDefinition(entry.name)) {
            if (!definition->description.empty()) {
                choice.displayName = QStringLiteral("%1 (%2)")
                    .arg(QString::fromStdString(definition->description), QString::fromStdString(entry.name));
            }
        }

        const auto projectSource = sourcePathInProject(entry.name);
        const auto* definition = projectDefinition(entry.name);
        if (projectSource && (definition == nullptr || definition->sourceAvailable)) {
            choice.kind = ScriptChoice::Kind::ProjectSource;
            choice.label = QStringLiteral("%1  [project SSL]").arg(choice.displayName);
        } else if (definition != nullptr && !definition->sourceAvailable) {
            choice.kind = ScriptChoice::Kind::CompiledOnly;
            choice.label = QStringLiteral("%1  [imported INT only; no SSL]").arg(choice.displayName);
        } else {
            const auto matchesIt = targetSourceIndex.find(foldedName);
            const std::vector<resource::ScriptFileLocation>* matches =
                matchesIt == targetSourceIndex.end() ? nullptr : &matchesIt->second;
            if (matches != nullptr && matches->size() == 1) {
                choice.kind = ScriptChoice::Kind::TargetRuntimeSource;
                choice.sourceResources = _resourcesShared.get();
                choice.sourceVfsPath = matches->front().vfsPath;
                choice.sourceDiskPath = matches->front().diskPath;
                choice.sourceRootPath = matches->front().sourceRoot;
                choice.sourceLabel = entry.vanilla ? tr("active target") : tr("active target dependency");
                choice.label = QStringLiteral("%1  [%2 SSL source available]")
                    .arg(choice.displayName, entry.vanilla ? tr("target") : tr("dependency"));
            } else if (matches != nullptr && matches->size() > 1) {
                choice.kind = ScriptChoice::Kind::CompiledOnly;
                choice.label = QStringLiteral("%1  [multiple SSL sources; resolve ambiguity]").arg(choice.displayName);
            } else if (entry.vanilla) {
                choice.kind = ScriptChoice::Kind::CompiledOnly;
                choice.label = QStringLiteral("%1  [vanilla script; compiled INT only]").arg(choice.displayName);
            } else {
                choice.kind = ScriptChoice::Kind::ReadOnlyDependency;
                choice.label = QStringLiteral("%1  [mounted dependency; compiled INT only]").arg(choice.displayName);
            }
        }
        if (!entry.programAvailable) {
            choice.label += tr("  [INT not currently available]");
        }
        scriptChoices.push_back(std::move(choice));
    };

    for (const auto& entry : targetEntries) {
        addTargetScript(entry);
    }

    // External reference sources have independent script registries. Build one SSL
    // index per mounted source, then reconcile it with the target and source registries.
    // Never perform a full VFS listing or recursive source-tree walk inside the per-script loop.
    if (_externalResourceSources) {
        for (const auto& mountedSource : _externalResourceSources->sources()) {
            resource::GameResources* sourceResources = mountedSource.resources;
            if (sourceResources == nullptr) continue;

            const auto sourceReport = sourceResources->rebuildFissionScriptRegistry();
            const bool sourceRegistryAvailable = sourceReport.vanillaListFound
                && sourceReport.vanillaListValid && sourceReport.error.empty()
                && sourceReport.malformedEntries == 0 && sourceReport.collisions.empty();
            const auto sourceEntries = sourceResources->fissionScripts();

            std::unordered_map<std::string, std::string> candidateNames;
            candidateNames.reserve(targetScriptNames.size() + sourceEntries.size());
            for (const auto& name : targetScriptNames) candidateNames.try_emplace(lowerAscii(name), name);
            for (const auto& entry : sourceEntries) candidateNames.try_emplace(lowerAscii(entry.name), entry.name);

            std::vector<std::string> namesToIndex;
            namesToIndex.reserve(candidateNames.size());
            for (const auto& [folded, name] : candidateNames) {
                (void)folded;
                namesToIndex.push_back(name);
            }
            const auto sourceVfsIndex = resource::indexScriptSources(sourceResources->files(), namesToIndex);
            const fs::path externalRoot = mountedSource.rootPath.empty()
                ? mountedSource.selectedPath : mountedSource.rootPath;
            const auto sourceDiskIndex = resource::indexScriptSourcesInExternalRoot(externalRoot, namesToIndex);

            for (const auto& [foldedName, sourceName] : candidateNames) {
                const bool alreadyInTarget = seenTargetNames.contains(foldedName);
                if (alreadyInTarget) {
                    const auto targetChoice = std::find_if(scriptChoices.begin(), scriptChoices.end(),
                        [&foldedName](const ScriptChoice& candidate) {
                            return lowerAscii(candidate.scriptName) == foldedName;
                        });
                    if (targetChoice == scriptChoices.end()
                        || targetChoice->kind == ScriptChoice::Kind::ProjectSource
                        || targetChoice->kind == ScriptChoice::Kind::TargetRuntimeSource) {
                        continue;
                    }
                }

                std::vector<resource::ScriptFileLocation> sourceMatches;
                if (const auto found = sourceVfsIndex.find(foldedName); found != sourceVfsIndex.end()) {
                    sourceMatches = found->second;
                }
                if (const auto found = sourceDiskIndex.find(foldedName); found != sourceDiskIndex.end()) {
                    for (const auto& diskMatch : found->second) {
                        const fs::path normalizedDisk = diskMatch.file.lexically_normal();
                        const bool duplicate = std::any_of(sourceMatches.begin(), sourceMatches.end(),
                            [&normalizedDisk](const auto& existing) {
                                return !existing.diskPath.empty()
                                    && existing.diskPath.lexically_normal() == normalizedDisk;
                            });
                        if (duplicate) continue;
                        resource::ScriptFileLocation location;
                        location.diskPath = diskMatch.file;
                        location.sourceRoot = diskMatch.sourceRoot;
                        sourceMatches.push_back(std::move(location));
                    }
                }

                const auto sourceEntry = std::find_if(sourceEntries.begin(), sourceEntries.end(),
                    [&foldedName](const auto& entry) { return lowerAscii(entry.name) == foldedName; });
                const bool listedBySource = sourceEntry != sourceEntries.end();
                if (sourceMatches.empty() && !listedBySource) continue;

                ScriptChoice choice;
                choice.scriptName = sourceName;
                choice.displayName = QString::fromStdString(sourceName);
                choice.sourceResources = sourceResources;
                choice.sourceLabel = QString::fromStdString(mountedSource.name);

                if (sourceMatches.size() == 1
                    && (!sourceMatches.front().diskPath.empty() || !sourceMatches.front().vfsPath.empty())) {
                    choice.sourceDiskPath = sourceMatches.front().diskPath;
                    choice.sourceRootPath = sourceMatches.front().sourceRoot.empty()
                        ? choice.sourceDiskPath.parent_path() : sourceMatches.front().sourceRoot;
                    choice.sourceVfsPath = sourceMatches.front().vfsPath;
                    if (alreadyInTarget) {
                        choice.kind = ScriptChoice::Kind::TargetRuntimeSource;
                        choice.label = QStringLiteral("%1  [SSL source in %2 - copy for active target script]")
                            .arg(choice.displayName, choice.sourceLabel);
                    } else if (!choice.sourceDiskPath.empty()) {
                        choice.kind = ScriptChoice::Kind::ExternalSslSource;
                        choice.label = QStringLiteral("%1  [SSL source in %2 - import]")
                            .arg(choice.displayName, choice.sourceLabel);
                    } else {
                        choice.kind = ScriptChoice::Kind::CompiledOnly;
                        choice.label = QStringLiteral("%1  [%2: archive-only SSL source]")
                            .arg(choice.displayName, choice.sourceLabel);
                    }
                } else if (sourceMatches.size() > 1) {
                    choice.kind = ScriptChoice::Kind::CompiledOnly;
                    choice.label = QStringLiteral("%1  [%2: multiple SSL sources]")
                        .arg(choice.displayName, choice.sourceLabel);
                } else {
                    choice.kind = ScriptChoice::Kind::CompiledOnly;
                    choice.label = sourceRegistryAvailable
                        ? QStringLiteral("%1  [%2: compiled only or archive-only SSL]")
                            .arg(choice.displayName, choice.sourceLabel)
                        : QStringLiteral("%1  [%2: source script registry unavailable]")
                            .arg(choice.displayName, choice.sourceLabel);
                }
                scriptChoices.push_back(std::move(choice));
            }
        }
    }

    if (scriptChoices.empty()) {
        QtDialogs::showWarning(this, tr("FISSION Dialogue Studio"),
            tr("No scripts were found in the active target or mounted reference sources."));
        return;
    }

    std::sort(scriptChoices.begin(), scriptChoices.end(), [](const auto& left, const auto& right) {
        return left.label.compare(right.label, Qt::CaseInsensitive) < 0;
    });
    QStringList choices;
    for (const auto& choice : scriptChoices) choices.push_back(choice.label);
    bool accepted = false;
    const QString selected = QInputDialog::getItem(this, tr("FISSION Dialogue Studio"),
        tr("Choose a script. Target scripts retain their vanilla indices; mounted SSL sources can be imported into this project."),
        choices, 0, true, &accepted);
    if (!accepted) return;
    const auto selectedIt = std::find_if(scriptChoices.begin(), scriptChoices.end(),
        [&selected](const ScriptChoice& choice) {
            return choice.label == selected
                || QString::fromStdString(choice.scriptName).compare(selected, Qt::CaseInsensitive) == 0;
        });
    if (selectedIt == scriptChoices.end()) return;
    ScriptChoice choice = *selectedIt;

    if (choice.kind == ScriptChoice::Kind::CompiledOnly
        && choice.sourceResources != nullptr && choice.sourceResources != _resourcesShared.get()) {
        QtDialogs::showWarning(this, tr("SSL Source Required"),
            tr("'%1' exists only in the external reference source '%2'. Its compiled .int program is not registered in the active target, and no unique loose SSL source was found.\n\n"
               "Mount the script source folder or import an available SSL source before using it in this project.")
                .arg(QString::fromStdString(choice.scriptName), choice.sourceLabel));
        return;
    }
    if (choice.kind == ScriptChoice::Kind::CompiledOnly
        || choice.kind == ScriptChoice::Kind::ReadOnlyDependency) {
        QMessageBox previewOnly(QMessageBox::Information, tr("Compiled Script - Dialogue Preview"),
            tr("'%1' is registered in the active target catalogue, but MUCK does not have editable SSL source for it.\n\n"
               "You can still use Dialogue Studio to preview the registered head, author project dialogue text and generate its .msg file. The compiled .int and its existing talk_p_proc will not be changed; the generated SSL include must be integrated manually if source later becomes available.")
                .arg(QString::fromStdString(choice.scriptName)),
            QMessageBox::Yes | QMessageBox::Cancel, this);
        previewOnly.setDefaultButton(QMessageBox::Cancel);
        if (previewOnly.exec() != QMessageBox::Yes) return;
    }

    if (choice.kind == ScriptChoice::Kind::TargetRuntimeSource) {
        const auto sourceRelative = project::fissionScriptSourceRelativePath(choice.scriptName);
        const auto destination = sourceRelative ? _activeProject->workspace().resolveContentPath(*sourceRelative) : std::nullopt;
        if (!destination || !_activeProject->workspace().isSafeContentPath(*destination)) {
            QtDialogs::showError(this, tr("Import Target SSL Source"),
                tr("The project source path for '%1' is not safe.").arg(QString::fromStdString(choice.scriptName)));
            return;
        }
        std::error_code ec;
        const auto status = fs::symlink_status(*destination, ec);
        if (ec != std::errc::no_such_file_or_directory && ec) {
            QtDialogs::showError(this, tr("Import Target SSL Source"),
                tr("Could not inspect the project source path: %1").arg(QString::fromStdString(ec.message())));
            return;
        }
        if (!ec && status.type() != fs::file_type::not_found) {
            QtDialogs::showWarning(this, tr("Source Already Exists"),
                tr("The project already contains a source file for '%1'. Reopen Dialogue Studio to use it.")
                    .arg(QString::fromStdString(choice.scriptName)));
            return;
        }
        std::string sourceContents;
        if (choice.sourceResources != nullptr && !choice.sourceVfsPath.empty()) {
            const auto bytes = choice.sourceResources->files().readRawBytes(choice.sourceVfsPath);
            if (bytes) {
                sourceContents.assign(reinterpret_cast<const char*>(bytes->data()), bytes->size());
            }
        }
        if (sourceContents.empty() && !choice.sourceDiskPath.empty()) {
            std::ifstream input(choice.sourceDiskPath, std::ios::binary);
            if (input) {
                sourceContents.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
                if (input.bad()) sourceContents.clear();
            }
        }
        if (sourceContents.empty()) {
            QtDialogs::showError(this, tr("Import Target SSL Source"),
                tr("The mounted SSL source for '%1' could not be read.").arg(QString::fromStdString(choice.scriptName)));
            return;
        }
        QSaveFile output(QString::fromStdString(destination->string()));
        if (!output.open(QIODevice::WriteOnly)
            || output.write(sourceContents.data(), static_cast<qint64>(sourceContents.size()))
                != static_cast<qint64>(sourceContents.size())
            || !output.commit()) {
            QtDialogs::showError(this, tr("Import Target SSL Source"),
                tr("Could not copy the SSL source into the project: %1").arg(output.errorString()));
            return;
        }
        _resourcesShared->files().refresh();
        showStatusMessage(tr("Imported SSL source for '%1' into the project without changing its active runtime index. Include files may need to be imported separately.")
            .arg(QString::fromStdString(choice.scriptName)));
        choice.kind = ScriptChoice::Kind::ProjectSource;
    }

    if (choice.kind == ScriptChoice::Kind::ExternalSslSource) {
        if (choice.sourceDiskPath.empty() || choice.sourceRootPath.empty()) {
            QtDialogs::showWarning(this, tr("SSL Source Unavailable"),
                tr("The SSL source is inside an archive and cannot currently be dependency-scanned as a source tree. Extract or mount its source folder, then retry."));
            return;
        }

        std::vector<fs::path> additionalRoots = _settings
            ? _settings->getScriptSourcePaths() : std::vector<fs::path>{};
        auto rawAnalysis = fission::FissionScriptDependencyAnalyzer::analyze(
            choice.sourceDiskPath, choice.sourceRootPath, additionalRoots);
        std::vector<std::string> probeSymbols;
        probeSymbols.reserve(rawAnalysis.dependencies.size());
        for (const auto& dependency : rawAnalysis.dependencies) probeSymbols.push_back(dependency.symbol);
        std::vector<fs::path> includeRoots{ choice.sourceRootPath };
        includeRoots.insert(includeRoots.end(), additionalRoots.begin(), additionalRoots.end());
        const auto preprocessed = FissionScriptCompiler::preprocessForDependencyAnalysis(
            choice.sourceDiskPath, includeRoots, probeSymbols);
        fission::FissionScriptDependencyAnalysis analysis;
        if (preprocessed.success) {
            analysis = fission::FissionScriptDependencyAnalyzer::analyzePreprocessed(
                choice.sourceDiskPath, choice.sourceRootPath, additionalRoots, probeSymbols, preprocessed.output);
        } else {
            analysis = std::move(rawAnalysis);
            analysis.preprocessingAttempted = true;
            analysis.warnings.push_back("Bundled sslc preprocessing failed: " + preprocessed.error);
            analysis.complete = false;
        }
        const auto compatibility = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
            analysis, *choice.sourceResources, *_resourcesShared, _activeProject->descriptor().internalName);
        const auto plan = fission::FissionScriptDependencyImportPlanner::build(
            analysis, compatibility, *choice.sourceResources, *_resourcesShared, *_activeProject);
        if (!plan.executionReady || !plan.blockers.empty()) {
            QMessageBox blocked(QMessageBox::Warning, tr("SSL Import Is Not Ready"),
                tr("The source '%1' was found in %2, but its supported dependency plan is not safe to execute yet.")
                    .arg(QString::fromStdString(choice.scriptName), choice.sourceLabel), QMessageBox::Ok, this);
            blocked.setDetailedText(QString::fromStdString(plan.toText()));
            blocked.exec();
            return;
        }

        const auto programRelative = project::fissionScriptProgramRelativePath(choice.scriptName);
        const auto programPath = programRelative ? _activeProject->workspace().resolveContentPath(*programRelative) : std::nullopt;
        if (!programPath || !_activeProject->workspace().isSafeContentPath(*programPath)) {
            QtDialogs::showError(this, tr("SSL Import Blocked"),
                tr("The project compiled-program path for '%1' is not safe.")
                    .arg(QString::fromStdString(choice.scriptName)));
            return;
        }
        bool replaceExistingProgram = false;
        {
            std::error_code ec;
            const auto status = fs::symlink_status(*programPath, ec);
            if (ec != std::errc::no_such_file_or_directory && ec) {
                QtDialogs::showError(this, tr("SSL Import Blocked"),
                    tr("Could not inspect the existing compiled-program path: %1").arg(QString::fromStdString(ec.message())));
                return;
            }
            if (!ec && status.type() != fs::file_type::not_found) {
                if (status.type() != fs::file_type::regular) {
                    QtDialogs::showError(this, tr("SSL Import Blocked"),
                        tr("The project compiled-program path for '%1' is not a regular file.")
                            .arg(QString::fromStdString(choice.scriptName)));
                    return;
                }
                replaceExistingProgram = true;
            }
        }
        QString confirmationText = tr("Import '%1' from %2? MUCK will stage the source and supported dependencies, remap verified resource identities, compile it, then register the project script.")
            .arg(QString::fromStdString(choice.scriptName), choice.sourceLabel);
        if (replaceExistingProgram) {
            confirmationText += tr("\n\nAn existing project .int file will be replaced by the newly compiled target-compatible program. The existing file is preserved until the import transaction commits.");
        }
        QMessageBox confirm(QMessageBox::Question, tr("Import SSL Source"), confirmationText,
            QMessageBox::Yes | QMessageBox::Cancel, this);
        confirm.setDefaultButton(QMessageBox::Cancel);
        confirm.setDetailedText(QString::fromStdString(plan.toText()));
        if (confirm.exec() != QMessageBox::Yes) return;

        const FissionScriptImportTargetValidator validateTarget = [this](
            std::string_view scriptName,
            int plannedScriptIndex,
            const std::vector<std::pair<int, std::string>>& plannedGvarSlots,
            std::string& validationError) {
            if (!_resourcesShared) {
                validationError = "the target resource registries are unavailable.";
                return false;
            }
            _resourcesShared->files().refresh();
            const auto report = _resourcesShared->rebuildFissionScriptRegistry();
            if (!report.vanillaListFound || !report.vanillaListValid || !report.error.empty()
                || report.malformedEntries != 0 || !report.collisions.empty()) {
                validationError = "the mounted script registry is missing, malformed, or has hash collisions.";
                return false;
            }
            const auto currentIndex = project::fissionScriptIndex(scriptName, report.vanillaScriptCount);
            if (!currentIndex || *currentIndex != plannedScriptIndex || _resourcesShared->fissionScriptByName(scriptName)) {
                validationError = "the target script index or registration for '" + std::string(scriptName) + "' changed after planning.";
                return false;
            }
            if (!plannedGvarSlots.empty()) {
                const auto gvarReport = _resourcesShared->rebuildFissionGvarRegistry();
                if (!gvarReport.vanillaFileFound || !gvarReport.vanillaSectionFound || !gvarReport.error.empty()
                    || gvarReport.malformedModEntries != 0 || !gvarReport.collisions.empty()) {
                    validationError = "the mounted GVAR registry is missing, malformed, or has hashed-slot collisions.";
                    return false;
                }
                for (const auto& [index, identity] : plannedGvarSlots) {
                    if (_resourcesShared->fissionGvar(index)) {
                        validationError = "the proposed GVAR slot for '" + identity + "' is no longer free.";
                        return false;
                    }
                }
            }
            return true;
        };
        const auto importResult = FissionScriptDependencyImporter::execute(
            plan, *_activeProject, validateTarget, replaceExistingProgram);
        if (!importResult.success) {
            QtDialogs::showError(this, tr("SSL Import Failed"),
                QString::fromUtf8(importResult.error.data(), static_cast<qsizetype>(importResult.error.size())));
            return;
        }
        _resourcesShared->files().refresh();
        (void)_resourcesShared->rebuildFissionScriptRegistry();
        (void)_resourcesShared->rebuildFissionGvarRegistry();
        refreshFileBrowser();
        const auto registered = _resourcesShared->fissionScriptByName(choice.scriptName);
        if (!registered) {
            QtDialogs::showWarning(this, tr("SSL Imported"),
                tr("The script was imported, but its new runtime registration could not be resolved. Reopen the project script catalogue before opening Dialogue Studio."));
            return;
        }
        showStatusMessage(tr("Imported SSL script '%1' and its supported dependencies into the project.")
            .arg(QString::fromStdString(choice.scriptName)));
    }

    const auto registered = _resourcesShared->fissionScriptByName(choice.scriptName);
    if (!registered) {
        QtDialogs::showError(this, tr("FISSION Dialogue Studio"),
            tr("Script '%1' is not present in the active FISSION script catalogue.")
                .arg(QString::fromStdString(choice.scriptName)));
        return;
    }
    const QString displayName = choice.displayName.isEmpty()
        ? QString::fromStdString(choice.scriptName) : choice.displayName;
    FissionDialogueEditorDialog dialog(*_activeProject, choice.scriptName, registered->index,
        displayName, _resourcesShared.get(), this);
    dialog.exec();
}

void MainWindow::showFissionNpcPresentationProjectDialog() {
    if (!_activeProject || !_activeProject->isFissionMod() || !_resourcesShared) {
        return;
    }

    (void)_resourcesShared->rebuildFissionArtRegistry();
    (void)_resourcesShared->rebuildFissionScriptRegistry();
    (void)_resourcesShared->rebuildFissionGvarRegistry();
    (void)_resourcesShared->rebuildFissionCityRegistry();
    (void)_resourcesShared->rebuildFissionPipboyRegistry();

    std::string error;
    const auto existing = project::FissionGameContentProjectStore::load(*_activeProject, &error);
    if (!existing) {
        QtDialogs::showError(this, tr("Project NPC Presentation"),
            QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
        return;
    }

    FissionGameContentProjectDialog dialog(
        *_activeProject, *existing, *_resourcesShared,
        FissionGameContentProjectDialog::Page::NpcPresentation, this);
    dialog.setMountedResourceContext(_resourcesShared, _externalResourceSources.get());
    if (dialog.exec() != QDialog::Accepted || !dialog.changed()) {
        return;
    }

    _resourcesShared->files().refresh();
    (void)_resourcesShared->rebuildFissionArtRegistry();
    (void)_resourcesShared->rebuildFissionScriptRegistry();
    (void)_resourcesShared->rebuildFissionGvarRegistry();
    refreshFileBrowser();
    showStatusMessage(tr("Saved FISSION NPC presentation for '%1'.")
        .arg(QString::fromStdString(_activeProject->descriptor().displayName)));
}

void MainWindow::showProjectPropertiesDialog() {
    if (!_activeProject) {
        return;
    }

    ProjectPropertiesDialog dialog(_activeProject->descriptor(), _activeProject->workspace(), this);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    std::optional<project::ProjectDescriptor> updatedDescriptor = dialog.takeUpdatedDescriptor();
    std::optional<project::TargetInstallation> updatedInstallation = dialog.takeUpdatedTargetInstallation();
    if (!updatedDescriptor) {
        return;
    }

    try {
        project::Project updated = project::Project::create(
            std::move(*updatedDescriptor), _activeProject->workspace().rootPath());
        std::string error;
        std::optional<std::vector<std::filesystem::path>> updatedTargetDataPaths;
        std::optional<project::TargetInstallation> previousInstallation;
        bool targetInstallationRecordUpdated = false;
        if (updatedInstallation) {
            const auto report = resource::validateTargetInstallation(updatedInstallation->rootPath, updated.targetProfile());
            if (!report.valid || updatedInstallation->game != updated.targetProfile().baseGame) {
                QtDialogs::showError(this, tr("Invalid Target Installation"),
                    QString::fromStdString(report.valid
                        ? "The selected installation identity does not match the project's target profile"
                        : report.error));
                return;
            }
            updatedInstallation->rootPath = report.rootPath;
            previousInstallation = project::TargetInstallationStore::load(_activeProject->workspace(), &error);
            if (!previousInstallation) {
                QMessageBox::warning(this, tr("Could Not Preserve Target Installation"),
                    QString::fromStdString(error.empty()
                        ? "The project's existing target installation record could not be read."
                        : error));
                return;
            }

            // Re-selecting the same verified installation is not a resource-context change.
            // Avoid closing the current map or rebuilding every resource panel unnecessarily.
            if (*previousInstallation == *updatedInstallation) {
                updatedInstallation.reset();
                previousInstallation.reset();
            } else {
                // Persist the new local record before asking to close the current map. If the
                // write fails, the editor remains exactly as it was. If the user cancels the
                // map-save prompt, restore the old record before returning.
                if (!project::TargetInstallationStore::save(updated.workspace(), *updatedInstallation, &error)) {
                    QMessageBox::warning(this, tr("Could Not Save Target Installation"), QString::fromStdString(error));
                    return;
                }
                targetInstallationRecordUpdated = true;
                if (hasActiveMap() && !prepareForProjectSwitch()) {
                    std::string restoreError;
                    if (!project::TargetInstallationStore::save(updated.workspace(), *previousInstallation, &restoreError)) {
                        QtDialogs::showError(this, tr("Could Not Restore Target Installation"),
                            QString::fromStdString("The installation change was cancelled, but the previous record could not be restored: " + restoreError));
                    }
                    return;
                }
                updatedTargetDataPaths = report.dataPaths;
            }
        }
        if (!updated.save(&error)) {
            if (targetInstallationRecordUpdated && previousInstallation) {
                std::string restoreError;
                if (!project::TargetInstallationStore::save(updated.workspace(), *previousInstallation, &restoreError)) {
                    error += "\nThe previous target installation could not be restored: " + restoreError;
                }
            }
            QMessageBox::warning(this, tr("Could Not Save Project Properties"),
                QString::fromUtf8(error.data(), static_cast<qsizetype>(error.size())));
            return;
        }

        _activeProject = std::move(updated);
        if (updatedTargetDataPaths) {
            _activeProjectTargetDataPaths = std::move(*updatedTargetDataPaths);
            rebuildGameResourcesFromSettings();
        }
        updateProjectActions();
        updateWindowTitle();
        recordLastProject(*_activeProject);
        refreshFileBrowser();
        showStatusMessage(tr("Saved properties for project '%1'.")
            .arg(QString::fromStdString(_activeProject->descriptor().displayName)));
    } catch (const std::exception& exception) {
        QMessageBox::warning(this, tr("Invalid Project Properties"), QString::fromUtf8(exception.what()));
    }
}

void MainWindow::closeActiveProject() {
    if (!_activeProject) {
        return;
    }

    if (!prepareForProjectSwitch()) {
        return;
    }
    const QString projectName = QString::fromStdString(_activeProject->descriptor().displayName);
    _activeProject.reset();
    _activeProjectTargetDataPaths.clear();
    restoreExternalResourceSourcesForActiveProject();
    rebuildGameResourcesFromSettings();
    updateProjectActions();
    updateWindowTitle();
    showStatusMessage(tr("Closed project '%1'.").arg(projectName));
}

void MainWindow::updateProjectActions() {
    const bool hasProject = _activeProject.has_value();
    if (_closeProjectAction != nullptr) {
        _closeProjectAction->setEnabled(hasProject);
    }
    if (_projectPropertiesAction != nullptr) {
        _projectPropertiesAction->setEnabled(hasProject);
    }
    if (_fissionMapProjectAction != nullptr) {
        _fissionMapProjectAction->setEnabled(_activeProject && _activeProject->isFissionMod());
    }
    if (_fissionProtoProjectAction != nullptr) {
        _fissionProtoProjectAction->setEnabled(_activeProject && _activeProject->isFissionMod());
    }
    if (_fissionScriptProjectAction != nullptr) {
        _fissionScriptProjectAction->setEnabled(_activeProject && _activeProject->isFissionMod());
    }
    if (_fissionDialogueProjectAction != nullptr) {
        _fissionDialogueProjectAction->setEnabled(_activeProject && _activeProject->isFissionMod());
    }
    if (_fissionGvarProjectAction != nullptr) {
        _fissionGvarProjectAction->setEnabled(_activeProject && _activeProject->isFissionMod());
    }
    if (_fissionQuestProjectAction != nullptr) {
        _fissionQuestProjectAction->setEnabled(_activeProject && _activeProject->isFissionMod());
    }
    if (_fissionHolodiskProjectAction != nullptr) {
        _fissionHolodiskProjectAction->setEnabled(_activeProject && _activeProject->isFissionMod());
    }
    if (_fissionNpcPresentationProjectAction != nullptr) {
        _fissionNpcPresentationProjectAction->setEnabled(_activeProject && _activeProject->isFissionMod());
    }
}

void MainWindow::showPreferences() {
    SettingsDialog dialog(_settings, this);

    connect(&dialog, &SettingsDialog::settingsSaved, this, [this](bool dataPathsChanged) {
        if (dataPathsChanged && !_activeProject) {
            rebuildGameResourcesFromSettings();
        } else if (dataPathsChanged && _activeProject) {
            showStatusMessage(tr("Default game data sources were updated. They will be used when no project is open; this project remains on its configured target installation."));
        }
        applySelectionColorsToEditor();

        // Keep the View-menu toggle and the live editor in step with the dialog's edge-scroll choice.
        // Block the action's signal so re-checking it doesn't loop back into another settings save.
        if (_edgeScrollAction && _settings) {
            const QSignalBlocker block(_edgeScrollAction);
            _edgeScrollAction->setChecked(_settings->getEdgeScrollEnabled());
        }
        if (_currentEditorWidget && _settings) {
            _currentEditorWidget->setEdgeScrollEnabled(_settings->getEdgeScrollEnabled());
            _currentEditorWidget->setModToolsAvailable(modToolsConfigured());
        }
    });

    int result = dialog.exec();

    if (result == QDialog::Accepted) {
        spdlog::debug("Settings dialog closed with changes");
    } else {
        spdlog::debug("Settings dialog cancelled");
    }

    showFileBrowserPanel();
}

void MainWindow::showAbout() {
    AboutDialog dialog(this);
    dialog.exec();
}

// ------------------------------------------------------------------------------ mod tools

namespace {

    QString pidText(quint32 pid) {
        return "0x" + QString::number(pid, 16).toUpper().rightJustified(8, u'0');
    }

    /// A mod-tools command, waited for under a wait cursor.
    ModToolResult runWithWaitCursor(ModToolsRunner& runner, const QStringList& args) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        ModToolResult result = runner.runAndWait(args);
        QApplication::restoreOverrideCursor();
        return result;
    }

    const QString AFTER_APPLY = "Tools > Apply New Art puts it in the palette and the game.";

} // namespace

bool MainWindow::modToolsConfigured() const {
    return _settings && !ModToolsRunner::resolveRoot(_settings->getModToolsRoot()).empty();
}

std::unique_ptr<ModToolsRunner> MainWindow::makeModToolsRunner() {
    if (!modToolsConfigured()) {
        const bool openPreferences = QtDialogs::showQuestion(this, "Mod Tools",
            "The Tools menu runs your mod's own tools: tools/gecko_assets.py in the mod folder, "
            "with Python.\n\nSet the mod folder in File > Preferences > Mod Tools. Open Preferences now?");
        if (openPreferences) {
            showPreferences();
        }
        if (!modToolsConfigured()) {
            return nullptr;
        }
    }
    return std::make_unique<ModToolsRunner>(ModToolsRunner::resolveRoot(_settings->getModToolsRoot()),
        _settings->getPythonExecutable());
}

void MainWindow::showAddSceneryDialog() {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return;
    }
    AddSceneryDialog dialog(runner.get(), this);
    dialog.exec();
    if (dialog.piecesMade() > 0) {
        showStatusMessage(QString("%1 new piece(s) made. %2").arg(dialog.piecesMade()).arg(AFTER_APPLY));
    }
}

void MainWindow::showCutBuildingDialog() {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return;
    }
    CutBuildingDialog dialog(runner.get(), this);
    dialog.exec();
    if (dialog.buildingsMade() > 0) {
        showStatusMessage(QString("%1 building(s) cut into walls. Tools > Apply New Art puts them in the game; "
                                  "then Edit > Stamp Pattern > Custom.")
                              .arg(dialog.buildingsMade()));
    }
}

void MainWindow::showMakeTilesDialog() {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return;
    }
    MakeTilesDialog dialog(runner.get(), this);
    dialog.exec();
    if (dialog.tilesMade() > 0) {
        showStatusMessage(QString("%1 new tile(s) made. Tools > Apply New Art puts them in the tile palette and the game.")
                              .arg(dialog.tilesMade()));
    }
}

void MainWindow::showMakeCritterDialog() {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return;
    }
    const ModToolResult info = runWithWaitCursor(*runner, { "critter-info" });
    if (!info.ok || !info.json.value("available").toBool()) {
        QtDialogs::showWarning(this, "Make Critter from 3D Model",
            info.ok ? info.json.value("problem").toString()
                    : "The mod tools didn't answer:\n\n" + info.error);
        return;
    }
    MakeCritterDialog dialog(runner.get(), this);
    dialog.exec();
    if (dialog.crittersStarted() > 0) {
        showStatusMessage(QString("%1 critter(s) building in their own window. When it says FINISHED, Tools > Apply "
                                  "New Art puts them in the game.")
                              .arg(dialog.crittersStarted()));
    }
}

void MainWindow::showMakeTalkingHeadDialog() {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return;
    }
    const ModToolResult info = runWithWaitCursor(*runner, { "critter-info" }); // the same 3D kit
    if (!info.ok || !info.json.value("available").toBool()) {
        QtDialogs::showWarning(this, "Make Talking Head from 3D Model",
            info.ok ? info.json.value("problem").toString().replace("Make Critter", "Make Talking Head")
                    : "The mod tools didn't answer:\n\n" + info.error);
        return;
    }
    MakeTalkingHeadDialog dialog(runner.get(), this);
    dialog.exec();
    if (dialog.headsMade() > 0) {
        showStatusMessage(QString("%1 talking head(s) in your mod. Tools > Apply New Art puts them in the game.")
                              .arg(dialog.headsMade()));
    }
}

void MainWindow::showDialogueEditor(std::shared_ptr<MapObject> critter) {
    Map* map = _currentEditorWidget ? _currentEditorWidget->getMap() : nullptr;
    if (!critter || !map) {
        return;
    }

    // FISSION Critter dialogue is the native script assigned in the Critter PRO.
    // Keep the visual DLG/Mod Tools workflow below for existing non-FISSION projects.
    if (_activeProject && _activeProject->isFissionMod()) {
        const Pro* critterPro = resources().loadPro(critter->pro_pid);
        if (critterPro == nullptr || critterPro->type() != Pro::OBJECT_TYPE::CRITTER) {
            QtDialogs::showWarning(this, tr("FISSION Dialogue"),
                tr("The selected map object does not resolve to a Critter prototype."));
            return;
        }

        const auto programIndex = project::fissionScriptProgramIndexFromProtoSid(
            critterPro->commonItemData.SID);
        if (!programIndex) {
            QtDialogs::showWarning(this, tr("FISSION Dialogue"),
                tr("This Critter has no valid native FISSION script assigned in its PRO file. "
                   "Assign a project script in Project > Objects before editing its dialogue."));
            return;
        }

        const auto script = resources().fissionScript(*programIndex);
        if (!script) {
            QtDialogs::showWarning(this, tr("FISSION Dialogue"),
                tr("The Critter's PRO references script index %1, but that index is not present in the "
                   "active FISSION script catalogue. Check the project's script registrations.")
                    .arg(*programIndex));
            return;
        }

        const auto sourceRelative = project::fissionScriptSourceRelativePath(script->name);
        bool hasProjectSource = false;
        if (sourceRelative) {
            const auto sourcePath = _activeProject->workspace().resolveContentPath(*sourceRelative);
            if (sourcePath && _activeProject->workspace().isSafeContentPath(*sourcePath)) {
                std::error_code sourceError;
                const auto sourceStatus = std::filesystem::symlink_status(*sourcePath, sourceError);
                hasProjectSource = !sourceError && sourceStatus.type() == std::filesystem::file_type::regular;
            }
        }

        QString critterName = QString::fromStdString(script->name);
        if (const auto message = resources().fissionProtoMessage(
                Pro::OBJECT_TYPE::CRITTER, static_cast<int>(critterPro->header.message_id))) {
            if (!message->text.empty()) critterName = QString::fromStdString(message->text);
        }
        if (!hasProjectSource) {
            showStatusMessage(tr("Opening dialogue preview for '%1'. No project-local SSL source is available, so the existing program and talk_p_proc will remain unchanged.")
                .arg(QString::fromStdString(script->name)));
        } else {
            showStatusMessage(tr("Opening FISSION Dialogue Studio for '%1'.").arg(QString::fromStdString(script->name)));
        }
        FissionDialogueEditorDialog dialog(*_activeProject, script->name, *programIndex, critterName, _resourcesShared.get(), this);
        dialog.exec();
        return;
    }

    auto runner = makeModToolsRunner();
    if (!runner) {
        return;
    }
    const ModToolResult info = runWithWaitCursor(*runner, { "dialogue-info" });
    if (!info.ok || !info.json.value("available").toBool()) {
        QtDialogs::showWarning(this, "Dialogue",
            info.ok ? info.json.value("problem").toString() : "The mod tools didn't answer:\n\n" + info.error);
        return;
    }
    // its script now: the program its map script runs, by scripts.lst's name
    QString script;
    int current = -1;
    if (critter->map_scripts_pid != -1) {
        const auto sid = static_cast<uint32_t>(critter->map_scripts_pid);
        const int section = MapScript::sidSection(sid);
        if (section >= 0 && section < Map::SCRIPT_SECTIONS) {
            for (const auto& s : map->getMapFile().map_scripts[section]) {
                if (s.pid == sid) {
                    current = static_cast<int>(s.script_id);
                    auto* lst = resources().repository().load<Lst>(ResourcePaths::Lst::SCRIPTS);
                    if (lst && s.script_id < lst->list().size()) {
                        script = QString::fromStdString(lst->list().at(s.script_id)).section('.', 0, 0).trimmed();
                    } else {
                        QtDialogs::showWarning(this, "Dialogue", QString("Its script, number %1, is not in the game's "
                                                                         "script list (Apply New Art brings a new one in).")
                                                                     .arg(s.script_id));
                        return;
                    }
                    break;
                }
            }
        }
    }
    QString name;
    if (const Pro* pro = resources().loadPro(critter->pro_pid)) {
        if (Msg* msg = ProHelper::msgFile(resources(), pro->type())) {
            name = QString::fromStdString(msg->message(pro->header.message_id).text);
        }
    }
    const DialogueEditorDialog::Where where{ critter->pro_pid, QString::fromStdString(map->filename()), critter->position,
        static_cast<int>(critter->elevation) };
    DialogueEditorDialog dialog(runner.get(), script, name, critter->frm_pid, this, where);
    dialog.exec();
    // a person the mod gives a script as the game runs needs none on the map
    if (dialog.savedIndex() >= 0 && dialog.savedIndex() != current && !dialog.isGivenByGame()) {
        _currentEditorWidget->attachScript(critter, static_cast<int>(MapScript::ScriptType::CRITTER),
            static_cast<uint32_t>(dialog.savedIndex()));
        showStatusMessage(QString("The critter has its conversation's script, %1. Save the map; Tools > Apply New Art "
                                  "puts the script in the game.")
                              .arg(dialog.savedScript()));
    }
}

void MainWindow::showTownLabelDialog() {
    // needs only the game gecko has open: the mod folder, if there is one, is where Save suggests
    TownLabelDialog dialog(resources(), ModToolsRunner::resolveRoot(_settings->getModToolsRoot()), this);
    dialog.exec();
}

void MainWindow::showMapMaker() {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return;
    }
    const QString title = "Make World Map from Picture";
    const ModToolResult info = runWithWaitCursor(*runner, { "map-maker-info" });
    if (!info.ok || !info.json.value("available").toBool()) {
        QtDialogs::showWarning(this, title,
            info.ok ? info.json.value("problem").toString()
                    : "The mod tools didn't answer:\n\n" + info.error);
        return;
    }
    QString error;
    if (!runner->startWindow({ "map-maker" }, &error)) {
        QtDialogs::showError(this, title, error);
        return;
    }
    showStatusMessage("The Fallout Map Maker is opening in a window of its own.");
}

void MainWindow::applyNewArt() {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return;
    }
    const ModToolResult info = runWithWaitCursor(*runner, { "info" });
    if (!info.ok) {
        QtDialogs::showWarning(this, "Apply New Art", "The mod tools didn't answer:\n\n" + info.error);
        return;
    }
    if (info.json.value("browse_session").toBool()) {
        QtDialogs::showWarning(this, "Apply New Art",
            "This M.U.C.K. is open on another game (a gecko_browse launcher). Close it so your mod's "
            "settings come back, then use Apply New Art from the M.U.C.K. open on your mod.");
        return;
    }
    const QJsonArray running = info.json.value("games_running").toArray();
    if (!running.isEmpty()) {
        QStringList names;
        for (const auto& name : running) {
            names << name.toString();
        }
        QtDialogs::showWarning(this, "Apply New Art",
            QString("The game is running (%1). Close it first: a deploy replaces the files it is reading.")
                .arg(names.join(", ")));
        return;
    }

    const int pending = info.json.value("pending").toInt();
    const bool haveMap = hasActiveMap() && _currentEditorWidget->getMap();
    QString question = pending > 0
        ? QString("%1 new piece(s) or name change(s) are waiting to go in.").arg(pending)
        : QString("Nothing new was made since the last Apply; this deploys the mod as it is.");
    question += "\n\nM.U.C.K. will " + QString(haveMap ? "save this map, " : "")
        + "close, and deploy the mod in a console window (gen_ids, deploy, scenery_text, deploy, "
          "repack_art, validate). Then it opens again"
        + (haveMap ? QString(" on %1").arg(QString::fromStdString(_currentEditorWidget->getMap()->filename())) : QString())
        + ".\n\nGo ahead?";
    if (!QtDialogs::showQuestion(this, "Apply New Art", question)) {
        return;
    }

    QString mapPath;
    if (haveMap) {
        if (_mapModified) {
            if (!_currentEditorWidget->saveMap(writableMapsDir())) {
                return; // save cancelled or failed: stay open, nothing started
            }
            handleMapSaved();
        }
        const std::filesystem::path path = _currentEditorWidget->getMap()->path();
        std::error_code ec;
        if (path.is_absolute() && std::filesystem::exists(path, ec)) {
            mapPath = QString::fromStdU16String(path.u16string());
        }
    }

    QString error;
    if (!runner->startApply(QCoreApplication::applicationPid(), QCoreApplication::applicationFilePath(), mapPath, &error)) {
        QtDialogs::showError(this, "Apply New Art", error);
        return;
    }
    spdlog::info("Apply New Art started; closing so the deploy can run");
    close();
}

void MainWindow::onModAssetAction(int action, quint32 pid) {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return;
    }
    switch (static_cast<ModAssetAction>(action)) {
        case ModAssetAction::MirroredCopy:
            makeMirroredCopy(*runner, pid);
            break;
        case ModAssetAction::ResizedCopy:
            makeResizedCopy(*runner, pid);
            break;
        case ModAssetAction::NameAndText:
            editNameAndText(*runner, pid);
            break;
    }
}

void MainWindow::makeMirroredCopy(ModToolsRunner& runner, quint32 pid) {
    const ModToolResult suggestion = runWithWaitCursor(runner, { "suggest-name", "--pid", pidText(pid), "--suffix", "m" });
    bool accepted = false;
    const QString name = QInputDialog::getText(this, "Mirrored Copy",
        "A left-right mirrored copy of this piece becomes a new piece; the original stays as it is.\n\n"
        "File name for the copy (up to 8 letters):",
        QLineEdit::Normal, suggestion.json.value("name").toString(), &accepted)
                             .trimmed()
                             .toLower();
    if (!accepted || name.isEmpty()) {
        return;
    }
    const ModToolResult result = runWithWaitCursor(runner, { "mirror", pidText(pid), "--name", name });
    if (!result.ok) {
        QtDialogs::showWarning(this, "Mirrored Copy", result.error);
        return;
    }
    QtDialogs::showInfo(this, "Mirrored Copy",
        QString("Made %1 (%2), mirrored from %3.\n\n%4").arg(name, result.json.value("pid").toString(), pidText(pid), AFTER_APPLY));
}

void MainWindow::makeResizedCopy(ModToolsRunner& runner, quint32 pid) {
    const ModToolResult suggestion = runWithWaitCursor(runner, { "suggest-name", "--pid", pidText(pid), "--suffix", "x" });

    QDialog dialog(this);
    dialog.setWindowTitle("Bigger or Smaller Copy");
    auto* form = new QFormLayout(&dialog);
    auto* intro = new QLabel("A bigger or smaller copy of this piece becomes a new piece; the original stays as it is.");
    intro->setWordWrap(true);
    form->addRow(intro);
    auto* size = new QSpinBox();
    size->setRange(10, 800);
    size->setSingleStep(10);
    size->setValue(200);
    size->setSuffix(" %");
    form->addRow("Size:", size);
    auto* nameEdit = new QLineEdit(suggestion.json.value("name").toString());
    nameEdit->setMaxLength(8);
    form->addRow("File name:", nameEdit);
    auto* pixel = new QCheckBox("Keep hard pixels (no smoothing)");
    form->addRow(pixel);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString name = nameEdit->text().trimmed().toLower();
    if (name.isEmpty()) {
        return;
    }
    QStringList args{ "resize", pidText(pid), "--name", name, "--scale", QString::number(size->value() / 100.0, 'g', 4) };
    if (pixel->isChecked()) {
        args << "--pixel";
    }
    const ModToolResult result = runWithWaitCursor(runner, args);
    if (!result.ok) {
        QtDialogs::showWarning(this, "Bigger or Smaller Copy", result.error);
        return;
    }
    QtDialogs::showInfo(this, "Bigger or Smaller Copy",
        QString("Made %1 (%2), %3% of %4.\n\n%5")
            .arg(name, result.json.value("pid").toString())
            .arg(size->value())
            .arg(pidText(pid), AFTER_APPLY));
}

void MainWindow::editNameAndText(ModToolsRunner& runner, quint32 pid) {
    const ModToolResult current = runWithWaitCursor(runner, { "text", pidText(pid) });
    if (!current.ok) {
        QtDialogs::showWarning(this, "Name and Examine Text", current.error);
        return;
    }

    QDialog dialog(this);
    dialog.setWindowTitle("Name and Examine Text");
    dialog.setMinimumWidth(460);
    auto* form = new QFormLayout(&dialog);
    auto* intro = new QLabel(QString("What the game shows for every object made from proto %1. "
                                     "Objects with the same name share one examine text.")
                                 .arg(pidText(pid)));
    intro->setWordWrap(true);
    form->addRow(intro);
    auto* titleEdit = new QLineEdit(current.json.value("title").toString());
    form->addRow("Name:", titleEdit);
    auto* textEdit = new QPlainTextEdit(current.json.value("text").toString());
    textEdit->setFixedHeight(90);
    form->addRow("Examine text:", textEdit);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const ModToolResult result = runWithWaitCursor(runner,
        { "text", pidText(pid), "--title", titleEdit->text(), "--text", textEdit->toPlainText() });
    if (!result.ok) {
        QtDialogs::showWarning(this, "Name and Examine Text", result.error);
        return;
    }
    showStatusMessage(QString("Saved the name and examine text for %1. %2").arg(pidText(pid), AFTER_APPLY));
}

QList<QPair<QString, QString>> MainWindow::listOtherGames(QString* note) {
    QList<QPair<QString, QString>> games;
    if (!modToolsConfigured()) {
        *note = "Other games come from your mod's tools: set the mod folder in File > Preferences > Mod Tools";
        return games;
    }
    ModToolsRunner runner(ModToolsRunner::resolveRoot(_settings->getModToolsRoot()), _settings->getPythonExecutable());
    const ModToolResult result = runner.runAndWait({ "sources" });
    if (!result.ok) {
        *note = "The mod tools didn't list the other games: " + result.error;
        return games;
    }
    for (const auto& value : result.json.value("games").toArray()) {
        const QJsonObject game = value.toObject();
        games.push_back({ game.value("id").toString(), game.value("label").toString() });
    }
    if (games.isEmpty()) {
        const QString hint = result.json.value("note").toString();
        *note = hint.isEmpty() ? QString("No other games are set up in the mod's tools/sources.json") : hint;
    }
    return games;
}

void MainWindow::connectOtherGames() {
    // The Fallout 2 folder gecko loads (a data path or the Game Location holding master.dat, one with
    // RPU first): what the mod tools' working copy is made from when their own setup knows none.
    ModToolsRunner::setGameFolderHint([this]() {
        namespace fs = std::filesystem;
        std::error_code ec;
        fs::path best;
        const auto consider = [&best, &ec](fs::path path) {
            if (path.empty()) {
                return;
            }
            if (fs::is_regular_file(path, ec)) {
                path = path.parent_path();
            }
            if (!fs::exists(path / "master.dat", ec)) {
                return;
            }
            if (best.empty() || (fs::exists(path / "mods" / "rpu.dat", ec) && !fs::exists(best / "mods" / "rpu.dat", ec))) {
                best = path;
            }
        };
        // Mod Tools' working-copy workflow is specifically Fallout 2-oriented. A project's
        // target may be Sonora, Nevada, or Fallout 1, so never offer project target resources
        // as the implicit Fallout 2 source. Only standalone Preferences can supply this hint.
        if (!_activeProject) {
            for (const auto& path : _settings->getDataPaths()) {
                consider(path);
            }
            consider(_settings->getGameDataDirectory());
            consider(_settings->getExecutableGameLocation().parent_path());
        }
        return QString::fromStdU16String(best.u16string());
    });
    ModToolsRunner::setWorkingCopyMadeHook([window = QPointer<MainWindow>(this)](const std::filesystem::path& root) {
        if (window) {
            window->offerToReadWorkingCopy(root);
        }
    });
    if (!_objectPalettePanel) {
        return;
    }
    _objectPalettePanel->setOtherGameLayersProvider(
        [this](const QString& id, QString* error) -> std::optional<ObjectPalettePanel::OtherGameData> {
            showStatusMessage("Reading the other game's resource paths...");
            ModToolsRunner runner(ModToolsRunner::resolveRoot(_settings->getModToolsRoot()), _settings->getPythonExecutable());
            const ModToolResult result = runner.runAndWait({ "source", id, "--new" });
            clearStatusMessage();
            if (!result.ok) {
                *error = result.error;
                return std::nullopt;
            }
            ObjectPalettePanel::OtherGameData data;
            for (const auto& value : result.json.value("paths").toArray()) {
                data.layers.emplace_back(value.toString().toStdU16String());
            }
            return data;
        });

}

std::optional<uint32_t> MainWindow::adoptPaletteObject(const ObjectInfo& objectInfo) {
    if (!objectInfo.requiresProjectAdoption || objectInfo.resources == nullptr || objectInfo.pro == nullptr
        || objectInfo.sourceVfsPath.empty()) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("The selected object is not a non-project object from All Mounted Resources."));
        return std::nullopt;
    }
    if (!_activeProject || !_activeProject->isFissionMod()) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("Automatic object adoption requires an open FISSION mod project."));
        return std::nullopt;
    }

    const project::Project& project = *_activeProject;
    resource::GameResources& sourceResources = *objectInfo.resources;
    const Pro& sourcePro = *objectInfo.pro;
    const Pro::OBJECT_TYPE objectType = sourcePro.type();

    // Critter adoption is intentionally deferred until MUCK can import and validate
    // both combat-AI and script dependencies. Previewing and browsing critters remains
    // supported; only copying them into a project is blocked here.
    if (objectType == Pro::OBJECT_TYPE::CRITTER) {
        QtDialogs::showWarning(this, tr("Critter Adoption Not Yet Supported"),
            tr("Critter adoption is deferred until MUCK supports importing and validating the required AI and script dependencies. The critter remains available for preview in All Mounted Resources."));
        return std::nullopt;
    }

    project::FissionProtoType projectType;
    std::string messageBlockKey;
    switch (objectType) {
        case Pro::OBJECT_TYPE::ITEM:
            projectType = project::FissionProtoType::Item;
            messageBlockKey = "item";
            break;
        case Pro::OBJECT_TYPE::CRITTER:
            projectType = project::FissionProtoType::Critter;
            messageBlockKey = "crit";
            break;
        case Pro::OBJECT_TYPE::SCENERY:
            projectType = project::FissionProtoType::Scenery;
            messageBlockKey = "scen";
            break;
        case Pro::OBJECT_TYPE::WALL:
            projectType = project::FissionProtoType::Wall;
            messageBlockKey = "wall";
            break;
        case Pro::OBJECT_TYPE::MISC:
            projectType = project::FissionProtoType::Misc;
            messageBlockKey = "misc";
            break;
        default:
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("This object type is not supported by the Object Palette adoption workflow."));
            return std::nullopt;
    }

    // Only ITEM, CRITTER, SCENERY and WALL PRO records contain the common SID
    // field. MISC deliberately skips it in ProReader, leaving the in-memory
    // field zeroed; interpreting that zero as a script ID would be incorrect.
    const bool hasScriptId = objectType == Pro::OBJECT_TYPE::ITEM
        || objectType == Pro::OBJECT_TYPE::CRITTER
        || objectType == Pro::OBJECT_TYPE::SCENERY
        || objectType == Pro::OBJECT_TYPE::WALL;

    const auto prototypeMatchesTarget = [&](int32_t dependencyPid) {
        if (dependencyPid < 0) {
            return true;
        }
        try {
            const auto sourcePath = sourceResources.protoPath(static_cast<uint32_t>(dependencyPid));
            const auto targetPath = _resourcesShared->protoPath(static_cast<uint32_t>(dependencyPid));
            const auto sourceBytes = sourceResources.files().readRawBytes(sourcePath);
            const auto targetBytes = _resourcesShared->files().readRawBytes(targetPath);
            return sourceBytes.has_value() && targetBytes.has_value() && *sourceBytes == *targetBytes;
        } catch (const std::exception&) {
            return false;
        }
    };
    const auto elevatorMatchesTarget = [&](uint32_t elevatorType) {
        if (elevatorType > static_cast<uint32_t>(std::numeric_limits<int>::max())) {
            return false;
        }
        const auto sourceElevator = sourceResources.fissionElevator(static_cast<int>(elevatorType));
        const auto targetElevator = _resourcesShared->fissionElevator(static_cast<int>(elevatorType));
        if (!sourceElevator || !targetElevator) {
            return false;
        }
        const auto& left = *sourceElevator;
        const auto& right = *targetElevator;
        if (left.id != right.id || left.legacyId != right.legacyId || left.name != right.name
            || left.backgroundFrmId != right.backgroundFrmId || left.panelFrmId != right.panelFrmId
            || left.levelCount != right.levelCount || left.levelCount < 0
            || left.levelCount > static_cast<int>(fission::FISSION_ELEVATOR_LEVEL_MAX)) {
            return false;
        }
        for (int index = 0; index < left.levelCount; ++index) {
            const auto& sourceLevel = left.levels[static_cast<std::size_t>(index)];
            const auto& targetLevel = right.levels[static_cast<std::size_t>(index)];
            if (sourceLevel.key != targetLevel.key
                || sourceLevel.mapLookupName != targetLevel.mapLookupName
                || sourceLevel.mapIndex != targetLevel.mapIndex
                || sourceLevel.elevation != targetLevel.elevation
                || sourceLevel.tile != targetLevel.tile
                || sourceLevel.gaugePosition != targetLevel.gaugePosition
                || sourceLevel.hasGaugePosition != targetLevel.hasGaugePosition) {
                return false;
            }
        }
        return true;
    };

    if (objectType == Pro::OBJECT_TYPE::ITEM && sourcePro.itemType() == Pro::ITEM_TYPE::WEAPON) {
        if (!prototypeMatchesTarget(sourcePro.weaponData.ammoPID)
            || !prototypeMatchesTarget(sourcePro.weaponData.projectilePID)) {
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("This weapon depends on ammunition or projectile prototypes that are not identical in the active target. Import those dependencies first; the weapon was not added."));
            return std::nullopt;
        }
    } else if (objectType == Pro::OBJECT_TYPE::MISC && sourcePro.miscData.powerTypePid >= 0
        && !prototypeMatchesTarget(sourcePro.miscData.powerTypePid)) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("This miscellaneous item depends on a power-source prototype that is not identical in the active target. Import that dependency first; the item was not added."));
        return std::nullopt;
    } else if (objectType == Pro::OBJECT_TYPE::SCENERY
        && sourcePro.objectSubtypeId() == static_cast<unsigned>(Pro::SCENERY_TYPE::ELEVATOR)
        && !elevatorMatchesTarget(sourcePro.sceneryData.elevatorData.type)) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("This elevator depends on an elevator definition that is missing or different in the active target. Import or recreate that elevator definition before adopting this object."));
        return std::nullopt;
    } else if (objectType == Pro::OBJECT_TYPE::CRITTER) {
        const int sourcePacketId = static_cast<int>(sourcePro.critterData.aiPacket);
        const auto sourcePacket = sourceResources.fissionAiPacket(sourcePacketId);
        const auto targetPacket = _resourcesShared->fissionAiPacket(sourcePacketId);
        const auto samePacket = [](const AiPacket& left, const AiPacket& right) {
            return left.packetNum == right.packetNum
                && left.name == right.name
                && left.aggression == right.aggression
                && left.disposition == right.disposition
                && left.runAwayMode == right.runAwayMode
                && left.areaAttackMode == right.areaAttackMode
                && left.bestWeapon == right.bestWeapon
                && left.distance == right.distance
                && left.secondaryFreq == right.secondaryFreq;
        };
        if (!sourcePacket || !targetPacket || !samePacket(sourcePacket->packet, targetPacket->packet)) {
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("This critter depends on a combat AI packet that is missing or different in the active target. AI dependencies must be imported before this critter can be adopted."));
            return std::nullopt;
        }
    }

    std::string error;
    auto protoProject = project::FissionProtoProjectStore::load(project, &error);
    if (!protoProject) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"), QString::fromStdString(error));
        return std::nullopt;
    }
    if (protoProject->needsLegacyMigration) {
        QtDialogs::showWarning(this, tr("Project Migration Required"),
            tr("Open Project > Objects first so MUCK can move older prototype properties into their .pro files. "
               "Then retry adopting this object."));
        return std::nullopt;
    }

    const auto hash64 = [](std::string_view value) {
        uint64_t hash = 14695981039346656037ull;
        for (unsigned char ch : value) {
            hash ^= ch;
            hash *= 1099511628211ull;
        }
        return hash;
    };
    const auto safeMessageText = [](std::string value) {
        QString text = QString::fromUtf8(value.data(), static_cast<qsizetype>(value.size()));
        text.replace(QLatin1Char('\r'), QLatin1Char(' '));
        text.replace(QLatin1Char('\n'), QLatin1Char(' '));
        text.replace(QLatin1Char('}'), QLatin1Char(')'));
        text = text.simplified();
        while (!text.isEmpty() && text.toUtf8().size() >= 1024) {
            text.chop(1);
        }
        return text.toUtf8().toStdString();
    };

    std::filesystem::path sourceMountPath = objectInfo.externalMountPath;
    if (sourceMountPath.empty()) {
        const auto sourceInfo = sourceResources.files().sourceInfo(objectInfo.sourceVfsPath);
        if (sourceInfo) {
            sourceMountPath = sourceInfo->sourcePath;
        }
    }
    if (sourceMountPath.empty()) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("MUCK could not identify the resource source containing this object."));
        return std::nullopt;
    }
    std::error_code sourcePathError;
    sourceMountPath = std::filesystem::weakly_canonical(sourceMountPath, sourcePathError);
    if (sourcePathError) {
        sourceMountPath = sourceMountPath.lexically_normal();
    }
    std::string sourceIdentity = sourceMountPath.generic_string();
    sourceIdentity += "|" + objectInfo.sourceVfsPath.lexically_normal().generic_string();
    sourceIdentity += "|" + std::to_string(static_cast<unsigned>(objectType));
    const uint64_t sourceHash = hash64(sourceIdentity);
    std::ostringstream sourceKeyStream;
    sourceKeyStream << std::hex << std::setfill('0') << std::setw(16) << sourceHash;
    const std::string sourceKey = sourceKeyStream.str();
    const std::string legacyProtoName = "external_" + sourceKey;

    (void)_resourcesShared->rebuildFissionProtoRegistry();
    (void)_resourcesShared->rebuildFissionArtRegistry();
    const auto existingRegistry = _resourcesShared->fissionPrototypes();
    const std::string modName = project.descriptor().internalName;

    const auto verifyExistingAdoption = [&](const project::FissionProtoDefinition& definition,
                                             std::string& verificationError) -> std::optional<uint32_t> {
        const uint32_t pid = fission::makeProtoPid(modName, definition.protoName, objectType);
        const auto registeredPrototypes = _resourcesShared->fissionPrototypes(modName);
        const auto registered = std::find_if(registeredPrototypes.begin(), registeredPrototypes.end(),
            [pid, &definition, objectType](const fission::FissionProtoEntry& entry) {
                return entry.pid == pid && entry.type == objectType && entry.protoName == definition.protoName;
            });
        if (registered == registeredPrototypes.end()) {
            verificationError = "the existing project prototype is missing from the rebuilt FISSION registry";
            return std::nullopt;
        }

        Pro* existingPro = nullptr;
        try {
            existingPro = _resourcesShared->loadPro(pid);
        } catch (const std::exception& exception) {
            verificationError = exception.what();
            return std::nullopt;
        }
        if (existingPro == nullptr || static_cast<uint32_t>(existingPro->header.PID) != pid) {
            verificationError = "the existing project prototype could not be loaded with its generated PID";
            return std::nullopt;
        }
        if (hasScriptId && existingPro->commonItemData.SID != 0xFFFFFFFFu) {
            const auto script = _resourcesShared->fissionScript(
                static_cast<int>(existingPro->commonItemData.SID));
            if (!script || !script->programAvailable) {
                verificationError = "the existing project prototype's compiled script dependency is missing from the target script registry";
                return std::nullopt;
            }
        }

        const int nameMessageId = static_cast<int>(existingPro->header.message_id);
        const auto nameMessage = _resourcesShared->fissionProtoMessage(objectType, nameMessageId);
        const auto descriptionMessage = _resourcesShared->fissionProtoMessage(objectType, nameMessageId + 1);
        if (!nameMessage || !descriptionMessage
            || nameMessage->text != definition.displayName || descriptionMessage->text != definition.description) {
            verificationError = "the existing project's prototype name/description messages are missing or inconsistent";
            return std::nullopt;
        }

        std::vector<uint32_t> requiredFids{ static_cast<uint32_t>(existingPro->header.FID) };
        if (objectType == Pro::OBJECT_TYPE::ITEM) {
            requiredFids.push_back(static_cast<uint32_t>(existingPro->commonItemData.inventoryFID));
            if (existingPro->itemType() == Pro::ITEM_TYPE::ARMOR) {
                requiredFids.push_back(static_cast<uint32_t>(existingPro->armorData.armorMaleFID));
                requiredFids.push_back(static_cast<uint32_t>(existingPro->armorData.armorFemaleFID));
            }
        } else if (objectType == Pro::OBJECT_TYPE::CRITTER) {
            requiredFids.push_back(existingPro->critterData.headFID);
        }

        for (const uint32_t fid : requiredFids) {
            if (fid == 0xFFFFFFFFu) {
                continue;
            }
            try {
                const std::filesystem::path artPath = _resourcesShared->frmResolver().resolve(fid);
                if (!_resourcesShared->files().readRawBytes(artPath)) {
                    verificationError = "an existing project's required FRM cannot be read: " + artPath.generic_string();
                    return std::nullopt;
                }
            } catch (const std::exception& exception) {
                verificationError = exception.what();
                return std::nullopt;
            }
        }
        return pid;
    };

    const auto existingSource = std::find_if(protoProject->prototypes.begin(), protoProject->prototypes.end(),
        [&sourceKey, projectType](const project::FissionProtoDefinition& definition) {
            return definition.type == projectType && definition.sourceKey == sourceKey;
        });
    if (existingSource != protoProject->prototypes.end()) {
        const auto relative = project::fissionProtoRelativePath(projectType, existingSource->protoName);
        const auto path = relative ? project.workspace().resolveContentPath(*relative) : std::nullopt;
        std::error_code pathError;
        if (!path || !project.workspace().isSafeContentPath(*path)
            || !std::filesystem::is_regular_file(*path, pathError) || pathError) {
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("This external object is already registered in the project, but its prototype file is missing or inaccessible. Repair the existing project entry before importing it again."));
            return std::nullopt;
        }
        std::string verificationError;
        const auto existingPid = verifyExistingAdoption(*existingSource, verificationError);
        if (!existingPid) {
            QtDialogs::showWarning(this, tr("Cannot Reuse Imported Object"),
                tr("This object is already registered, but its prototype, messages or artwork are incomplete. Repair the project entry before using it again.\n\n%1")
                    .arg(QString::fromStdString(verificationError)));
            return std::nullopt;
        }
        return existingPid;
    }

    // Projects created before sourceKey metadata used external_<source-hash> as
    // the prototype name. Recognize that legacy identity so re-importing the same
    // resource does not create a second prototype or change its already-used PID.
    const auto legacySource = std::find_if(protoProject->prototypes.begin(), protoProject->prototypes.end(),
        [&legacyProtoName, projectType](const project::FissionProtoDefinition& definition) {
            return definition.type == projectType && definition.protoName == legacyProtoName
                && definition.sourceKey.empty();
        });
    if (legacySource != protoProject->prototypes.end()) {
        const auto relative = project::fissionProtoRelativePath(projectType, legacySource->protoName);
        const auto path = relative ? project.workspace().resolveContentPath(*relative) : std::nullopt;
        std::error_code pathError;
        if (!path || !project.workspace().isSafeContentPath(*path)
            || !std::filesystem::is_regular_file(*path, pathError) || pathError) {
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("MUCK found an older imported-object registration, but its prototype file is missing or inaccessible. Repair the existing project entry before importing it again."));
            return std::nullopt;
        }
        std::string verificationError;
        const auto existingPid = verifyExistingAdoption(*legacySource, verificationError);
        if (!existingPid) {
            QtDialogs::showWarning(this, tr("Cannot Reuse Imported Object"),
                tr("MUCK found an older imported-object registration, but its prototype, messages or artwork are incomplete. Repair the project entry before using it again.\n\n%1")
                    .arg(QString::fromStdString(verificationError)));
            return std::nullopt;
        }
        legacySource->sourceKey = sourceKey;
        if (!project::FissionProtoProjectStore::save(project, *protoProject, &error)) {
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("MUCK found the previously imported object but could not update its source identity: %1")
                    .arg(QString::fromStdString(error)));
            return std::nullopt;
        }
        return existingPid;
    }

    std::optional<project::FissionProtoScriptOmission> omittedScript;
    if (hasScriptId && sourcePro.commonItemData.SID != 0xFFFFFFFFu) {
        // Binary PRO SIDs pack the script type in the high byte. FISSION's
        // proto-list script overrides are normalized to a zero-based index by
        // FissionProtoLoader, so extracting the low 24 bits handles both forms.
        const std::uint32_t sourceScriptIndex = MapScript::sidIndex(sourcePro.commonItemData.SID);
        std::string sourceScriptName;
        bool sourceAvailable = false;
        bool sourceAmbiguous = false;
        QString sourceLocation;
        std::filesystem::path sourceDiskPath;
        std::filesystem::path sourceRootPath;

        const auto sourceScriptReport = sourceResources.rebuildFissionScriptRegistry();
        if (sourceScriptIndex <= static_cast<std::uint32_t>(std::numeric_limits<int>::max())
            && sourceScriptReport.vanillaListFound && sourceScriptReport.vanillaListValid) {
            if (const auto sourceEntry = sourceResources.fissionScript(static_cast<int>(sourceScriptIndex))) {
                sourceScriptName = sourceEntry->name;
            }
        }

        if (!sourceScriptName.empty()) {
            // Respect the user's explicitly marked SSL source roots first, matching
            // ScriptSourceService's source-editor lookup order.
            if (_settings) {
                for (const auto& root : _settings->getScriptSourcePaths()) {
                    bool rootAmbiguous = false;
                    const auto match = resource::findScriptSourceInRoots({ root }, sourceScriptName, &rootAmbiguous);
                    if (rootAmbiguous) {
                        sourceAmbiguous = true;
                        break;
                    }
                    if (match) {
                        std::ifstream input(match->file, std::ios::binary);
                        if (input && input.peek() != std::ifstream::traits_type::eof()) {
                            sourceAvailable = true;
                            sourceLocation = QString::fromStdString(match->file.string());
                            sourceDiskPath = match->file;
                            sourceRootPath = match->sourceRoot;
                        }
                        break;
                    }
                }
            }

            if (!sourceAvailable && !sourceAmbiguous) {
                const auto mountedSources = resource::findScriptSources(sourceResources.files(), sourceScriptName);
                if (mountedSources.size() == 1) {
                    const auto bytes = sourceResources.files().readRawBytes(mountedSources.front().vfsPath);
                    if (bytes && !bytes->empty()) {
                        sourceAvailable = true;
                        sourceLocation = QString::fromStdString(mountedSources.front().vfsPath.generic_string());
                        sourceDiskPath = mountedSources.front().diskPath;
                        sourceRootPath = mountedSources.front().sourceRoot;
                    }
                } else if (mountedSources.size() > 1) {
                    sourceAmbiguous = true;
                }
            }

            // An installation mount with engine DATs and a loose data/ directory
            // exposes data/ through GameResources, but source trees such as
            // BIS_mapper/ and scripts_src/ commonly live beside data/. Search those
            // known source roots directly without mounting the whole installation
            // root into the runtime resource VFS.
            if (!sourceAvailable && !sourceAmbiguous && !objectInfo.externalMountPath.empty()) {
                bool rootAmbiguous = false;
                const auto match = resource::findScriptSourceInExternalRoot(
                    objectInfo.externalMountPath, sourceScriptName, &rootAmbiguous);
                if (rootAmbiguous) {
                    sourceAmbiguous = true;
                } else if (match) {
                    std::ifstream input(match->file, std::ios::binary);
                    if (input && input.peek() != std::ifstream::traits_type::eof()) {
                        sourceAvailable = true;
                        sourceLocation = QString::fromStdString(match->file.string());
                        sourceDiskPath = match->file;
                        sourceRootPath = match->sourceRoot;
                    }
                }
            }

            // A modder may mount a dedicated SSL source folder as another read-only
            // reference source in the VFB. Those folders are intentionally separate
            // GameResources instances, so search the other mounted sources as well.
            if (!sourceAvailable && !sourceAmbiguous && _externalResourceSources) {
                struct MountedSourceMatch {
                    resource::ExternalResourceSourceInfo source;
                    resource::ScriptFileLocation location;
                };
                std::vector<MountedSourceMatch> matches;
                for (const auto& mountedSource : _externalResourceSources->sources()) {
                    if (mountedSource.resources == nullptr
                        || mountedSource.resources == &sourceResources
                        || (!objectInfo.externalSourceId.empty()
                            && mountedSource.id == objectInfo.externalSourceId)) {
                        continue;
                    }
                    for (auto& location : resource::findScriptSources(
                             mountedSource.resources->files(), sourceScriptName)) {
                        matches.push_back({ mountedSource, std::move(location) });
                    }
                }
                if (matches.size() == 1) {
                    const auto& match = matches.front();
                    const auto bytes = match.source.resources->files().readRawBytes(match.location.vfsPath);
                    if (bytes && !bytes->empty()) {
                        sourceAvailable = true;
                        sourceLocation = tr("%1: %2")
                            .arg(QString::fromStdString(match.source.name),
                                QString::fromStdString(match.location.vfsPath.generic_string()));
                        sourceDiskPath = match.location.diskPath;
                        sourceRootPath = match.location.sourceRoot;
                    }
                } else if (matches.size() > 1) {
                    sourceAmbiguous = true;
                }
            }
        }

        QString sourceStatus;
        std::string omissionReason;
        if (sourceAvailable) {
            sourceStatus = tr("A matching SSL source was found at:\n%1\n\nMUCK has scanned its resource dependencies and checked which of them can be safely mapped into this target project.")
                .arg(sourceLocation);
            omissionReason = "SSL source found, but source resource references are not yet remapped for the target project.";
        } else if (sourceAmbiguous) {
            sourceStatus = tr("Multiple SSL source files match this script name. Mark a single authoritative source folder in Preferences to resolve the ambiguity.");
            omissionReason = "Multiple SSL source files matched; a unique source could not be selected.";
        } else if (sourceScriptName.empty()) {
            sourceStatus = tr("The source script index could not be resolved through the external FISSION script registry.");
            omissionReason = "The source script index could not be resolved through the external FISSION script registry.";
        } else {
            sourceStatus = tr("No matching SSL source was found in the selected source's mounted resources, its external source-tree folders, other mounted reference folders, or marked script-source folders.");
            omissionReason = "No matching SSL source was found in mounted resources, external source-tree folders, other mounted reference folders, or marked script-source folders.";
        }

        QString dependencyDetails;
        std::optional<fission::FissionScriptDependencyImportPlan> scriptImportPlan;
        if (sourceAvailable && !sourceDiskPath.empty()) {
            std::vector<std::filesystem::path> additionalRoots =
                _settings ? _settings->getScriptSourcePaths() : std::vector<std::filesystem::path>{};
            const std::filesystem::path effectiveSourceRoot = sourceRootPath.empty()
                ? sourceDiskPath.parent_path() : sourceRootPath;
            auto rawAnalysis = fission::FissionScriptDependencyAnalyzer::analyze(
                sourceDiskPath, effectiveSourceRoot, additionalRoots);
            std::vector<std::string> probeSymbols;
            probeSymbols.reserve(rawAnalysis.dependencies.size());
            for (const auto& dependency : rawAnalysis.dependencies) {
                probeSymbols.push_back(dependency.symbol);
            }

            std::vector<std::filesystem::path> preprocessorIncludeRoots{ effectiveSourceRoot };
            preprocessorIncludeRoots.insert(preprocessorIncludeRoots.end(), additionalRoots.begin(), additionalRoots.end());
            const auto preprocessed = FissionScriptCompiler::preprocessForDependencyAnalysis(
                sourceDiskPath, preprocessorIncludeRoots, probeSymbols);
            fission::FissionScriptDependencyAnalysis analysis;
            if (preprocessed.success) {
                analysis = fission::FissionScriptDependencyAnalyzer::analyzePreprocessed(
                    sourceDiskPath, effectiveSourceRoot, additionalRoots, probeSymbols, preprocessed.output);
            } else {
                analysis = std::move(rawAnalysis);
                analysis.preprocessingAttempted = true;
                analysis.warnings.push_back("Bundled sslc preprocessing failed: " + preprocessed.error);
                analysis.complete = false;
            }

            const auto targetCompatibility = fission::FissionScriptDependencyCompatibilityAnalyzer::analyze(
                analysis, sourceResources, *_resourcesShared, project.descriptor().internalName);
            scriptImportPlan = fission::FissionScriptDependencyImportPlanner::build(
                analysis, targetCompatibility, sourceResources, *_resourcesShared, project);

            const auto displaySourcePath = [&analysis](const std::filesystem::path& path) {
                const auto relative = path.lexically_relative(analysis.sourceRoot);
                return QString::fromStdString(
                    relative.empty() ? path.generic_string() : relative.generic_string());
            };
            QStringList detailLines;
            const auto activeIncludeCount = static_cast<qulonglong>(std::count_if(
                analysis.includes.begin(), analysis.includes.end(), [](const auto& include) {
                    return !include.activityKnown || include.active;
                }));
            const auto hasDirectUse = [&analysis](const auto& dependency) {
                return std::any_of(dependency.locations.begin(), dependency.locations.end(),
                    [&analysis](const auto& location) { return location.file == analysis.sourceFile; });
            };
            const auto hasIncludedUse = [&analysis](const auto& dependency) {
                return std::any_of(dependency.locations.begin(), dependency.locations.end(),
                    [&analysis](const auto& location) { return location.file != analysis.sourceFile; });
            };
            const auto directOnlyCount = static_cast<qulonglong>(std::count_if(
                analysis.dependencies.begin(), analysis.dependencies.end(), [&](const auto& dependency) {
                    return hasDirectUse(dependency) && !hasIncludedUse(dependency);
                }));
            const auto includedOnlyCount = static_cast<qulonglong>(std::count_if(
                analysis.dependencies.begin(), analysis.dependencies.end(), [&](const auto& dependency) {
                    return !hasDirectUse(dependency) && hasIncludedUse(dependency);
                }));
            const auto sharedUseCount = static_cast<qulonglong>(std::count_if(
                analysis.dependencies.begin(), analysis.dependencies.end(), [&](const auto& dependency) {
                    return hasDirectUse(dependency) && hasIncludedUse(dependency);
                }));
            const std::string_view targetProfileName = project.targetProfile().displayName;
            detailLines << tr("Read-only SSL dependency scan")
                << tr("Target profile: %1")
                    .arg(QString::fromUtf8(targetProfileName.data(), static_cast<qsizetype>(targetProfileName.size())))
                << tr("Files inspected: %1").arg(static_cast<qulonglong>(analysis.filesVisited));
            if (analysis.preprocessingSucceeded) {
                detailLines << tr("Files contributing active code: %1")
                    .arg(static_cast<qulonglong>(analysis.activeFilesVisited));
            }
            detailLines << (analysis.preprocessingSucceeded
                    ? tr("Include directives: %1 (%2 active)")
                        .arg(static_cast<qulonglong>(analysis.includes.size())).arg(activeIncludeCount)
                    : tr("Include directives: %1 (%2 potentially active)")
                        .arg(static_cast<qulonglong>(analysis.includes.size())).arg(activeIncludeCount))
                << (analysis.preprocessingSucceeded
                    ? tr("Active resource symbols: %1 (%2 script-only, %3 included-code-only, %4 in both)")
                        .arg(static_cast<qulonglong>(analysis.dependencies.size()))
                        .arg(directOnlyCount).arg(includedOnlyCount).arg(sharedUseCount)
                    : tr("Unfiltered resource candidates: %1").arg(static_cast<qulonglong>(analysis.dependencies.size())))
                << (analysis.complete ? tr("Active include tree: complete") : tr("Active include tree: incomplete"))
                << (analysis.conditionalCompilationEvaluated
                    ? tr("Conditional compilation: evaluated by bundled sslc.")
                    : (analysis.hasConditionalCompilation
                        ? tr("Conditional compilation: present; preprocessing was unavailable.")
                        : tr("Conditional compilation: no conditional directives found.")));
            if (targetCompatibility.evaluated) {
                detailLines << tr("Target compatibility: %1 compatible, %2 remappable, %3 missing, %4 different, %5 unverified.")
                    .arg(static_cast<qulonglong>(targetCompatibility.count(fission::FissionScriptTargetStatus::Compatible)))
                    .arg(static_cast<qulonglong>(targetCompatibility.count(fission::FissionScriptTargetStatus::Remappable)))
                    .arg(static_cast<qulonglong>(targetCompatibility.count(fission::FissionScriptTargetStatus::Missing)))
                    .arg(static_cast<qulonglong>(targetCompatibility.count(fission::FissionScriptTargetStatus::Different)))
                    .arg(static_cast<qulonglong>(targetCompatibility.count(fission::FissionScriptTargetStatus::Unverified)));
                detailLines << tr("PRO dependency scan: %1 files inspected; %2 additional dependencies; %3.")
                    .arg(static_cast<qulonglong>(targetCompatibility.prototypeFilesInspected))
                    .arg(static_cast<qulonglong>(targetCompatibility.transitiveDependencyCount))
                    .arg(targetCompatibility.prototypeScanComplete ? tr("complete") : tr("incomplete"));
            } else {
                detailLines << tr("Target compatibility: not evaluated because compiler preprocessing did not complete.");
            }

            if (!analysis.includes.empty()) {
                detailLines << QString() << tr("Include files:");
                for (const auto& include : analysis.includes) {
                    const QString requested = QString::fromStdString(include.requestedPath);
                    const QString includeLocation = QStringLiteral("%1:%2")
                        .arg(displaySourcePath(include.includingFile))
                        .arg(static_cast<qulonglong>(include.line));
                    QString state;
                    if (include.activityKnown && !include.active) {
                        state = tr("Inactive in the compiler-selected conditional branch");
                    } else {
                        switch (include.status) {
                        case fission::FissionScriptInclude::Status::Resolved:
                            state = include.activityKnown
                                ? tr("Active; resolved: %1").arg(displaySourcePath(include.resolvedFile))
                                : tr("Resolved: %1").arg(displaySourcePath(include.resolvedFile));
                            break;
                        case fission::FissionScriptInclude::Status::Missing:
                            state = tr("Missing");
                            break;
                        case fission::FissionScriptInclude::Status::Ambiguous:
                            state = tr("Ambiguous");
                            break;
                        case fission::FissionScriptInclude::Status::OutsideSourceRoots:
                            state = tr("Outside allowed source roots");
                            break;
                        case fission::FissionScriptInclude::Status::UnsupportedDirective:
                            state = tr("Unsupported include directive");
                            break;
                        }
                    }
                    detailLines << QStringLiteral("  %1: include \"%2\" - %3")
                        .arg(includeLocation, requested, state);
                }
            }

            if (!analysis.dependencies.empty()) {
                detailLines << QString() << tr("Resource references:");
                for (const auto& dependency : analysis.dependencies) {
                    QString value = dependency.numericValue
                        ? QString::number(static_cast<qlonglong>(*dependency.numericValue))
                        : (dependency.definitionExpression.empty()
                            ? tr("definition not found")
                            : QString::fromStdString(dependency.definitionExpression));
                    QStringList useLocations;
                    for (const auto& location : dependency.locations) {
                        const QString origin = location.file == analysis.sourceFile
                            ? tr("script") : tr("included code");
                        useLocations << QStringLiteral("%1 %2:%3")
                            .arg(origin, displaySourcePath(location.file))
                            .arg(static_cast<qulonglong>(location.line));
                        if (useLocations.size() == 4) break;
                    }
                    const std::size_t displayedLocationCount = static_cast<std::size_t>(useLocations.size());
                    if (dependency.locations.size() > displayedLocationCount) {
                        useLocations << tr("and %1 more use locations")
                            .arg(static_cast<qulonglong>(dependency.locations.size() - displayedLocationCount));
                    }
                    const QString definitionLocation = dependency.definitionLocationAmbiguous
                        ? tr("multiple conditional definitions")
                        : dependency.definitionFile.empty()
                            ? tr("definition not found")
                            : QStringLiteral("%1:%2")
                                .arg(displaySourcePath(dependency.definitionFile))
                                .arg(static_cast<qulonglong>(dependency.definitionLine));
                    detailLines << QStringLiteral("  %1: %2 = %3 [used at %4; defined at %5]")
                        .arg(QString::fromLatin1(fission::fissionScriptDependencyKindName(dependency.kind)),
                            QString::fromStdString(dependency.symbol), value,
                            useLocations.join(QStringLiteral(", ")), definitionLocation);
                }
            }
            if (targetCompatibility.evaluated && !targetCompatibility.dependencies.empty()) {
                detailLines << QString() << tr("Target resource checks (direct script references and supported transitive PRO links):");
                for (const auto& dependency : targetCompatibility.dependencies) {
                    const QString targetValue = dependency.targetValue
                        ? QStringLiteral(" -> %1").arg(static_cast<qlonglong>(*dependency.targetValue))
                        : QString();
                    const QString origin = dependency.transitive
                        ? tr(" [via %1: %2]").arg(QString::fromStdString(dependency.viaPrototype),
                            QString::fromStdString(dependency.viaField))
                        : tr(" [direct]");
                    detailLines << QStringLiteral("  %1: %2 = %3%4%5 - %6")
                        .arg(QString::fromLatin1(fission::fissionScriptTargetStatusName(dependency.status)),
                            QString::fromLatin1(fission::fissionScriptDependencyKindName(dependency.kind)),
                            QString::fromStdString(dependency.symbol), targetValue, origin,
                            QString::fromStdString(dependency.detail));
                }
            }
            for (const auto& warning : analysis.warnings) {
                detailLines << tr("Warning: %1").arg(QString::fromStdString(warning));
            }
            for (const auto& warning : targetCompatibility.warnings) {
                detailLines << tr("PRO scan warning: %1").arg(QString::fromStdString(warning));
            }
            dependencyDetails = detailLines.join(QLatin1Char('\n'));
            sourceStatus += analysis.preprocessingSucceeded
                ? tr("\n\nThe source was preprocessed with bundled sslc. This is a read-only analysis; no resources or remap files are written. The report follows supported links in effective PRO data, including FISSION list overrides for script SIDs and critter AI packets, weapon ammunition/projectile prototypes, and misc-item power sources. Art FIDs, prototype message text, elevator links, and other engine-specific fields are not yet part of this pass. Unverified references and incomplete PRO scans still require manual review.")
                : tr("\n\nThe source was found, but compiler-aware preprocessing did not complete. Resource candidates are therefore unfiltered and target compatibility was not evaluated. See Details for diagnostics.");
        } else if (sourceAvailable) {
            dependencyDetails = tr("The source file is available through a read-only archive mount. Native source-tree analysis is not available for this location yet.");
            sourceStatus += tr("\n\nSource-side dependency analysis is unavailable for this archive-only copy.");
        }

        QMessageBox scriptChoice(QMessageBox::Warning,
            tr("Prototype Has an External Script"),
            tr("This prototype references script '%1' at source index %2.\n\n"
               "Copying its compiled .int is not safe: the bytecode may contain resource IDs that refer to different objects or variables in the target project.")
                .arg(sourceScriptName.empty() ? tr("(unresolved)") : QString::fromStdString(sourceScriptName))
                .arg(static_cast<qulonglong>(sourceScriptIndex)),
            QMessageBox::NoButton, this);
        QString scriptChoiceDetails = sourceStatus
            + tr("\n\nYou can adopt the object without its original script behavior, or cancel adoption. The omission will be recorded in the project's MUCK metadata.");
        if (scriptImportPlan && scriptImportPlan->executionReady) {
            scriptChoiceDetails += tr("\n\nA separate SSL-only import is ready. It imports the source script and its supported dependencies into the project, but does not adopt this prototype.");
        }
        scriptChoice.setInformativeText(scriptChoiceDetails);
        auto* previewImportPlan = scriptImportPlan && scriptImportPlan->previewable
            ? scriptChoice.addButton(tr("Preview Import Plan"), QMessageBox::ActionRole)
            : nullptr;
        auto* importSourceScript = scriptImportPlan && scriptImportPlan->executionReady
            ? scriptChoice.addButton(tr("Import SSL Only"), QMessageBox::ActionRole)
            : nullptr;
        auto* adoptWithoutScript = scriptChoice.addButton(tr("Adopt Without Script"), QMessageBox::DestructiveRole);
        auto* cancelAdoption = scriptChoice.addButton(QMessageBox::Cancel);
        scriptChoice.setDefaultButton(cancelAdoption);
        scriptChoice.setEscapeButton(cancelAdoption);
        if (!dependencyDetails.isEmpty()) {
            scriptChoice.setDetailedText(dependencyDetails);
        }
        for (;;) {
            scriptChoice.exec();
            if (importSourceScript != nullptr && scriptChoice.clickedButton() == importSourceScript) {
                const FissionScriptImportTargetValidator validateTarget = [this](
                    std::string_view scriptName,
                    int plannedScriptIndex,
                    const std::vector<std::pair<int, std::string>>& plannedGvarSlots,
                    std::string& validationError) {
                    if (!_resourcesShared) {
                        validationError = "the target resource registries are unavailable.";
                        return false;
                    }
                    _resourcesShared->files().refresh();
                    const auto scriptReport = _resourcesShared->rebuildFissionScriptRegistry();
                    if (!scriptReport.vanillaListFound || !scriptReport.vanillaListValid
                        || !scriptReport.error.empty() || scriptReport.malformedEntries != 0
                        || !scriptReport.collisions.empty()) {
                        validationError = "the mounted script registry is missing, malformed, or has hash collisions.";
                        return false;
                    }
                    const auto currentScriptIndex = project::fissionScriptIndex(
                        scriptName, scriptReport.vanillaScriptCount);
                    if (!currentScriptIndex || *currentScriptIndex != plannedScriptIndex
                        || _resourcesShared->fissionScriptByName(scriptName)) {
                        validationError = "the target script index or registration for '" + std::string(scriptName)
                            + "' changed after planning.";
                        return false;
                    }
                    if (!plannedGvarSlots.empty()) {
                        const auto gvarReport = _resourcesShared->rebuildFissionGvarRegistry();
                        if (!gvarReport.vanillaFileFound || !gvarReport.vanillaSectionFound
                            || !gvarReport.error.empty() || gvarReport.malformedModEntries != 0
                            || !gvarReport.collisions.empty()) {
                            validationError = "the mounted GVAR registry is missing, malformed, or has hashed-slot collisions.";
                            return false;
                        }
                        for (const auto& [index, identity] : plannedGvarSlots) {
                            if (_resourcesShared->fissionGvar(index)) {
                                validationError = "the proposed GVAR slot for '" + identity + "' is no longer free.";
                                return false;
                            }
                        }
                    }
                    return true;
                };
                const FissionScriptImportResult importResult =
                    FissionScriptDependencyImporter::execute(*scriptImportPlan, project, validateTarget);
                if (!importResult.success) {
                    QtDialogs::showError(this, tr("SSL Import Failed"),
                        QString::fromUtf8(importResult.error.data(), static_cast<qsizetype>(importResult.error.size())));
                    continue;
                }
                if (_resourcesShared) {
                    _resourcesShared->files().refresh();
                    (void)_resourcesShared->rebuildFissionGvarRegistry();
                    (void)_resourcesShared->rebuildFissionScriptRegistry();
                }
                refreshFileBrowser();
                showStatusMessage(tr("Imported SSL script '%1' and its supported dependencies into the project.")
                    .arg(QString::fromStdString(scriptImportPlan->scriptName)));
                return std::nullopt;
            }
            if (previewImportPlan == nullptr || scriptChoice.clickedButton() != previewImportPlan) {
                break;
            }
            QMessageBox planPreview(QMessageBox::Information,
                tr("FISSION SSL Import Plan"),
                tr("MUCK has assembled an import plan for the SSL and its supported dependency closure. Review the planned identities, warnings, and blockers below."),
                QMessageBox::Ok, this);
            planPreview.setDetailedText(QString::fromStdString(scriptImportPlan->toText()));
            planPreview.setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
            planPreview.exec();
        }
        if (scriptChoice.clickedButton() != adoptWithoutScript) {
            return std::nullopt;
        }

        project::FissionProtoScriptOmission omission;
        omission.sourceIndex = sourceScriptIndex;
        omission.sourceName = sourceScriptName;
        omission.sourceAvailable = sourceAvailable;
        omission.reason = std::move(omissionReason);
        omittedScript = std::move(omission);
    }

    // FISSION hashes modName:protoName to make the runtime PID. Keep the source
    // .pro filename stem as the natural prototype name whenever it is available;
    // only add a deterministic suffix when this project already uses that name.
    const std::string baseProtoName = project::makeFissionProtoName(objectInfo.sourceVfsPath.stem().string());
    std::string protoName;
    uint32_t newPid = 0;
    for (unsigned suffix = 0; suffix < 10000; ++suffix) {
        std::string candidate = baseProtoName;
        if (suffix != 0) {
            std::string suffixText = "_" + sourceKey.substr(0, 8);
            if (suffix > 1) {
                suffixText += "_" + std::to_string(suffix - 1);
            }
            const std::size_t maxBaseLength = 127 - suffixText.size();
            candidate = baseProtoName.substr(0, maxBaseLength) + suffixText;
        }

        const bool nameUsed = std::any_of(protoProject->prototypes.begin(), protoProject->prototypes.end(),
            [&candidate, projectType](const project::FissionProtoDefinition& definition) {
                return definition.type == projectType
                    && lowerAscii(definition.protoName) == lowerAscii(candidate);
            });
        if (nameUsed) {
            continue;
        }

        const uint32_t candidatePid = fission::makeProtoPid(modName, candidate, objectType);
        const bool pidUsed = std::any_of(existingRegistry.begin(), existingRegistry.end(),
            [candidatePid, &modName, &candidate](const fission::FissionProtoEntry& entry) {
                return entry.pid == candidatePid && (entry.modName != modName || entry.protoName != candidate);
            });
        const auto relative = project::fissionProtoRelativePath(projectType, candidate);
        const auto path = relative ? project.workspace().resolveContentPath(*relative) : std::nullopt;
        std::error_code pathError;
        if (pidUsed || !path || !project.workspace().isSafeContentPath(*path)
            || std::filesystem::exists(*path, pathError) || pathError) {
            continue;
        }
        protoName = candidate;
        newPid = candidatePid;
        break;
    }
    if (protoName.empty() || newPid == 0) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("MUCK could not allocate a unique FISSION prototype identity for this object."));
        return std::nullopt;
    }

    const auto blockBase = fission::makeMessageBlockBaseId(
        fission::MessageBlockType::PROTO, modName, messageBlockKey);
    if (blockBase == 0) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("MUCK could not allocate the prototype's name and description message IDs."));
        return std::nullopt;
    }
    const std::size_t localMessageIndex = static_cast<std::size_t>(std::count_if(
        protoProject->prototypes.begin(), protoProject->prototypes.end(), [projectType](const auto& definition) {
            return definition.type == projectType;
        }));

    auto sourceMessage = [&](uint32_t id) -> std::string {
        if (fission::isModProtoPid(static_cast<uint32_t>(sourcePro.header.PID))) {
            if (const auto message = sourceResources.fissionProtoMessage(objectType, static_cast<int>(id));
                message && !message->text.empty()) {
                return message->text;
            }
        }
        if (const Msg* messages = ProHelper::msgFile(sourceResources, objectType); messages != nullptr) {
            const auto found = messages->getMessages().find(static_cast<int>(id));
            if (found != messages->getMessages().end()) {
                return found->second.text;
            }
        }
        return {};
    };

    std::string displayName = sourceMessage(sourcePro.header.message_id);
    if (displayName.empty()) {
        displayName = objectInfo.displayName.toUtf8().toStdString();
    }
    if (displayName.empty() || displayName == objectInfo.proFileName.toStdString()) {
        displayName = objectInfo.proFileName.toStdString();
        if (displayName.ends_with(".pro")) {
            displayName.resize(displayName.size() - 4);
        }
    }
    std::string description = sourceMessage(sourcePro.header.message_id + 1u);
    displayName = safeMessageText(std::move(displayName));
    description = safeMessageText(std::move(description));
    if (displayName.empty()) {
        displayName = protoName;
    }

    struct PendingArtFile {
        std::filesystem::path relativePath;
        std::vector<uint8_t> bytes;
    };
    std::vector<PendingArtFile> pendingArtFiles;
    std::map<std::string, std::vector<std::string>> artListEntries;
    std::map<std::string, std::string> assetStemBySource;
    std::set<std::pair<unsigned, int>> pendingArtSlots;
    static constexpr std::array<std::string_view, 11> artCategories{
        "items", "critters", "scenery", "walls", "tiles", "misc", "intrface", "inven", "heads", "backgrnd", "skilldex"
    };
    static constexpr char headAnimation1[] = "gggnnnbbbgnb";
    static constexpr char headAnimation2[] = "vfngfbnfvppp";

    auto readSourceBytes = [&](const std::filesystem::path& path) -> std::optional<std::vector<uint8_t>> {
        const auto bytes = sourceResources.files().readRawBytes(path);
        if (!bytes) {
            return std::nullopt;
        }
        // Do not commit an art dependency that exists as bytes but is not a usable FRM.
        // Critter/head imports may copy several related animation files, so validate each one.
        if (resource::hasFrmExtension(path.generic_string())) {
            try {
                if (!sourceResources.repository().load<Frm>(path)) {
                    return std::nullopt;
                }
            } catch (const std::exception& e) {
                spdlog::warn("MainWindow: rejected malformed reference FRM '{}': {}", path.generic_string(), e.what());
                return std::nullopt;
            }
        }
        return bytes;
    };
    auto allocateArtStem = [&](unsigned typeValue, const std::string& identity) -> std::optional<std::string> {
        for (unsigned attempt = 0; attempt < 4096; ++attempt) {
            const std::string stem = "muck_" + [&]() {
                std::ostringstream hashText;
                hashText << std::hex << std::setfill('0') << std::setw(12) << (hash64(identity) & 0xFFFFFFFFFFFFull);
                return hashText.str();
            }() + (attempt == 0 ? std::string{} : "_" + std::to_string(attempt));
            const int index = fission::makeArtIndex(stem);
            if (pendingArtSlots.contains({ typeValue, index })) {
                continue;
            }
            const uint32_t probeFid = 0x80000000u
                | (static_cast<uint32_t>(typeValue) << 24)
                | static_cast<uint32_t>(index - fission::MOD_ART_START);
            bool occupied = false;
            try {
                (void)_resourcesShared->frmResolver().resolve(probeFid);
                occupied = true;
            } catch (const std::exception& e) {
                // An absent registry entry is free; a registered-but-unusable (for example PNG)
                // slot is still occupied and must not be overwritten by this import.
                occupied = std::string_view(e.what()).find("is not registered") == std::string_view::npos;
            }
            if (!occupied) {
                pendingArtSlots.emplace(typeValue, index);
                return stem;
            }
        }
        return std::nullopt;
    };

    auto importArtForFid = [&](uint32_t sourceFid) -> std::optional<uint32_t> {
        if (sourceFid == 0xFFFFFFFFu) {
            return sourceFid;
        }
        const unsigned typeValue = (sourceFid & 0x0F000000u) >> 24;
        if (typeValue >= artCategories.size()) {
            return std::nullopt;
        }
        std::filesystem::path resolvedPath;
        try {
            resolvedPath = sourceResources.frmResolver().resolve(sourceFid);
        } catch (const std::exception& e) {
            spdlog::warn("MainWindow: could not resolve reference art FID 0x{:08X}: {}", sourceFid, e.what());
            return std::nullopt;
        }
        const std::string filename = resolvedPath.filename().string();
        const std::string extension = resolvedPath.extension().string();
        const auto requestedBytes = readSourceBytes(resolvedPath);
        if (!requestedBytes) {
            return std::nullopt;
        }
        const auto equalFilename = [](std::string_view left, std::string_view right) {
            if (left.size() != right.size()) return false;
            for (std::size_t i = 0; i < left.size(); ++i) {
                const auto lower = [](unsigned char ch) {
                    return ch >= 'A' && ch <= 'Z' ? static_cast<unsigned char>(ch + ('a' - 'A')) : ch;
                };
                if (lower(static_cast<unsigned char>(left[i])) != lower(static_cast<unsigned char>(right[i]))) {
                    return false;
                }
            }
            return true;
        };
        std::string originalBase = resolvedPath.stem().string();
        std::filesystem::path sourceBasePath = resolvedPath.parent_path() / originalBase;
        std::string variantSuffix;

        if (typeValue == static_cast<unsigned>(Frm::FRM_TYPE::CRITTER)) {
            if (originalBase.size() <= 2) {
                return std::nullopt;
            }
            originalBase.resize(originalBase.size() - 2);
            sourceBasePath = resolvedPath.parent_path() / originalBase;
        } else if (typeValue == static_cast<unsigned>(Frm::FRM_TYPE::HEAD)) {
            const uint32_t animation = (sourceFid & 0x00FF0000u) >> 16;
            const uint32_t weapon = (sourceFid & 0x0000F000u) >> 12;
            if (animation >= sizeof(headAnimation1) - 1) {
                return std::nullopt;
            }
            variantSuffix.push_back(headAnimation1[animation]);
            if (headAnimation2[animation] == 'f') {
                variantSuffix.push_back('f');
                variantSuffix += std::to_string(weapon);
            } else {
                variantSuffix.push_back(headAnimation2[animation]);
            }
            if (!originalBase.ends_with(variantSuffix)) {
                return std::nullopt;
            }
            originalBase.resize(originalBase.size() - variantSuffix.size());
            sourceBasePath = resolvedPath.parent_path() / originalBase;
        }

        const std::string assetIdentity = sourceIdentity + "|art|" + std::to_string(typeValue)
            + "|" + sourceBasePath.lexically_normal().generic_string();
        std::string newStem;
        const auto existingStem = assetStemBySource.find(assetIdentity);
        if (existingStem != assetStemBySource.end()) {
            newStem = existingStem->second;
        } else {
            const auto allocated = allocateArtStem(typeValue, assetIdentity);
            if (!allocated) {
                return std::nullopt;
            }
            newStem = *allocated;
            assetStemBySource.emplace(assetIdentity, newStem);

            const std::string category(artCategories[typeValue]);
            bool copiedRequestedAsset = false;
            if (typeValue == static_cast<unsigned>(Frm::FRM_TYPE::CRITTER)) {
                const std::string sourceBase = originalBase;
                for (const auto& file : sourceResources.files().list("art/critters/*")) {
                    const std::string sourceFilename = file.filename().string();
                    if (!CritterFrmResolver::matchesCritterBase(sourceBase, sourceFilename)) {
                        continue;
                    }
                    const auto bytes = readSourceBytes(file);
                    if (!bytes) {
                        continue;
                    }
                    const std::string tail = sourceFilename.substr(sourceBase.size());
                    pendingArtFiles.push_back({ std::filesystem::path("art/critters") / (newStem + tail), *bytes });
                    if (equalFilename(sourceFilename, filename)) {
                        copiedRequestedAsset = true;
                    }
                }
                if (!copiedRequestedAsset) {
                    const std::string tail = filename.substr(originalBase.size());
                    pendingArtFiles.push_back({ std::filesystem::path("art/critters") / (newStem + tail), *requestedBytes });
                    copiedRequestedAsset = true;
                }
            } else if (typeValue == static_cast<unsigned>(Frm::FRM_TYPE::HEAD)) {
                for (uint32_t animation = 0; animation < sizeof(headAnimation1) - 1; ++animation) {
                    const uint32_t weaponEnd = headAnimation2[animation] == 'f' ? 16u : 1u;
                    for (uint32_t weapon = 0; weapon < weaponEnd; ++weapon) {
                        std::string suffix(1, headAnimation1[animation]);
                        if (headAnimation2[animation] == 'f') {
                            suffix += "f" + std::to_string(weapon);
                        } else {
                            suffix.push_back(headAnimation2[animation]);
                        }
                        const std::filesystem::path candidate = resolvedPath.parent_path() / (originalBase + suffix + ".frm");
                        const auto bytes = readSourceBytes(candidate);
                        if (!bytes) {
                            continue;
                        }
                        pendingArtFiles.push_back({ std::filesystem::path("art/heads") / (newStem + suffix + ".frm"), *bytes });
                        if (equalFilename(candidate.filename().string(), filename)) {
                            copiedRequestedAsset = true;
                        }
                    }
                }
                if (!copiedRequestedAsset) {
                    pendingArtFiles.push_back({
                        std::filesystem::path("art/heads") / (newStem + variantSuffix + extension), *requestedBytes });
                    copiedRequestedAsset = true;
                }
            } else {
                const std::string token = newStem + extension;
                pendingArtFiles.push_back({ std::filesystem::path("art") / category / token, *requestedBytes });
                artListEntries[category].push_back(token);
                copiedRequestedAsset = true;
            }

            if (typeValue == static_cast<unsigned>(Frm::FRM_TYPE::CRITTER)
                || typeValue == static_cast<unsigned>(Frm::FRM_TYPE::HEAD)) {
                artListEntries[category].push_back(newStem);
            }
            if (!copiedRequestedAsset) {
                return std::nullopt;
            }
        }

        const int index = fission::makeArtIndex(newStem);
        const uint32_t remapped = (sourceFid & ~0x0FFFu)
            | static_cast<uint32_t>(index - fission::MOD_ART_START)
            | 0x80000000u;
        return remapped;
    };

    Pro adoptedPro = sourcePro;
    adoptedPro.header.PID = static_cast<int32_t>(newPid);
    adoptedPro.header.message_id = blockBase + static_cast<uint32_t>(localMessageIndex * 2);
    if (omittedScript) {
        // PRO commonItemData.SID uses 0xFFFFFFFF to mean that the prototype has no script.
        adoptedPro.commonItemData.SID = 0xFFFFFFFFu;
    }
    auto remapField = [&](int32_t& field) -> bool {
        const auto remapped = importArtForFid(static_cast<uint32_t>(field));
        if (!remapped) return false;
        field = static_cast<int32_t>(*remapped);
        return true;
    };
    if (!remapField(adoptedPro.header.FID)) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("MUCK could not copy the object's main FRM artwork from the external resource."));
        return std::nullopt;
    }
    if (objectType == Pro::OBJECT_TYPE::ITEM) {
        if (!remapField(adoptedPro.commonItemData.inventoryFID)) {
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("MUCK could not copy the object's inventory artwork from the external resource."));
            return std::nullopt;
        }
        if (sourcePro.itemType() == Pro::ITEM_TYPE::ARMOR) {
            if (!remapField(adoptedPro.armorData.armorMaleFID)
                || !remapField(adoptedPro.armorData.armorFemaleFID)) {
                QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                    tr("MUCK could not copy the armor artwork from the external resource."));
                return std::nullopt;
            }
        }
    } else if (objectType == Pro::OBJECT_TYPE::CRITTER) {
        const auto remapped = importArtForFid(adoptedPro.critterData.headFID);
        if (!remapped) {
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("MUCK could not copy the critter's head artwork from the external resource."));
            return std::nullopt;
        }
        adoptedPro.critterData.headFID = *remapped;
    }

    const auto protoRelative = project::fissionProtoRelativePath(projectType, protoName);
    const auto protoPath = protoRelative ? project.workspace().resolveContentPath(*protoRelative) : std::nullopt;
    if (!protoPath || !project.workspace().isSafeContentPath(*protoPath)) {
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("The generated prototype path is not safe inside the project workspace."));
        return std::nullopt;
    }

    std::vector<std::filesystem::path> createdFiles;
    std::map<std::filesystem::path, std::optional<std::string>> originalArtLists;
    auto rollbackFiles = [&]() {
        for (auto it = originalArtLists.rbegin(); it != originalArtLists.rend(); ++it) {
            std::error_code ec;
            if (it->second) {
                std::filesystem::create_directories(it->first.parent_path(), ec);
                std::ofstream restore(it->first, std::ios::binary | std::ios::trunc);
                if (restore) {
                    restore.write(it->second->data(), static_cast<std::streamsize>(it->second->size()));
                }
            } else {
                std::filesystem::remove(it->first, ec);
            }
        }
        for (auto it = createdFiles.rbegin(); it != createdFiles.rend(); ++it) {
            std::error_code ec;
            std::filesystem::remove(*it, ec);
        }
    };
    auto writeBytes = [&](const std::filesystem::path& path, const std::vector<uint8_t>& bytes) -> bool {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec || std::filesystem::exists(path, ec) || ec) {
            return false;
        }
        std::ofstream output(path, std::ios::binary | std::ios::trunc);
        if (!output) return false;
        output.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        output.close();
        if (!output) {
            std::filesystem::remove(path, ec);
            return false;
        }
        createdFiles.push_back(path);
        return true;
    };

    for (const PendingArtFile& artFile : pendingArtFiles) {
        const auto destination = project.workspace().resolveContentPath(artFile.relativePath.generic_string());
        if (!destination || !project.workspace().isSafeContentPath(*destination)
            || !writeBytes(*destination, artFile.bytes)) {
            rollbackFiles();
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("MUCK could not write the object's artwork into the project."));
            return std::nullopt;
        }
    }

    for (const auto& [category, tokens] : artListEntries) {
        const std::filesystem::path relative = std::filesystem::path("art") / category / (category + "_" + modName + ".lst");
        const auto destination = project.workspace().resolveContentPath(relative.generic_string());
        if (!destination || !project.workspace().isSafeContentPath(*destination)) {
            rollbackFiles();
            QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                tr("The generated artwork list path is not safe inside the project workspace."));
            return std::nullopt;
        }
        std::optional<std::string> original;
        std::error_code ec;
        if (std::filesystem::exists(*destination, ec) && !ec) {
            std::ifstream input(*destination, std::ios::binary);
            if (!input) {
                rollbackFiles();
                QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
                    tr("MUCK could not read the project's existing artwork list."));
                return std::nullopt;
            }
            original = std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
        } else if (ec) {
            rollbackFiles();
            return std::nullopt;
        }
        originalArtLists.emplace(*destination, original);
        std::string contents = original.value_or(std::string{});
        for (const std::string& token : tokens) {
            if (!contents.empty() && contents.back() != '\n' && contents.back() != '\r') {
                contents.push_back('\n');
            }
            contents += token + "\n";
        }
        const std::filesystem::path temporary(destination->string() + ".muck-tmp");
        std::filesystem::create_directories(destination->parent_path(), ec);
        if (ec) {
            rollbackFiles();
            return std::nullopt;
        }
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            if (!output) {
                rollbackFiles();
                return std::nullopt;
            }
            output.write(contents.data(), static_cast<std::streamsize>(contents.size()));
            output.close();
            if (!output) {
                std::filesystem::remove(temporary, ec);
                rollbackFiles();
                return std::nullopt;
            }
        }
        if (std::filesystem::exists(*destination, ec) && !ec) {
            std::filesystem::remove(*destination, ec);
            if (ec) {
                std::filesystem::remove(temporary, ec);
                rollbackFiles();
                return std::nullopt;
            }
        }
        std::filesystem::rename(temporary, *destination, ec);
        if (ec) {
            std::filesystem::remove(temporary, ec);
            rollbackFiles();
            return std::nullopt;
        }
    }

    ProWriter writer;
    try {
        writer.openFile(*protoPath, false);
        createdFiles.push_back(*protoPath);
        adoptedPro.setPath(*protoPath);
        if (!writer.write(adoptedPro)) {
            throw std::runtime_error("the PRO writer reported a failure");
        }
        writer.flush();
    } catch (const FileExistsException& e) {
        // A file appeared after the unique-path check. It is not ours to remove.
        rollbackFiles();
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("The generated project prototype path is already occupied: %1").arg(QString::fromStdString(e.filePath().string())));
        return std::nullopt;
    } catch (const std::exception& e) {
        if (std::find(createdFiles.begin(), createdFiles.end(), *protoPath) == createdFiles.end()) {
            std::error_code cleanupError;
            std::filesystem::remove(*protoPath, cleanupError);
        }
        rollbackFiles();
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"),
            tr("MUCK could not write the new project prototype: %1").arg(QString::fromUtf8(e.what())));
        return std::nullopt;
    }

    const project::FissionProtoProject previousProtoProject = *protoProject;
    project::FissionProtoDefinition definition;
    definition.type = projectType;
    definition.protoName = protoName;
    definition.displayName = displayName;
    definition.description = description;
    definition.sourceKey = sourceKey;
    definition.omittedScript = omittedScript;
    protoProject->prototypes.push_back(std::move(definition));
    if (!project::FissionProtoProjectStore::save(project, *protoProject, &error)) {
        rollbackFiles();
        QtDialogs::showWarning(this, tr("Cannot Adopt Object"), QString::fromStdString(error));
        return std::nullopt;
    }

    const auto refreshAdoptionResources = [&]() {
        _resourcesShared->files().refresh();
        _resourcesShared->repository().forget(std::filesystem::path(*protoRelative));
        for (const PendingArtFile& artFile : pendingArtFiles) {
            _resourcesShared->repository().forget(artFile.relativePath);
        }
        for (const auto& [category, tokens] : artListEntries) {
            (void)tokens;
            const std::string relative = "art/" + category + "/" + category + "_" + modName + ".lst";
            _resourcesShared->repository().forget(relative);
        }
        (void)_resourcesShared->rebuildFissionProtoRegistry();
        (void)_resourcesShared->rebuildFissionArtRegistry();
        (void)_resourcesShared->rebuildFissionMessageRegistry();
        (void)_resourcesShared->rebuildFissionScriptRegistry();
        if (_fileBrowserPanel != nullptr) {
            _fileBrowserPanel->refreshFileList();
        }
    };

    refreshAdoptionResources();

    std::string verificationError;
    try {
        const auto registeredPrototypes = _resourcesShared->fissionPrototypes(modName);
        const auto registered = std::find_if(registeredPrototypes.begin(), registeredPrototypes.end(),
            [newPid, &protoName](const fission::FissionProtoEntry& entry) {
                return entry.pid == newPid && entry.protoName == protoName;
            });
        if (registered == registeredPrototypes.end()) {
            verificationError = "the new prototype was not found in the rebuilt FISSION prototype registry";
        } else {
            Pro* loadedPrototype = _resourcesShared->loadPro(newPid);
            if (loadedPrototype == nullptr || static_cast<uint32_t>(loadedPrototype->header.PID) != newPid) {
                verificationError = "the new prototype could not be loaded back through the project resource system";
            } else if (omittedScript && hasScriptId && loadedPrototype->commonItemData.SID != 0xFFFFFFFFu) {
                verificationError = "the adopted prototype still references its original script after the script was omitted";
            }
        }

        if (verificationError.empty()) {
            const int nameMessageId = static_cast<int>(adoptedPro.header.message_id);
            const auto nameMessage = _resourcesShared->fissionProtoMessage(objectType, nameMessageId);
            const auto descriptionMessage = _resourcesShared->fissionProtoMessage(objectType, nameMessageId + 1);
            if (!nameMessage || !descriptionMessage
                || nameMessage->text != displayName || descriptionMessage->text != description) {
                verificationError = "the prototype's generated name/description messages did not resolve from the project";
            }
        }

        if (verificationError.empty()) {
            std::vector<uint32_t> requiredFids{ static_cast<uint32_t>(adoptedPro.header.FID) };
            if (objectType == Pro::OBJECT_TYPE::ITEM) {
                requiredFids.push_back(static_cast<uint32_t>(adoptedPro.commonItemData.inventoryFID));
                if (sourcePro.itemType() == Pro::ITEM_TYPE::ARMOR) {
                    requiredFids.push_back(static_cast<uint32_t>(adoptedPro.armorData.armorMaleFID));
                    requiredFids.push_back(static_cast<uint32_t>(adoptedPro.armorData.armorFemaleFID));
                }
            } else if (objectType == Pro::OBJECT_TYPE::CRITTER) {
                requiredFids.push_back(adoptedPro.critterData.headFID);
            }

            for (const uint32_t fid : requiredFids) {
                if (fid == 0xFFFFFFFFu) {
                    continue; // -1 is FISSION's valid "no inventory art" sentinel.
                }
                const std::filesystem::path artPath = _resourcesShared->frmResolver().resolve(fid);
                if (!_resourcesShared->files().readRawBytes(artPath)) {
                    verificationError = "a remapped FRM could not be read back from the project: " + artPath.generic_string();
                    break;
                }
            }
        }

        if (verificationError.empty()) {
            for (const PendingArtFile& artFile : pendingArtFiles) {
                if (!_resourcesShared->files().readRawBytes(artFile.relativePath)) {
                    verificationError = "an imported artwork dependency could not be read back from the project: "
                        + artFile.relativePath.generic_string();
                    break;
                }
            }
        }
    } catch (const std::exception& exception) {
        verificationError = exception.what();
    }

    if (!verificationError.empty()) {
        std::string restoreError;
        bool metadataRestored = project::FissionProtoProjectStore::save(
            project, previousProtoProject, &restoreError);
        if (metadataRestored) {
            rollbackFiles();
            refreshAdoptionResources();
        } else {
            spdlog::critical("Object Palette adoption verification failed ('{}') and project metadata rollback failed ('{}'). Imported files were retained to avoid leaving a registry pointing at removed files.",
                verificationError, restoreError);
        }
        QtDialogs::showWarning(this, tr("Object Adoption Failed"),
            metadataRestored
                ? tr("MUCK imported the object but could not verify it through the project resource system. The import was rolled back.\n\n%1")
                    .arg(QString::fromStdString(verificationError))
                : tr("MUCK could not verify the imported object, and could not restore the previous project registries. The imported files were retained to avoid breaking the project.\n\nVerification: %1\n\nRollback: %2")
                    .arg(QString::fromStdString(verificationError), QString::fromStdString(restoreError)));
        return std::nullopt;
    }

    if (_objectPalettePanel) {
        _objectPalettePanel->refreshObjects();
    }
    QString message = tr("Added %1 to the project as %2 (PID 0x%3).")
        .arg(QString::fromStdString(displayName), QString::fromStdString(protoName))
        .arg(newPid, 8, 16, QLatin1Char('0'));
    if (omittedScript) {
        message += tr(" Original script omitted; see MUCK prototype metadata.");
    }
    showStatusMessage(message);
    spdlog::info("{}", message.toStdString());
    return newPid;
}

std::optional<uint32_t> MainWindow::bringInFromOtherGame(const QString& source, uint32_t sourcePid) {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return std::nullopt;
    }
    showStatusMessage(QString("Bringing %1 into your mod...").arg(pidText(sourcePid)));
    const ModToolResult result = runWithWaitCursor(*runner, { "port", source, pidText(sourcePid) });
    if (!result.ok) {
        clearStatusMessage();
        QtDialogs::showWarning(this, "Bring In from Another Game", result.error);
        return std::nullopt;
    }
    bool parsed = false;
    const uint32_t pid = result.json.value("pid").toString().toUInt(&parsed, 0);
    if (!parsed) {
        QtDialogs::showWarning(this, "Bring In from Another Game", "The mod tools gave no PID for it.");
        return std::nullopt;
    }

    mountOverlay(result.json);

    QString message = result.json.value("new").toBool()
        ? QString("Brought %1 in from %2 as %3. Tools > Apply New Art puts it in the game.")
              .arg(pidText(sourcePid), result.json.value("label").toString(), pidText(pid))
        : QString("%1 from %2 is already in your mod as %3.")
              .arg(pidText(sourcePid), result.json.value("label").toString(), pidText(pid));
    const QJsonArray notes = result.json.value("notes").toArray();
    for (const auto& note : notes) {
        message += " " + note.toString();
    }
    showStatusMessage(message);
    spdlog::info("{}", message.toStdString());
    return pid;
}

void MainWindow::mountOverlay(const QJsonObject& answer) {
    // The overlay holds the lists a deploy would write and the new files. Mounted last it wins over
    // the mod's deployed layer; the lists it replaces are read again from it.
    const QString overlay = answer.value("overlay").toString();
    if (overlay.isEmpty()) {
        return;
    }
    const std::filesystem::path overlayPath(overlay.toStdU16String());
    auto& files = _resourcesShared->files();
    const auto mounts = files.mounts();
    const bool mounted = std::any_of(mounts.begin(), mounts.end(), [&overlayPath](const auto& mount) {
        std::error_code ec;
        return std::filesystem::equivalent(mount.sourcePath, overlayPath, ec);
    });
    if (mounted) {
        files.refresh();
    } else {
        files.addDataPath(overlayPath);
    }
    for (const auto& value : answer.value("changed").toArray()) {
        _resourcesShared->repository().forget(value.toString().toStdString());
    }
}

std::optional<QString> MainWindow::convertStampFromOtherGame(const QString& source, const QString& stampPath) {
    auto runner = makeModToolsRunner();
    if (!runner) {
        return std::nullopt;
    }
    showStatusMessage("Bringing the stamp's pieces into your mod (the first time takes a little while)...");
    const ModToolResult result = runWithWaitCursor(*runner, { "stamp-convert", source, QDir::toNativeSeparators(stampPath) });
    if (!result.ok) {
        clearStatusMessage();
        QtDialogs::showWarning(this, "Stamp from Another Game", result.error);
        return std::nullopt;
    }
    mountOverlay(result.json);
    const QString label = result.json.value("label").toString();
    const QString folder = QFileInfo(QFileInfo(result.json.value("stamp").toString()).path()).fileName();
    QString message = result.json.value("new").toBool()
        ? QString("Converted the stamp from %1 into your mod; it is in your stamps (Custom > %2). "
                  "Tools > Apply New Art puts its new pieces in the game.")
              .arg(label, folder)
        : QString("Using the stamp from %1 converted before (Custom > %2).").arg(label, folder);
    for (const auto& note : result.json.value("notes").toArray()) {
        message += " " + note.toString();
    }
    showStatusMessage(message);
    spdlog::info("{}", message.toStdString());
    return result.json.value("stamp").toString();
}

void MainWindow::onPlayGame() {
    // No save prompt: playGame writes the in-memory map into the game folder, so the file on disk
    // has no bearing on what is played.
    const Map::MapFile* mapFile = _currentEditorWidget ? &_currentEditorWidget->getMapFile() : nullptr;
    std::string mapFilename = _currentEditorWidget ? _currentEditorWidget->getMap()->filename() : "";

    if (!mapFilename.ends_with(".map")) {
        mapFilename += ".map";
    }

    _gameLauncher->playGame(mapFile, mapFilename);
}

void MainWindow::showSavePatternDialog() {
    if (!_currentEditorWidget || !hasActiveMap()) {
        showStatusMessage("Open a map and select objects or tiles first.");
        return;
    }
    auto* selectionManager = _currentEditorWidget->getSelectionManager();
    Map* map = _currentEditorWidget->getMap();
    if (!selectionManager || !map) {
        return;
    }

    const project::Project* projectContext = projectForCurrentMap();
    const bool projectOwnedMap = projectContext != nullptr;
    QString saveDirectory = pattern::PatternLibrary::customDir();
    std::filesystem::path projectPatternsRoot;
    if (projectOwnedMap) {
        const std::filesystem::path editorRoot = projectContext->workspace().editorDataPath();
        projectPatternsRoot = editorRoot / "patterns";
        const std::filesystem::path projectPatterns = projectPatternsRoot / "Custom";
        if (!projectContext->workspace().isSafeContentPath(projectPatterns)) {
            QtDialogs::showError(this, "Save Selection as Pattern",
                "The project pattern folder resolves outside the project's private .muck data directory.");
            return;
        }
        std::error_code ec;
        std::filesystem::create_directories(projectPatterns, ec);
        if (ec) {
            QtDialogs::showError(this, "Save Selection as Pattern",
                QString("Could not create the project pattern folder: %1").arg(QString::fromStdString(ec.message())));
            return;
        }
        const auto canonicalProjectRoot = std::filesystem::canonical(
            projectContext->workspace().rootPath(), ec);
        if (ec) {
            QtDialogs::showError(this, "Save Selection as Pattern", "The project workspace could not be resolved safely.");
            return;
        }
        ec.clear();
        const auto canonicalEditorRoot = std::filesystem::canonical(editorRoot, ec);
        if (ec) {
            QtDialogs::showError(this, "Save Selection as Pattern", "The project's private editor-data folder could not be resolved safely.");
            return;
        }
        ec.clear();
        const auto canonicalPatterns = std::filesystem::canonical(projectPatterns, ec);
        std::filesystem::path relativeEditor;
        std::filesystem::path relativePatterns;
        if (ec || !relativePathWithin(canonicalProjectRoot, canonicalEditorRoot, relativeEditor)
            || relativeEditor.generic_string() != ".muck"
            || !relativePathWithin(canonicalEditorRoot, canonicalPatterns, relativePatterns)
            || relativePatterns.generic_string() != "patterns/Custom") {
            QtDialogs::showError(this, "Save Selection as Pattern",
                "The project pattern folder resolves outside the project's private .muck data directory.");
            return;
        }
        saveDirectory = QString::fromStdString(projectPatterns.string());
    }

    const QString path = QFileDialog::getSaveFileName(
        this, "Save Selection as Pattern", saveDirectory, "M.U.C.K. Pattern (*.json)");
    if (path.isEmpty()) {
        return;
    }
    if (projectOwnedMap) {
        const std::filesystem::path selectedPath(path.toStdString());
        std::error_code ec;
        const auto canonicalPatternsRoot = std::filesystem::weakly_canonical(projectPatternsRoot, ec);
        if (ec || !projectContext->workspace().isSafeContentPath(selectedPath)) {
            QtDialogs::showError(this, "Save Selection as Pattern",
                "The selected pattern path is not a safe project-private location.");
            return;
        }
        ec.clear();
        const auto canonicalSelectedPath = std::filesystem::weakly_canonical(selectedPath, ec);
        std::filesystem::path relativeSelected;
        if (ec || !relativePathWithin(canonicalPatternsRoot, canonicalSelectedPath, relativeSelected)) {
            QtDialogs::showError(this, "Save Selection as Pattern",
                "Project patterns must be saved inside the project's private .muck/patterns folder.");
            return;
        }
    }

    const std::string name = QFileInfo(path).completeBaseName().toStdString();
    auto pattern = pattern::PatternBuilder::fromSelection(
        selectionManager->getCurrentSelection(), *map, _currentEditorWidget->getCurrentElevation(), name);
    if (!pattern.has_value()) {
        showStatusMessage("Nothing selected to save as a pattern.");
        return;
    }
    if (projectOwnedMap) {
        const auto& target = _activeProject->targetProfile();
        pattern->origin = pattern::PatternOrigin{
            std::string(target.sourceGameKey),
            std::string(target.key),
            projectContext->descriptor().projectId,
            projectContext->descriptor().internalName,
        };
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        showStatusMessage("Failed to write pattern file.");
        return;
    }
    const QByteArray serialized = pattern::PatternSerializer::serialize(*pattern);
    if (file.write(serialized) != serialized.size() || !file.commit()) {
        showStatusMessage("Failed to save the pattern completely.");
        return;
    }
    showStatusMessage(QString("Saved pattern '%1' (%2 variant).")
            .arg(QString::fromStdString(pattern->name))
            .arg(pattern->variants.size()));
}

void MainWindow::showStampPatternDialog() {
    if (!_currentEditorWidget || !hasActiveMap()) {
        // A box, not the status bar: from the welcome screen nothing else would happen at all.
        QtDialogs::showInfo(this, "Stamp Pattern",
            "Open a map first (File > Open Map, or File > New Map for an empty one): a stamp is placed "
            "on the map you are editing. Then Edit > Stamp Pattern again.");
        return;
    }

    PatternBrowserDialog dialog(*_resourcesShared, this);
    if (const project::Project* projectContext = projectForCurrentMap()) {
        if (!dialog.setProjectContext(*projectContext)) {
            // A project map must never fall back to the unscoped global Pattern Library.
            return;
        }
    }
    if (modToolsConfigured()) {
        // The stamps that came with gecko and were cut from another game: drawn with that game's data,
        // converted into the mod when picked.
        dialog.setOtherGames(
            [this]() {
                std::map<QString, PatternBrowserDialog::StampGame> games;
                ModToolsRunner runner(ModToolsRunner::resolveRoot(_settings->getModToolsRoot()), _settings->getPythonExecutable());
                const QJsonObject folders = runner.runAndWait({ "stamp-games" }).json.value("folders").toObject();
                for (auto it = folders.constBegin(); it != folders.constEnd(); ++it) {
                    const QJsonObject game = it.value().toObject();
                    games[it.key()] = { game.value("id").toString(), game.value("label").toString(),
                        game.value("available").toBool(), game.value("why").toString() };
                }
                return games;
            },
            [this](const QString& id, const QString& label) -> resource::GameResources* {
                return _objectPalettePanel ? _objectPalettePanel->otherGameResources(id, label) : nullptr;
            });
    }
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    auto selected = dialog.selectedPattern();
    if (selected.has_value() && !dialog.selectedGameId().isEmpty()) {
        const auto converted = convertStampFromOtherGame(dialog.selectedGameId(), dialog.selectedPath());
        if (!converted) {
            return;
        }
        QFile file(*converted);
        selected = file.open(QIODevice::ReadOnly) ? pattern::PatternSerializer::deserialize(file.readAll()) : std::nullopt;
        if (!selected) {
            QtDialogs::showWarning(this, "Stamp from Another Game", "The converted stamp couldn't be read: " + *converted);
            return;
        }
    }
    if (selected.has_value()) {
        _currentEditorWidget->beginStampPattern(std::move(*selected));
    }
}

void MainWindow::showFillDialog() {
    if (!_currentEditorWidget || !hasActiveMap()) {
        showStatusMessage("Open a map before filling a selection.");
        return;
    }
    if (!_currentEditorWidget->hasFillableSelection()) {
        showStatusMessage("Select an area (floor/roof tiles or hexes) to fill first.");
        return;
    }
    // The dialog drives the editor's preview/apply over the current selection; closing it clears any
    // live ghost (its destructor calls clearFillPreview).
    FillDialog dialog(*_currentEditorWidget, this, projectForCurrentMap());
    dialog.exec();
}

void MainWindow::updateFillSelectionAction() {
    if (!_fillSelectionAction) {
        return;
    }
    const bool enabled = _currentEditorWidget && hasActiveMap()
        && _currentEditorWidget->hasFillableSelection();
    _fillSelectionAction->setEnabled(enabled);
}

void MainWindow::updateEraseSelectionActions() {
    const bool open = _currentEditorWidget && hasActiveMap();
    if (_eraseSelectedFloorAction) {
        _eraseSelectedFloorAction->setEnabled(open && _currentEditorWidget->hasSelectedTiles(false));
    }
    if (_eraseSelectedRoofAction) {
        _eraseSelectedRoofAction->setEnabled(open && _currentEditorWidget->hasSelectedTiles(true));
    }
}

void MainWindow::showMapBrowserDialog() {
    // The Game list above the maps (the same games as the object palette's): picking one opens the
    // browser again on that game's maps, drawn with its own data.
    QList<MapBrowserDialog::Game> others;
    if (modToolsConfigured()) {
        QString note;
        for (const auto& [id, label] : listOtherGames(&note)) {
            others.push_back({ id, label });
        }
    }
    QString game; // "" = the game being edited
    for (;;) {
        resource::GameResources* resources = _resourcesShared.get();
        std::vector<std::filesystem::path> dataPaths;
        if (game.isEmpty()) {
            dataPaths = baseGameDataPathsForCurrentContext();
            util::ensureFallbackDataPath(dataPaths, Application::getResourcesPath());
            if (!_activeProject) {
                dataPaths = ModToolsRunner::withToolsData(std::move(dataPaths),
                    ModToolsRunner::resolveRoot(_settings->getModToolsRoot()), _settings->isBrowsingAnotherGame());
            }
            const auto projectPaths = activeProjectResourcePaths();
            dataPaths.insert(dataPaths.end(), projectPaths.begin(), projectPaths.end());
        } else {
            const auto picked = std::find_if(others.begin(), others.end(), [&game](const auto& g) { return g.id == game; });
            const QString label = picked != others.end() ? picked->label : game;
            resources = _objectPalettePanel ? _objectPalettePanel->otherGameResources(game, label) : nullptr;
            if (resources == nullptr) { // it said why; back to the game being edited
                game.clear();
                continue;
            }
            dataPaths = _objectPalettePanel->otherGameLayers(game);
            util::ensureFallbackDataPath(dataPaths, Application::getResourcesPath());
        }
        MapBrowserDialog dialog(*resources, std::move(dataPaths), this);
        dialog.setGames(others, game);
        const int answer = dialog.exec();
        if (answer == MapBrowserDialog::SwitchGame) {
            game = dialog.requestedGame();
            continue;
        }
        if (answer != QDialog::Accepted || !game.isEmpty()) {
            return;
        }
        const QString mapPath = dialog.selectedMapPath();
        if (!mapPath.isEmpty()) {
            handleMapLoadRequest(mapPath.toStdString(), false);
        }
        return;
    }
}

void MainWindow::clearWorldMapAction() {
    if (_worldMapAction != nullptr && _worldMapAction->isChecked()) {
        const QSignalBlocker blocker(_worldMapAction);
        _worldMapAction->setChecked(false);
    }
    _pageBeforeWorldMap = nullptr;
}

std::string MainWindow::findMountedMapPath(const QString& mapFileName) const {
    for (const auto& path : _resourcesShared->files().list("*.map")) {
        if (QString::fromStdString(path.filename().string()).compare(mapFileName, Qt::CaseInsensitive) == 0) {
            return path.generic_string();
        }
    }
    return {};
}

void MainWindow::toggleWorldMap(bool show) {
    if (!show) {
        // Back to whatever was showing before — the open map, or the welcome screen if it has since
        // been closed and the remembered page is gone.
        QWidget* target = _pageBeforeWorldMap;
        if (target == nullptr || _centralStack->indexOf(target) < 0) {
            target = _currentEditorWidget != nullptr ? static_cast<QWidget*>(_currentEditorWidget)
                                                     : static_cast<QWidget*>(_welcomeWidget);
        }
        _centralStack->setCurrentWidget(target);
        _pageBeforeWorldMap = nullptr;
        return;
    }

    if (_worldMapWidget == nullptr) {
        _worldMapWidget = new WorldMapWidget(*_resourcesShared, this);
        connect(_worldMapWidget, &WorldMapWidget::openMapRequested, this, [this](const QString& mapFileName) {
            // The worldmap knows areas by .map filename; the loader wants the VFS path.
            const std::string mapPath = findMountedMapPath(mapFileName);
            if (mapPath.empty()) {
                QtDialogs::showError(this, "Map Not Found",
                    QString("%1 is not in the mounted game data.").arg(mapFileName));
                return;
            }
            if (_worldMapAction != nullptr) {
                _worldMapAction->setChecked(false); // leave the world map for the editor
            }
            handleMapLoadRequest(mapPath, false);
        });
        _centralStack->addWidget(_worldMapWidget);
    }

    // Rendering the whole worldmap takes a moment, so do it on first show and after the data paths
    // change (reload() is cheap to call again and reports its own failure in place of the map).
    if (!_worldMapWidget->hasScene()) {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        _worldMapWidget->reload();
        QApplication::restoreOverrideCursor();
    }

    _pageBeforeWorldMap = _centralStack->currentWidget();
    _centralStack->setCurrentWidget(_worldMapWidget);
}

void MainWindow::showStatusMessage(const QString& message) {
    if (_statusLabel) {
        _statusLabel->setText(message);
    }
}

void MainWindow::clearStatusMessage() {
    if (_statusLabel) {
        _statusLabel->setText("Ready");
    }
}

void MainWindow::deselectMarkExitsMode() {
    if (_exitGridsAction) {
        QSignalBlocker blocker(_exitGridsAction);
        _exitGridsAction->setChecked(false);
        _exitGridsAction->setText("Exit Grids");
    }
}

} // namespace geck
