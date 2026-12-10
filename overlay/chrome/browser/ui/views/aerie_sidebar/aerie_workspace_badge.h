// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_BADGE_H_
#define CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_BADGE_H_

#include <string>

#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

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
  // What a badge shows, from the Workspace record drawn in its own look.
  struct Data {
    std::string workspace_id;
    std::u16string name;
    SkColor accent = 0;
    SkColor on_accent = 0;
  };

  explicit AerieWorkspaceBadge(const Data& data);
  AerieWorkspaceBadge(const AerieWorkspaceBadge&) = delete;
  AerieWorkspaceBadge& operator=(const AerieWorkspaceBadge&) = delete;
  ~AerieWorkspaceBadge() override;

  // The letter a Workspace icon carries: the first one of `name`, upper case.
  static std::u16string InitialOf(const std::u16string& name);

  const Data& data() const { return data_; }

  // views::View:
  gfx::Size CalculatePreferredSize(
      const views::SizeBounds& available_size) const override;
  void OnPaint(gfx::Canvas* canvas) override;

 private:
  const Data data_;
  const std::u16string initial_;
};

#endif  // CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_BADGE_H_
