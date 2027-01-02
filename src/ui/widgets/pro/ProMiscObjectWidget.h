#pragma once

#include "ProTabWidget.h"

class QLineEdit;

namespace geck {

/// Editor for OBJ_TYPE_MISC prototypes (exit-grid markers and other special objects).
/// Their only type-specific PRO field is the raw 32-bit extended-flags word.
class ProMiscObjectWidget final : public ProTabWidget {
    Q_OBJECT

public:
    explicit ProMiscObjectWidget(resource::GameResources& resources, QWidget* parent = nullptr);

    void loadFromPro(const std::shared_ptr<Pro>& pro) override;
    void saveToPro(std::shared_ptr<Pro>& pro) override;
    [[nodiscard]] bool canHandle(const std::shared_ptr<Pro>& pro) const override;
    [[nodiscard]] QString getTabLabel() const override;

    [[nodiscard]] bool hasValidExtendedFlags() const;

private:
    void setupUI();

    QLineEdit* _extendedFlagsEdit = nullptr;
};

} // namespace geck
