#define QT_NO_EMIT
#include "Application.h"
#include "ui/core/GuardedApplication.h"

#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/spdlog.h>
#include <algorithm>
#include <cctype>
#include <QCommandLineParser>
#include <QCommandLineOption>
#include <QObject>
#include <QIcon>
#include <QCoreApplication>
#include <QDir>
#include <QStandardPaths>

#include "version.h"
#include "resource/GameResources.h"
#include "resource/ResourcePaths.h"
#include "ui/logging/LogModel.h"
#include "ui/logging/LogModelSink.h"
#include "util/GameDataPathResolver.h"
#include "ui/Settings.h"
#include "ui/QtDialogs.h"
#include "ui/core/MainWindow.h"
#include "ui/assets/BundledSetup.h"
#include "ui/assets/ModToolsRunner.h"
#include "ui/core/EditorWidget.h"
#include "ui/widgets/LoadingWidget.h"
#include "ui/dialogs/SettingsDialog.h"
#include "project/ProjectWorkspace.h"
#include "state/loader/DataPathLoader.h"
#include "ui/panels/FileBrowserPanel.h"
#include "ui/panels/ObjectPalettePanel.h"

namespace geck {

Application::Application(int argc, char** argv)
    : _qtApp(std::make_unique<GuardedApplication>(argc, argv)) // an exception in an event is caught, not fatal
    , _settings(std::make_shared<Settings>())
    , _mainWindow(nullptr)
    , _resources(std::make_shared<resource::GameResources>()) {

    _qtApp->setApplicationName(geck::version::name);
    _qtApp->setApplicationDisplayName(geck::version::displayName);
    _qtApp->setApplicationVersion(geck::version::string);

    // Mirror every log record into the Log panel's model from here on, so load-time warnings
    // (missing tile art, unresolved sprites, ...) reach the UI, not just the console.
    _logModel = std::make_unique<LogModel>();
    _logSink = std::make_shared<LogModelSink>(_logModel.get());
    spdlog::default_logger()->sinks().push_back(_logSink);

    // Also persist the log to a rotating file: a Finder-launched app has no visible console,
    // and slow-start reports need the timings from the exact run that misbehaved.
    try {
        const QString logDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/logs";
        QDir().mkpath(logDir);
        const std::string logFile = (logDir + "/gecko.log").toStdString();
        auto fileSink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(logFile, 2 * 1024 * 1024, 2);
        fileSink->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
        spdlog::default_logger()->sinks().push_back(std::move(fileSink));
        // Flush every record: this file exists to explain hangs and kills, so it must be
        // current even when the process never exits cleanly.
        spdlog::default_logger()->flush_on(spdlog::level::info);
        spdlog::info("Logging to {}", logFile);
    } catch (const std::exception& e) {
        spdlog::warn("Could not open the log file: {}", e.what());
    }

    // gecko.ico has the icon drawn for each size the title bar and taskbar ask for (the head alone below 48
    // pixels); icon.png, where it is, the large one. The release ships only gecko.ico.
    QIcon appIcon;
    for (const char* name : { "gecko.ico", "icon.png" }) {
        const std::filesystem::path iconPath = getResourcesPath() / name;
        if (std::filesystem::exists(iconPath)) {
            appIcon.addFile(QString::fromStdString(iconPath.string()));
        }
    }
    _qtApp->setWindowIcon(appIcon);

    const std::string finalMapPath = processCommandLineArgs();

    std::filesystem::path relativeStartupMap;
    const bool startupMapBelongsToProject = !finalMapPath.empty()
        && project::ProjectWorkspace::rootContainingMap(finalMapPath, relativeStartupMap).has_value();

    initUI();

    // A project map selects its own verified target installation. Do not block startup,
    // mount global Fallout 2 Preferences paths, or run the standalone setup dialog first.
    checkDataConfiguration(!startupMapBelongsToProject);

    loadMap(finalMapPath);
}

void Application::loadMap(const std::filesystem::path& mapPath) {
    if (mapPath.empty()) {
        spdlog::info("No map file specified, starting with empty editor");
        return;
    }

    // Route startup map paths through MainWindow's normal map-opening path. It detects
    // whether the map belongs to a Project, verifies/relinks that Project's target
    // installation, and only then loads the map against the Project resource stack.
    if (_mainWindow) {
        _mainWindow->openMapFile(mapPath);
    }
}

std::string Application::processCommandLineArgs() {
    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    parser.setApplicationDescription(geck::version::description);

    std::filesystem::path default_resources_path = getResourcesPath();

    QCommandLineOption dataOption(QStringList() << "d" << "data",
        "Path to the standalone game data directory or individual resource archives, e.g. master.dat and critter.dat",
        "path", QString::fromStdString(default_resources_path.string()));
    parser.addOption(dataOption);

    QCommandLineOption mapOption(QStringList() << "m" << "map",
        "Path to the map file to load",
        "mapfile");
    parser.addOption(mapOption);

    QCommandLineOption debugOption("debug", "Show debug messages");
    parser.addOption(debugOption);

    parser.process(*_qtApp);

    if (parser.isSet(dataOption)) {
        _cliDataPathOverride = std::filesystem::path(parser.value(dataOption).toStdString());
    }

    if (parser.isSet(debugOption)) {
        spdlog::set_pattern("[%H:%M:%S.%e] [%^%l%$] [thread %t] %v");
        spdlog::set_level(spdlog::level::debug);
    }

    auto& settings = *_settings;
    bool isFirstRun = !settings.exists();

    if (!isFirstRun) {
        settings.load();
    }

    // For first run, we'll add the default path but won't load it yet
    if (settings.getDataPaths().empty()) {
        QString dataPath = parser.value(dataOption);
        spdlog::info("No data paths in settings, will use command line default: {}", dataPath.toStdString());

        // Expand a folder into the folder + its master.dat/critter.dat so the DATs are explicit,
        // mounted entries (DataFileSystem no longer nested-mounts them). Add to settings, don't save/load yet.
        for (const auto& entry : util::expandDataPaths({ std::filesystem::path(dataPath.toStdString()) })) {
            settings.addDataPath(entry);
        }
    }

    // Data paths will be loaded after settings dialog in checkFirstRun()
    return parser.isSet(mapOption) ? parser.value(mapOption).toStdString() : "";
}

Application::~Application() {
    if (_logSink) {
        // Detach only — do not mutate the logger's sink list here: a worker thread still logging
        // would race the unsynchronized vector. The detached sink stays installed but inert
        // (detach and sink_it_ hold the same base_sink mutex) until spdlog tears down at exit.
        _logSink->detach();
    }
    if (_mainWindow) {
        _mainWindow->stopGameLoop();
        // Other games shown in the object palette hold textures of their own.
        if (auto* palette = _mainWindow->getObjectPalettePanel()) {
            palette->releaseOtherGames();
        }
    }
    // OpenGL textures must be destroyed while the OpenGL context is still valid;
    // without this we get mutex/context crash during static destruction
    if (_resources) {
        _resources->clearCaches();
    }
}

void Application::initUI() {
    _mainWindow = std::make_unique<MainWindow>(_resources, _settings);
    _mainWindow->setLogModel(_logModel.get());

    // Check if this is first run or if user prefers maximized
    auto& settings = *_settings;
    if (!settings.exists() || settings.getWindowMaximized()) {
        _mainWindow->showMaximized();
    } else {
        _mainWindow->show();
    }
}

void Application::run() {
    _mainWindow->startGameLoop();

    int result = _qtApp->exec();
    spdlog::debug("Application exited with code: {}", result);
}

bool Application::isRunning() const {
    return _mainWindow && _mainWindow->isVisible();
}

namespace {

