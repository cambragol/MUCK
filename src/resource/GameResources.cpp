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
namespace {

void logFissionMapRegistryReport(const fission::FissionMapRegistryReport& report)
{
    spdlog::info("FISSION map registry loaded {} vanilla map(s), {} mod map(s) from {} mod file(s)",
        report.vanillaMapsLoaded, report.modMapsAdded, report.modListFilesScanned);
    if (!report.vanillaListFound) {
        spdlog::warn("FISSION map registry could not read data/maps.txt; continuing with mod map files");
    }
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION map registry found {} hashed slot collision(s); later conflicting maps were skipped",
            report.collisions.size());
    }
    if (report.missingMapNames != 0) {
        spdlog::warn("FISSION map registry found {} map entr(y/ies) without map_name", report.missingMapNames);
    }
    if (report.unreadableModFiles != 0) {
        spdlog::warn("FISSION map registry could not read {} mod map file(s)", report.unreadableModFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION map registry: {}", report.error);
    }
}

void logFissionWorldmapRegistryReport(const fission::FissionWorldmapRegistryReport& report)
{
    spdlog::info("FISSION worldmap registry loaded {} vanilla encounter table(s), added {} mod table(s), {} named encounter(s), and recorded {} tile field(s)",
        report.vanillaEncounterTablesLoaded, report.modEncounterTablesAdded,
        report.modNamedEncountersAdded, report.modTileFieldsRecorded);
    if (!report.vanillaFileFound) {
        spdlog::warn("FISSION worldmap registry could not read data/worldmap.txt; mod worldmap files were not processed");
    }
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION worldmap registry skipped {} encounter-table or named-encounter slot collision(s)",
            report.collisions.size());
    }
    if (report.unresolvedMapNames != 0) {
        spdlog::warn("FISSION worldmap registry could not resolve {} encounter map name(s)", report.unresolvedMapNames);
    }
    if (report.invalidTileSections != 0) {
        spdlog::warn("FISSION worldmap registry skipped {} tile override section(s) outside the vanilla tile range",
            report.invalidTileSections);
    }
    if (report.unreadableModFiles != 0) {
        spdlog::warn("FISSION worldmap registry could not read {} mod file(s)", report.unreadableModFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION worldmap registry: {}", report.error);
    }
}

bool equalsAsciiCaseInsensitive(std::string_view left, std::string_view right)
{
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t index = 0; index < left.size(); ++index) {
        unsigned char a = static_cast<unsigned char>(left[index]);
        unsigned char b = static_cast<unsigned char>(right[index]);
        if (a >= 'A' && a <= 'Z') a = static_cast<unsigned char>(a + ('a' - 'A'));
        if (b >= 'A' && b <= 'Z') b = static_cast<unsigned char>(b + ('a' - 'A'));
        if (a != b) return false;
    }
    return true;
}

void logFissionEndingRegistryReport(const fission::FissionEndingRegistryReport& report)
{
    spdlog::info("FISSION ending registry loaded {} endgame slide(s) ({} vanilla, {} mod) and {} death ending(s) ({} vanilla, {} mod)",
        report.endgameVanillaEntriesLoaded + report.endgameModEntriesLoaded,
        report.endgameVanillaEntriesLoaded, report.endgameModEntriesLoaded,
        report.enddeathVanillaEntriesLoaded + report.enddeathModEntriesLoaded,
        report.enddeathVanillaEntriesLoaded, report.enddeathModEntriesLoaded);
    if (!report.fallout1 && !report.endgameVanillaFileFound) {
        spdlog::warn("FISSION ending registry could not read data/endgame.txt; continuing with mod ending files");
    }
    if (!report.fallout1 && !report.enddeathVanillaFileFound) {
        spdlog::warn("FISSION ending registry could not read data/enddeath.txt; continuing with mod death-ending files");
    }
    if (report.usesFallout1DefaultSlideshow) {
        spdlog::info("FISSION ending registry: Fallout 1 hardcoded slideshow remains active");
    }
    if (report.usesFallout1DefaultDeathNarrators) {
        spdlog::info("FISSION ending registry: Fallout 1 hardcoded death narrators remain active");
    }
    if (report.endgameUnreadableModFiles != 0 || report.enddeathUnreadableModFiles != 0) {
        spdlog::warn("FISSION ending registry could not read {} endgame and {} enddeath mod file(s)",
            report.endgameUnreadableModFiles, report.enddeathUnreadableModFiles);
    }
    if (report.endgameMalformedRowsSkipped != 0 || report.enddeathMalformedRowsSkipped != 0) {
        spdlog::warn("FISSION ending registry skipped {} malformed endgame and {} malformed enddeath row(s)",
            report.endgameMalformedRowsSkipped, report.enddeathMalformedRowsSkipped);
    }
}

} // namespace

GameResources::GameResources()
    : _files()
    , _repository(_files)
    , _fissionArtRegistry()
    , _frmResolver(_repository, _files, _fissionArtRegistry)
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

    // Build the art index before forming the cache key: FISSION's critter override
    // may choose its rotation based on which animation files are mounted.
    (void)frmResolver();
    uint64_t artGeneration = 0;
    {
        const std::scoped_lock lock(_fissionArtRegistryMutex);
        artGeneration = _fissionArtRegistryGeneration;
    }

    // Cache the processed prototype separately from its raw .pro path: the raw file
    // may also be opened by file-browser/editor code, while this instance carries
    // FISSION's generated PID, message ID and list overrides.
    const std::string cacheKey = "@fission-proto/" + std::to_string(resolved.generation)
        + "/" + std::to_string(artGeneration) + "/" + std::to_string(pid);
    if (Pro* cached = _repository.find<Pro>(cacheKey)) {
        return cached;
    }

    fission::FissionProtoLoadOptions loadOptions = options;
    if (!loadOptions.artExists) {
        loadOptions.artExists = [this](uint32_t fid) {
            try {
                return _files.exists(frmResolver().resolve(fid));
            } catch (const std::exception&) {
                return false;
            }
        };
    }

    auto proto = fission::loadFissionProto(resolved.entry, _files, loadOptions);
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

