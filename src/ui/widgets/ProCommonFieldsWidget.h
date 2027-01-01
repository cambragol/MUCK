#pragma once

#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QSpinBox>
#include <QComboBox>
#include <QCheckBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTextEdit>
#include <memory>
#include <climits>

#include "format/pro/Pro.h"
#include "format/msg/Msg.h"

namespace geck {

namespace resource {
    class GameResources;
}

/**
 * @brief Reusable widget for editing PRO file common fields
 *
 * This widget edits shared FISSION PRO header fields plus ITEM-only common fields.
 * Type-specific fields are handled by the corresponding ProTabWidget.
 *
 */
class ProCommonFieldsWidget : public QWidget {
    Q_OBJECT

public:
    explicit ProCommonFieldsWidget(resource::GameResources& resources, QWidget* parent = nullptr);
    ~ProCommonFieldsWidget() = default;

    /**
     * @brief Load data from PRO file into widget fields
     * @param pro PRO file to load from
     */
    void loadFromPro(const std::shared_ptr<Pro>& pro);

    /**
     * @brief Save widget field values back to PRO file
     * @param pro PRO file to save to
     */
    void saveToPro(std::shared_ptr<Pro>& pro);

    /**
     * @brief Get current PID value
     */
    int32_t getPID() const;

    /**
     * @brief Set PID value
     */
    void setPID(int32_t pid);

    /**
     * @brief Enable/disable item-specific fields based on object type
     * @param isItem True if this is an item type (armor, weapon, etc.)
     */
    void setItemFieldsVisible(bool isItem);

    static constexpr int MAX_SOUND_ID = 255; // 8-bit sound ID

signals:
    /**
     * @brief Emitted when any field value changes
     */
    void fieldChanged();

private slots:
    void onFieldChanged();
    void onObjectFlagChanged();

private:
    void setupUI();
    void setupLightingFields(QFormLayout* layout);
    void setupObjectFlags(QFormLayout* layout);
    void setupExtendedFlags(QFormLayout* layout);
    void setupItemFields(QFormLayout* layout);

    void loadObjectFlags(uint32_t flags);
    void loadExtendedFlags(uint32_t flagsExt);
    uint32_t saveObjectFlags() const;
    uint32_t saveExtendedFlags() const;

    QSpinBox* createSpinBox(int min, int max, const QString& tooltip = QString());
    QComboBox* createMaterialComboBox(const QString& tooltip = QString());
    void connectSpinBox(QSpinBox* spinBox);
    void connectComboBox(QComboBox* comboBox);
    void connectCheckBox(QCheckBox* checkBox);

    // UI Components
    QVBoxLayout* _mainLayout;
    QGroupBox* _lightingGroup;
    QGroupBox* _objectFlagsGroup;
    QGroupBox* _extendedFlagsGroup;
    QGroupBox* _itemFieldsGroup; // Only visible for items

    // Basic Fields (PID moved to main dialog)

    // Lighting Fields
    QLabel* _lightRadiusLabel;
    QSpinBox* _lightRadiusEdit;
    QLabel* _lightIntensityLabel;
    QSpinBox* _lightIntensityEdit;

    // Object Flags (core engine flags)
    QCheckBox* _flatCheck;        // 0x00000008 - Flat (rendered with tiles)
    QCheckBox* _noBlockCheck;     // 0x00000010 - NoBlock (doesn't block movement)
    QCheckBox* _multiHexCheck;    // 0x00000800 - MultiHex (occupies multiple hexes)
    QCheckBox* _noHighlightCheck; // 0x00001000 - No Highlight
    QCheckBox* _transRedCheck;    // 0x00004000 - Red transparency
    QCheckBox* _transNoneCheck;   // 0x00008000 - No transparency (opaque)
    QCheckBox* _transWallCheck;   // 0x00010000 - Wall transparency
    QCheckBox* _transGlassCheck;  // 0x00020000 - Glass transparency
    QCheckBox* _transSteamCheck;  // 0x00040000 - Steam transparency
    QCheckBox* _transEnergyCheck; // 0x00080000 - Energy transparency
    QCheckBox* _wallTransEndCheck; // 0x10000000 - End wall transparency
    QCheckBox* _lightThruCheck;   // 0x20000000 - Light passes through
    QCheckBox* _shootThruCheck;   // 0x80000000 - Can shoot through

    // Item extended flags and attack-mode animation nibbles.
    QSpinBox* _animationPrimaryEdit;   // Primary attack animation (bits 0-3)
    QSpinBox* _animationSecondaryEdit; // Secondary attack animation (bits 4-7)
    QCheckBox* _bigGunCheck;
    QCheckBox* _twoHandedCheck;
    QCheckBox* _canUseCheck;
    QCheckBox* _canUseOnCheck;
    QCheckBox* _canTalkToCheck;
    QCheckBox* _canPickUpCheck;
    QCheckBox* _hiddenItemCheck;

    // Item-specific Common Fields (only for item types)
    QSpinBox* _sidEdit;           // Script ID
    QComboBox* _materialCombo;    // Material type
    QSpinBox* _itemSizeEdit;      // FISSION common item size field
    QSpinBox* _weightEdit;        // Weight (pounds * 16)
    QSpinBox* _basePriceEdit;     // Base price in caps
    QSpinBox* _soundIdEdit;       // Sound effect ID

    // Data storage
    std::shared_ptr<Pro> _pro;
    uint32_t _originalObjectFlags = 0;
    uint32_t _originalExtendedFlags = 0;
    resource::GameResources& _resources;
};

} // namespace geck
