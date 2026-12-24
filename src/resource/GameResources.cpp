#include "GameResources.h"

#include "format/pro/Pro.h"
#include "fission/FissionIds.h"
#include "fission/FissionProtoLoader.h"
#include "util/ProHelper.h"

#include <iomanip>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <spdlog/spdlog.h>

namespace geck::resource {

GameResources::GameResources()
    : _files()
    , _repository(_files)
    , _frmResolver(_repository)
    , _textures(_repository, _files) {
}

DataFileSystem& GameResources::files() {
    return _files;
}

ResourceRepository& GameResources::repository() {
    return _repository;
}

Pro* GameResources::loadPro(uint32_t pid)
{
    return loadPro(pid, fission::FissionProtoLoadOptions{});
}

Pro* GameResources::loadPro(uint32_t pid, const fission::FissionProtoLoadOptions& options)
{
    if (!fission::isModProtoPid(pid)) {
        // Master-game prototypes retain their existing LST-based identity and path.
        return _repository.load<Pro>(ProHelper::basePath(*this, pid));
    }

    const FissionProtoLookup resolved = resolveFissionProto(pid);

    // Cache the processed prototype separately from its raw .pro path: the raw file
    // may also be opened by file-browser/editor code, while this instance carries
    // FISSION's generated PID, message ID and list overrides.
    const std::string cacheKey = "@fission-proto/" + std::to_string(resolved.generation)
        + "/" + std::to_string(pid);
    if (Pro* cached = _repository.find<Pro>(cacheKey)) {
        return cached;
    }

    auto proto = fission::loadFissionProto(resolved.entry, _files, options);
    return _repository.cacheParsed<Pro>(cacheKey, std::move(proto));
}

std::filesystem::path GameResources::protoPath(uint32_t pid)
{
    if (!fission::isModProtoPid(pid)) {
        return ProHelper::basePath(*this, pid);
    }
    return resolveFissionProto(pid).entry.protoPath;
}

GameResources::FissionProtoLookup GameResources::resolveFissionProto(uint32_t pid)
{
    const std::scoped_lock lock(_fissionProtoRegistryMutex);
    if (!_fissionProtoRegistryBuilt) {
        const auto report = _fissionProtoRegistry.rebuild(_files);
        _fissionProtoRegistryBuilt = true;
        ++_fissionProtoRegistryGeneration;
        if (!report.collisions.empty()) {
            spdlog::error("FISSION prototype registry found {} PID collision(s)", report.collisions.size());
        }
        spdlog::info("FISSION prototype registry loaded {} prototype(s) from {} list file(s)",
            report.entriesLoaded, report.listFilesScanned);
    }

    const fission::FissionProtoEntry* registered = _fissionProtoRegistry.findByPid(pid);
    if (registered == nullptr) {
        std::ostringstream message;
        message << "FISSION prototype PID 0x" << std::uppercase << std::hex << pid
                << " is in the reserved mod range but is not present in the mounted prototype lists";
        throw std::runtime_error(message.str());
    }

    return { *registered, _fissionProtoRegistryGeneration };
}

fission::FissionProtoRegistryReport GameResources::rebuildFissionProtoRegistry()
{
    const std::scoped_lock lock(_fissionProtoRegistryMutex);
    fission::FissionProtoRegistryReport report = _fissionProtoRegistry.rebuild(_files);
    _fissionProtoRegistryBuilt = true;
    ++_fissionProtoRegistryGeneration;
    return report;
}

FrmResolver& GameResources::frmResolver() {
    return _frmResolver;
}

TextureManager& GameResources::textures() {
    return _textures;
}

void GameResources::clearCaches() {
    _textures.clear();
    _repository.clear();
    const std::scoped_lock lock(_fissionProtoRegistryMutex);
    _fissionProtoRegistry.clear();
    _fissionProtoRegistryBuilt = false;
    ++_fissionProtoRegistryGeneration;
}

void GameResources::clearAllDataPaths() {
    clearCaches();
    _files.clear();
}

} // namespace geck::resource
