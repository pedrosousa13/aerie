// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_drag_host.h"

#include <algorithm>
#include <functional>
#include <map>

#include "base/auto_reset.h"
#include "base/strings/string_number_conversions.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_row_view.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_tile_view.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_view.h"
#include "chrome/grit/generated_resources.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "components/aerie_tab_model/folder_tree.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/web_contents.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/color/color_provider_key.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/widget/widget.h"

namespace {

gfx::Rect RectIn(views::View* ancestor, views::View* view) {
  return views::View::ConvertRectToTarget(view->parent(), ancestor,
                                          view->bounds());
}

}  // namespace

AerieSidebarDragHost::AerieSidebarDragHost(AerieSidebarView* view)
    : view_(view) {}

AerieSidebarDragHost::~AerieSidebarDragHost() = default;

views::View* AerieSidebarDragHost::SidebarView() {
  return view_;
}

aerie_tab_model::TabModel* AerieSidebarDragHost::Model() {
  return view_->model_;
}

const PrefService* AerieSidebarDragHost::Prefs() {
  return view_->browser_->GetProfile()->GetPrefs();
}

const aerie_sidebar::SidebarPalette& AerieSidebarDragHost::Palette() const {
  return view_->palette_;
}

bool AerieSidebarDragHost::Dark() const {
  return view_->GetWidget() && view_->GetWidget()->GetColorMode() ==
                                   ui::ColorProviderKey::ColorMode::kDark;
}

bool AerieSidebarDragHost::CanBeginDrag() {
  if (!view_->model_ || !view_->closing_rows_.empty() ||
      view_->folders_.collapsing_row_count() > 0 || view_->folder_group()) {
    return false;
  }
  for (const auto* rows : {&view_->rows_, &view_->pinned_rows_}) {
    for (const AerieSidebarView::Row& row : *rows) {
      if (row.view &&
          (row.view->height_animating() || row.view->is_closing())) {
        return false;
      }
    }
  }
  return true;
}

AerieSidebarDragController::MeasuredLayout AerieSidebarDragHost::Measure() {
  AerieSidebarDragController::MeasuredLayout layout;
  auto rows_of = [&](const std::vector<AerieSidebarView::Row>& rows,
                     const std::vector<aerie_tab_model::TreeRow>& tree,
                     std::vector<AerieSidebarDragController::MeasuredRow>* out) {
    if (rows.size() != tree.size()) {
      return;
    }
    for (size_t i = 0; i < rows.size(); ++i) {
      // A row of a long Today list that has no view is a place in a spacer
      // (issue #227): a drop on it still has a target.
      out->push_back({tree[i], rows[i].view ? RectIn(view_, rows[i].view)
                                            : view_->TodayRowRect(i)});
    }
  };
  if (view_->scroll_->GetVisible()) {
    layout.today_viewport = RectIn(view_, view_->scroll_);
    rows_of(view_->rows_, view_->today_tree_rows_, &layout.today);
  }
  if (view_->pinned_scroll_->GetVisible()) {
    layout.pinned_viewport = RectIn(view_, view_->pinned_scroll_);
    rows_of(view_->pinned_rows_, view_->pinned_tree_rows_, &layout.pinned);
  }
  layout.favorites_divider = RectIn(view_, view_->favorites_divider_);
  layout.pinned_divider = RectIn(view_, view_->pinned_divider_);
  if (view_->favorites_grid_->GetVisible()) {
    layout.favorites_area = RectIn(view_, view_->favorites_grid_);
    for (const AerieSidebarView::Tile& tile : view_->tiles_) {
      layout.tiles.emplace_back(tile.tab_id, RectIn(view_, tile.view));
    }
  }
  return layout;
}

bool AerieSidebarDragHost::RectFor(const std::string& id, gfx::Rect* rect) {
  if (AerieSidebarRowView* row = view_->RowForId(id)) {
    *rect = RectIn(view_, row);
    return true;
  }
  for (const AerieSidebarView::Tile& tile : view_->tiles_) {
    if (tile.tab_id == id) {
      *rect = RectIn(view_, tile.view);
      return true;
    }
  }
  return false;
}

