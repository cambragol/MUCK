#pragma once

#include "ProTabWidget.h"

class QLineEdit;

namespace geck {

/**
 * @brief Editor for native FISSION TileProto data.
 *
 * Tile flags are exposed through the shared ProtoFlags controls. The tile
 * extended-flags word is retained as raw hexadecimal because FISSION does not
 * define additional TILE-specific bit meanings. The script SID is shown for
 * project-authored objects and uses -1 for no script.
 */
class ProTileWidget : public ProTabWidget {
    Q_OBJECT

public:
    explicit ProTileWidget(resource::GameResources& resources, QWidget* parent = nullptr);
    ~ProTileWidget() override = default;

    void setFissionProjectMode(bool enabled);

    void loadFromPro(const std::shared_ptr<Pro>& pro) override;
    void saveToPro(std::shared_ptr<Pro>& pro) override;
    bool canHandle(const std::shared_ptr<Pro>& pro) const override;
    QString getTabLabel() const override;

    [[nodiscard]] bool hasValidExtendedFlags() const;

private:
    void setupUI();

    QComboBox* _materialIdCombo = nullptr;
    QLabel* _scriptIdLabel = nullptr;
    QSpinBox* _scriptIdEdit = nullptr;
    QLineEdit* _extendedFlagsEdit = nullptr;
    bool _fissionProjectMode = false;

    ProTileData _tileData;
};

} // namespace geck
