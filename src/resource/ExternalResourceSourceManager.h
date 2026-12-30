#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace geck::resource {

class GameResources;

/// The resolved layers for one external reference source. Layers are ordered from
/// lowest to highest priority and are mounted only inside this source's own VFS.
struct ExternalResourceSourceLayout {
    std::filesystem::path selectedPath;
    std::filesystem::path rootPath;
    std::vector<std::filesystem::path> layers;
};

/// Persistent identity plus runtime access for one independent external resource source.
/// The GameResources pointer is borrowed from the manager and remains valid until unmount/clear.
struct ExternalResourceSourceInfo {
    std::string id;
    std::string name;
    std::filesystem::path selectedPath;
    std::filesystem::path rootPath;
    std::vector<std::filesystem::path> layers;
    GameResources* resources = nullptr;
};

/// Resolves a selected folder or DAT archive to an independent resource-source layout.
/// A game installation groups all sibling DAT archives and its extracted master/critter/data
/// directories. A standalone DAT or extracted resource folder remains its own source.
[[nodiscard]] std::optional<ExternalResourceSourceLayout> resolveExternalResourceSourceLayout(
    const std::filesystem::path& selectedPath,
    std::string* error = nullptr);

/// Owns the external reference sources shared by the VFB and Object Palette.
/// Every source receives a private GameResources/DataFileSystem instance; no source is ever
/// added to the active target's resource stack.
class ExternalResourceSourceManager final {
public:
    ExternalResourceSourceManager();
    ~ExternalResourceSourceManager();

    ExternalResourceSourceManager(const ExternalResourceSourceManager&) = delete;
    ExternalResourceSourceManager& operator=(const ExternalResourceSourceManager&) = delete;

    /// Mount a source using its persisted identity and label. Returns the mounted source info.
    /// Mounting an already-mounted path returns its existing source instead of duplicating it.
    [[nodiscard]] std::optional<ExternalResourceSourceInfo> mount(
        const std::filesystem::path& selectedPath,
        std::string id,
        std::string name,
        std::string* error = nullptr);

    [[nodiscard]] bool unmount(std::string_view sourceId);
    void clear();

    [[nodiscard]] std::vector<ExternalResourceSourceInfo> sources() const;
    [[nodiscard]] std::optional<ExternalResourceSourceInfo> find(std::string_view sourceId) const;
    [[nodiscard]] GameResources* resources(std::string_view sourceId) const;
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> readRawBytes(
        std::string_view sourceId, const std::filesystem::path& resourcePath) const;

private:
    struct Source;
    std::vector<std::unique_ptr<Source>> _sources;
};

} // namespace geck::resource
