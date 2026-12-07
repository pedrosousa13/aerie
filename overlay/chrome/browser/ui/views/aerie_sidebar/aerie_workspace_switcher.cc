// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/aerie_sidebar/aerie_workspace_switcher.h"

#include <utility>

#include "base/i18n/case_conversion.h"
#include "base/numerics/safe_conversions.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_focus_ring.h"
#include "chrome/grit/generated_resources.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "components/aerie_sidebar/aerie_workspace_switcher_model.h"
#include "components/aerie_tab_model/tab_model_types.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/layout/box_layout.h"

namespace {

constexpr int kIconSize = aerie::tokens::kSizeWorkspaceIcon;
constexpr int kRingWidth = aerie::tokens::kSizeWorkspaceIconRingWidth;
constexpr int kRingGap = aerie::tokens::kSizeWorkspaceIconRingGap;
// The button holds the disc and, around it, the gap and the ring.
constexpr int kIconButtonSize = kIconSize + 2 * (kRingGap + kRingWidth);

std::u16string Initial(const std::u16string& name) {
  if (name.empty()) {
    return std::u16string();
  }
  return base::i18n::ToUpper(name.substr(0, 1));
}

constexpr int kShortcutModifiers = ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN;

}  // namespace

namespace aerie_workspace_keys {

ui::Accelerator ForNumber(int number) {
  return ui::Accelerator(static_cast<ui::KeyboardCode>(ui::VKEY_1 + number - 1),
                         kShortcutModifiers);
}

std::vector<ui::Accelerator> All() {
  std::vector<ui::Accelerator> keys;
  for (size_t number = 1; number <= aerie_tab_model::kMaxWorkspaces;
       ++number) {
    keys.push_back(ForNumber(static_cast<int>(number)));
  }
  keys.emplace_back(ui::VKEY_OEM_4, kShortcutModifiers);  // [
  keys.emplace_back(ui::VKEY_OEM_6, kShortcutModifiers);  // ]
  return keys;
}

std::optional<std::string> Target(
    const ui::Accelerator& accelerator,
    const aerie_sidebar::WorkspaceSwitcherModel& switcher) {
  if (accelerator.modifiers() != kShortcutModifiers) {
    return std::nullopt;
  }
  const ui::KeyboardCode key = accelerator.key_code();
  if (key == ui::VKEY_OEM_4) {
    return switcher.Previous();
  }
  if (key == ui::VKEY_OEM_6) {
    return switcher.Next();
  }
  const int number = key - ui::VKEY_1 + 1;
  if (number >= 1 &&
      number <= static_cast<int>(aerie_tab_model::kMaxWorkspaces)) {
    return switcher.AtNumber(number);
  }
  return std::nullopt;
}

}  // namespace aerie_workspace_keys

// One Workspace: a disc in its accent with the first letter of its name, and a
// ring around it when it is the selected one. A radio of the group.
class AerieWorkspaceSwitcher::IconButton : public views::Button {
  METADATA_HEADER(IconButton, views::Button)

 public:
  // `number` is the icon's place in the row, 1 first: its shortcut.
  IconButton(PressedCallback callback,
             const AerieWorkspaceSwitcher::Entry& entry,
             int number,
             bool selected,
             const aerie_sidebar::SidebarPalette& palette)
      : views::Button(std::move(callback)),
        id_(entry.id),
        initial_(Initial(entry.name)),
        accent_(entry.accent),
        on_accent_(entry.on_accent),
        selected_(selected) {
    SetPreferredSize(gfx::Size(kIconButtonSize, kIconButtonSize));
    // The tooltip names the shortcut, in the accelerator's own text, so the
    // key names come from a grd.
    SetTooltipText(l10n_util::GetStringFUTF16(
        IDS_AERIE_WORKSPACE_BUTTON_TOOLTIP, entry.name,
        aerie_workspace_keys::ForNumber(number).GetShortcutText()));
    GetViewAccessibility().SetRole(ax::mojom::Role::kRadioButton);
    GetViewAccessibility().SetName(entry.name);
    GetViewAccessibility().SetCheckedState(
        selected ? ax::mojom::CheckedState::kTrue
                 : ax::mojom::CheckedState::kFalse);
    AerieSidebarFocusRing::InstallOnButton(this, /*corner_radius=*/-1);
    AerieSidebarFocusRing::Get(this)->SetColor(palette.accent);
  }

  const std::string& workspace_id() const { return id_; }
  bool selected() const { return selected_; }