    // Shared between loadDataPaths() (to refuse mounting it) and showStartupSettingsDialog()
    // (to refuse PERSISTING it) - a real, confirmed bug: the dialog's own save used to run
    // unconditionally after dialog.exec(), so whenever this exact placeholder shape was already
    // sitting in memory when the recovery dialog opened, closing that dialog wrote it straight
    // back to disk regardless of what the user did - permanently locking in a bad config that
    // would otherwise have been transient. Every occurrence traced so far shows the SAME frozen
    // mtime from the moment this first got saved, never updating again on its own.
    bool isPlaceholderOnlyDataPaths(const std::vector<std::filesystem::path>& dataPaths) {
        if (dataPaths.empty()) {
            return false;
        }
        const std::string resourcesPrefix = [] {
            std::string s = Application::getResourcesPath().lexically_normal().string();
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
            return s;
        }();
        const bool allUnderResources = !resourcesPrefix.empty()
            && std::all_of(dataPaths.begin(), dataPaths.end(), [&resourcesPrefix](const std::filesystem::path& p) {
                   std::string s = p.lexically_normal().string();
                   std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
                   return s.rfind(resourcesPrefix, 0) == 0; // starts_with
               });
        return allUnderResources && dataPaths.size() <= 3;
    }

} // namespace

void Application::checkDataConfiguration(bool standaloneEnvironmentRelevant) {
    auto& settings = *_settings;
    if (standaloneEnvironmentRelevant) {
        // The full download has every game beside MUCK.exe: nothing to ask.
        if (!_cliDataPathOverride && bundled_setup::apply(settings, std::filesystem::path(QCoreApplication::applicationDirPath().toStdU16String()))) {
            settings.save();
        }
        if (!settings.exists()) {
            spdlog::info("First run detected, showing standalone settings dialog");
            showStartupSettingsDialog();
        }
    }

    loadDataPaths(standaloneEnvironmentRelevant);

    if (!standaloneEnvironmentRelevant) {
        spdlog::info("Startup map belongs to a MUCK Project; global standalone data paths are not loaded");
        _mainWindow->showStatusMessage(QCoreApplication::translate("Application", "Opening a Project map. Its verified Target Installation supplies the game resources; global Default Game Data Sources are not used."));
        return;
    }

    // Standalone data sources are optional: a user can create or open a Project and use
    // that project's verified target installation without configuring a global Fallout 2
    // installation first. Only prompt again when the user has actually configured standalone
    // sources (or supplied --data) and those sources no longer provide essential game data.
    const auto configuredPaths = settings.getDataPaths();
    const bool hasStandaloneSources = _cliDataPathOverride.has_value()
        || (!configuredPaths.empty() && !isPlaceholderOnlyDataPaths(configuredPaths));
    if (!hasEssentialGameData() && hasStandaloneSources) {
        spdlog::warn("Configured standalone data sources are missing essential game files, showing settings dialog");
        if (showStartupSettingsDialog()) {
            _resources->clearAllDataPaths();
            loadDataPaths();
        }
    }
    if (!hasStandaloneSources) {
        spdlog::info("No standalone game data configured; Project target installations will supply game resources when a Project is opened");
        _mainWindow->showStatusMessage(QCoreApplication::translate("Application", "No standalone game data configured. Create or open a Project to use its target installation, or add default sources in Preferences."));
    }

    _mainWindow->startThumbnailPrewarm();
}

bool Application::showStartupSettingsDialog() {
    SettingsDialog dialog(_settings, _mainWindow.get());

    bool dataPathsChanged = false;
    QObject::connect(&dialog, &SettingsDialog::settingsSaved, [&dataPathsChanged](bool changed) {
        dataPathsChanged = dataPathsChanged || changed;
    });

    dialog.exec();

    // Save whether or not the dialog was accepted, so we keep at least the default data path
    // from the command line and the app is usable either way - UNLESS what's currently in
    // memory is the known placeholder-only pattern loadDataPaths() refuses to mount. Saving
    // that unconditionally was the actual bug behind data paths "permanently" resetting: this
    // dialog only ever opens because something is already wrong, so persisting whatever is
    // sitting in memory at that moment (rather than what the user actually configured) writes
    // the bad state right back to disk and locks it in for every future launch.
    if (isPlaceholderOnlyDataPaths(_settings->getDataPaths())) {
        spdlog::warn("showStartupSettingsDialog - not saving: in-memory data paths are still the "
                     "placeholder-only pattern; saving this would freeze it to disk permanently");
    } else {
        _settings->save();
    }
    return dataPathsChanged;
}

bool Application::hasEssentialGameData() const {
    // The palette and the tile list back every rendering path; if the mounted data paths can't
    // resolve them, no map can be displayed and the data configuration needs fixing.
    const auto& files = _resources->files();
    return files.exists(ResourcePaths::Pal::COLOR) && files.exists(ResourcePaths::Lst::TILES);
}

void Application::loadDataPaths(bool includeStandaloneSources) {
    auto& settings = *_settings;
    auto dataPaths = includeStandaloneSources
        ? settings.getDataPaths() : std::vector<std::filesystem::path>{};

    // Preferences define only the default, non-project editing environment. The separate
    // Game Location setting is reserved for the standalone launch workflow and must never be
    // silently promoted into mounted editor resources.
    if (includeStandaloneSources && (dataPaths.empty() || isPlaceholderOnlyDataPaths(dataPaths)) && _cliDataPathOverride) {
        spdlog::warn("loadDataPaths - settings contain only bundled editor resources; using the explicit --data argument: {}",
            _cliDataPathOverride->string());
        dataPaths = util::expandDataPaths({ *_cliDataPathOverride });
        // Preserve the historical --data convenience: sibling mod folders are included in
        // standalone mode only. Project sessions never inherit these global Mod Tools paths.
        std::error_code ec;
        const auto modsDir = *_cliDataPathOverride / "mods";
        if (std::filesystem::is_directory(modsDir, ec)) {
            for (const auto& entry : std::filesystem::directory_iterator(modsDir, ec)) {
                if (!ec && entry.is_directory()) {
                    spdlog::info("loadDataPaths - explicit --data source also mounts mod folder: {}",
                        entry.path().string());
                    dataPaths.push_back(entry.path());
                }
            }
        }
        settings.setDataPaths(dataPaths);
    }

    const bool requireEssentialLists = !dataPaths.empty() && !isPlaceholderOnlyDataPaths(dataPaths)
        && util::providesGameData(dataPaths);

    // No standalone installation is not an error: keep the bundled editor resources mounted
    // so the application can open a Project and load that Project's own verified target stack.
    // The application does not use the global Game Location as an implicit replacement.
    if (isPlaceholderOnlyDataPaths(dataPaths)) {
        spdlog::info("No standalone game sources configured; loading bundled editor resources only");
    }

    // Keep the bundled editor assets (blank tile, overlay art, ...) mounted at lowest priority.
    util::ensureFallbackDataPath(dataPaths, getResourcesPath());
    if (dataPaths.empty()) {
        spdlog::warn("No standalone or bundled data paths are available; a Project can still be linked to a target installation later");
        return;
    }

    // The global Mod Tools deployment is part of the standalone Preferences environment only.
    const auto configuredCount = dataPaths.size();
    if (includeStandaloneSources) {
        dataPaths = ModToolsRunner::withToolsData(std::move(dataPaths),
            ModToolsRunner::resolveRoot(settings.getModToolsRoot()), settings.isBrowsingAnotherGame());
    }
    for (auto i = configuredCount; i < dataPaths.size(); ++i) {
        spdlog::info("Mounting from the mod tools (not saved as a data path): {}",
            QString::fromStdU16String(dataPaths[i].u16string()).toStdString());
    }

    spdlog::info("Loading {} default data paths with progress dialog", dataPaths.size());
    for (const auto& path : dataPaths) {
        spdlog::info("  data path: {}", path.string());
    }

    auto loadingWidget = std::make_unique<LoadingWidget>(_mainWindow.get());
    loadingWidget->setWindowTitle(requireEssentialLists ? "Loading Default Game Data" : "Loading Editor Resources");
    loadingWidget->addLoader(std::make_unique<DataPathLoader>(_resources, dataPaths,
        std::vector<std::filesystem::path>{}, requireEssentialLists));
    loadingWidget->exec();

    if (_mainWindow) {
        _mainWindow->refreshFileBrowser();
        _mainWindow->showFileBrowserPanel();
    }

    spdlog::debug("Default data paths loaded");
}

std::filesystem::path Application::getResourcesPath() {
    // Always the EXECUTABLE's own directory, never the process's current working
    // directory. current_path() depends on how gecko happened to be launched (a
    // shortcut with an explicit "Start in", a taskbar pin, double-clicking the exe
    // from Explorer, a debugger) and is not guaranteed to equal the exe's folder -
    // when it doesn't, this path silently resolves to the wrong (or a nonexistent)
    // location, which breaks both the bundled-resources fallback mount AND the
    // loadDataPaths() safety check that string-compares configured paths against
    // this same prefix (a mismatch here means that check can't recognize the exact
    // bundled-placeholder pattern it exists to catch, and quietly lets it through).
    QString appPath = QCoreApplication::applicationDirPath();
#ifdef __APPLE__
    // Check if we're running from a macOS app bundle
    if (appPath.contains(".app/Contents/MacOS")) {
        // Inside a bundle, resources live in ../Resources
        std::filesystem::path bundlePath = appPath.toStdString();
        return bundlePath.parent_path() / "Resources" / RESOURCES_DIR;
    }
#endif
    return std::filesystem::path(appPath.toStdString()) / RESOURCES_DIR;
}

bool Application::isDefaultResourcesPath(const std::filesystem::path& path) {
    try {
        std::filesystem::path defaultPath = getResourcesPath();
        return std::filesystem::equivalent(path, defaultPath);
    } catch (const std::filesystem::filesystem_error&) {
        // If we can't compare paths (e.g., one doesn't exist), compare strings
        return path == getResourcesPath();
    }
}

} // namespace geck
