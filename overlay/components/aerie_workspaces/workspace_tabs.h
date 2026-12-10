// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_WORKSPACES_WORKSPACE_TABS_H_
#define COMPONENTS_AERIE_WORKSPACES_WORKSPACE_TABS_H_

#include <string>
#include <string_view>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "url/gurl.h"

namespace aerie_tab_model {
class TabModel;
}

namespace aerie_workspaces {

// Whether a Workspace of this id exists. Injected: until the many-Workspaces
// issue lands it is wired to the one Workspace record (issue #343).
using WorkspaceExistsFn = base::RepeatingCallback<bool(std::string_view)>;

// The Workspace a new tab opens in: the Workspace of its source tab, else the
// active Workspace of the window (ADR 0006, constraint 5). A source Workspace
// that does not exist any more counts as no source. `source_workspace` is the
// source tab's `workspace_id` from the Tab Model, empty when there is no source.
// An id that is not valid counts as no id; with no valid active Workspace the
// result is empty.
std::string WorkspaceForNewTab(std::string_view source_workspace,
                               std::string_view active_workspace,
                               const WorkspaceExistsFn& exists);

// The Tab Model API of Workspaces (ADR 0006, constraints 1, 2, 4, 5, 8): open a
// tab in a Workspace and move a tab to another one. A tab's Workspace is fixed
// for its life and is read from its Tab Model record, never from its
// WebContents. Moving is create-new-and-close-old: the page keeps nothing (no
// cookie, no storage, no opener, no scroll or form state).
class WorkspaceTabs {
 public:
  // What the browser side does. In the browser it creates a WebContents in the
  // Workspace's partition and closes tabs of the window's tab strip; in tests it
  // is a fake WebContents factory.
  class Host {
   public:
    virtual ~Host() = default;
    // The address of the tab of `record_id`, empty if it has none.
    virtual GURL UrlOf(const std::string& record_id) = 0;
    // Whether the tab of `record_id` is the one the user looks at.
    virtual bool IsActive(const std::string& record_id) = 0;
    // Creates a tab that loads `url` in the partition of `workspace_id` and
    // returns the id of its Tab Model record, or an empty string when it could
    // not be made. The record's `workspace_id` is set when the tab is made.
    virtual std::string CreateTab(const GURL& url,
                                  const std::string& workspace_id,
                                  bool activate) = 0;
    // Closes the tab of `record_id` and drops its record.
    virtual void CloseTab(const std::string& record_id) = 0;
  };

  // `model` and `host` must outlive this object.
  WorkspaceTabs(aerie_tab_model::TabModel* model,
                Host* host,
                WorkspaceExistsFn exists);
  WorkspaceTabs(const WorkspaceTabs&) = delete;
  WorkspaceTabs& operator=(const WorkspaceTabs&) = delete;
  ~WorkspaceTabs();

  // Opens `url` in a new foreground tab of `workspace_id`. Returns the new tab's
  // record id, or an empty string for an invalid id, a Workspace that does not
  // exist, an address that is not valid, or a tab that could not be made.
  std::string OpenInWorkspace(const GURL& url, const std::string& workspace_id);

  // Opens `url` in the Workspace WorkspaceForNewTab picks for a tab opened from
  // the tab of `source_record_id` (empty: no source tab).
  std::string OpenFrom(const GURL& url,
                       const std::string& source_record_id,
                       const std::string& active_workspace);

  // Moves the tab of `tab_id` to `workspace_id`: a new tab loads the address in
  // the target Workspace, at the end of its Today (issue #351), takes the old
  // tab's place as the active tab when the old one was, and the old tab is
  // closed. Returns the new tab's record id.
  // Returns an empty string, and changes nothing, for an unknown tab, a tab of
  // the Pinned or Favorites section, an invalid or missing Workspace, or the
  // Workspace the tab is in already.
  std::string MoveToWorkspace(const std::string& tab_id,
                              const std::string& workspace_id);

 private:
  const raw_ptr<aerie_tab_model::TabModel> model_;
  const raw_ptr<Host> host_;
  const WorkspaceExistsFn exists_;
};

}  // namespace aerie_workspaces

#endif  // COMPONENTS_AERIE_WORKSPACES_WORKSPACE_TABS_H_