  void PaintButtonContents(gfx::Canvas* canvas) override {
    const gfx::RectF bounds(GetLocalBounds());
    const gfx::PointF center = bounds.CenterPoint();
    cc::PaintFlags flags;
    flags.setAntiAlias(true);
    flags.setColor(accent_);
    canvas->DrawCircle(center, kIconSize / 2.0f, flags);
    if (selected_) {
      cc::PaintFlags ring;
      ring.setAntiAlias(true);
      ring.setStyle(cc::PaintFlags::kStroke_Style);
      ring.setStrokeWidth(kRingWidth);
      ring.setColor(accent_);
      canvas->DrawCircle(center, kIconSize / 2.0f + kRingGap + kRingWidth / 2.0f,
                         ring);
    }
    // The letter at the label size, in the on-accent text colour.
    const gfx::FontList font = gfx::FontList().DeriveWithSizeDelta(
        aerie::tokens::kTypeSizeLabel - gfx::FontList().GetFontSize());
    canvas->DrawStringRectWithFlags(initial_, font, on_accent_,
                                    GetLocalBounds(),
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  const std::string id_;
  const std::u16string initial_;
  const SkColor accent_;
  const SkColor on_accent_;
  const bool selected_;
};

BEGIN_METADATA(AerieWorkspaceSwitcher, IconButton)
END_METADATA

AerieWorkspaceSwitcher::AerieWorkspaceSwitcher(
    base::RepeatingCallback<void(const std::string&)> switch_to,
    base::RepeatingClosure create)
    : switch_to_(std::move(switch_to)) {
  layout_ = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      aerie::tokens::kSpace4));
  layout_->set_main_axis_alignment(
      views::BoxLayout::MainAxisAlignment::kCenter);
  layout_->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  icons_ = AddChildView(std::make_unique<views::View>());
  icons_layout_ = icons_->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      aerie::tokens::kSpace2));
  icons_layout_->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  icons_->GetViewAccessibility().SetRole(ax::mojom::Role::kRadioGroup);
  icons_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_WORKSPACE_SWITCHER_NAME));

  new_button_ = AddChildView(std::make_unique<views::ImageButton>(
      base::BindRepeating(
          [](base::RepeatingClosure create) { create.Run(); },
          std::move(create))));
  new_button_->SetPreferredSize(
      gfx::Size(aerie::tokens::kSizeWorkspaceNewButton,
                aerie::tokens::kSizeWorkspaceNewButton));
  new_button_->SetImageHorizontalAlignment(views::ImageButton::ALIGN_CENTER);
  new_button_->SetImageVerticalAlignment(views::ImageButton::ALIGN_MIDDLE);
  new_button_->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_AERIE_WORKSPACE_NEW));
  new_button_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_WORKSPACE_NEW));
  AerieSidebarFocusRing::InstallOnButton(new_button_, aerie::tokens::kRadiusMd);
}

AerieWorkspaceSwitcher::~AerieWorkspaceSwitcher() = default;

void AerieWorkspaceSwitcher::SetVertical(bool vertical) {
  if (vertical_ == vertical) {
    return;
  }
  vertical_ = vertical;
  const views::BoxLayout::Orientation orientation =
      vertical ? views::BoxLayout::Orientation::kVertical
               : views::BoxLayout::Orientation::kHorizontal;
  layout_->SetOrientation(orientation);
  icons_layout_->SetOrientation(orientation);
  InvalidateLayout();
  PreferredSizeChanged();
}

void AerieWorkspaceSwitcher::Update(
    const std::vector<Entry>& entries,
    const std::string& active_id,
    bool show_icons,
    bool can_create,
    const aerie_sidebar::SidebarPalette& palette) {
  active_id_ = active_id;
  icons_->RemoveAllChildViews();
  int number = 1;
  for (const Entry& entry : entries) {
    icons_->AddChildView(std::make_unique<IconButton>(
        base::BindRepeating(
            [](AerieWorkspaceSwitcher* self, const std::string& id) {
              self->switch_to_.Run(id);
            },
            base::Unretained(this), entry.id),
        entry, number++, entry.id == active_id, palette));
  }
  // The single-Workspace rule (docs/sidebar-design.md, "Switcher").
  icons_->SetVisible(show_icons);
  new_button_->SetEnabled(can_create);
  new_button_->SetTooltipText(
      can_create ? l10n_util::GetStringUTF16(IDS_AERIE_WORKSPACE_NEW)
                 : l10n_util::GetStringFUTF16(
                       IDS_AERIE_WORKSPACE_NEW_FULL,
                       base::NumberToString16(aerie_tab_model::kMaxWorkspaces)));
  new_button_->SetImageModel(
      views::Button::STATE_NORMAL,
      ui::ImageModel::FromVectorIcon(kAddIcon, palette.text_muted,
                                     aerie::tokens::kSizeIcon));
  new_button_->SetImageModel(
      views::Button::STATE_DISABLED,
      ui::ImageModel::FromVectorIcon(
          kAddIcon,
          SkColorSetA(palette.text_muted,
                      base::ClampRound<SkAlpha>(
                          aerie::tokens::kMotionOpacityDisabled * 255)),
          aerie::tokens::kSizeIcon));
  AerieSidebarFocusRing::Get(new_button_)->SetColor(palette.accent);
  InvalidateLayout();
  SchedulePaint();
}

std::vector<views::Button*> AerieWorkspaceSwitcher::icon_buttons() const {
  std::vector<views::Button*> buttons;
  for (views::View* child : icons_->children()) {
    buttons.push_back(static_cast<views::Button*>(child));
  }
  return buttons;
}

bool AerieWorkspaceSwitcher::OnKeyPressed(const ui::KeyEvent& event) {
  // Left and Right move the focus between the icons of the row, Up and Down
  // between those of the rail's column; they do not wrap.
  const ui::KeyboardCode next = vertical_ ? ui::VKEY_DOWN : ui::VKEY_RIGHT;
  const ui::KeyboardCode previous = vertical_ ? ui::VKEY_UP : ui::VKEY_LEFT;
  const std::vector<views::Button*> buttons = icon_buttons();
  for (size_t i = 0; i < buttons.size(); ++i) {
    if (!buttons[i]->HasFocus()) {
      continue;
    }
    if (event.key_code() == next && i + 1 < buttons.size()) {
      buttons[i + 1]->RequestFocus();
      return true;
    }
    if (event.key_code() == previous && i > 0) {
      buttons[i - 1]->RequestFocus();
      return true;
    }
  }
  return views::View::OnKeyPressed(event);
}

BEGIN_METADATA(AerieWorkspaceSwitcher)
END_METADATA