std::vector<fission::FissionProtoEntry> GameResources::fissionPrototypes(std::string_view modName)
{
    const std::scoped_lock lock(_fissionProtoRegistryMutex);
    if (!_fissionProtoRegistryBuilt) {
        (void)_fissionProtoRegistry.rebuild(_files);
        _fissionProtoRegistryBuilt = true;
        ++_fissionProtoRegistryGeneration;
    }

    std::vector<fission::FissionProtoEntry> result;
    for (const fission::FissionProtoEntry& entry : _fissionProtoRegistry.entries()) {
        if (modName.empty() || equalsAsciiCaseInsensitive(entry.modName, modName)) {
            result.push_back(entry);
        }
    }
    return result;
}

fission::FissionArtRegistryReport GameResources::rebuildFissionArtRegistry()
{
    const std::scoped_lock lock(_fissionArtRegistryMutex);
    fission::FissionArtRegistryReport report = _fissionArtRegistry.rebuild(_files);
    _fissionArtRegistryBuilt = true;
    ++_fissionArtRegistryGeneration;
    spdlog::info("FISSION art registry loaded {} asset(s) from {} list file(s)",
        report.entriesLoaded, report.listFilesScanned);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION art registry found {} art-slot collision(s); later processed art-list entry wins (mounted data order determines layer precedence)",
            report.collisions.size());
    }
    if (report.remapDirectivesSkipped != 0) {
        spdlog::warn("FISSION art registry skipped {} vanilla art remap directive(s); vanilla-slot remapping is not integrated yet",
            report.remapDirectivesSkipped);
    }
    return report;
}


fission::FissionMessageRegistryReport GameResources::rebuildFissionMessageRegistry(std::string_view language) {
    const std::scoped_lock lock(_fissionMessageRegistryMutex);
    {
        const std::scoped_lock pipboyLock(_fissionPipboyRegistryMutex);
        _fissionPipboyRegistry.clear();
        _fissionQuestCollisions.clear();
        _fissionPipboyRegistryBuilt = false;
    }
    _fissionMessageLanguage = language.empty() ? "english" : std::string(language);
    fission::FissionMessageRegistryReport report = _fissionMessageRegistry.rebuild(_files, _fissionMessageLanguage);
    _fissionMessageCollisions = report.collisions;
    _fissionMessageRegistryBuilt = true;
    spdlog::info("FISSION message registry loaded {} message(s) from {} file(s)",
        report.messagesLoaded, report.messageFilesLoaded);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION message registry found {} ID collision(s); later processed message file wins",
            report.collisions.size());
    }
    if (report.missingMessageFiles != 0) {
        spdlog::warn("FISSION message registry could not read {} referenced message file(s)",
            report.missingMessageFiles);
    }
    if (report.malformedMessageLines != 0) {
        spdlog::warn("FISSION message registry skipped {} malformed message line(s)",
            report.malformedMessageLines);
    }
    return report;
}

void GameResources::ensureFissionMessageRegistry() {
    const std::scoped_lock lock(_fissionMessageRegistryMutex);
    if (_fissionMessageRegistryBuilt) {
        return;
    }
    const fission::FissionMessageRegistryReport report = _fissionMessageRegistry.rebuild(_files, _fissionMessageLanguage);
    _fissionMessageCollisions = report.collisions;
    _fissionMessageRegistryBuilt = true;
    spdlog::info("FISSION message registry loaded {} message(s) from {} file(s)",
        report.messagesLoaded, report.messageFilesLoaded);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION message registry found {} ID collision(s); later processed message file wins",
            report.collisions.size());
    }
    if (report.missingMessageFiles != 0) {
        spdlog::warn("FISSION message registry could not read {} referenced message file(s)",
            report.missingMessageFiles);
    }
    if (report.malformedMessageLines != 0) {
        spdlog::warn("FISSION message registry skipped {} malformed message line(s)",
            report.malformedMessageLines);
    }
}

std::optional<fission::FissionMessageEntry> GameResources::fissionMessage(
    fission::FissionMessageList list, int id) {
    ensureFissionMessageRegistry();
    return _fissionMessageRegistry.find(list, id);
}

std::vector<fission::FissionMessageCollision> GameResources::fissionMessageCollisions() {
    ensureFissionMessageRegistry();
    const std::scoped_lock lock(_fissionMessageRegistryMutex);
    return _fissionMessageCollisions;
}

std::optional<fission::FissionMessageEntry> GameResources::fissionProtoMessage(
    Pro::OBJECT_TYPE type, int id) {
    const auto list = fission::fissionProtoMessageList(type);
    if (!list) {
        return std::nullopt;
    }
    return fissionMessage(*list, id);
}

fission::FissionGvarRegistryReport GameResources::rebuildFissionGvarRegistry() {
    const std::scoped_lock lock(_fissionGvarRegistryMutex);
    const fission::FissionGvarRegistryReport report = _fissionGvarRegistry.rebuild(_files);
    _fissionGvarCollisions = report.collisions;
    _fissionGvarRegistryBuilt = true;
    spdlog::info("FISSION GVAR registry loaded {} variable(s) ({} vanilla, {} mod file(s))",
        report.entriesLoaded, report.vanillaCount, report.modFilesScanned);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION GVAR registry found {} hashed slot collision(s); later definitions were rejected",
            report.collisions.size());
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION GVAR registry: {}", report.error);
    }
    return report;
}

void GameResources::ensureFissionGvarRegistryLocked() {
    if (_fissionGvarRegistryBuilt) {
        return;
    }
    const fission::FissionGvarRegistryReport report = _fissionGvarRegistry.rebuild(_files);
    _fissionGvarCollisions = report.collisions;
    _fissionGvarRegistryBuilt = true;
    spdlog::info("FISSION GVAR registry loaded {} variable(s) ({} vanilla, {} mod file(s))",
        report.entriesLoaded, report.vanillaCount, report.modFilesScanned);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION GVAR registry found {} hashed slot collision(s); later definitions were rejected",
            report.collisions.size());
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION GVAR registry: {}", report.error);
    }
}

std::optional<fission::FissionGvarEntry> GameResources::fissionGvar(int index) {
    const std::scoped_lock lock(_fissionGvarRegistryMutex);
    ensureFissionGvarRegistryLocked();
    const auto* entry = _fissionGvarRegistry.findByIndex(index);
    return entry ? std::optional<fission::FissionGvarEntry>(*entry) : std::nullopt;
}

