// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_BADGE_H_
#define CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_BADGE_H_

#include <string>

#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

namespace gfx {
class Canvas;
class Rect;
}  // namespace gfx

// One Workspace as its icon shows it: the switcher's icons and the Workspace
// badge both draw from it. The colours are the Workspace record drawn in its
// own look.
struct AerieWorkspaceIcon {
  std::string id;
  std::u16string name;
  // The Workspace accent: the fill of the disc (and the switcher's ring).
  SkColor accent = 0;
  // The letter on that fill (SidebarPalette::on_accent).
  SkColor on_accent = 0;
};

// The Workspace badge (issue #351, maintainer 2026-12-02): the Workspace's icon
// and colour, small, on a row of a list that holds tabs of more than one
// Workspace. Only the Recent tabs cards (#269) and the Archive panel (#183)
// carry it; the sidebar's own lists never do (they show one Workspace). It is
// the switcher's icon at the icon size: a disc in the Workspace accent with the
// first letter of the name in the on-accent colour. The tooltip and the
// accessible name say which Workspace it is.
class AerieWorkspaceBadge : public views::View {
  METADATA_HEADER(AerieWorkspaceBadge, views::View)

 public:
  explicit AerieWorkspaceBadge(const AerieWorkspaceIcon& data);
  AerieWorkspaceBadge(const AerieWorkspaceBadge&) = delete;
  AerieWorkspaceBadge& operator=(const AerieWorkspaceBadge&) = delete;
  ~AerieWorkspaceBadge() override;

  // The letter a Workspace icon carries: the first one of `name`, upper case.
  static std::u16string InitialOf(const std::u16string& name);

  // Draws a Workspace icon: a disc of `radius` in `icon`'s accent, centred in
  // `bounds`, with `initial` on it in the on-accent colour at `letter_size`.
  // The switcher's icons and the badge share it.
  static void PaintDisc(gfx::Canvas* canvas,
                        const gfx::Rect& bounds,
                        float radius,
                        const std::u16string& initial,
                        const AerieWorkspaceIcon& icon,
                        int letter_size);

  const AerieWorkspaceIcon& data() const { return data_; }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void OnPaint(gfx::Canvas* canvas) override;

 private:
  const AerieWorkspaceIcon data_;
  const std::u16string initial_;
};

#endif  // CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_BADGE_H_
