#include "pattern/PatternThumbnail.h"

#include <memory>
#include <vector>

#include <SFML/Graphics/Sprite.hpp>

#include <QCryptographicHash>
#include <QDateTime>
#include <QFileInfo>

#include "editor/HexagonGrid.h"
#include "editor/Object.h"
#include "pattern/Pattern.h"
#include "pattern/PatternSprite.h"
#include "pattern/PatternStamper.h"
#include "pattern/ThumbnailComposer.h"
#include "resource/GameResources.h"
#include "resource/MapCompleteness.h"
#include "ui/rendering/ThumbnailRenderer.h"

namespace geck::pattern {

namespace {

    // Pattern IDs are meaningful only inside a particular resource set. A bundled stamp can
    // be previewed against its own source game's isolated resources, while project-eligible
    // stamps are drawn against Project + Target & Dependencies. Never reuse one context's
    // thumbnail in another, even when the JSON path and mtime are identical.
    QString resourceSetKey(resource::GameResources& resources) {
        QByteArray identity = QByteArray::number(static_cast<qulonglong>(reinterpret_cast<quintptr>(&resources)));
        identity += '\n';
        for (const auto& mount : resources.files().mounts()) {
            const QString source = QString::fromStdString(mount.sourcePath.lexically_normal().generic_string());
            const QFileInfo sourceInfo(source);
            identity += QByteArray::number(static_cast<int>(mount.kind));
            identity += ':';
            identity += source.toUtf8();
            identity += ':';
            identity += QByteArray::number(sourceInfo.lastModified().toMSecsSinceEpoch());
            identity += ':';
            identity += QByteArray::number(sourceInfo.size());
            identity += '\n'; // Preserve mount order: later mounts override earlier ones.
        }
        return QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
    }

    // The cache is keyed by both the pattern file and the resource context that interprets its IDs.
    QString cacheKey(const QString& sourcePath, resource::GameResources& resources, int size) {
        const QFileInfo sourceInfo(sourcePath);
        const qint64 mtime = sourceInfo.lastModified().toMSecsSinceEpoch();
        return sourcePath + '|' + QString::number(mtime) + '|' + QString::number(sourceInfo.size())
            + '|' + QString::number(size) + '|' + resourceSetKey(resources);
    }

} // namespace

QPixmap PatternThumbnail::forPattern(const Pattern& pattern, const QString& sourcePath,
    resource::GameResources& resources, const HexagonGrid& hexgrid, int size) {
    const QString key = sourcePath.isEmpty() ? QString() : cacheKey(sourcePath, resources, size);
    if (auto hit = ThumbnailRenderer::cached(key)) {
        return *hit;
    }

    if (pattern.variants.empty()) {
        return {};
    }

    // Build positioned sprites for variant 0 at its authored positions: floor and roof
    // tiles plus objects. They are kept alive here while ThumbnailRenderer draws them.
    const PatternVariant& variant = pattern.variants.front();
    const PatternStamper::Plan plan = PatternStamper::plan(variant, variant.anchorHex);

    std::vector<sf::Sprite> floorSprites;
    std::vector<sf::Sprite> roofSprites;
    for (const PatternStamper::TilePlacement& tp : plan.tiles) {
        if (auto sprite = buildTileSprite(resources, tp.tileIndex, tp.isRoof, tp.tileId)) {
            (tp.isRoof ? roofSprites : floorSprites).push_back(std::move(*sprite));
        }
    }

    std::vector<std::shared_ptr<Object>> objects;
    for (const PatternStamper::ObjectPlacement& op : plan.objects) {
        // A stamp may come from another game, or the mounted data may be incomplete.
        // Check availability quietly before asking the sprite builder to load the FRM:
        // buildSpriteObject reports failed lookups, which would otherwise flood the log
        // once for every unavailable object in every thumbnail.
        if (!resource::objectArtDraws(resources, op.frmPid)) {
            continue;
        }
        if (auto object = buildSpriteObject(resources, hexgrid, op.frmPid, op.hex, op.direction)) {
            objects.push_back(std::move(object));
        }
    }

    return composeThumbnail(floorSprites, objects, roofSprites, size, key);
}

} // namespace geck::pattern