std::optional<fission::FissionGvarEntry> GameResources::fissionGvarByName(
    std::string_view modName, std::string_view symbol) {
    const std::scoped_lock lock(_fissionGvarRegistryMutex);
    ensureFissionGvarRegistryLocked();
    const auto* entry = _fissionGvarRegistry.findByName(modName, symbol);
    return entry ? std::optional<fission::FissionGvarEntry>(*entry) : std::nullopt;
}

std::vector<fission::FissionGvarEntry> GameResources::fissionGvars() {
    const std::scoped_lock lock(_fissionGvarRegistryMutex);
    ensureFissionGvarRegistryLocked();
    return _fissionGvarRegistry.entries();
}

std::vector<fission::FissionGvarCollision> GameResources::fissionGvarCollisions() {
    const std::scoped_lock lock(_fissionGvarRegistryMutex);
    ensureFissionGvarRegistryLocked();
    return _fissionGvarCollisions;
}

fission::FissionScriptRegistryReport GameResources::rebuildFissionScriptRegistry(std::string_view language) {
    const std::scoped_lock lock(_fissionScriptRegistryMutex);
    _fissionScriptLanguage = language.empty() ? "english" : std::string(language);
    const fission::FissionScriptRegistryReport report = _fissionScriptRegistry.rebuild(_files, _fissionScriptLanguage);
    _fissionScriptRegistryBuilt = true;
    spdlog::info("FISSION script registry loaded {} script(s) ({} vanilla slots, {} mod list file(s))",
        report.entriesLoaded, report.vanillaScriptCount, report.modListFilesScanned);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION script registry found {} hashed slot collision(s); later list entries were rejected, matching FISSION",
            report.collisions.size());
    }
    if (report.missingProgramFiles != 0) {
        spdlog::warn("FISSION script registry found {} listed script(s) without a compiled .int program",
            report.missingProgramFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION script registry: {}", report.error);
    }
    return report;
}

void GameResources::ensureFissionScriptRegistryLocked() {
    if (_fissionScriptRegistryBuilt) {
        return;
    }
    const auto report = _fissionScriptRegistry.rebuild(_files, _fissionScriptLanguage);
    _fissionScriptRegistryBuilt = true;
    spdlog::info("FISSION script registry loaded {} script(s) ({} vanilla slots, {} mod list file(s))",
        report.entriesLoaded, report.vanillaScriptCount, report.modListFilesScanned);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION script registry found {} hashed slot collision(s); later list entries were rejected, matching FISSION",
            report.collisions.size());
    }
    if (report.missingProgramFiles != 0) {
        spdlog::warn("FISSION script registry found {} listed script(s) without a compiled .int program",
            report.missingProgramFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION script registry: {}", report.error);
    }
}

fission::FissionAiRegistryReport GameResources::rebuildFissionAiRegistry() {
    const std::scoped_lock lock(_fissionAiRegistryMutex);
    const fission::FissionAiRegistryReport report = _fissionAiRegistry.rebuild(_files);
    _fissionAiRegistryBuilt = true;
    spdlog::info("FISSION combat AI registry loaded {} packet(s) ({} vanilla, {} mod file(s))",
        report.entriesLoaded, report.vanillaPacketsLoaded, report.modFilesScanned);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION combat AI registry found {} packet-number collision(s); later packets were rejected",
            report.collisions.size());
    }
    if (report.malformedSections != 0) {
        spdlog::warn("FISSION combat AI registry skipped {} malformed packet section(s)",
            report.malformedSections);
    }
    if (report.unreadableModFiles != 0 || report.invalidModFiles != 0) {
        spdlog::warn("FISSION combat AI registry skipped {} unreadable and {} invalid mod file(s)",
            report.unreadableModFiles, report.invalidModFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION combat AI registry: {}", report.error);
    }
    return report;
}

void GameResources::ensureFissionAiRegistryLocked() {
    if (_fissionAiRegistryBuilt) {
        return;
    }
    const fission::FissionAiRegistryReport report = _fissionAiRegistry.rebuild(_files);
    _fissionAiRegistryBuilt = true;
    spdlog::info("FISSION combat AI registry loaded {} packet(s) ({} vanilla, {} mod file(s))",
        report.entriesLoaded, report.vanillaPacketsLoaded, report.modFilesScanned);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION combat AI registry found {} packet-number collision(s); later packets were rejected",
            report.collisions.size());
    }
    if (report.malformedSections != 0) {
        spdlog::warn("FISSION combat AI registry skipped {} malformed packet section(s)",
            report.malformedSections);
    }
    if (report.unreadableModFiles != 0 || report.invalidModFiles != 0) {
        spdlog::warn("FISSION combat AI registry skipped {} unreadable and {} invalid mod file(s)",
            report.unreadableModFiles, report.invalidModFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION combat AI registry: {}", report.error);
    }
}

std::optional<fission::FissionAiPacketEntry> GameResources::fissionAiPacket(int packetNum) {
    const std::scoped_lock lock(_fissionAiRegistryMutex);
    ensureFissionAiRegistryLocked();
    const auto* entry = _fissionAiRegistry.findByPacketNum(packetNum);
    return entry ? std::optional<fission::FissionAiPacketEntry>(*entry) : std::nullopt;
}

std::optional<fission::FissionAiPacketEntry> GameResources::fissionAiPacketByName(
    std::string_view modName, std::string_view sectionName) {
    const std::scoped_lock lock(_fissionAiRegistryMutex);
    ensureFissionAiRegistryLocked();
    const auto* entry = _fissionAiRegistry.findByName(modName, sectionName);
    return entry ? std::optional<fission::FissionAiPacketEntry>(*entry) : std::nullopt;
}

std::vector<fission::FissionAiPacketEntry> GameResources::fissionAiPackets() {
    const std::scoped_lock lock(_fissionAiRegistryMutex);
    ensureFissionAiRegistryLocked();
    return _fissionAiRegistry.entries();
}

