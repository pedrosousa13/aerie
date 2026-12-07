// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/aerie_sidebar/aerie_workspace_switcher.h"

#include <utility>

#include "base/i18n/case_conversion.h"
#include "base/strings/utf_string_conversions.h"
#include "cc/paint/paint_flags.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_focus_ring.h"
#include "chrome/grit/generated_resources.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/events/event_constants.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/color_utils.h"
#include "ui/gfx/font_list.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/layout/box_layout.h"

namespace {

// The icon is one rail tile, the size the collapsed rail uses for its icons.
constexpr int kIconSize = aerie::tokens::kSizeRailTile - 10;
constexpr int kRingWidth = 2;

std::u16string Initial(const std::u16string& name) {
  if (name.empty()) {
    return std::u16string();
  }
  return base::i18n::ToUpper(name.substr(0, 1));
}

}  // namespace

// One Workspace: a disc in its accent with the first letter of its name, and a
// ring around it when it is the selected one. A radio of the group.
class AerieWorkspaceSwitcher::IconButton : public views::Button {
  METADATA_HEADER(IconButton, views::Button)

 public:
  IconButton(PressedCallback callback,
             const AerieWorkspaceSwitcher::Entry& entry,
             bool selected,
             const aerie_sidebar::SidebarPalette& palette)
      : views::Button(std::move(callback)),
        id_(entry.id),
        initial_(Initial(entry.name)),
        accent_(entry.accent),
        selected_(selected) {
    SetPreferredSize(gfx::Size(kIconSize + 2 * (kRingWidth + 2),
                               kIconSize + 2 * (kRingWidth + 2)));
    SetTooltipText(entry.name);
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
      canvas->DrawCircle(center, kIconSize / 2.0f + 1.5f + kRingWidth / 2.0f,
                         ring);
    }
    // The letter in the colour that reads best on the accent.
    const SkColor letter = color_utils::GetColorWithMaxContrast(accent_);
    canvas->DrawStringRectWithFlags(initial_, gfx::FontList(), letter,
                                    GetLocalBounds(),
                                    gfx::Canvas::TEXT_ALIGN_CENTER);
  }

 private:
  const std::string id_;
  const std::u16string initial_;
  const SkColor accent_;
  const bool selected_;
};

BEGIN_METADATA(AerieWorkspaceSwitcher, IconButton)
END_METADATA

AerieWorkspaceSwitcher::AerieWorkspaceSwitcher(
    base::RepeatingCallback<void(const std::string&)> switch_to,
    base::RepeatingClosure create)
    : switch_to_(std::move(switch_to)) {
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      aerie::tokens::kSpace4));
  layout->set_main_axis_alignment(views::BoxLayout::MainAxisAlignment::kCenter);
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);

  icons_ = AddChildView(std::make_unique<views::View>());
  icons_->SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
      aerie::tokens::kSpace2));
  icons_->GetViewAccessibility().SetRole(ax::mojom::Role::kRadioGroup);
  icons_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_WORKSPACE_SWITCHER_NAME));

  new_button_ = AddChildView(std::make_unique<views::ImageButton>(
      base::BindRepeating(
          [](base::RepeatingClosure create) { create.Run(); },
          std::move(create))));
  new_button_->SetPreferredSize(
      gfx::Size(aerie::tokens::kSizeRailTile - 6,
                aerie::tokens::kSizeRailTile - 6));
  new_button_->SetImageHorizontalAlignment(views::ImageButton::ALIGN_CENTER);
  new_button_->SetImageVerticalAlignment(views::ImageButton::ALIGN_MIDDLE);
  new_button_->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_AERIE_WORKSPACE_NEW));
  new_button_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_WORKSPACE_NEW));
  AerieSidebarFocusRing::InstallOnButton(new_button_, aerie::tokens::kRadiusMd);
}

AerieWorkspaceSwitcher::~AerieWorkspaceSwitcher() = default;

void AerieWorkspaceSwitcher::Update(
    const std::vector<Entry>& entries,
    const std::string& active_id,
    bool show_icons,
    bool can_create,
    const aerie_sidebar::SidebarPalette& palette) {
  active_id_ = active_id;
  icons_->RemoveAllChildViews();
  for (const Entry& entry : entries) {
    icons_->AddChildView(std::make_unique<IconButton>(
        base::BindRepeating(
            [](AerieWorkspaceSwitcher* self, const std::string& id) {
              self->switch_to_.Run(id);
            },
            base::Unretained(this), entry.id),
        entry, entry.id == active_id, palette));
  }
  // Each icon names its shortcut in its tooltip: Ctrl+Shift+1 to 9 by order,
  // in the accelerator's own text, so the key names come from a grd.
  int index = 0;
  for (views::View* child : icons_->children()) {
    auto* button = static_cast<IconButton*>(child);
    const ui::Accelerator shortcut(
        static_cast<ui::KeyboardCode>(ui::VKEY_1 + index++),
        ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN);
    button->SetTooltipText(l10n_util::GetStringFUTF16(
        IDS_AERIE_WORKSPACE_BUTTON_TOOLTIP, button->GetTooltipText(),
        shortcut.GetShortcutText()));
  }
  // The single-Workspace rule (docs/sidebar-design.md, "Switcher").
  icons_->SetVisible(show_icons);
  new_button_->SetEnabled(can_create);
  new_button_->SetTooltipText(l10n_util::GetStringUTF16(
      can_create ? IDS_AERIE_WORKSPACE_NEW : IDS_AERIE_WORKSPACE_NEW_FULL));
  new_button_->SetImageModel(
      views::Button::STATE_NORMAL,
      ui::ImageModel::FromVectorIcon(kAddIcon, palette.text_muted,
                                     aerie::tokens::kSizeIcon));
  new_button_->SetImageModel(
      views::Button::STATE_DISABLED,
      ui::ImageModel::FromVectorIcon(
          kAddIcon, SkColorSetA(palette.text_muted, 0x60),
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
  // Left and Right move the focus between the icons; they do not wrap.
  const std::vector<views::Button*> buttons = icon_buttons();
  for (size_t i = 0; i < buttons.size(); ++i) {
    if (!buttons[i]->HasFocus()) {
      continue;
    }
    if (event.key_code() == ui::VKEY_RIGHT && i + 1 < buttons.size()) {
      buttons[i + 1]->RequestFocus();
      return true;
    }
    if (event.key_code() == ui::VKEY_LEFT && i > 0) {
      buttons[i - 1]->RequestFocus();
      return true;
    }
  }
  return views::View::OnKeyPressed(event);
}

BEGIN_METADATA(AerieWorkspaceSwitcher)
END_METADATA
