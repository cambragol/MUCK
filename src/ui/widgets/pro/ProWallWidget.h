#pragma once

#include "ProTabWidget.h"

class QLineEdit;

namespace geck {

/**
 * @brief Editor for FISSION WALL prototype data.
 *
 * The common tab owns the WALL header fields (FID, lighting and ProtoFlags).
 * This tab edits the remaining native WALL fields: material, script SID and
 * the complete 32-bit extended-flags word.
 */
class ProWallWidget : public ProTabWidget {
    Q_OBJECT

public:
    explicit ProWallWidget(resource::GameResources& resources, QWidget* parent = nullptr);
    ~ProWallWidget() override = default;

    void loadFromPro(const std::shared_ptr<Pro>& pro) override;
    void saveToPro(std::shared_ptr<Pro>& pro) override;
    bool canHandle(const std::shared_ptr<Pro>& pro) const override;
    QString getTabLabel() const override;

    [[nodiscard]] bool hasValidExtendedFlags() const;

private:
    void setupUI();

    QComboBox* _materialIdCombo = nullptr;
    QSpinBox* _scriptSidEdit = nullptr;
    QLineEdit* _extendedFlagsEdit = nullptr;

    ProWallData _wallData;
};

} // namespace geck