fission::FissionMapRegistryReport GameResources::rebuildFissionMapRegistry()
{
    const std::scoped_lock lock(_fissionMapRegistryMutex);
    const fission::FissionMapRegistryReport report = _fissionMapRegistry.rebuild(_files);
    _fissionMapRegistryBuilt = true;
    logFissionMapRegistryReport(report);
    {
        const std::scoped_lock cityLock(_fissionCityRegistryMutex);
        _fissionCityRegistry.clear();
        _fissionCityRegistryBuilt = false;
    }
    {
        const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
        _fissionWorldmapRegistry.clear();
        _fissionWorldmapRegistryBuilt = false;
    }
    return report;
}

void GameResources::ensureFissionMapRegistryLocked()
{
    if (_fissionMapRegistryBuilt) {
        return;
    }
    const fission::FissionMapRegistryReport report = _fissionMapRegistry.rebuild(_files);
    _fissionMapRegistryBuilt = true;
    logFissionMapRegistryReport(report);
}

std::optional<fission::FissionMapEntry> GameResources::fissionMap(int index)
{
    const std::scoped_lock lock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const auto* entry = _fissionMapRegistry.findByIndex(index);
    return entry ? std::optional<fission::FissionMapEntry>(*entry) : std::nullopt;
}

std::optional<fission::FissionMapEntry> GameResources::fissionMapByLookupName(std::string_view lookupName)
{
    const std::scoped_lock lock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const auto* entry = _fissionMapRegistry.findByLookupName(lookupName);
    return entry ? std::optional<fission::FissionMapEntry>(*entry) : std::nullopt;
}

std::vector<fission::FissionMapEntry> GameResources::fissionMaps()
{
    const std::scoped_lock lock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    return _fissionMapRegistry.entries();
}

static void logFissionCityRegistryReport(const fission::FissionCityRegistryReport& report)
{
    spdlog::info("FISSION city registry loaded {} vanilla area(s), added {} mod area(s), applied {} vanilla override(s)",
        report.vanillaAreasLoaded, report.modAreasAdded, report.baseAreasOverridden);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION city registry skipped {} area slot collision(s)", report.collisions.size());
    }
    if (report.unresolvedEntranceMaps != 0) {
        spdlog::warn("FISSION city registry could not resolve {} entrance map name(s)",
            report.unresolvedEntranceMaps);
    }
    if (report.unreadableModFiles != 0) {
        spdlog::warn("FISSION city registry could not read {} mod file(s)", report.unreadableModFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION city registry: {}", report.error);
    }
}

fission::FissionCityRegistryReport GameResources::rebuildFissionCityRegistry()
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock cityLock(_fissionCityRegistryMutex);
    const fission::FissionCityRegistryReport report = _fissionCityRegistry.rebuild(_files, _fissionMapRegistry);
    _fissionCityRegistryBuilt = true;
    logFissionCityRegistryReport(report);
    return report;
}

void GameResources::ensureFissionCityRegistryLocked()
{
    if (_fissionCityRegistryBuilt) {
        return;
    }
    const fission::FissionCityRegistryReport report = _fissionCityRegistry.rebuild(_files, _fissionMapRegistry);
    _fissionCityRegistryBuilt = true;
    logFissionCityRegistryReport(report);
}

std::optional<fission::FissionCityEntry> GameResources::fissionCity(int index)
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock cityLock(_fissionCityRegistryMutex);
    ensureFissionCityRegistryLocked();
    const auto* entry = _fissionCityRegistry.findByIndex(index);
    return entry ? std::optional<fission::FissionCityEntry>(*entry) : std::nullopt;
}

std::optional<fission::FissionCityEntry> GameResources::fissionCityByName(std::string_view areaName)
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock cityLock(_fissionCityRegistryMutex);
    ensureFissionCityRegistryLocked();
    const auto* entry = _fissionCityRegistry.findByName(areaName);
    return entry ? std::optional<fission::FissionCityEntry>(*entry) : std::nullopt;
}

std::vector<fission::FissionCityEntry> GameResources::fissionCities()
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock cityLock(_fissionCityRegistryMutex);
    ensureFissionCityRegistryLocked();
    return _fissionCityRegistry.entries();
}

fission::FissionWorldmapRegistryReport GameResources::rebuildFissionWorldmapRegistry()
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    const fission::FissionWorldmapRegistryReport report = _fissionWorldmapRegistry.rebuild(_files, _fissionMapRegistry);
    _fissionWorldmapRegistryBuilt = true;
    logFissionWorldmapRegistryReport(report);
    return report;
}

void GameResources::ensureFissionWorldmapRegistryLocked()
{
    if (_fissionWorldmapRegistryBuilt) {
        return;
    }
    const fission::FissionWorldmapRegistryReport report = _fissionWorldmapRegistry.rebuild(_files, _fissionMapRegistry);
    _fissionWorldmapRegistryBuilt = true;
    logFissionWorldmapRegistryReport(report);
}

std::optional<fission::FissionWorldmapEncounterTable> GameResources::fissionWorldmapEncounterTable(int index)
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    const auto* entry = _fissionWorldmapRegistry.findEncounterTable(index);
    return entry ? std::optional<fission::FissionWorldmapEncounterTable>(*entry) : std::nullopt;
}

std::optional<fission::FissionWorldmapEncounterTable> GameResources::fissionWorldmapEncounterTableByName(
    std::string_view lookupName)
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    const auto* entry = _fissionWorldmapRegistry.findEncounterTableByName(lookupName);
    return entry ? std::optional<fission::FissionWorldmapEncounterTable>(*entry) : std::nullopt;
}

std::vector<fission::FissionWorldmapEncounterTable> GameResources::fissionWorldmapEncounterTables()
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    return _fissionWorldmapRegistry.encounterTables();
}

std::optional<fission::FissionWorldmapNamedEncounter> GameResources::fissionWorldmapNamedEncounter(int index)
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    const auto* entry = _fissionWorldmapRegistry.findNamedEncounter(index);
    return entry ? std::optional<fission::FissionWorldmapNamedEncounter>(*entry) : std::nullopt;
}

std::optional<fission::FissionWorldmapNamedEncounter> GameResources::fissionWorldmapNamedEncounterByLazyLookupIndex(int index)
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    const auto* entry = _fissionWorldmapRegistry.findNamedEncounterByLazyLookupIndex(index);
    return entry ? std::optional<fission::FissionWorldmapNamedEncounter>(*entry) : std::nullopt;
}