bool AerieSidebarDragHost::DragContentFor(const std::string& id,
                                          AerieSidebarDragContent* content) {
  if (AerieSidebarRowView* row = view_->RowForId(id)) {
    *content = row->GetDragContent();
    return true;
  }
  for (const AerieSidebarView::Tile& tile : view_->tiles_) {
    if (tile.tab_id == id) {
      *content = tile.view->GetDragContent();
      return true;
    }
  }
  return false;
}

void AerieSidebarDragHost::SetDragHidden(const std::string& id, bool hidden) {
  if (AerieSidebarRowView* row = view_->RowForId(id)) {
    row->SetDragHidden(hidden);
    return;
  }
  for (const AerieSidebarView::Tile& tile : view_->tiles_) {
    if (tile.tab_id == id) {
      tile.view->SetDragHidden(hidden);
      return;
    }
  }
}

void AerieSidebarDragHost::SetDragCursor(const std::string& id,
                                         const ui::Cursor& cursor) {
  if (AerieSidebarRowView* row = view_->RowForId(id)) {
    row->SetDragCursor(cursor);
    return;
  }
  for (const AerieSidebarView::Tile& tile : view_->tiles_) {
    if (tile.tab_id == id) {
      tile.view->SetDragCursor(cursor);
      return;
    }
  }
}

void AerieSidebarDragHost::ShiftRow(const std::string& id, int dy) {
  if (AerieSidebarRowView* row = view_->RowForId(id)) {
    row->ShiftTo(dy, Prefs());
  }
}

void AerieSidebarDragHost::ResetRowShift(const std::string& id) {
  if (AerieSidebarRowView* row = view_->RowForId(id)) {
    if (!row->drag_hidden()) {
      row->ResetDrag();
    }
  }
}

bool AerieSidebarDragHost::ScrollList(aerie_tab_model::Section section,
                                      int dy) {
  views::ScrollView* scroll = section == aerie_tab_model::Section::kPinned
                                  ? view_->pinned_scroll_.get()
                                  : view_->scroll_.get();
  views::View* list = scroll->contents();
  // The part of the list that shows is the scroll view's height, from the
  // negative of the list's offset.
  const gfx::Rect before(0, -list->y(), list->width(), scroll->height());
  gfx::Rect wanted = before;
  wanted.Offset(0, dy);
  list->ScrollRectToVisible(wanted);
  return list->y() != -before.y();
}

aerie_sidebar::MoveResult AerieSidebarDragHost::ApplyMove(
    const aerie_sidebar::MoveRequest& request) {
  if (!view_->model_) {
    return aerie_sidebar::MoveResult::kInvalid;
  }
  const std::map<std::string, tabs::TabInterface*> lookup =
      view_->BuildTabLookup();
  auto listed = [&](const std::string& id) {
    return lookup.find(id) != lookup.end();
  };
  auto url_for = [&](const std::string& id) {
    auto it = lookup.find(id);
    if (it == lookup.end()) {
      return std::string();
    }
    tabs::TabInterface* tab = it->second;
    GURL url;
    if (content::WebContents* contents = tab->GetContents()) {
      url = contents->GetLastCommittedURL();
    }
    if (url.is_empty()) {
      url = tab->GetURL();
    }
    return url.spec();
  };
  const aerie_sidebar::MoveResult result =
      aerie_sidebar::ApplyMove(*view_->model_, request, listed, url_for);
  if (result == aerie_sidebar::MoveResult::kMoved &&
      request.section == aerie_tab_model::Section::kToday) {
    SyncStripToToday(lookup);
  }
  if (result == aerie_sidebar::MoveResult::kMoved) {
    // The lists follow at once, so that the drag layer can land on the new
    // place. No FLIP: the layer is the motion.
    view_->SyncAll(/*allow_flip=*/false);
    view_->DeprecatedLayoutImmediately();
  }
  return result;
}

