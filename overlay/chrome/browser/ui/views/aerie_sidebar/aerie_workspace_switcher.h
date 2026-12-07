// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_SWITCHER_H_
#define CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_SWITCHER_H_

#include <optional>
#include <string>
#include <vector>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "components/aerie_sidebar/aerie_sidebar_palette.h"
#include "third_party/skia/include/core/SkColor.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/views/view.h"

namespace aerie_sidebar {
class WorkspaceSwitcherModel;
}  // namespace aerie_sidebar

namespace ui {
class Accelerator;
}  // namespace ui

namespace views {
class BoxLayout;
class Button;
class ImageButton;
}  // namespace views

// The Workspace shortcuts (docs/sidebar-design.md, "Shortcuts"; the Linux and
// Windows map, macOS waits for #132): Ctrl+Shift+1 to 9 go to the Workspace at
// that number, Ctrl+Shift+[ and ] to the one before and after. The one map
// that the window registers, the sidebar answers and the icon tooltips name.
namespace aerie_workspace_keys {

// Ctrl+Shift+`number`, for the Workspace at `number` (1 is the first, up to
// aerie_tab_model::kMaxWorkspaces).
ui::Accelerator ForNumber(int number);
// Every Workspace shortcut: the numbers in order, then [ and ].
std::vector<ui::Accelerator> All();
// The Workspace `accelerator` goes to from the active one of `switcher`, or
// nullopt when it goes nowhere (no such Workspace, the end of the list, the
// active one, or not a Workspace shortcut).
std::optional<std::string> Target(
    const ui::Accelerator& accelerator,
    const aerie_sidebar::WorkspaceSwitcherModel& switcher);

}  // namespace aerie_workspace_keys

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
    // The letter on that fill (SidebarPalette::on_accent).
    SkColor on_accent = 0;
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

  // In the collapsed rail the switcher is a column: one icon per row, then
  // "New workspace" (docs/sidebar-design.md, "Densities"). Otherwise a row.
  void SetVertical(bool vertical);
  bool vertical() const { return vertical_; }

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
  raw_ptr<views::BoxLayout> layout_ = nullptr;
  raw_ptr<views::View> icons_ = nullptr;
  raw_ptr<views::BoxLayout> icons_layout_ = nullptr;
  bool vertical_ = false;
  raw_ptr<views::ImageButton> new_button_ = nullptr;
  std::string active_id_;
};

#endif  // CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_WORKSPACE_SWITCHER_H_