std::optional<fission::FissionWorldmapNamedEncounter> GameResources::fissionWorldmapNamedEncounterByName(
    std::string_view name)
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    const auto* entry = _fissionWorldmapRegistry.findNamedEncounterByName(name);
    return entry ? std::optional<fission::FissionWorldmapNamedEncounter>(*entry) : std::nullopt;
}

std::vector<fission::FissionWorldmapNamedEncounter> GameResources::fissionWorldmapNamedEncounters()
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    return _fissionWorldmapRegistry.namedEncounters();
}

std::optional<fission::FissionWorldmapTileOverride> GameResources::fissionWorldmapTileOverride(int tileIndex)
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    const auto* entry = _fissionWorldmapRegistry.findTileOverride(tileIndex);
    return entry ? std::optional<fission::FissionWorldmapTileOverride>(*entry) : std::nullopt;
}

std::vector<fission::FissionWorldmapTileOverride> GameResources::fissionWorldmapTileOverrides()
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    return _fissionWorldmapRegistry.tileOverrides();
}

int GameResources::fissionWorldmapVanillaEncounterTableCount()
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    return _fissionWorldmapRegistry.vanillaEncounterTableCount();
}

int GameResources::fissionWorldmapVanillaTileCount()
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    return _fissionWorldmapRegistry.vanillaTileCount();
}

int GameResources::fissionWorldmapNumHorizontalTiles()
{
    const std::scoped_lock mapLock(_fissionMapRegistryMutex);
    ensureFissionMapRegistryLocked();
    const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
    ensureFissionWorldmapRegistryLocked();
    return _fissionWorldmapRegistry.numHorizontalTiles();
}

