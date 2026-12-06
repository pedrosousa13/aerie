// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_SWITCHER_H_
#define CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_SWITCHER_H_

#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "components/aerie_sidebar/aerie_sidebar_palette.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

namespace views {
class Button;
class ImageButton;
}  // namespace views

// The Workspace switcher at the bottom of the sidebar (issue #349,
// docs/sidebar-design.md, "Switcher"): a radio group with one icon per
// Workspace, a ring in the Workspace accent on the selected one, and "New
// workspace" after the icons. With one Workspace the icons are hidden and only
// "New workspace" shows; at the cap "New workspace" is turned off. The view
// draws what it is given and calls back; the sidebar decides
// (aerie_sidebar::WorkspaceSwitcherModel).
class AerieWorkspaceSwitcher : public views::View {
  METADATA_HEADER(AerieWorkspaceSwitcher, views::View)

 public:
  struct Entry {
    std::string id;
    std::u16string name;
    // The Workspace accent: the fill of the icon and its ring.
    SkColor accent = 0;
  };

  AerieWorkspaceSwitcher(
      base::RepeatingCallback<void(const std::string&)> switch_to,
      base::RepeatingClosure create);
  AerieWorkspaceSwitcher(const AerieWorkspaceSwitcher&) = delete;
  AerieWorkspaceSwitcher& operator=(const AerieWorkspaceSwitcher&) = delete;
  ~AerieWorkspaceSwitcher() override;

  // Rebuilds the icons. `show_icons` is the single-Workspace rule;
  // `can_create` is false at the cap.
  void Update(const std::vector<Entry>& entries,
              const std::string& active_id,
              bool show_icons,
              bool can_create,
              const aerie_sidebar::SidebarPalette& palette);

  // For tests and the screenshot driver.
  std::vector<views::Button*> icon_buttons() const;
  views::ImageButton* new_button() const { return new_button_; }
  views::View* icons() const { return icons_; }
  const std::string& active_id() const { return active_id_; }

  // views::View:
  bool OnKeyPressed(const ui::KeyEvent& event) override;

 private:
  class IconButton;

  base::RepeatingCallback<void(const std::string&)> switch_to_;
  raw_ptr<views::View> icons_ = nullptr;
  raw_ptr<views::ImageButton> new_button_ = nullptr;
  std::string active_id_;
};

#endif  // CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_SWITCHER_H_
