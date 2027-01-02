#include "FissionDialoguePreviewAssets.h"

#include "project/FissionGameContentProject.h"
#include "resource/GameResources.h"
#include "format/frm/Frm.h"
#include "format/pal/Pal.h"

#include <QPainter>
#include <QObject>
#include <QStringList>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace geck {
namespace {

constexpr int kScreenWidth = 640;
constexpr int kScreenHeight = 480;
constexpr int kHeadWidth = 388;
constexpr int kHeadHeight = 200;
constexpr uint32_t kInterfaceType = static_cast<uint32_t>(Frm::FRM_TYPE::INTERFACE) << 24;
constexpr uint32_t kBackgroundType = static_cast<uint32_t>(Frm::FRM_TYPE::BACKGROUND) << 24;

void setError(QString* error, const QString& message)
{
    if (error != nullptr) {
        *error = message;
    }
}

uint16_t readBeU16(const QByteArray& bytes, qsizetype offset)
{
    return static_cast<uint16_t>((static_cast<uint16_t>(static_cast<unsigned char>(bytes[offset])) << 8)
        | static_cast<uint16_t>(static_cast<unsigned char>(bytes[offset + 1])));
}

int16_t readBeS16(const QByteArray& bytes, qsizetype offset)
{
    return static_cast<int16_t>(readBeU16(bytes, offset));
}

int32_t readBeS32(const QByteArray& bytes, qsizetype offset)
{
    const uint32_t value = (static_cast<uint32_t>(static_cast<unsigned char>(bytes[offset])) << 24)
        | (static_cast<uint32_t>(static_cast<unsigned char>(bytes[offset + 1])) << 16)
        | (static_cast<uint32_t>(static_cast<unsigned char>(bytes[offset + 2])) << 8)
        | static_cast<uint32_t>(static_cast<unsigned char>(bytes[offset + 3]));
    return static_cast<int32_t>(value);
}

bool safeAssetBaseName(const std::string& value)
{
    if (value.empty() || value == "." || value == "..") {
        return false;
    }
    return std::all_of(value.begin(), value.end(), [](unsigned char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z')
            || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
    });
}

struct LoadedFrame {
    QImage image;
    int shiftX = 0;
    int shiftY = 0;
    int offsetX = 0;
};

std::optional<LoadedFrame> loadFrame(
    resource::GameResources& resources,
    const std::filesystem::path& path,
    const Pal* palette)
{
    if (palette == nullptr || !resources.files().exists(path)) {
        return std::nullopt;
    }

    try {
        const Frm* frm = resources.repository().load<Frm>(path);
        if (frm == nullptr || frm->directions().empty() || frm->directions().front().frames().empty()) {
            return std::nullopt;
        }
        const Direction& direction = frm->directions().front();
        const Frame& frame = direction.frames().front();
        if (frame.width() == 0 || frame.height() == 0) {
            return std::nullopt;
        }
        const uint8_t* pixels = frame.rgba(palette);
        if (pixels == nullptr) {
            return std::nullopt;
        }
        QImage image(pixels, frame.width(), frame.height(), QImage::Format_RGBA8888);
        LoadedFrame loaded;
        loaded.image = image.copy();
        loaded.shiftX = direction.shiftX();
        loaded.shiftY = direction.shiftY();
        loaded.offsetX = frame.offsetX();
        return loaded;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<std::filesystem::path> resolveFidPath(resource::GameResources& resources, uint32_t fid)
{
    try {
        const std::string path = resources.frmResolver().resolve(fid);
        if (path.empty() || !resources.files().exists(path)) {
            return std::nullopt;
        }
        return std::filesystem::path(path);
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

std::optional<std::filesystem::path> resolveDialogueBackgroundPath(resource::GameResources& resources)
{
    return resolveFidPath(resources, kBackgroundType | 2u);
}

std::optional<std::filesystem::path> resolveDialogueScreenPath(resource::GameResources& resources)
{
    auto base = resolveFidPath(resources, kInterfaceType | 103u);
    if (!base) {
        for (const char* candidate : { "art/intrface/hr_alltlk.frm", "art/intrface/alltlk.frm" }) {
            if (resources.files().exists(candidate)) {
                base = std::filesystem::path(candidate);
                break;
            }
        }
    }
    if (!base) {
        return std::nullopt;
    }

    // FISSION selects the configured widescreen variant when it is registered.
    // MUCK's default target variant is _800; retain the base art as a fallback.
    std::filesystem::path variant = *base;
    variant.replace_filename(variant.stem().string() + "_800" + variant.extension().string());
    if (resources.files().exists(variant)) {
        return variant;
    }
    return base;
}

QImage makeHeadCanvas(const LoadedFrame& frame)
{
    QImage canvas(kHeadWidth, kHeadHeight, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);
    QPainter painter(&canvas);
    const int x = (kHeadWidth - frame.image.width()) / 2 + frame.shiftX + frame.offsetX;
    const int y = kHeadHeight - frame.image.height() + frame.shiftY;
    painter.drawImage(x, y, frame.image);
    return canvas;
}

QHash<QString, QColor> gameDialogueColors()
{
    const QColor hover(0xFC, 0xFC, 0x7C);
    const QColor limeGreen(0x3C, 0xF8, 0x00);
    return {
        { QStringLiteral("reply"), limeGreen },
        { QStringLiteral("text"), limeGreen },
        { QStringLiteral("hover"), hover },
        { QStringLiteral("good"), QColor(0x00, 0x00, 0xFF) },
        { QStringLiteral("good_hover"), QColor(0xC4, 0x60, 0xA8) },
        { QStringLiteral("bad"), QColor(0xFC, 0x00, 0x00) },
        { QStringLiteral("bad_hover"), QColor(0xFC, 0x48, 0x48) },
    };
}

} // namespace

std::optional<DialogueScreenWidget::Font> parseFissionDialogueFontAaf(const QByteArray& bytes, QString* error)
{
    constexpr qsizetype kHeaderSize = 2060;
    if (bytes.size() < kHeaderSize || bytes.left(4) != QByteArrayLiteral("AAFF")) {
        setError(error, QObject::tr("The AAF font has an invalid signature or truncated header."));
        return std::nullopt;
    }

    DialogueScreenWidget::Font font;
    font.maxHeight = readBeS16(bytes, 4);
    font.letterSpacing = readBeS16(bytes, 6);
    font.wordSpacing = readBeS16(bytes, 8);
    font.lineSpacing = readBeS16(bytes, 10);
    if (font.maxHeight <= 0 || font.maxHeight > 128 || font.wordSpacing < 0
        || font.letterSpacing < 0 || font.lineSpacing < 0 || font.lineSpacing > 64) {
        setError(error, QObject::tr("The AAF font contains invalid spacing or height values."));
        return std::nullopt;
    }

    struct Glyph {
        int width = 0;
        int height = 0;
        int32_t offset = 0;
    };
    std::array<Glyph, 256> glyphs{};
    int maxWidth = 0;
    for (int index = 0; index < 256; ++index) {
        const qsizetype offset = 12 + static_cast<qsizetype>(index) * 8;
        Glyph glyph;
        glyph.width = readBeS16(bytes, offset);
        glyph.height = readBeS16(bytes, offset + 2);
        glyph.offset = readBeS32(bytes, offset + 4);
        if (glyph.width < 0 || glyph.height < 0 || glyph.width > 128 || glyph.height > font.maxHeight) {
            setError(error, QObject::tr("The AAF font contains an invalid glyph descriptor."));
            return std::nullopt;
        }
        const qsizetype pixelCount = static_cast<qsizetype>(glyph.width) * glyph.height;
        if (pixelCount > 0 && (glyph.offset < 0 || glyph.offset > bytes.size() - kHeaderSize
                || pixelCount > bytes.size() - kHeaderSize - glyph.offset)) {
            setError(error, QObject::tr("The AAF font contains a glyph outside its pixel data."));
            return std::nullopt;
        }
        glyphs[static_cast<std::size_t>(index)] = glyph;
        maxWidth = std::max(maxWidth, glyph.width);
        font.widths << glyph.width;
    }
    if (maxWidth <= 0) {
        setError(error, QObject::tr("The AAF font has no drawable glyphs."));
        return std::nullopt;
    }

    font.cellWidth = maxWidth;
    font.sheet = QImage(font.cellWidth * 16, font.maxHeight * 16, QImage::Format_ARGB32);
    font.sheet.fill(Qt::transparent);
    for (int index = 0; index < 256; ++index) {
        const Glyph& glyph = glyphs[static_cast<std::size_t>(index)];
        if (glyph.width == 0 || glyph.height == 0) {
            continue;
        }
        const int cellX = (index % 16) * font.cellWidth;
        const int cellY = (index / 16) * font.maxHeight + font.maxHeight - glyph.height;
        const qsizetype sourceOffset = kHeaderSize + glyph.offset;
        for (int y = 0; y < glyph.height; ++y) {
            for (int x = 0; x < glyph.width; ++x) {
                const auto level = static_cast<unsigned char>(bytes[sourceOffset + y * glyph.width + x]);
                const int alpha = std::min(255, static_cast<int>(level) * 255 / 7);
                font.sheet.setPixelColor(cellX + x, cellY + y, QColor(255, 255, 255, alpha));
            }
        }
    }
    return font;
}

FissionDialoguePreviewAssets loadFissionDialoguePreviewAssets(
    resource::GameResources& resources,
    const project::FissionHeadDefinition* head,
    FissionDialoguePreviewReaction reaction)
{
    FissionDialoguePreviewAssets assets;
    assets.colors = gameDialogueColors();

    std::optional<std::vector<uint8_t>> fontBytes = resources.files().readRawBytes("text/english/font1.aaf");
    if (!fontBytes) {
        fontBytes = resources.files().readRawBytes("font1.aaf");
    }
    if (fontBytes) {
        const QByteArray bytes(reinterpret_cast<const char*>(fontBytes->data()), static_cast<qsizetype>(fontBytes->size()));
        if (const auto font = parseFissionDialogueFontAaf(bytes)) {
            assets.font = *font;
            assets.fontLoaded = true;
        }
    }

    const Pal* palette = nullptr;
    try {
        palette = resources.repository().load<Pal>("color.pal");
    } catch (const std::exception&) {
        palette = nullptr;
    }

    if (palette != nullptr) {
        const auto screenPath = resolveDialogueScreenPath(resources);
        if (screenPath) {
            if (const auto screenFrame = loadFrame(resources, *screenPath, palette)) {
                assets.screen = QImage(kScreenWidth, kScreenHeight, QImage::Format_ARGB32);
                assets.screen.fill(Qt::black);
                QPainter painter(&assets.screen);
                painter.drawImage(0, 0, screenFrame->image);

                std::optional<LoadedFrame> panel;
                for (const char* candidate : { "art/intrface/di_talk2.frm", "art/intrface/di_talk.frm" }) {
                    panel = loadFrame(resources, candidate, palette);
                    if (panel) break;
                }
                if (panel) {
                    painter.drawImage(0, kScreenHeight - panel->image.height(), panel->image);
                    assets.panelLoaded = true;
                }
                painter.end();
                assets.screenLoaded = true;
            }
        }

        if (head != nullptr && safeAssetBaseName(head->assetName)) {
            char fidgetPrefix = 'n';
            int fidgetCount = head->neutralFidgetCount;
            switch (reaction) {
            case FissionDialoguePreviewReaction::Good:
                fidgetPrefix = 'g';
                fidgetCount = head->goodFidgetCount;
                break;
            case FissionDialoguePreviewReaction::Neutral:
                break;
            case FissionDialoguePreviewReaction::Bad:
                fidgetPrefix = 'b';
                fidgetCount = head->badFidgetCount;
                break;
            }
            const int fidgetFrame = fidgetCount > 0 ? 1 : 0;
            const std::string headPath = "art/heads/" + head->assetName + fidgetPrefix + "f"
                + std::to_string(fidgetFrame) + ".frm";
            auto headFrame = loadFrame(resources, headPath, palette);
            if (!headFrame && fidgetFrame != 0) {
                headFrame = loadFrame(resources,
                    "art/heads/" + head->assetName + fidgetPrefix + "f0.frm", palette);
            }
            if (headFrame) {
                assets.head = makeHeadCanvas(*headFrame);
                assets.headLoaded = true;
            }

            if (safeAssetBaseName(head->staticBackground)) {
                if (const auto background = loadFrame(resources,
                        "art/backgrnd/" + head->staticBackground + ".frm", palette)) {
                    assets.backdrop = background->image;
                    assets.backdropLoaded = true;
                }
            }
        }

        if (head != nullptr && !assets.backdropLoaded) {
            const auto backgroundPath = resolveDialogueBackgroundPath(resources);
            if (backgroundPath) {
                if (const auto background = loadFrame(resources, *backgroundPath, palette)) {
                    assets.backdrop = background->image;
                    assets.backdropLoaded = true;
                }
            }
        }
    }

    QStringList details;
    details << (assets.screenLoaded
        ? QObject::tr("Fallout dialogue interface loaded")
        : QObject::tr("Fallout dialogue interface unavailable; using fallback frame"));
    details << (assets.panelLoaded ? QObject::tr("Fallout dialogue panel loaded")
                                  : QObject::tr("Fallout dialogue panel unavailable"));
    details << (assets.fontLoaded ? QObject::tr("native font1.aaf loaded") : QObject::tr("native font1.aaf unavailable"));
    const QString reactionName = reaction == FissionDialoguePreviewReaction::Good ? QObject::tr("good")
        : reaction == FissionDialoguePreviewReaction::Bad ? QObject::tr("bad") : QObject::tr("neutral");
    details << (assets.headLoaded
        ? QObject::tr("registered %1 head reaction frame loaded").arg(reactionName)
        : QObject::tr("no registered %1 head reaction frame available").arg(reactionName));
    if (head != nullptr && head->backgroundGvar) {
        details << QObject::tr("background is GVAR-driven; preview uses its static/default fallback");
    }
    details << (assets.backdropLoaded ? QObject::tr("dialogue background loaded")
                                     : QObject::tr("dialogue background unavailable"));
    assets.description = details.join(QStringLiteral(" · "));
    return assets;
}

} // namespace geck