fission::FissionElevatorRegistryReport GameResources::rebuildFissionElevatorRegistry(
    fission::FissionGameVersion version) {
    const std::scoped_lock lock(_fissionElevatorRegistryMutex);
    const fission::FissionElevatorRegistryReport report = _fissionElevatorRegistry.rebuild(_files, version);
    _fissionElevatorRegistryBuilt = true;
    _fissionElevatorGameVersion = version;
    spdlog::info("FISSION elevator registry loaded {} entries ({} hardcoded slots, {} mod additions, {} overrides)",
        _fissionElevatorRegistry.entries().size(), report.hardcodedElevatorsSeeded,
        report.modElevatorsAdded, report.modOverridesApplied);
    if (report.malformedSections != 0) {
        spdlog::warn("FISSION elevator registry skipped {} malformed section(s)", report.malformedSections);
    }
    if (report.missingOverrideTargets != 0) {
        spdlog::warn("FISSION elevator registry found {} override(s) with missing LegacyId targets",
            report.missingOverrideTargets);
    }
    if (report.idReplacements != 0) {
        spdlog::warn("FISSION elevator registry replaced {} existing entry/entries after generated-ID collisions",
            report.idReplacements);
    }
    if (report.unreadableModFiles != 0) {
        spdlog::warn("FISSION elevator registry could not read {} mod file(s)", report.unreadableModFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION elevator registry: {}", report.error);
    }
    return report;
}

void GameResources::ensureFissionElevatorRegistryLocked(fission::FissionGameVersion version) {
    if (_fissionElevatorRegistryBuilt && _fissionElevatorGameVersion == version) {
        return;
    }
    const fission::FissionElevatorRegistryReport report = _fissionElevatorRegistry.rebuild(_files, version);
    _fissionElevatorRegistryBuilt = true;
    _fissionElevatorGameVersion = version;
    spdlog::info("FISSION elevator registry loaded {} entries ({} hardcoded, {} mod additions, {} overrides)",
        _fissionElevatorRegistry.entries().size(), report.hardcodedElevatorsSeeded,
        report.modElevatorsAdded, report.modOverridesApplied);
    if (report.malformedSections != 0) {
        spdlog::warn("FISSION elevator registry skipped {} malformed section(s)", report.malformedSections);
    }
    if (report.missingOverrideTargets != 0) {
        spdlog::warn("FISSION elevator registry found {} override(s) with missing LegacyId targets",
            report.missingOverrideTargets);
    }
    if (report.idReplacements != 0) {
        spdlog::warn("FISSION elevator registry replaced {} existing entry/entries after generated-ID collisions",
            report.idReplacements);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION elevator registry: {}", report.error);
    }
}

std::optional<fission::FissionElevatorEntry> GameResources::fissionElevator(
    int id, fission::FissionGameVersion version) {
    const std::scoped_lock lock(_fissionElevatorRegistryMutex);
    ensureFissionElevatorRegistryLocked(version);
    const auto* entry = _fissionElevatorRegistry.findById(id);
    return entry ? std::optional<fission::FissionElevatorEntry>(*entry) : std::nullopt;
}

std::optional<fission::FissionElevatorEntry> GameResources::fissionElevatorByName(
    std::string_view modName, std::string_view sectionName, fission::FissionGameVersion version) {
    const std::scoped_lock lock(_fissionElevatorRegistryMutex);
    ensureFissionElevatorRegistryLocked(version);
    const auto* entry = _fissionElevatorRegistry.findByName(modName, sectionName);
    return entry ? std::optional<fission::FissionElevatorEntry>(*entry) : std::nullopt;
}

std::vector<fission::FissionElevatorEntry> GameResources::fissionElevators(
    fission::FissionGameVersion version) {
    const std::scoped_lock lock(_fissionElevatorRegistryMutex);
    ensureFissionElevatorRegistryLocked(version);
    return _fissionElevatorRegistry.entries();
}

std::vector<fission::FissionAutomaticElevatorAppearance> GameResources::fissionAutomaticElevatorAppearances(
    fission::FissionGameVersion version) {
    const std::scoped_lock lock(_fissionElevatorRegistryMutex);
    ensureFissionElevatorRegistryLocked(version);
    return _fissionElevatorRegistry.automaticAppearances();
}

std::optional<fission::FissionScriptEntry> GameResources::fissionScript(int programIndex) {
    const std::scoped_lock lock(_fissionScriptRegistryMutex);
    ensureFissionScriptRegistryLocked();
    const auto* entry = _fissionScriptRegistry.findByIndex(programIndex);
    return entry ? std::optional<fission::FissionScriptEntry>(*entry) : std::nullopt;
}

std::optional<fission::FissionScriptEntry> GameResources::fissionScriptByName(std::string_view name) {
    const std::scoped_lock lock(_fissionScriptRegistryMutex);
    ensureFissionScriptRegistryLocked();
    const auto* entry = _fissionScriptRegistry.findByName(name);
    return entry ? std::optional<fission::FissionScriptEntry>(*entry) : std::nullopt;
}

std::vector<fission::FissionScriptEntry> GameResources::fissionScripts() {
    const std::scoped_lock lock(_fissionScriptRegistryMutex);
    ensureFissionScriptRegistryLocked();
    return _fissionScriptRegistry.entries();
}

FrmResolver& GameResources::frmResolver() {
    const std::scoped_lock lock(_fissionArtRegistryMutex);
    if (!_fissionArtRegistryBuilt) {
        const fission::FissionArtRegistryReport report = _fissionArtRegistry.rebuild(_files);
        _fissionArtRegistryBuilt = true;
        ++_fissionArtRegistryGeneration;
        spdlog::info("FISSION art registry loaded {} asset(s) from {} list file(s)",
            report.entriesLoaded, report.listFilesScanned);
        if (!report.collisions.empty()) {
            spdlog::warn("FISSION art registry found {} art-slot collision(s); later processed art-list entry wins (mounted data order determines layer precedence)",
                report.collisions.size());
        }
        if (report.remapDirectivesSkipped != 0) {
            spdlog::warn("FISSION art registry skipped {} vanilla art remap directive(s); vanilla-slot remapping is not integrated yet",
                report.remapDirectivesSkipped);
        }
    }
    return _frmResolver;
}

std::vector<std::pair<int, std::string>> GameResources::fissionTileEntries() {
    // frmResolver() lazily builds the FISSION art registry before returning.
    (void)frmResolver();

    std::vector<std::pair<int, std::string>> entries;
    for (const auto& entry : _fissionArtRegistry.entriesForType(fission::ArtType::TILE)) {
        entries.emplace_back(entry.index, entry.assetName);
    }
    return entries;
}

TextureManager& GameResources::textures() {
    return _textures;
}

void GameResources::clearCaches() {
    _textures.clear();
    _repository.clear();

    {
        const std::scoped_lock karmaLock(_fissionKarmaRegistryMutex);
        _fissionKarmaRegistry.clear();
        _fissionKarmaRegistryBuilt = false;
    }
    {
        const std::scoped_lock endingLock(_fissionEndingRegistryMutex);
        _fissionEndingRegistry.clear();
        _fissionEndingRegistryBuilt = false;
    }
    {
        const std::scoped_lock partyLock(_fissionPartyRegistryMutex);
        _fissionPartyRegistry.clear();
        _fissionPartyRegistryBuilt = false;
    }
    const std::scoped_lock lock(_fissionProtoRegistryMutex);
    _fissionProtoRegistry.clear();
    _fissionProtoRegistryBuilt = false;
    ++_fissionProtoRegistryGeneration;

    {
        const std::scoped_lock messageLock(_fissionMessageRegistryMutex);
        _fissionMessageRegistry.clear();
        _fissionMessageCollisions.clear();
        _fissionMessageRegistryBuilt = false;
        const std::scoped_lock pipboyLock(_fissionPipboyRegistryMutex);
        _fissionPipboyRegistry.clear();
        _fissionPipboyRegistryBuilt = false;
    }

    {
        const std::scoped_lock artLock(_fissionArtRegistryMutex);
        _fissionArtRegistry.clear();
        _fissionArtRegistryBuilt = false;
        ++_fissionArtRegistryGeneration;
    }

    {
        const std::scoped_lock gvarLock(_fissionGvarRegistryMutex);
        _fissionGvarRegistry.clear();
        _fissionGvarCollisions.clear();
        _fissionGvarRegistryBuilt = false;
    }

    {
        const std::scoped_lock scriptLock(_fissionScriptRegistryMutex);
        _fissionScriptRegistry.clear();
        _fissionScriptRegistryBuilt = false;
    }

    {
        const std::scoped_lock aiLock(_fissionAiRegistryMutex);
        _fissionAiRegistry.clear();
        _fissionAiRegistryBuilt = false;
    }

    {
        const std::scoped_lock mapLock(_fissionMapRegistryMutex);
        _fissionMapRegistry.clear();
        _fissionMapRegistryBuilt = false;
    }
    {
        const std::scoped_lock cityLock(_fissionCityRegistryMutex);
        _fissionCityRegistry.clear();
        _fissionCityRegistryBuilt = false;
    }

    {
        const std::scoped_lock worldmapLock(_fissionWorldmapRegistryMutex);
        _fissionWorldmapRegistry.clear();
        _fissionWorldmapRegistryBuilt = false;
    }

    {
        const std::scoped_lock elevatorLock(_fissionElevatorRegistryMutex);
        _fissionElevatorRegistry.clear();
        _fissionElevatorRegistryBuilt = false;
    }
}

void GameResources::clearAllDataPaths() {
    clearCaches();
    _files.clear();
}

fission::FissionPipboyRegistryReport GameResources::rebuildFissionPipboyRegistry(std::string_view language) {
    const std::scoped_lock messageLock(_fissionMessageRegistryMutex);
    _fissionMessageLanguage = language.empty() ? "english" : std::string(language);
    const auto messageReport = _fissionMessageRegistry.rebuild(_files, _fissionMessageLanguage);
    _fissionMessageCollisions = messageReport.collisions;
    _fissionMessageRegistryBuilt = true;

    const std::scoped_lock pipboyLock(_fissionPipboyRegistryMutex);
    fission::FissionPipboyRegistryReport report =
        _fissionPipboyRegistry.rebuild(_files, _fissionMessageRegistry, _fissionMessageLanguage);
    _fissionPipboyRegistryBuilt = true;
    _fissionPipboyLanguage = _fissionMessageLanguage;
    _fissionQuestCollisions = report.collisions;

    spdlog::info("FISSION Pip-Boy registry loaded {} vanilla quest(s), {} mod quest(s), {} vanilla holodisk(s), and {} mod holodisk(s)",
        report.vanillaQuestsLoaded,
        report.modQuestEntriesLoaded,
        report.vanillaHolodisksLoaded,
        report.modHolodisksLoaded);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION Pip-Boy registry found {} quest slot collision(s); later mod entries were rejected",
            report.collisions.size());
    }
    if (report.missingHolodiskMessageFiles != 0) {
        spdlog::warn("FISSION Pip-Boy registry found {} missing mod holodisk message file(s)",
            report.missingHolodiskMessageFiles);
    }
    if (report.invalidHolodiskMessageFiles != 0) {
        spdlog::warn("FISSION Pip-Boy registry skipped {} mod holodisk(s) whose message files were invalid",
            report.invalidHolodiskMessageFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION Pip-Boy registry: {}", report.error);
    }
    return report;
}

