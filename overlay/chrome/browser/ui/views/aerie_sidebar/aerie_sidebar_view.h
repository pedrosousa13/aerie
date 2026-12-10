// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_SIDEBAR_VIEW_H_
#define CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_SIDEBAR_VIEW_H_

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "base/callback_list.h"
#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "chrome/browser/ui/tabs/tab_strip_model_observer.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_archive_controller.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_workspace_badge.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_context_menu.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_folder_controller.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_regions.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_row_entry.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_selection_keys.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_toolbar_parts.h"
#include "components/aerie_design_tokens/aerie_motion.h"
#include "components/aerie_sidebar/aerie_sidebar_density.h"
#include "components/aerie_sidebar/aerie_sidebar_drag.h"
#include "components/aerie_sidebar/aerie_sidebar_move.h"
#include "components/aerie_sidebar/aerie_sidebar_peek.h"
#include "components/aerie_sidebar/aerie_sidebar_hover_card.h"
#include "components/aerie_sidebar/aerie_sidebar_palette.h"
#include "components/aerie_sidebar/aerie_sidebar_selection.h"
#include "components/aerie_sidebar/aerie_sidebar_today_list.h"
#include "components/aerie_tab_model/auto_file_controller.h"
#include "components/aerie_tab_model/folder_tree.h"
#include "components/aerie_tab_model/smart_folder.h"
#include "components/aerie_tab_model/tab_model_observer.h"
#include "components/aerie_tab_model/title_resolver.h"
#include "components/aerie_tab_model/title_settings.h"
#include "components/prefs/pref_change_registrar.h"
#include "ui/base/metadata/metadata_header_macros.h"
#include "ui/base/mojom/menu_source_type.mojom-forward.h"
#include "ui/gfx/geometry/point.h"
#include "ui/views/context_menu_controller.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"
#include "ui/views/view_tracker.h"

namespace ui {
class Accelerator;
}

class BrowserWindowInterface;
class AerieSidebarRowView;
class AerieSidebarTileView;
class AerieSidebarTopRow;
class AerieSidebarContextMenu;
class AerieSidebarRenamePopover;
class AerieSidebarFolderGroup;
class AerieSidebarFolderRowView;
class AerieSidebarDragController;
class AerieSidebarDragHost;
class AerieSidebarPeekDriver;
class AerieSidebarPeekSurface;
class AerieSidebarMediaCard;
class AerieSidebarAudioWatcher;
class AerieSidebarMediaController;
class AerieSidebarHoverCard;
class AerieSidebarRecentTabs;
class AerieWorkspaceSwitcher;

namespace aerie_sidebar {
class WorkspaceSwitcherModel;
}  // namespace aerie_sidebar

namespace aerie_tab_model {
class PinnedTabsController;
class TabModel;
class TabModelService;
}  // namespace aerie_tab_model

namespace ui {
class Layer;
}  // namespace ui

class AerieSidebarFolderSheet;

namespace views {
class BoxLayout;
class BoxLayoutView;
class ImageButton;
class Label;
class LabelButton;
class ScrollView;
}  // namespace views

namespace tabs {
class TabInterface;
}  // namespace tabs

