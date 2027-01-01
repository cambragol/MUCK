# ProCommonFieldsWidget

A reusable Qt widget for editing PRO file common fields following DRY and KISS principles.

## Overview

The `ProCommonFieldsWidget` edits the shared FISSION PRO header fields and the ITEM-only fields that follow them. The precise record layout varies by prototype type:

- **ObjectType & ObjectID (PID)** - 4 bytes
- **TextID (Message ID)** - 4 bytes  
- **FrmType & FrmID (FID)** - 4 bytes
- **Light Radius** - 4 bytes
- **Light Intensity** - 4 bytes
- **Prototype flags** - FISSION's 32-bit `ProtoFlags` word
- **Extended flags and script SID** - present for the applicable prototype types
- **Additional ITEM fields** - material, size, weight, cost, inventory FID, and sound ID

## Key Features

### DRY Implementation
- Consolidates common PRO editing functionality in one reusable widget
- Eliminates code duplication across different PRO type editors
- Provides standardized helper methods for widget creation

### KISS Design
- Simple, focused interface with logical field grouping
- Clear separation between basic, lighting, flags, and item-specific properties
- Straightforward load/save methods

### Based on Reference Implementation
- Field layout and semantics verified against the supplied FISSION source
- Material names are resolved from the active game resources
- FISSION prototype flags are distinct from runtime/map-object flags
- Unknown flag and enum values are preserved when they are not exposed as controls

## Usage Example

```cpp
// Create the widget
auto commonFields = new ProCommonFieldsWidget(parent);

// Connect signals
connect(commonFields, &ProCommonFieldsWidget::fieldChanged, 
        this, &MyDialog::onFieldChanged);
connect(commonFields, &ProCommonFieldsWidget::fidSelectorRequested,
        this, &MyDialog::onFidSelectorRequested);
connect(commonFields, &ProCommonFieldsWidget::editMessageRequested,
        this, &MyDialog::onEditMessageRequested);

// Load from PRO file
commonFields->loadFromPro(proObject);

// Show/hide item-specific fields based on type
bool isItem = (proObject->type() == Pro::OBJECT_TYPE::ITEM);
commonFields->setItemFieldsVisible(isItem);

// Save changes back to PRO
commonFields->saveToPro(proObject);
```

## Widget Groups

### Basic Properties
- Object name/description (loaded from MSG files)
- PID (Object Type & ID)
- Message ID
- FID (Frame Type & ID) with selector button

### Lighting
- Light distance and intensity (raw signed FISSION fields; normal game values are 0-8 and 0-65536)

### Object Flags
Core engine flags for rendering and behavior:
- Flat, No Block, Wall Transparency End
- Multi-hex, No Highlight  
- Transparency modes (Red, None, Wall, Glass, Steam, Energy)
- Light/Shoot Through

### Extended Properties
- Primary and secondary attack-animation indices packed into the low byte
- FISSION item flags: Big Guns, Two-Handed, Can Use, Can Use On, Can Talk To, Can Pick Up, and Hidden/Integral
- Unexposed bits (including `LOOK` and the Sfall-only energy bit) are preserved unchanged

### Item Properties (Items Only)
- Script SID (`-1` means no script)
- Material type
- Item size, weight, and base price
- Inventory FID
- Sound ID

## Integration with ProEditorDialog

The widget can be integrated into existing dialogs by:

1. Adding it to the dialog's layout
2. Connecting the signals for FID selection and message editing
3. Calling `loadFromPro()` when opening a PRO file
4. Calling `saveToPro()` before saving changes

## Validation

- Signed 32-bit FISSION fields retain their complete stored range
- The sound field is constrained to its native 8-bit width
- Unknown enum values remain selectable as explicit unknown values
- Unexposed bits in flag words are preserved during edits
- Tooltips distinguish normal gameplay ranges from the raw serialized field range

## Field ranges

The editor uses the serialized FISSION field width as its input range. Where the game has a usual gameplay range, the control tooltip describes it without clamping the stored value. The sound ID remains limited to its native unsigned 8-bit field.