void GameResources::ensureFissionPipboyRegistry() {
    const std::scoped_lock messageLock(_fissionMessageRegistryMutex);
    if (!_fissionMessageRegistryBuilt) {
        const auto report = _fissionMessageRegistry.rebuild(_files, _fissionMessageLanguage);
        _fissionMessageCollisions = report.collisions;
        _fissionMessageRegistryBuilt = true;
        spdlog::info("FISSION message registry loaded {} message(s) from {} file(s)",
            report.messagesLoaded, report.messageFilesLoaded);
    }

    const std::scoped_lock pipboyLock(_fissionPipboyRegistryMutex);
    if (_fissionPipboyRegistryBuilt && _fissionPipboyLanguage == _fissionMessageLanguage) {
        return;
    }
    const auto report = _fissionPipboyRegistry.rebuild(_files, _fissionMessageRegistry, _fissionMessageLanguage);
    _fissionPipboyRegistryBuilt = true;
    _fissionPipboyLanguage = _fissionMessageLanguage;
    _fissionQuestCollisions = report.collisions;
    spdlog::info("FISSION Pip-Boy registry loaded {} vanilla quest(s), {} mod quest(s), {} vanilla holodisk(s), and {} mod holodisk(s)",
        report.vanillaQuestsLoaded,
        report.modQuestEntriesLoaded,
        report.vanillaHolodisksLoaded,
        report.modHolodisksLoaded);
    if (!report.collisions.empty()) {
        spdlog::warn("FISSION Pip-Boy registry found {} quest slot collision(s); later mod entries were rejected",
            report.collisions.size());
    }
    if (report.missingHolodiskMessageFiles != 0) {
        spdlog::warn("FISSION Pip-Boy registry found {} missing mod holodisk message file(s)",
            report.missingHolodiskMessageFiles);
    }
    if (report.invalidHolodiskMessageFiles != 0) {
        spdlog::warn("FISSION Pip-Boy registry skipped {} mod holodisk(s) whose message files were invalid",
            report.invalidHolodiskMessageFiles);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION Pip-Boy registry: {}", report.error);
    }
}

std::optional<fission::FissionQuestEntry> GameResources::fissionQuest(int slot) {
    ensureFissionPipboyRegistry();
    return _fissionPipboyRegistry.findQuest(slot);
}

std::vector<fission::FissionQuestEntry> GameResources::fissionQuests() {
    ensureFissionPipboyRegistry();
    return _fissionPipboyRegistry.quests();
}

std::vector<fission::FissionQuestCollision> GameResources::fissionQuestCollisions() {
    ensureFissionPipboyRegistry();
    const std::scoped_lock lock(_fissionPipboyRegistryMutex);
    return _fissionQuestCollisions;
}

std::vector<fission::FissionHolodiskEntry> GameResources::fissionHolodisks() {
    ensureFissionPipboyRegistry();
    return _fissionPipboyRegistry.holodisks();
}

fission::FissionPartyRegistryReport GameResources::rebuildFissionPartyRegistry() {
    const std::scoped_lock lock(_fissionPartyRegistryMutex);
    const auto report = _fissionPartyRegistry.rebuild(_files);
    _fissionPartyRegistryBuilt = true;
    spdlog::info("FISSION party registry loaded {} vanilla companion(s) and {} mod companion(s) from {} mod file(s)",
        report.vanillaEntriesLoaded, report.modEntriesLoaded, report.modFilesScanned);
    if (report.vanillaPidOverrides != 0 || report.modPidOverrides != 0) {
        spdlog::info("FISSION party registry applied {} vanilla PID override(s) and {} mod PID override(s)",
            report.vanillaPidOverrides, report.modPidOverrides);
    }
    if (report.duplicatePidsRejected != 0) {
        spdlog::warn("FISSION party registry rejected {} duplicate companion PID(s)", report.duplicatePidsRejected);
    }
    if (report.stableIdCollisions != 0) {
        spdlog::warn("FISSION party registry rejected {} stable-ID collision(s)", report.stableIdCollisions);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION party registry: {}", report.error);
    }
    return report;
}

void GameResources::ensureFissionPartyRegistryLocked() {
    if (_fissionPartyRegistryBuilt) {
        return;
    }
    const auto report = _fissionPartyRegistry.rebuild(_files);
    _fissionPartyRegistryBuilt = true;
    spdlog::info("FISSION party registry loaded {} vanilla companion(s) and {} mod companion(s) from {} mod file(s)",
        report.vanillaEntriesLoaded, report.modEntriesLoaded, report.modFilesScanned);
    if (report.vanillaPidOverrides != 0 || report.modPidOverrides != 0) {
        spdlog::info("FISSION party registry applied {} vanilla PID override(s) and {} mod PID override(s)",
            report.vanillaPidOverrides, report.modPidOverrides);
    }
    if (report.duplicatePidsRejected != 0) {
        spdlog::warn("FISSION party registry rejected {} duplicate companion PID(s)", report.duplicatePidsRejected);
    }
    if (report.stableIdCollisions != 0) {
        spdlog::warn("FISSION party registry rejected {} stable-ID collision(s)", report.stableIdCollisions);
    }
    if (!report.error.empty()) {
        spdlog::warn("FISSION party registry: {}", report.error);
    }
}