// The contents of Aerie's sidebar (issues #177, #215 and #180), top to bottom:
// the top row (window controls, the sidebar toggle, Back, Forward, Reload), the
// address pill (the real location bar), the Favorites grid (one tile per
// Favorite, in `size-favorites-columns` columns), the Pinned list (one row per
// pinned tab, with the "Back to pinned page" button), a New Tab row, the Today
// list, one row per unpinned tab of this window, and the bottom bar (a
// placeholder; the toolbar's remaining buttons live there for now). The lists
// are kept from the Tab Model (aerie_sidebar::TodayList, one per section).
// A short message (the toast) shows above the bottom bar for a moment, for the
// 13th Favorite. It is a child of VerticalTabStripRegionView,
// which keeps owning the frame of the column: its slot in the window layout,
// its background, its resize area and its width. docs/sidebar-design.md,
// "Native sidebar view", has the reasons.
//
// The view reads tabs from the window's TabStripModel and asks it to select or
// close them; it does not move tabs.
class AerieSidebarView : public views::View,
                         public views::ViewObserver,
                         public TabStripModelObserver,
                         public aerie_tab_model::TabModelObserver,
                         public aerie_tab_model::AutoFileController::Observer,
                         public aerie_sidebar::TodayList::Delegate,
                         public views::ContextMenuController,
                         private AerieSidebarFolderController::Host,
                         private AerieSidebarArchiveController::ViewHost {
  METADATA_HEADER(AerieSidebarView, views::View)

 public:
  // `new_tab` opens a new tab in the window.
  AerieSidebarView(BrowserWindowInterface* browser,
                   base::RepeatingClosure new_tab);
  AerieSidebarView(const AerieSidebarView&) = delete;
  AerieSidebarView& operator=(const AerieSidebarView&) = delete;
  ~AerieSidebarView() override;

  // The rows, top to bottom, for tests and the screenshot driver.
  size_t row_count() const { return rows_.size(); }

  // Takes the toolbar's parts in (see AerieSidebarToolbarParts). Call once,
  // after the toolbar has made its buttons.
  void AdoptToolbar(const AerieSidebarToolbarParts& parts);
  bool has_toolbar_parts() const { return !!adopted_toolbar_; }

  // `leading_inset` is the room the platform's own window controls take at
  // the leading edge of the window; `draw_window_controls` asks the top row to
  // draw its own (the frame draws them on the far side of the window).
  void SetWindowControls(int leading_inset, bool draw_window_controls);

  // True when `point` (in this view's coordinates) is the empty part of the top
  // row, which the window manager treats as the title bar.
  bool IsPositionInWindowCaption(const gfx::Point& point) const;

  // The regions, for tests and for the layout that follows.
  AerieSidebarTopRow* top_row() const { return top_row_; }
  views::View* address_pill() const { return pill_; }
  views::View* bottom_bar() const { return bottom_bar_; }
  AerieSidebarArchiveButton* archive_button() const { return archive_button_; }
  // Where a restored row lands: the first Today row or, with none, one row of
  // the current density at the top of the list.
  gfx::Rect TodayTopSlotForTesting() const;
  AerieSidebarArchiveController* archive() const { return archive_.get(); }

  // F6 (issue #215): the regions of the sidebar that hold keyboard focus, in
  // focus order: the top row, the address pill, the Today tree and, last, what
  // is left of the toolbar in the bottom bar. BrowserView::GetAccessiblePanes
  // puts them where it used to put the toolbar and the tab strip, so the page
  // follows them.
  void GetAccessiblePanes(std::vector<views::View*>* panes);

  // True while a row or tile is being dragged (issue #182). The controller is
  // made on the first drag; null before.
  bool dragging() const;
  AerieSidebarDragController* drag_controller() const {
    return drag_controller_.get();
  }
  // What the last keyboard move or refusal said to a screen reader, for tests.
  const std::u16string& last_announcement_for_testing() const {
    return last_announcement_;
  }
  // The same as the keys Alt+Arrow on the row `id`, for tests.
  void MoveKeyForTesting(const std::string& id,
                         aerie_sidebar::MoveKey key,
                         aerie_tab_model::Section section) {
    OnMoveKey(section, id, key);
  }

  // The Pinned list and the Favorites grid (issue #180), for tests.
  size_t pinned_row_count() const { return pinned_rows_.size(); }
  AerieSidebarRowView* pinned_row_at(size_t index) const;
  std::string pinned_tab_id_at(size_t index) const;
  AerieSidebarTodayTree* pinned_tree() const { return pinned_list_; }
  AerieSidebarRowView* pinned_tab_stop_row() const;
  size_t favorite_tile_count() const { return tiles_.size(); }
  AerieSidebarTileView* tile_at(size_t index) const;
  std::string favorite_tab_id_at(size_t index) const;
  AerieSidebarFavoritesGrid* favorites_grid() const { return favorites_grid_; }
  // The hairlines between the sections, for tests.
  AerieSidebarSectionDivider* favorites_divider() const {
    return favorites_divider_;
  }
  AerieSidebarSectionDivider* pinned_divider() const { return pinned_divider_; }
  AerieSidebarTileView* tile_stop() const;
  // The short message above the bottom bar, and whether it shows now.
  views::Label* toast() const { return toast_; }
  // The toast of a tab that a folder rule filed (issue #139): the card that
  // holds the message and the Undo and "Don't file this site" buttons.
  views::View* toast_card() const { return toast_card_; }
  // The media card above the bottom bar (issue #263), and what feeds it.
  AerieSidebarMediaCard* media_card() const { return media_card_; }
  AerieSidebarMediaController* media() const { return media_.get(); }
  // Ctrl+Tab and the recent tabs overlay (issue #269).
  AerieSidebarRecentTabs* recent_tabs() const { return recent_tabs_.get(); }
  // The card that previews a tab when its row is hovered or focused (issue
  // #270).
  AerieSidebarHoverCard* hover_card() const { return hover_card_.get(); }
  // The title that the sidebar shows for `tab` (a name the user gave it, or the
  // tidied page title), for the cards of the recent tabs overlay.
  std::u16string ShownTitleOfTab(tabs::TabInterface* tab) const;
  views::LabelButton* toast_undo_button() const { return toast_undo_; }
  views::LabelButton* toast_dont_file_button() const { return toast_dont_file_; }
  // The folder editor (issue #139): null when it is not open.
  AerieSidebarFolderSheet* folder_sheet() const { return folder_sheet_.get(); }
  void OpenFolderSheet(const std::string& folder_id);
  void FolderContextCommandForTesting(
      const std::string& folder_id,
      AerieSidebarContextMenu::Command command) {
    OnFolderContextCommand(folder_id, command);
  }
  void ContextCommandForTesting(const std::string& tab_id,
                                AerieSidebarContextMenu::Command command) {
    OnContextCommand(tab_id, command);
  }
  // aerie_tab_model::AutoFileController::Observer:
  void OnTabFiled(const aerie_tab_model::AutoFileController::Filed& filed) override;
  void OnAutoFileControllerDestroyed() override;
  bool toast_visible() const;
  // The Clear button at the end of the Today heading (issue #266), and the
  // tabs that the last Clear archived and Undo would bring back, in Today order.
  views::LabelButton* clear_button() const { return clear_button_; }
  std::vector<std::string> cleared_ids_for_testing() const;
  const std::u16string& last_toast_announcement_for_testing() const {
    return last_toast_announcement_;
  }
  // The menu of the Clear button, opened from the keyboard or by right-click.
  void ShowClearMenuForTesting(const gfx::Point& screen_point);
  // Starts the fade out at once instead of waiting for the hold.
  void HideToastForTesting() { HideToast(); }
  void ShowToastForTesting(const std::u16string& text) { ShowToast(text); }
  ui::Layer* toast_layer() const;

  // The rows, in order, for tests: the live ones, then the ones that are
  // closing.
  AerieSidebarRowView* row_at(size_t index) const;
  // The Tab Model record id of the row at `index`, for tests.
  std::string tab_id_at(size_t index) const;
  // Rows that have left the Today list and are still collapsing.
  size_t closing_row_count() const { return closing_rows_.size(); }
  AerieSidebarRowView* closing_row_at(size_t index) const;
  // The row that holds the roving tab stop, or null when the list is empty.
  AerieSidebarRowView* tab_stop_row() const;
  AerieSidebarTodayTree* today_tree() const { return list_; }
  views::ScrollView* pinned_scroll() const { return pinned_scroll_; }
  views::ScrollView* today_scroll() const { return scroll_; }

  // Density, side and auto-hide (issue #184).
  aerie_sidebar::Density density() const { return density_; }
  const aerie_sidebar::DensitySizes& density_sizes() const { return sizes_; }
  // True when the sidebar sits on the right of the window (the pref).
  bool side_on_right() const;
  // The width of the column while it is on screen: the rail's fixed width, or
  // the width the user chose.
  int column_width() const;
  const PrefService* profile_prefs() const;
  // The square Guard button that stands in for the address pill in the rail.
  views::ImageButton* guard_button() const { return guard_button_; }
  views::View* today_header_for_testing() const { return today_header_; }
  views::View* new_tab_row_for_testing() const;
  // The card under the floating sidebar, or null before the first peek.
  const views::View* peek_surface_for_testing() const {
    return surface_tracker_.view();
  }
  void CloseContextMenuForTesting() {
    if (context_menu_) {
      context_menu_->Close();
    }
  }
  // Applies the density pref to every row, tile and region once. No animation.
  void ApplyDensity();
  // The auto-hide peek of this window. Made with the view; inactive unless the
  // sidebar is auto-hidden and undocked.
  AerieSidebarPeekDriver* peek_driver() const { return peek_.get(); }
  // Busy sources of the peek (issue #184). Each source holds a ScopedBusy of its
  // own while it is open (`menu_hold_` and the others below), so that none can
  // forget to release it.
  bool any_row_renaming() const;
  bool omnibox_has_focus() const;
  // A resize drag of the edge runs (called by the region view).
  void SetResizing(bool resizing);
  // F6 on an auto-hidden sidebar opens it. Called by the window's pane
  // rotation just before it lists the panes (never by the listing itself).
  void PeekForPaneFocus();
  // For tests: the menus, the drag and the Guard panel that a click would open.
  void ShowRowContextMenuForTesting(const std::string& tab_id);
  bool BeginDragForTesting(const std::string& tab_id);
  void EndDragForTesting();
  // A hold on the peek for `source`; empty when there is no peek.
  aerie_sidebar::ScopedBusy HoldPeek(aerie_sidebar::PeekBusy source);
  // The toast that Ctrl+Alt+S shows.
  void ShowPeekToast(bool kept_open);
  // Ctrl+Alt+S (views::View registers it with the focus manager).
  void AddedToWidget() override;
  void RemovedFromWidget() override;
  void OnBoundsChanged(const gfx::Rect& previous_bounds) override;
  // views::ViewObserver: the region's kFloatingWidth turns the opaque card on
  // and off, for a peek and for a hide that slides (issue #237).
  void OnViewPropertyChanged(views::View* observed_view,
                             const void* key,
                             int64_t old_value) override;
  void OnViewIsDeleting(views::View* observed_view) override;

  // The colours the sidebar draws with now: the theme, the colour mode of the
  // window and the Workspace colour (issue #215, item 7). They follow a change
  // of either at once.
  const aerie_sidebar::SidebarPalette& palette() const { return palette_; }

  // aerie_sidebar::TodayList::Delegate:
  void OnRowInserted(int index, const std::string& tab_id) override;
  void OnRowRemoved(int index, const std::string& tab_id) override;
  void OnRowsReset() override;

  // aerie_tab_model::TabModelObserver:
  void OnWorkspaceChanged(const aerie_tab_model::Workspace& workspace) override;
  void OnWorkspaceAdded(const aerie_tab_model::Workspace& workspace) override;
  void OnWorkspaceRemoved(const aerie_tab_model::Workspace& workspace) override;
  void OnWorkspacesReordered() override;
  void OnActiveWorkspaceChanged(aerie_tab_model::WindowId window,
                                const std::string& workspace_id) override;
  void OnModelLoaded() override;

  // Workspaces (issue #349). The Workspace this window shows: its lists, its
  // colour, the one a new tab opens in.
  std::string ActiveWorkspaceId() const;
  // The Tab Model service when this window has Workspaces, else null: an
  // Incognito window has none (ADR 0006, constraint 9), though its profile has
  // a Tab Model. TabModelService::ForWorkspaceWindow decides; every Workspace
  // feature of the sidebar (the switcher, its keys, tab cycling) asks here.
  aerie_tab_model::TabModelService* WorkspaceService() const;
  // Whether `tab` belongs to the Workspace the window shows. Every tab does in
  // a window with no Workspaces. Ctrl+Tab and the recent tabs cards stay
  // among these tabs.
  bool IsTabInActiveWorkspace(tabs::TabInterface* tab) const;
  // Ctrl+Tab, Ctrl+Shift+Tab, Ctrl+PageDown and Ctrl+PageUp go along the tab
  // order, as Chromium's commands do, but only among the tabs of the shown
  // Workspace (maintainer, 2026-12-09): they never select a tab of another
  // Workspace and never switch. False, so Chromium's command runs, when every
  // tab of the window is in the shown Workspace.
  bool OnTabCycleKey(const ui::Accelerator& accelerator);
  // Switches the window to Workspace `id`, as a click on its icon does.
  void SwitchToWorkspace(const std::string& id);
  // The Workspace badge (issue #351) of Workspace `workspace_id`, drawn in that
  // Workspace's own look as its switcher icon is; of the Workspace of `tab`.
  // Empty in a window with no Workspaces, with one Workspace (nothing mixes
  // then) and for an unknown Workspace.
  std::optional<AerieWorkspaceIcon> WorkspaceBadgeFor(
      const std::string& workspace_id) const override;
  std::optional<AerieWorkspaceIcon> WorkspaceBadgeOfTab(
      tabs::TabInterface* tab) const;
  // "Move to workspace" (issue #351): each tab of `tab_ids` (Today records of
  // the shown Workspace) becomes a new tab at the end of Today of Workspace
  // `workspace_id`, made in its partition, and the old tab closes
  // (TabModelService::MoveTabsToWorkspace). The window stays where it is.
  void MoveTabsToWorkspace(const std::vector<std::string>& tab_ids,
                           const std::string& workspace_id);
  // "New workspace": a Workspace with the defaults ("Workspace N", the next
  // preset), and the window switches to it. Refused at the cap.
  void CreateWorkspace();
  AerieWorkspaceSwitcher* workspace_switcher() const {
    return workspace_switcher_;
  }
  // The tab-list pane that slides (Favorites to Today), and the copy of the
  // outgoing one while a switch runs. For tests.
  views::View* workspace_pane() const { return pane_; }
  ui::Layer* outgoing_pane_layer_for_testing() const {
    return outgoing_pane_.get();
  }
  bool pane_slide_running() const { return outgoing_pane_ != nullptr; }
  // Ends a running slide at once.
  void EndPaneSlideForTesting() { EndPaneSlide(); }
  // Selecting several rows (issue #265). The selected record ids in display
  // order; the model itself for the tests.
  const aerie_sidebar::SelectionModel& selection() const { return selection_; }
  std::vector<std::string> selected_ids() const {
    return selection_.Selected();
  }
  // The same as a Shift+click on the row, for the screen reader's "Select range
  // to here" and for the tests; and Esc.
  void SelectRangeTo(const std::string& id);
  void ClearSelection();
  // The batch menu's commands, run without the menu. The menu keeps the ids it
  // was built for: `SnapshotSelectionForTesting` is that moment, and a command
  // run without one takes the selection as it is.
  void SnapshotSelectionForTesting() { batch_menu_ids_ = selection_.Selected(); }
  void SelectionCommandForTesting(AerieSidebarContextMenu::Command command) {
    if (batch_menu_ids_.empty()) {
      SnapshotSelectionForTesting();
    }
    OnSelectionCommand(command);
    batch_menu_ids_.clear();
  }
  // True after the first Delete on a selection, until the second one or any
  // change of the selection.
  bool close_selection_armed() const { return close_selection_armed_; }
  void OnTabAdded(const aerie_tab_model::TabRecord& tab) override;
  void OnTabMoved(const aerie_tab_model::TabRecord& tab,
                  const aerie_tab_model::Placement& from) override;
  void OnTabChanged(const aerie_tab_model::TabRecord& tab) override;
  void OnTabRemoved(const aerie_tab_model::TabRecord& tab) override;
  void OnFolderAdded(const aerie_tab_model::FolderRecord& folder) override;
  void OnFolderChanged(const aerie_tab_model::FolderRecord& folder) override;
  void OnFolderMoved(const aerie_tab_model::FolderRecord& folder,
                     const aerie_tab_model::Placement& from) override;
  void OnFolderRemoved(const aerie_tab_model::FolderRecord& folder) override;

  // The text at the end of the Today heading (the number of sleeping tabs and
  // the memory estimate, issue #179), and whether it shows. For tests.
  views::Label* sleeping_summary() const { return sleeping_summary_; }
  // The context menu of a row while it is open, or null.
  AerieSidebarContextMenu* context_menu() const { return context_menu_.get(); }

  // Rename (issue #145). Opens the editor of a tab: in place on a row (Today or
  // Pinned), in a popover on a Favorites tile. False for a tab with no row.
  bool StartRename(const std::string& tab_id);
  // Keeps `text` as the tab's name (trimmed, cut, and a reset when empty or
  // equal to the page title) and resets the name with ResetName. Only the Tab
  // Model changes.
  void CommitRename(const std::string& tab_id, const std::u16string& text);
  void ResetName(const std::string& tab_id);
  // The open rename popover of a tile, or null.
  AerieSidebarRenamePopover* rename_popover() const {
    return rename_popover_.get();
  }

  // Folders (issue #181).
  // Opens or shuts a folder: writes the state in its record, and the rows that
  // appear or go play the folder motion. A toggle while the motion of the same
  // folder runs turns it around.
  void ToggleFolder(const std::string& folder_id);
  void SetFolderExpanded(const std::string& folder_id, bool expanded);
  // Makes a folder named "New folder" at the top of `parent_folder_id` (empty:
  // of the section) and opens its name for editing. Returns its id, or an empty
  // string when the folder would nest deeper than 5 levels.
  std::string CreateFolderIn(aerie_tab_model::Section section,
                             const std::string& parent_folder_id);
  // Delete folder: an empty folder goes at once; one with items asks first.
  // Returns true when a question was shown. The items move out next to it.
  bool RequestDeleteFolder(const std::string& folder_id);
  void DeleteFolderNow(const std::string& folder_id);
  // The row of a tab or a folder in either tree, or null.
  AerieSidebarRowView* RowForId(const std::string& id) const;
  // The same, when `id` is a folder; null for a tab or an unknown id.
  AerieSidebarFolderRowView* FolderRowForId(const std::string& id) const;
  // The rows of a tree as they are drawn now.
  const std::vector<aerie_tab_model::TreeRow>& tree_rows(
      aerie_tab_model::Section section) const;
  // The motion of the folder that opens or shuts now, or null.
  const AerieSidebarFolderGroup* folder_group() const {
    return folders_.group();
  }
  // True while the question about deleting a folder shows.
  bool delete_question_open() const { return delete_question_open_; }
  // Rows of a collapsed folder that still slide away.
  size_t collapsing_row_count() const {
    return folders_.collapsing_row_count();
  }

  // views::ContextMenuController: the heading and the empty part of a list.
  void ShowContextMenuForViewImpl(views::View* source,
                                  const gfx::Point& point,
                                  ui::mojom::MenuSourceType source_type) override;

  // views::View:
  void OnThemeChanged() override;
  void VisibilityChanged(views::View* starting_from, bool is_visible) override;

  // TabStripModelObserver:
  void OnTabStripModelChanged(
      TabStripModel* tab_strip_model,
      const TabStripModelChange& change,
      const TabStripSelectionChange& selection) override;
  void OnTabChangedAt(tabs::TabInterface* tab,
                      TabChangeType change_type) override;

 private:
  friend class AerieSidebarDragHost;
  using Row = AerieSidebarRowEntry;
  struct Tile {
    std::string tab_id;
    raw_ptr<AerieSidebarTileView> view;
  };
  // Tells the view that the Favorites or the Pinned list changed.
  class SectionNotifier;
  // What a row or tile shows for a tab, from the title resolver.
  struct ShownTitle {
    std::u16string text;
    bool renamed = false;
    // The pencil's tooltip; empty unless renamed.
    std::u16string tooltip;
    // Where the text came from (issue #146).
    aerie_tab_model::TitleSource source = aerie_tab_model::TitleSource::kPage;
    // The row's tooltip for a title that a rule or the tidy changed: "Tidied,
    // original: ..." or "Renamed by rule X, original: ...". Empty otherwise.
    std::u16string note;
  };
  // The result lives until the next call; read it at once.
  const ShownTitle& ShownTitleFor(
      tabs::TabInterface* tab,
      const aerie_tab_model::TabRecord* record) const;
  void OnTilePopoverDone(const std::string& tab_id,
                         std::optional<std::u16string> text,
                         bool refocus_anchor);

  // The tab of this window that has this record id, or null.
  tabs::TabInterface* FindTab(const std::string& tab_id) const;
  // Every tab of this window by record id, built in one pass over the strip.
  std::map<std::string, tabs::TabInterface*> BuildTabLookup() const;
  // Makes every section match the Tab Model. When a tab changed section, the
  // rows move to their new places with the FLIP motion (issue #180), unless
  // `allow_flip` is false (a drop: the drag layer is the motion, issue #182).
  void SyncAll(bool allow_flip = true);
  void SyncFavorites();
  void SyncPinned(const std::vector<aerie_tab_model::TreeRow>& wanted);
  // Makes the rows match the Today list, keeping the views of rows that stay.
  void SyncRows(const std::vector<aerie_tab_model::TreeRow>& wanted);
  // What a sync of one tree finds: the rows in order, the new rows that play the
  // open motion, the rows that are no longer wanted, and where each old row was.
  struct Reconciled {
    std::vector<Row> next;
    std::vector<AerieSidebarRowView*> added;
    std::vector<Row> gone;
    std::map<std::string, int> old_index;
  };
  Reconciled ReconcileRows(const std::vector<Row>& current,
                           const std::vector<aerie_tab_model::TreeRow>& wanted,
                           AerieSidebarTodayTree* list,
                           bool today);
  // Puts the live rows of `list` in the order of `rows`. In Today, a run of
  // rows that have no view is one spacer of the height of the run.
  void OrderRows(AerieSidebarTodayTree* list, const std::vector<Row>& rows);
  // Row views of a long Today list (issue #227). Only the rows near the
  // viewport have a view; far rows are height-only spacers, the band moves in
  // quarter-screen steps as the list scrolls, and a row that has keyboard focus,
  // the Tab stop, the open tab, a rename or a drag keeps its view.
  //
  // For each row of `wanted`: whether it has a view.
  std::vector<bool> BandFor(
      const std::vector<aerie_tab_model::TreeRow>& wanted) const;
  // Makes the views that came into the band and drops those that left it.
  // `force` runs it even when the viewport and the rows are as they were.
  void ApplyBand(bool force = false);
  // Gives row `index` of Today a view now (Tab stop, keyboard focus).
  AerieSidebarRowView* MaterialiseRow(size_t index);
  // The view of a new row of Today, filled like the rows of a sync.
  void FillNewRow(Row* row, size_t index);
  // Where row `index` of Today is, or would be, in this view's coordinates.
  gfx::Rect TodayRowRect(size_t index) const;
  // The place of each row among its siblings, for a screen reader: position
  // and size of its set, by row.
  struct SiblingPlace {
    int position = 0;
    int set_size = 0;
  };
  static std::vector<SiblingPlace> PlacesOf(
      const std::vector<aerie_tab_model::TreeRow>& tree);
  static void ApplyPlace(AerieSidebarRowView* view, const SiblingPlace& place);
  static void ApplyPlaces(const std::vector<Row>& rows,
                          const std::vector<SiblingPlace>& places);
  // True when keyboard focus is on `view` or on a view inside it (a button of
  // the row, its rename field).
  bool FocusIsIn(const views::View* view) const;
  // The view of the row `id` of either tree, made first when it is a row of a
  // long Today list that has none, and scrolled into view. For every action
  // that needs the row on screen (rename, the folder sheet).
  AerieSidebarRowView* EnsureRowForId(const std::string& id);
  void OnTodayScrollLaidOut();
  // Above this many rows, the Today list keeps views for the band only.
  static constexpr size_t kVirtualiseRowsAbove = 100;
  // The row of a tab or a folder in either tree: its tree and index.
  struct RowPlace {
    bool today = false;
    size_t index = 0;
  };
  std::optional<RowPlace> FindRow(const std::string& id) const;
  // Smart folders (issue #140). The facts the rules are matched against: the
  // committed address and the page title of a tab of this window, or nothing.
  std::optional<aerie_tab_model::TabFacts> SmartFactsFor(
      const std::string& tab_id) const;
  // Brings the index up to date with what changed since the last sync. Only
  // the changed tabs are matched, and only the changed folders are matched
  // against every tab.
  void RefreshSmartIndex();
  // The tab at the address or with the title that just changed: re-matched at
  // once, and the lists sync when a folder's members changed.
  void UpdateSmartTab(tabs::TabInterface* tab);
  // The notice after a folder that held tabs became Smart.
  void OnTabsMovedOutOfFolder(const std::string& folder_id, int moved);
  // Where every row and tile is now, in this view's coordinates, by tab id.
  std::map<std::string, gfx::Point> CapturePositions() const;
  // The FLIP motion: from the places in `before` to the places now.
  void PlayFlip(const std::map<std::string, gfx::Point>& before,
                const std::string& moved_id);
  // The Tab Model tells its observers before the tab strip adapter has joined
  // the new record to its tab, so the rows are synced in a task after the
  // change, and several changes make one sync.
  void ScheduleSync();
  void UpdateRows();
  // The tidy and rename-rule prefs changed (issue #146): read them again and
  // show the titles again.
  void OnTitleSettingsChanged();
  // Opens Settings, Sidebar with the rule editor filled in from this tab
  // ("Make a rename rule from this tab...").
  void MakeRuleFromTab(const std::string& tab_id);
  void UpdateRow(const Row& row);
  // Shows or hides the Keep loaded mark (issue #267) on every row of `record`.
  void UpdateKeptMarks(const aerie_tab_model::TabRecord& record);
  void UpdateTile(const Tile& tile);
  // Only the title and the pencil of a row or tile (a manual name changed).
  void UpdateRowTitle(const Row& row,
                      tabs::TabInterface* tab,
                      const aerie_tab_model::TabRecord* record);
  void UpdateTileTitle(const Tile& tile,
                       tabs::TabInterface* tab,
                       const aerie_tab_model::TabRecord* record);
  void SelectTab(const std::string& tab_id);
  // The rows of one section from the Tab Model: the depth-first walk, limited
  // to the tabs this window has.
  std::vector<aerie_tab_model::TreeRow> WantedRows(
      aerie_tab_model::Section section) const;
  AerieSidebarRowView* MakeRow(const aerie_tab_model::TreeRow& entry,
                               AerieSidebarTodayTree* list,
                               bool today);
  // A folder row: its name, accessible name, state and dot.
  void UpdateFolderRow(const Row& row);
  std::string ActiveRecordId() const;
  // Key on a row of the Today or the Pinned tree, with folders.
  void OnTreeRowKey(bool today,
                    const std::string& id,
                    aerie_sidebar::ListKey key);
  // AerieSidebarFolderController::Host. IsInsideFolder: true when the row `id`
  // (a tab or a folder) is inside the folder `folder_id`, at any depth, and
  // still has a record. IsTreeRow compares pointers only.
  bool IsInsideFolder(const std::string& folder_id,
                      const std::string& id) const override;
  bool IsTreeRow(const AerieSidebarRowView* row) const override;
  const PrefService* GetPrefs() const override;

  // AerieSidebarArchiveController::ViewHost.
  views::View* SidebarView() override;
  AerieSidebarArchiveButton* ArchiveButton() override;
  const aerie_sidebar::SidebarPalette& Palette() const override;
  bool Dark() const override;
  PrefService* Prefs() const override;
  BrowserWindowInterface* Browser() const override;
  aerie_tab_model::TabModel* Model() const override;
  bool CanAnimate() const override;
  std::optional<AerieSidebarDragContent> RowContent(
      const std::string& id) const override;
  std::optional<gfx::Rect> RowBounds(const std::string& id) const override;
  gfx::Rect TodayTopSlot() const override;
  void OnCollapsedRowsRemoved() override;
  // Whether the rows of a section differ from what the Tab Model wants.
  bool TreeChanged(const std::vector<aerie_tab_model::TreeRow>& wanted,
                   const std::vector<Row>& rows) const;
  void FocusRowById(const std::string& id);
  void ShowFolderContextMenu(const std::string& folder_id,
                             const gfx::Point& screen_point,
                             ui::mojom::MenuSourceType source_type);
  void ShowSectionContextMenu(aerie_tab_model::Section section,
                              const gfx::Point& screen_point,
                              ui::mojom::MenuSourceType source_type);
  void OnFolderContextCommand(const std::string& folder_id,
                              AerieSidebarContextMenu::Command command);
  void OnSectionContextCommand(aerie_tab_model::Section section,
                               AerieSidebarContextMenu::Command command);
  // Opens the name of a folder for editing once its row exists.
  void RenameNewFolderSoon(const std::string& folder_id);
  // Selecting several rows (issue #265).
  void ApplySelection();
  aerie_tab_model::Section SectionOfId(const std::string& id) const;
  bool OnSelectionKey(const std::string& id, AerieSidebarSelectionKey key);
  void OnModifiedClick(const std::string& id, bool range);
  void ActivateTab(const std::string& id);
  void AnnounceSelection();
  void DisarmCloseSelection();
  // Delete on a selection: the first press asks, the second closes.
  void RequestCloseSelection();
  void CloseSelectionNow(const std::vector<std::string>& ids);
  void FocusSelectableById(const std::string& id);
  void ShowSelectionContextMenu(const gfx::Point& screen_point,
                                ui::mojom::MenuSourceType source_type);
  void OnSelectionCommand(AerieSidebarContextMenu::Command command);
  // True when `id` is one of two or more selected rows: the batch menu and
  // Delete act on the selection then, not on the row alone.
  bool IsInMultiSelection(const std::string& id) const;
  // Ends the selection and takes the Delete question back.
  void ResetSelection();
  // The context menu of a row or a tile (issues #179 and #180): Pin or Unpin,
  // Add to or Remove from Favorites, Sleep tab and Close tab.
  void ShowRowContextMenu(const std::string& tab_id,
                          const gfx::Point& screen_point,
                          ui::mojom::MenuSourceType source_type);
  void OnContextCommand(const std::string& tab_id,
                        AerieSidebarContextMenu::Command command);
  // Runs `context_menu_` and holds the peek open until it closes.
  void RunContextMenu(const gfx::Point& screen_point,
                      ui::mojom::MenuSourceType source_type);
  void OnRenameStateChanged();
  // Holds or releases `hold` for `source`, to match whether it is wanted.
  void SetHold(aerie_sidebar::ScopedBusy& hold,
               aerie_sidebar::PeekBusy source,
               bool wanted);
  // Shows the toast for `kMotionTimingToast` ms and says it politely to a
  // screen reader.
  // `announcement`, when set, is what the screen reader says instead of the
  // text (the Clear toast also says that Undo is there).
  void ShowToast(const std::u16string& text,
                 bool has_actions = false,
                 const std::u16string& announcement = std::u16string());
  void HideToast();
  void UndoFiling();
  void DontFileThisSite();
  // Clear (issue #266): archives the unpinned Today tabs, or closes them
  // (`close_only`: Alt+click, "Close all", and a private window).
  void ClearToday(bool close_only);
  void OnClearPressed(const ui::Event& event);
  void ShowClearMenu(const gfx::Point& screen_point,
                     ui::mojom::MenuSourceType source_type);
  void OnClearMenuCommand(AerieSidebarContextMenu::Command command);
  // The Undo button of the toast: undoes the filing or the Clear on screen.
  void OnToastUndo();
  void UndoClear();
  void FinishToastHide();
  aerie_tab_model::PinnedTabsController* PinnedController() const;
  void GoBackToPinnedPage(const std::string& tab_id);
  // Writes the count of sleeping tabs and the memory estimate into the Today
  // header, or hides them when no tab sleeps.
  void UpdateSleepingSummary();
  void CloseTab(const std::string& tab_id);
  // The audio mark of a row was pressed (issue #268): mutes the tab, or unmutes
  // it, with the call the stock tab strip makes.
  // What a row or a tile of `tab_id` tells the tab preview card (issue #270).
  bool HoverCardShownFor(views::View* anchor);
  void OnHoverCardTrigger(const std::string& tab_id,
                          views::View* anchor,
                          aerie_sidebar::HoverCardTrigger trigger);
  void ToggleTabAudio(const std::string& tab_id);
  // Keyboard focus is on a row: it is the Tab stop from now on.
  void OnRowFocused();
  // The same for the Pinned tree and the Favorites grid (issue #180).
  void OnPinnedRowFocused();
  void UpdatePinnedTabStop();
  void FocusPinnedRow(int index);
  void FocusPinnedTabStop();
  int IndexOfPinnedRow(const std::string& tab_id) const;
  void OnTileKey(const std::string& tab_id, aerie_sidebar::GridKey key);
  void OnTileFocused();
  void UpdateTileTabStop();
  void FocusTile(int index);
  void FocusTileStop();
  int IndexOfTile(const std::string& tab_id) const;
  // Gives the Tab stop to the focused row, else to the selected row, else to
  // the first one.
  void UpdateTabStop();
  // Marks row `index` as the Tab stop and moves keyboard focus to it.
  void FocusRow(int index);
  // Moves focus to the Tab stop (what F6 and the tree's RequestFocus do).
  void FocusTabStop();
  int IndexOfRow(const std::string& tab_id) const;
  // True when rows animate: the window is shown and no session is being
  // restored (docs/sidebar-design.md, "Performance rules", rule 3).
  bool CanAnimateRows() const override;
  // The side of the window the sidebar is on: -1 left, +1 right.
  int OuterEdgeSign() const;
  void RemoveClosedRow(AerieSidebarRowView* row);

  void ToggleSidebar();

  // Reads the density and side prefs and the dock state, and applies them
  // (issue #184).
  void OnLayoutPrefsChanged();
  void UpdateRail(bool rail);
  // `immediate`: add the card now (the caller is not inside a layout walk).
  void UpdatePeekSurface(bool immediate = false);
  bool RegionFloats() const;
  // True while the region's layer runs a slide or a fade: a show or a hide of
  // the sidebar, or the peek's (issue #248).
  bool RegionSlides() const;
  void AddPeekSurface();
  void UpdateRailInset();
  void SetRailMargins(bool rail);

  // Dragging a row or a tile (issues #215 and #182): the callbacks of the rows
  // and tiles go to AerieSidebarDragController, which is made on the first
  // drag. A change of the lists under a drag ends it (CancelDragIfListsChange).
  AerieSidebarDragController* EnsureDragController();
  bool OnItemDragBegin(const std::string& id, bool is_folder);
  void OnItemDragUpdate(const gfx::Point& widget_point);
  void OnItemDragEnd(const gfx::Point& widget_point,
                     bool cancelled,
                     bool outside);
  // Alt+Arrow on a row of the Today (`today`) or the Pinned tree.
  void OnMoveKey(aerie_tab_model::Section section,
                 const std::string& id,
                 aerie_sidebar::MoveKey key);
  // Ends a drag, or a settle, when the rows or tiles `today` and `pinned` would
  // make are not the ones there are now.
  void CancelDragIfListsChange(
      const std::vector<aerie_tab_model::TreeRow>& today,
      const std::vector<aerie_tab_model::TreeRow>& pinned);
  // Works the palette out for the window's colour mode and the Workspace colour
  // and hands it to every view that draws with it. Does nothing when it did not
  // change.
  void ApplyPalette();
  aerie_sidebar::SidebarPalette ResolvePalette() const;

  const raw_ptr<BrowserWindowInterface> browser_;
  base::RepeatingClosure new_tab_;
  raw_ptr<AerieSidebarTopRow> top_row_ = nullptr;
  raw_ptr<AerieSidebarPill> pill_ = nullptr;
  raw_ptr<views::BoxLayout> box_layout_ = nullptr;
  raw_ptr<views::View> today_header_ = nullptr;
  raw_ptr<views::View> location_bar_ = nullptr;
  raw_ptr<views::ImageButton> guard_button_ = nullptr;
  aerie_sidebar::Density density_ = aerie_sidebar::Density::kComfortable;
  aerie_sidebar::DensitySizes sizes_ =
      aerie_sidebar::SizesFor(aerie_sidebar::Density::kComfortable);
  bool resizing_ = false;
  views::ViewTracker surface_tracker_;
  base::ScopedObservation<views::View, views::ViewObserver> region_observation_{
      this};
  // Watches the animator of the region's layer, so that the card is there for
  // a show as it is for a hide (issue #248).
  class SlideObserver;
  std::unique_ptr<SlideObserver> slide_observer_;
  std::unique_ptr<AerieSidebarPeekDriver> peek_;
  // The busy sources of the sidebar itself (the driver holds the ones that
  // are about focus, the pointer and bubbles). A hold exists exactly while its
  // source is open.
  aerie_sidebar::ScopedBusy menu_hold_;
  aerie_sidebar::ScopedBusy popover_hold_;
  aerie_sidebar::ScopedBusy folder_sheet_hold_;
  aerie_sidebar::ScopedBusy drag_hold_;
  aerie_sidebar::ScopedBusy rename_hold_;
  aerie_sidebar::ScopedBusy resize_hold_;
  std::u16string new_tab_label_;
  raw_ptr<views::View> bottom_bar_ = nullptr;
  raw_ptr<AerieSidebarArchiveButton> archive_button_ = nullptr;
  std::unique_ptr<AerieSidebarArchiveController> archive_;
  // The toolbar and its parts that moved in. They go back to the toolbar when
  // the sidebar goes, so that the toolbar never points at a view that is gone.
  raw_ptr<views::View> adopted_toolbar_ = nullptr;
  std::vector<raw_ptr<views::View>> adopted_parts_;
  raw_ptr<aerie_tab_model::TabModel> model_ = nullptr;
  aerie_sidebar::SidebarPalette palette_;
  raw_ptr<views::Label> today_heading_ = nullptr;
  raw_ptr<views::Label> sleeping_summary_ = nullptr;
  std::unique_ptr<AerieSidebarContextMenu> context_menu_;
  base::WeakPtr<AerieSidebarRenamePopover> rename_popover_;
  // The tab the popover renames.
  std::string rename_popover_tab_id_;
  raw_ptr<views::LabelButton> new_tab_row_ = nullptr;
  raw_ptr<AerieSidebarTodayTree> list_ = nullptr;
  raw_ptr<views::ScrollView> scroll_ = nullptr;
  std::vector<Row> rows_;
  // The spacers of the rows of Today that have no view, and the first row and
  // the count of the run each one stands for.
  struct Spacer {
    raw_ptr<views::View> view;
    size_t first = 0;
    size_t count = 0;
  };
  std::vector<Spacer> spacers_;
  // The place of each row of Today among its siblings: (position, set size).
  std::vector<SiblingPlace> today_places_;
  // What the band was made for, to skip the work when nothing moved.
  struct BandKey {
    int top = -1;
    int height = -1;
    int row_height = -1;
    size_t rows = 0;
    bool operator==(const BandKey&) const = default;
  };
  BandKey band_key_;
  bool applying_band_ = false;
  base::CallbackListSubscription scrolled_subscription_;
  // The Favorites grid and the Pinned list (issue #180).
  raw_ptr<AerieSidebarFavoritesGrid> favorites_grid_ = nullptr;
  std::u16string last_announcement_;
  raw_ptr<AerieSidebarSectionDivider> favorites_divider_ = nullptr;
  raw_ptr<AerieSidebarSectionDivider> pinned_divider_ = nullptr;
  std::vector<Tile> tiles_;
  raw_ptr<views::ScrollView> pinned_scroll_ = nullptr;
  raw_ptr<AerieSidebarTodayTree> pinned_list_ = nullptr;
  std::vector<Row> pinned_rows_;
  // The rows of the two trees as the Tab Model wants them, in the order of
  // `rows_` and `pinned_rows_` (issue #181).
  std::vector<aerie_tab_model::TreeRow> today_tree_rows_;
  std::vector<aerie_tab_model::TreeRow> pinned_tree_rows_;
  // Smart folders (issue #140): which tabs each one lists, computed after the
  // model loads, and what changed since the last sync. The list is not stored.
  aerie_tab_model::SmartFolderIndex smart_index_;
  std::set<std::string> smart_dirty_tabs_;
  std::set<std::string> smart_dirty_folders_;
  bool smart_all_dirty_ = true;
  // The folder state and motion (issue #228): the toggle hand-off, the rows of
  // a folder that shut and still slide away, and the group that plays the
  // motion. Must stay declared after rows_, pinned_rows_, pinned_scroll_ and
  // pinned_list_: its group's destructor runs End(), which touches them (and
  // calls OnCollapsedRowsRemoved on this view).
  AerieSidebarFolderController folders_{this};
  // The folder row that takes keyboard focus when the row that had it went
  // into a folder that shut.
  std::string refocus_folder_id_;
  bool delete_question_open_ = false;
  // While set, FindTab reads this map instead of walking the strip.
  raw_ptr<const std::map<std::string, tabs::TabInterface*>> tab_lookup_ =
      nullptr;
  raw_ptr<views::BoxLayoutView> toast_card_ = nullptr;
  raw_ptr<AerieSidebarMediaCard> media_card_ = nullptr;
  std::unique_ptr<AerieSidebarMediaController> media_;
  std::unique_ptr<AerieSidebarRecentTabs> recent_tabs_;
  std::unique_ptr<AerieSidebarHoverCard> hover_card_;
  // Tells when the audio mark of a tab changes (issue #268).
  std::unique_ptr<AerieSidebarAudioWatcher> audio_;
  raw_ptr<views::Label> toast_ = nullptr;
  raw_ptr<views::BoxLayoutView> toast_actions_ = nullptr;
  raw_ptr<views::LabelButton> toast_undo_ = nullptr;
  raw_ptr<views::LabelButton> toast_dont_file_ = nullptr;
  raw_ptr<views::LabelButton> clear_button_ = nullptr;
  // A tab that Clear archived: where it was in Today, to put it back there.
  struct ClearedTab {
    std::string id;
    std::string parent;
    int position = 0;
  };
  // What Undo on the Clear toast brings back; empty when that toast is not
  // the one on screen.
  std::vector<ClearedTab> clear_undo_tabs_;
  // What the last toast told a screen reader beyond its text, for tests.
  std::u16string last_toast_announcement_;
  // What the toast on screen can undo.
  aerie_tab_model::AutoFileController::Filed last_filed_;
  base::WeakPtr<AerieSidebarFolderSheet> folder_sheet_;
  raw_ptr<aerie_tab_model::AutoFileController> auto_file_ = nullptr;
  base::OneShotTimer toast_timer_;
  aerie::motion::MotionHandle toast_motion_;
  PrefChangeRegistrar pref_registrar_;
  // The tidy switches and the rename rules (issue #146), read from the prefs
  // and read again when one changes. `title_resolver_` holds a pointer to
  // `title_settings_`, so the settings are declared first.
  aerie_tab_model::TitleSettings title_settings_;
  aerie_tab_model::TitleResolver title_resolver_;
  // What was resolved for each tab, so that a sync that changes neither the
  // page title, the address, the manual name nor the settings does not resolve
  // again. Dropped whole when the settings change or it grows past a bound.
  struct CachedTitle {
    // The part of the page title that the answer depends on (cut as the
    // resolver cuts it), and the address.
    std::u16string key;
    GURL url;
    ShownTitle shown;
  };
  mutable std::map<std::string, CachedTitle> title_cache_;
  // Answers that are not cached: a tab with a manual name, and a tab with no
  // record.
  mutable ShownTitle manual_title_;
  mutable ShownTitle plain_title_;
  // A tab changed section: the next sync plays the FLIP motion for it.
  bool flip_pending_ = false;
  std::map<std::string, gfx::Point> flip_before_;
  std::string flip_moved_id_;
  std::unique_ptr<AerieSidebarDragHost> drag_host_;
  std::unique_ptr<AerieSidebarDragController> drag_controller_;
  // Rows whose tab has gone and that are still sliding out and collapsing. They
  // stay in the list so that the others do not jump, and take no input.
  std::vector<raw_ptr<AerieSidebarRowView>> closing_rows_;
  std::unique_ptr<aerie_sidebar::TodayList> today_list_;
  std::unique_ptr<SectionNotifier> favorites_notifier_;
  std::unique_ptr<SectionNotifier> pinned_notifier_;
  std::unique_ptr<aerie_sidebar::TodayList> favorites_list_;
  std::unique_ptr<aerie_sidebar::TodayList> pinned_list_model_;
  bool sync_pending_ = false;
  // The tab that Delete or Ctrl+W asked to close from a row: when its row goes,
  // keyboard focus stays in the list (closing the selected tab would otherwise
  // hand focus to the page).
  std::string refocus_after_close_id_;
  std::string pinned_refocus_after_close_id_;
  // The selected rows (issue #265), and the ids the open batch menu was built
  // for: tabs may close while it is open, so a command re-resolves each one.
  aerie_sidebar::SelectionModel selection_;
  std::vector<std::string> batch_menu_ids_;
  bool close_selection_armed_ = false;
  base::OneShotTimer close_selection_timer_;
  // Workspaces (issue #349).
  class WorkspaceKeys;
  void UpdateWorkspaceSwitcher();
  // `workspace` as its icon shows it: its accent drawn in its own look, in the
  // theme and mode the window has now. The switcher and the badge share it.
  AerieWorkspaceIcon WorkspaceIconOf(
      const aerie_tab_model::Workspace& workspace) const;
  // The "Move to workspace" list of the menu of the tabs `tab_ids` in
  // `section` (aerie_sidebar::MoveToWorkspaceTargets): empty in a window with
  // no Workspaces, with one Workspace and outside Today.
  std::vector<AerieSidebarContextMenu::WorkspaceTarget> MoveToWorkspaceItems(
      aerie_tab_model::Section section,
      const std::vector<std::string>& tab_ids) const;
  // The switcher's picks over the Workspaces in order, from `active_id`.
  aerie_sidebar::WorkspaceSwitcherModel SwitcherModel(
      const std::string& active_id) const;
  // Points the Favorites, Pinned and Today lists at Workspace `workspace_id`
  // and records it as the shown one.
  void ShowWorkspaceInLists(const std::string& workspace_id);
  // Ctrl+Shift+1 to 9, Ctrl+Shift+[ and ]. Returns true: the keys are the
  // switcher's even when there is nowhere to go (no wrap-around).
  bool OnWorkspaceKey(const ui::Accelerator& accelerator);
  // The slide of the tab-list panes (aerie_sidebar::WorkspaceSwitchMotion):
  // BeginPaneSlide keeps the pixels of the outgoing pane in a layer of their
  // own before the lists change, RunPaneSlide moves (or fades) both panes, and
  // EndPaneSlide drops the copy and puts the pane back.
  bool BeginPaneSlide();
  void RunPaneSlide(int direction);
  void EndPaneSlide();
  // The Workspace the lists show now: what a switch slides away from.
  std::string shown_workspace_id_;
  bool switching_workspace_ = false;
  raw_ptr<views::View> pane_host_ = nullptr;
  raw_ptr<views::View> pane_ = nullptr;
  raw_ptr<AerieWorkspaceSwitcher> workspace_switcher_ = nullptr;
  std::unique_ptr<ui::Layer> outgoing_pane_;
  aerie::motion::MotionHandle pane_in_motion_;
  aerie::motion::MotionHandle pane_out_motion_;
  base::OneShotTimer pane_slide_timer_;
  std::unique_ptr<WorkspaceKeys> workspace_keys_;

  base::WeakPtrFactory<AerieSidebarView> weak_factory_{this};
};

#endif  // CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_SIDEBAR_VIEW_H_
