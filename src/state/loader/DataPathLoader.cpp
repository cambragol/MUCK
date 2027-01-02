#include "DataPathLoader.h"
#include "resource/GameResources.h"
#include "resource/ResourceInitializer.h"
#include <chrono>
#include <thread>
#include <spdlog/spdlog.h>

namespace geck {

DataPathLoader::DataPathLoader(std::shared_ptr<resource::GameResources> resources,
    const std::vector<std::filesystem::path>& dataPaths,
    const std::vector<std::filesystem::path>& projectPaths,
    bool requireEssentialLists)
    : _resources(std::move(resources))
    , _dataPaths(dataPaths)
    , _projectPaths(projectPaths)
    , _requireEssentialLists(requireEssentialLists) {
}

DataPathLoader::~DataPathLoader() {
    if (_thread.joinable()) {
        _thread.join();
    }
}

void DataPathLoader::init() {
    _thread = std::thread{ &DataPathLoader::load, this };
}

void DataPathLoader::load() {
    if (_dataPaths.empty() && _projectPaths.empty()) {
        spdlog::debug("DataPathLoader: No data paths to load");
        _percentDone = 100;
        _done = true;
        return;
    }

    setStatus("Loading game data files");
    _percentDone = 0;
    _currentPathIndex = 0;

    std::vector<std::filesystem::path> paths = _dataPaths;
    paths.insert(paths.end(), _projectPaths.begin(), _projectPaths.end());

    for (const auto& path : paths) {
        setProgress("Loading: " + path.filename().string());

        try {
            spdlog::debug("DataPathLoader: Loading data path: {}", path.string());
            _resources->files().addDataPath(path);

            _currentPathIndex++;
            _percentDone = static_cast<int>((_currentPathIndex * 80) / paths.size());

        } catch (const std::exception& e) {
            spdlog::error("DataPathLoader: Failed to load data path {}: {}", path.string(), e.what());
            _errorMessage = "Failed to load data path: " + path.string() + "\nError: " + e.what();
            _hasError = true;
            // Continue loading the remaining paths despite this failure.
        }
    }

    if (_requireEssentialLists) {
        try {
            setProgress("Loading resource lists");
            _percentDone = 90;
            const auto listsStart = std::chrono::steady_clock::now();
            ResourceInitializer::loadEssentialLstFiles(*_resources);
            spdlog::info("DataPathLoader: essential resource lists loaded in {}ms",
                std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - listsStart).count());
        } catch (const std::exception& e) {
            spdlog::error("DataPathLoader: Failed to initialize essential resource lists: {}", e.what());
            if (!_errorMessage.empty()) {
                _errorMessage += "\n\n";
            }
            _errorMessage += "Failed to initialize essential resource lists:\n";
            _errorMessage += e.what();
            _hasError = true;
        }
    } else {
        setProgress("Loading bundled editor resources");
        _percentDone = 90;
        spdlog::info("DataPathLoader: no standalone game configured; essential game lists will be loaded with the active project target");
    }

    if (_hasError) {
        setStatus("Loaded with errors");
    } else if (_requireEssentialLists) {
        setStatus("All data loaded successfully");
    } else {
        setStatus("Editor resources loaded; no standalone game selected");
    }

    _percentDone = 100;
    _done = true;
}

void DataPathLoader::onDone() {
    if (_hasError) {
        spdlog::warn("DataPathLoader completed with errors: {}", _errorMessage);
    }
}

} // namespace geck