std::optional<fission::FissionPartyMemberEntry> GameResources::fissionPartyMemberByPid(int pid) {
    const std::scoped_lock lock(_fissionPartyRegistryMutex);
    ensureFissionPartyRegistryLocked();
    const auto* entry = _fissionPartyRegistry.findByPid(pid);
    return entry ? std::optional<fission::FissionPartyMemberEntry>(*entry) : std::nullopt;
}

std::optional<fission::FissionPartyMemberEntry> GameResources::fissionPartyMemberByStableId(uint32_t stableId) {
    const std::scoped_lock lock(_fissionPartyRegistryMutex);
    ensureFissionPartyRegistryLocked();
    const auto* entry = _fissionPartyRegistry.findByStableId(stableId);
    return entry ? std::optional<fission::FissionPartyMemberEntry>(*entry) : std::nullopt;
}

std::vector<fission::FissionPartyMemberEntry> GameResources::fissionPartyMembers() {
    const std::scoped_lock lock(_fissionPartyRegistryMutex);
    ensureFissionPartyRegistryLocked();
    return _fissionPartyRegistry.entries();
}

fission::FissionKarmaRegistryReport GameResources::rebuildFissionKarmaRegistry(
    fission::FissionGameVersion version)
{
    const std::scoped_lock lock(_fissionKarmaRegistryMutex);
    const auto report = _fissionKarmaRegistry.rebuild(
        _files, version == fission::FissionGameVersion::Fallout2);
    _fissionKarmaRegistryBuilt = true;
    _fissionKarmaGameVersion = version;
    spdlog::info("FISSION karma registry loaded {} entry/entries ({} vanilla, {} mod) from {} mod file(s)",
        report.entriesLoaded, report.vanillaEntriesLoaded, report.modEntriesLoaded, report.modFilesScanned);
    if (report.skippedForFallout1) {
        spdlog::info("FISSION karma registry skipped for Fallout 1; the game uses its hardcoded karma roster");
    }
    if (!report.vanillaFileFound && !report.skippedForFallout1) {
        spdlog::warn("FISSION karma registry could not read data/karmavar.txt; continuing with mod karma files");
    }
    if (report.unreadableModFiles != 0) {
        spdlog::warn("FISSION karma registry could not read {} mod file(s)", report.unreadableModFiles);
    }
    if (report.malformedRowsSkipped != 0) {
        spdlog::warn("FISSION karma registry skipped {} incomplete row(s)", report.malformedRowsSkipped);
    }
    return report;
}

void GameResources::ensureFissionKarmaRegistryLocked(fission::FissionGameVersion version)
{
    if (_fissionKarmaRegistryBuilt && _fissionKarmaGameVersion == version) {
        return;
    }
    const auto report = _fissionKarmaRegistry.rebuild(
        _files, version == fission::FissionGameVersion::Fallout2);
    _fissionKarmaRegistryBuilt = true;
    _fissionKarmaGameVersion = version;
    spdlog::info("FISSION karma registry loaded {} entry/entries ({} vanilla, {} mod) from {} mod file(s)",
        report.entriesLoaded, report.vanillaEntriesLoaded, report.modEntriesLoaded, report.modFilesScanned);
    if (report.skippedForFallout1) {
        spdlog::info("FISSION karma registry skipped for Fallout 1; the game uses its hardcoded karma roster");
    }
    if (!report.vanillaFileFound && !report.skippedForFallout1) {
        spdlog::warn("FISSION karma registry could not read data/karmavar.txt; continuing with mod karma files");
    }
    if (report.unreadableModFiles != 0) {
        spdlog::warn("FISSION karma registry could not read {} mod file(s)", report.unreadableModFiles);
    }
    if (report.malformedRowsSkipped != 0) {
        spdlog::warn("FISSION karma registry skipped {} incomplete row(s)", report.malformedRowsSkipped);
    }
}

std::vector<fission::FissionKarmaEntry> GameResources::fissionKarmaEntries(
    fission::FissionGameVersion version)
{
    const std::scoped_lock lock(_fissionKarmaRegistryMutex);
    ensureFissionKarmaRegistryLocked(version);
    return _fissionKarmaRegistry.entries();
}

fission::FissionEndingRegistryReport GameResources::rebuildFissionEndingRegistry(
    fission::FissionGameVersion version)
{
    const std::scoped_lock lock(_fissionEndingRegistryMutex);
    const auto report = _fissionEndingRegistry.rebuild(
        _files, version == fission::FissionGameVersion::Fallout1);
    _fissionEndingRegistryBuilt = true;
    _fissionEndingGameVersion = version;
    logFissionEndingRegistryReport(report);
    return report;
}

void GameResources::ensureFissionEndingRegistryLocked(fission::FissionGameVersion version)
{
    if (_fissionEndingRegistryBuilt && _fissionEndingGameVersion == version) {
        return;
    }
    const auto report = _fissionEndingRegistry.rebuild(
        _files, version == fission::FissionGameVersion::Fallout1);
    _fissionEndingRegistryBuilt = true;
    _fissionEndingGameVersion = version;
    logFissionEndingRegistryReport(report);
}

std::vector<fission::FissionEndgameEntry> GameResources::fissionEndgameEntries(
    fission::FissionGameVersion version)
{
    const std::scoped_lock lock(_fissionEndingRegistryMutex);
    ensureFissionEndingRegistryLocked(version);
    return _fissionEndingRegistry.endgameEntries();
}

std::vector<fission::FissionEnddeathEntry> GameResources::fissionEnddeathEntries(
    fission::FissionGameVersion version)
{
    const std::scoped_lock lock(_fissionEndingRegistryMutex);
    ensureFissionEndingRegistryLocked(version);
    return _fissionEndingRegistry.enddeathEntries();
}

bool GameResources::fissionUsesFallout1DefaultSlideshow(fission::FissionGameVersion version)
{
    const std::scoped_lock lock(_fissionEndingRegistryMutex);
    ensureFissionEndingRegistryLocked(version);
    return _fissionEndingRegistry.usesFallout1DefaultSlideshow();
}

bool GameResources::fissionUsesFallout1DefaultDeathNarrators(fission::FissionGameVersion version)
{
    const std::scoped_lock lock(_fissionEndingRegistryMutex);
    ensureFissionEndingRegistryLocked(version);
    return _fissionEndingRegistry.usesFallout1DefaultDeathNarrators();
}

} // namespace geck::resource
