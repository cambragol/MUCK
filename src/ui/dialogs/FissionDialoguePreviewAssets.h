#pragma once

#include "ui/dialogs/DialogueScreenWidget.h"

#include <QByteArray>
#include <QColor>
#include <QHash>
#include <QImage>
#include <QString>

#include <optional>

namespace geck {
namespace project {
struct FissionHeadDefinition;
}
namespace resource {
class GameResources;
}

enum class FissionDialoguePreviewReaction {
    Good,
    Neutral,
    Bad,
};

struct FissionDialoguePreviewAssets {
    QImage screen;
    DialogueScreenWidget::Font font;
    QHash<QString, QColor> colors;
    QImage backdrop;
    QImage head;
    bool screenLoaded = false;
    bool panelLoaded = false;
    bool fontLoaded = false;
    bool backdropLoaded = false;
    bool headLoaded = false;
    QString description;
};

/// Parse the native FISSION/ Fallout 2 AAF interface font format.
[[nodiscard]] std::optional<DialogueScreenWidget::Font> parseFissionDialogueFontAaf(
    const QByteArray& bytes,
    QString* error = nullptr);

/// Load the visual dialogue assets from the active project resource scope.
[[nodiscard]] FissionDialoguePreviewAssets loadFissionDialoguePreviewAssets(
    resource::GameResources& resources,
    const project::FissionHeadDefinition* head,
    FissionDialoguePreviewReaction reaction = FissionDialoguePreviewReaction::Neutral);

} // namespace geck