// A drop of a selection (issue #265). The drop target says where the dragged row
// goes among the visible children of the container without counting itself.
// For many tabs that place is turned into "before sibling X", X being the first
// child at or after it that is not one of the tabs on the move (none: the end).
// Each tab then goes right before X in display order, which keeps their order
// whatever the old places were.
aerie_sidebar::MoveResult AerieSidebarDragHost::ApplyMoveMany(
    const std::vector<std::string>& ids,
    const aerie_sidebar::MoveRequest& request) {
  using aerie_sidebar::MoveResult;
  if (!view_->model_ || ids.empty()) {
    return MoveResult::kInvalid;
  }
  const std::map<std::string, tabs::TabInterface*> lookup =
      view_->BuildTabLookup();
  auto listed = [&](const std::string& id) {
    return lookup.find(id) != lookup.end();
  };
  auto on_the_move = [&](const std::string& id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
  };
  auto visible_without = [&](const std::string& skip) {
    std::vector<aerie_tab_model::ChildRef> children =
        aerie_tab_model::OrderedChildren(*view_->model_, request.section,
                                         request.container,
                                         /*listed_only=*/true, listed,
                                         view_->ActiveWorkspaceId());
    children.erase(std::remove_if(children.begin(), children.end(),
                                  [&](const aerie_tab_model::ChildRef& c) {
                                    return c.id == skip;
                                  }),
                   children.end());
    return children;
  };
  // The place was counted without the dragged row, so the first child at or
  // after it that stays is X.
  std::string before;
  {
    const auto children = visible_without(request.id);
    for (size_t i = static_cast<size_t>(std::max(request.index, 0));
         i < children.size(); ++i) {
      if (!on_the_move(children[i].id)) {
        before = children[i].id;
        break;
      }
    }
  }
  MoveResult first_refusal = MoveResult::kUnchanged;
  bool moved = false;
  size_t refused_for_room = 0;
  for (const std::string& id : ids) {
    aerie_sidebar::MoveRequest one = request;
    one.id = id;
    const auto children = visible_without(id);
    one.index = static_cast<int>(children.size());
    for (size_t i = 0; i < children.size(); ++i) {
      if (children[i].id == before) {
        one.index = static_cast<int>(i);
        break;
      }
    }
    const MoveResult result = ApplyMove(one);
    if (result == MoveResult::kMoved) {
      moved = true;
    } else if (result == MoveResult::kRefusedFavoritesFull) {
      ++refused_for_room;
    }
    if (result != MoveResult::kMoved && result != MoveResult::kUnchanged &&
        first_refusal == MoveResult::kUnchanged) {
      first_refusal = result;
    }
  }
  if (moved && refused_for_room > 0) {
    // Some fitted and some did not: say so, and report the move.
    view_->ShowToast(l10n_util::GetPluralStringFUTF16(
        IDS_AERIE_SIDEBAR_FAVORITES_PARTLY_FULL,
        static_cast<int>(refused_for_room)));
  }
  return moved ? MoveResult::kMoved : first_refusal;
}

void AerieSidebarDragHost::ShowRefusal(aerie_sidebar::RefusalReason reason,
                                       bool on_drop) {
  switch (reason) {
    case aerie_sidebar::RefusalReason::kTooDeep:
      view_->ShowToast(l10n_util::GetStringFUTF16(
          IDS_AERIE_SIDEBAR_FOLDER_TOO_DEEP,
          base::NumberToString16(aerie_tab_model::kMaxFolderDepth)));
      break;
    case aerie_sidebar::RefusalReason::kFavoritesFull:
      if (on_drop) {
        view_->ShowToast(l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_FAVORITES_FULL));
      }
      break;
    case aerie_sidebar::RefusalReason::kSmartFolder:
      // A smart folder shows tabs and holds none (issue #140).
      view_->ShowToast(l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_SMART_NO_DROP));
      break;
    default:
      break;
  }
}

void AerieSidebarDragHost::HideRefusal() {
  view_->HideToast();
}

