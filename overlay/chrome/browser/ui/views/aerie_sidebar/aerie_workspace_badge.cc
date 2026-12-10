// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/aerie_sidebar/aerie_workspace_badge.h"

#include <algorithm>

#include "base/i18n/case_conversion.h"
#include "cc/paint/paint_flags.h"
#include "chrome/grit/generated_resources.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "ui/accessibility/ax_enums.mojom.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/font_list.h"
#include "ui/gfx/geometry/rect_f.h"
#include "ui/views/accessibility/view_accessibility.h"

AerieWorkspaceBadge::AerieWorkspaceBadge(const AerieWorkspaceIcon& data)
    : data_(data), initial_(InitialOf(data.name)) {
  const std::u16string label =
      l10n_util::GetStringFUTF16(IDS_AERIE_WORKSPACE_BADGE_NAME, data_.name);
  SetTooltipText(label);
  GetViewAccessibility().SetRole(ax::mojom::Role::kImage);
  GetViewAccessibility().SetName(label);
}

AerieWorkspaceBadge::~AerieWorkspaceBadge() = default;

// static
std::u16string AerieWorkspaceBadge::InitialOf(const std::u16string& name) {
  if (name.empty()) {
    return std::u16string();
  }
  return base::i18n::ToUpper(name.substr(0, 1));
}

gfx::Size AerieWorkspaceBadge::CalculatePreferredSize(
    const views::SizeBounds&) const {
  return gfx::Size(aerie::tokens::kSizeIcon, aerie::tokens::kSizeIcon);
}

// static
void AerieWorkspaceBadge::PaintDisc(gfx::Canvas* canvas,
                                    const gfx::Rect& bounds,
                                    float radius,
                                    const std::u16string& initial,
                                    const AerieWorkspaceIcon& icon,
                                    int letter_size) {
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(icon.accent);
  canvas->DrawCircle(gfx::RectF(bounds).CenterPoint(), radius, flags);
  const gfx::FontList font = gfx::FontList().DeriveWithSizeDelta(
      letter_size - gfx::FontList().GetFontSize());
  canvas->DrawStringRectWithFlags(initial, font, icon.on_accent, bounds,
                                  gfx::Canvas::TEXT_ALIGN_CENTER);
}

void AerieWorkspaceBadge::OnPaint(gfx::Canvas* canvas) {
  const gfx::Rect bounds = GetLocalBounds();
  // The letter at the caption size: the badge is the icon size, smaller than
  // the switcher's disc, whose letter is at the label size.
  PaintDisc(canvas, bounds, std::min(bounds.width(), bounds.height()) / 2.0f,
            initial_, data_, aerie::tokens::kTypeSizeCaption);
}

BEGIN_METADATA(AerieWorkspaceBadge)
END_METADATA