void AerieSidebarDragHost::MoveToNewWindow(const std::string& tab_id) {
  TabStripModel* model = view_->browser_->GetTabStripModel();
  tabs::TabInterface* tab = view_->FindTab(tab_id);
  TabStripModelDelegate* delegate = model->delegate();
  if (tab && delegate) {
    const std::vector<int> indices = {model->GetIndexOfTab(tab)};
    if (delegate->CanMoveTabsToWindow(indices)) {
      delegate->MoveTabsToNewWindow(indices);
    }
  }
}

// The strip keeps the order of the Today list: the Today tabs of the window
// take the strip slots they hold now, in the order of the list read from the
// top (a folder's tabs follow the folder row). A move of the strip makes the
// adapter write the strip index into the record, which is not a place among
// the siblings of a folder, so the order that the move set is written back
// afterwards (issue #182; on main a Today drop moved the tab in the strip).
void AerieSidebarDragHost::SyncStripToToday(
    const std::map<std::string, tabs::TabInterface*>& lookup) {
  using aerie_tab_model::ChildRef;
  using aerie_tab_model::Section;
  aerie_tab_model::TabModel* model = view_->model_;
  // Only the tabs of the Workspace the window shows take part (issue #349):
  // the strip slots of another Workspace's tabs stay as they are.
  const std::string workspace = view_->ActiveWorkspaceId();
  auto listed = [&](const std::string& id) {
    return lookup.find(id) != lookup.end();
  };
  // The order of every parent now: the top of the section and each folder.
  std::map<std::string, std::vector<ChildRef>> order;
  order[std::string()] =
      aerie_tab_model::OrderedChildren(*model, Section::kToday, std::string(),
                                       /*listed_only=*/false, listed,
                                       workspace);
  for (const auto& [id, folder] : model->folders()) {
    if (folder.section == Section::kToday && folder.workspace_id == workspace) {
      order[id] = aerie_tab_model::OrderedChildren(
          *model, Section::kToday, id, /*listed_only=*/false, listed);
    }
  }
  // The tabs of this window in list order.
  std::vector<tabs::TabInterface*> wanted;
  std::function<void(const std::string&)> walk = [&](const std::string& parent) {
    auto it = order.find(parent);
    if (it == order.end()) {
      return;
    }
    for (const ChildRef& child : it->second) {
      if (child.is_folder) {
        walk(child.id);
      } else if (auto tab = lookup.find(child.id); tab != lookup.end()) {
        wanted.push_back(tab->second);
      }
    }
  };
  walk(std::string());

  TabStripModel* strip = view_->browser_->GetTabStripModel();
  std::map<tabs::TabInterface*, std::string> id_of;
  for (const auto& [id, tab] : lookup) {
    id_of[tab] = id;
  }
  auto today_slots = [&] {
    std::vector<int> slots;
    for (int i = 0; i < strip->count(); ++i) {
      auto it = id_of.find(strip->GetTabAtIndex(i));
      const aerie_tab_model::TabRecord* record =
          it == id_of.end() ? nullptr : model->GetTab(it->second);
      if (record && record->section == Section::kToday &&
          record->workspace_id == workspace) {
        slots.push_back(i);
      }
    }
    return slots;
  };
  for (size_t i = 0; i < wanted.size(); ++i) {
    const std::vector<int> slots = today_slots();
    if (i >= slots.size()) {
      break;
    }
    const int from = strip->GetIndexOfTab(wanted[i]);
    if (from >= 0 && from != slots[i]) {
      strip->MoveWebContentsAt(from, slots[i], /*select_after_move=*/false);
    }
  }
  // The strip moves wrote strip indices; put the order of the list back.
  for (const auto& [parent, children] : order) {
    for (size_t i = 0; i < children.size(); ++i) {
      const int position = static_cast<int>(i);
      if (children[i].is_folder) {
        const aerie_tab_model::FolderRecord* folder =
            model->GetFolder(children[i].id);
        if (folder && folder->position != position) {
          model->MoveFolder(folder->id, folder->section, folder->parent,
                            position);
        }
      } else {
        const aerie_tab_model::TabRecord* tab = model->GetTab(children[i].id);
        if (tab && tab->position != position) {
          model->MoveTab(tab->id, tab->section, tab->parent, position);
        }
      }
    }
  }
}
