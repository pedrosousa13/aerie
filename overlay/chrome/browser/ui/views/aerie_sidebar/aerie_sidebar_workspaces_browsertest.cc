// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Browser tests of switching between many Workspaces from the sidebar (issue
// #349, docs/sidebar-design.md "Switcher" and "Switching"): tabs in two
// Workspaces; a switch by click, by Ctrl+Shift+1 to 9 and by Ctrl+Shift+[ and
// ]; no wrap-around; page Back and Forward never switch; only the two tab-list
// panes animate a transform; a restored archived tab goes back to its
// Workspace; and removing a Workspace leaves nothing behind.

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/tab_archiver.h"
#include "chrome/browser/aerie_tab_model/tab_archiver_factory.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/color/aerie/aerie_color_mixer.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/aerie_frame/frame_tint_view.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_view.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_workspace_switcher.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/aerie_tab_model/folder_tree.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/aerie_workspaces/workspace_list.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_element.h"
#include "ui/compositor/layer_animator.h"
#include "ui/events/event.h"
#include "ui/events/event_utils.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view_utils.h"
#include "ui/views/widget/widget.h"

namespace {

using aerie_tab_model::Section;
using aerie_tab_model::TabModel;
using aerie_tab_model::TabModelService;

template <typename T>
T* FindDescendant(views::View* root) {
  if (auto* match = views::AsViewClass<T>(root)) {
    return match;
  }
  for (views::View* child : root->children()) {
    if (T* found = FindDescendant<T>(child)) {
      return found;
    }
  }
  return nullptr;
}

// Every layer of the tree under `layer`, the layers no view owns included
// (the copy of the outgoing pane is one).
void CollectLayers(ui::Layer* layer, std::vector<ui::Layer*>& out) {
  out.push_back(layer);
  for (ui::Layer* child : layer->children()) {
    CollectLayers(child, out);
  }
}

std::set<ui::Layer*> LayersAnimating(
    ui::Layer* root,
    ui::LayerAnimationElement::AnimatableProperty property) {
  std::vector<ui::Layer*> all;
  CollectLayers(root, all);
  std::set<ui::Layer*> animating;
  for (ui::Layer* layer : all) {
    if (layer->GetAnimator()->IsAnimatingProperty(property)) {
      animating.insert(layer);
    }
  }
  return animating;
}

}  // namespace

class AerieSidebarWorkspacesBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    embedded_test_server()->ServeFilesFromSourceDirectory("content/test/data");
    ASSERT_TRUE(embedded_test_server()->Start());
    service_ = aerie_tab_model::TabModelServiceFactory::GetForProfile(
        browser()->GetProfile());
    ASSERT_TRUE(service_);
    ASSERT_TRUE(base::test::RunUntil([&] { return service_->loaded(); }));
    ASSERT_TRUE(base::test::RunUntil([&] { return sidebar() != nullptr; }));
    // Motion as the user sees it, whatever the machine says.
    reduced_motion_.emplace(
        gfx::AnimationTestApi::SetPrefersReducedMotionForTesting(false));
    home_ = model()->home_workspace_id();
  }

  void TearDownOnMainThread() override {
    if (sidebar()) {
      sidebar()->EndPaneSlideForTesting();
    }
    reduced_motion_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  BrowserView* browser_view() {
    return BrowserView::GetBrowserViewForBrowser(browser());
  }
  AerieSidebarView* sidebar() {
    return FindDescendant<AerieSidebarView>(
        browser_view()->vertical_tab_strip_region_view_for_testing());
  }
  TabModel* model() { return service_->model(); }
  TabStripModel* strip() { return browser()->tab_strip_model(); }

  std::string AddWorkspace(const std::string& name) {
    const std::string id = service_->AddWorkspace(name, "tide");
    EXPECT_FALSE(id.empty());
    return id;
  }

  // A tab in Workspace `workspace`; returns its record id.
  std::string OpenIn(const std::string& workspace, const std::string& path) {
    aerie_tab_model::BrowserWorkspaceTabs tabs(service_, browser());
    const std::string id = tabs.tabs().OpenInWorkspace(
        embedded_test_server()->GetURL(path), workspace);
    EXPECT_FALSE(id.empty());
    return id;
  }

  std::string ActiveTabWorkspace() {
    return service_->WorkspaceOfTab(strip()->GetActiveTab());
  }

  // The Today rows the sidebar lists now.
  std::vector<std::string> TodayRows() {
    std::vector<std::string> ids;
    for (const aerie_tab_model::TreeRow& row :
         aerie_tab_model::BuildVisibleRows(
             *model(), Section::kToday,
             [&](const std::string& id) {
               return service_->adapter()->TabForRecord(id) != nullptr;
             },
             sidebar()->ActiveWorkspaceId())) {
      ids.push_back(row.id);
    }
    return ids;
  }

  bool PressKey(ui::KeyboardCode key, int flags) {
    return browser_view()->GetFocusManager()->ProcessAccelerator(
        ui::Accelerator(key, flags));
  }
  bool CtrlShift(ui::KeyboardCode key) {
    return PressKey(key, ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN);
  }

  void Click(views::Button* button) {
    views::test::ButtonTestApi(button).NotifyClick(ui::MouseEvent(
        ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
        ui::EventTimeForNow(), ui::EF_LEFT_MOUSE_BUTTON, 0));
  }

  raw_ptr<TabModelService> service_ = nullptr;
  std::string home_;
  std::optional<gfx::AnimationTestApi::PrefersReducedMotionResetter>
      reduced_motion_;
};

// With one Workspace the icons are hidden and only "New workspace" shows.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       OneWorkspaceShowsOnlyNewWorkspace) {
  AerieWorkspaceSwitcher* switcher = sidebar()->workspace_switcher();
  ASSERT_TRUE(switcher);
  EXPECT_FALSE(switcher->icons()->GetVisible());
  EXPECT_TRUE(switcher->new_button()->GetVisible());
  EXPECT_TRUE(switcher->new_button()->GetEnabled());
  AddWorkspace("Work");
  EXPECT_TRUE(switcher->icons()->GetVisible());
  EXPECT_EQ(switcher->icon_buttons().size(), 2u);
}

// "New workspace" makes "Workspace N" and goes there; at nine it refuses.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       NewWorkspaceStopsAtNine) {
  AerieWorkspaceSwitcher* switcher = sidebar()->workspace_switcher();
  Click(switcher->new_button());
  ASSERT_EQ(model()->workspaces().size(), 2u);
  EXPECT_EQ(model()->workspaces()[1].name, "Workspace 2");
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), model()->workspaces()[1].id);
  sidebar()->EndPaneSlideForTesting();
  while (model()->workspaces().size() < 9u) {
    AddWorkspace("More");
  }
  EXPECT_FALSE(switcher->new_button()->GetEnabled());
  sidebar()->CreateWorkspace();
  EXPECT_EQ(model()->workspaces().size(), 9u);
  // The model refuses a tenth too, whatever the UI does.
  EXPECT_TRUE(service_->AddWorkspace("Tenth", "dusk").empty());
}

// Tabs in two Workspaces; a click on an icon switches, the lists follow, and
// the selected tab is one of the Workspace's own.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       ClickSwitchesAndTheListsFollow) {
  const std::string work = AddWorkspace("Work");
  const std::string home_tab = OpenIn(home_, "/title1.html");
  const std::string work_tab = OpenIn(work, "/title2.html");
  // Opening a tab in Work selected it, and the window followed.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return sidebar()->ActiveWorkspaceId() == work; }));
  sidebar()->EndPaneSlideForTesting();
  EXPECT_EQ(TodayRows(), std::vector<std::string>{work_tab});

  Click(sidebar()->workspace_switcher()->icon_buttons()[0]);
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  EXPECT_EQ(ActiveTabWorkspace(), home_);
  const std::vector<std::string> home_rows = TodayRows();
  EXPECT_NE(std::ranges::find(home_rows, home_tab), home_rows.end());
  EXPECT_EQ(std::ranges::find(home_rows, work_tab), home_rows.end());
  EXPECT_EQ(sidebar()->workspace_switcher()->active_id(), home_);

  Click(sidebar()->workspace_switcher()->icon_buttons()[1]);
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), work);
  EXPECT_EQ(ActiveTabWorkspace(), work);
  EXPECT_EQ(TodayRows(), std::vector<std::string>{work_tab});

  // A new tab of the window opens in the active Workspace.
  chrome::ExecuteCommand(browser(), IDC_NEW_TAB);
  EXPECT_EQ(ActiveTabWorkspace(), work);
}

// Ctrl+Shift+1 to 9 pick by order, Ctrl+Shift+[ and ] step, and the ends do
// not wrap.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       ShortcutsSwitchAndTheEndsDoNotWrap) {
  const std::string b = AddWorkspace("B");
  const std::string c = AddWorkspace("C");
  EXPECT_TRUE(CtrlShift(ui::VKEY_3));
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), c);
  EXPECT_EQ(ActiveTabWorkspace(), c);
  // The last Workspace: ] goes nowhere.
  EXPECT_TRUE(CtrlShift(ui::VKEY_OEM_6));
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), c);
  EXPECT_TRUE(CtrlShift(ui::VKEY_OEM_4));
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), b);
  EXPECT_TRUE(CtrlShift(ui::VKEY_OEM_4));
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  // The first Workspace: [ goes nowhere.
  EXPECT_TRUE(CtrlShift(ui::VKEY_OEM_4));
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  EXPECT_TRUE(CtrlShift(ui::VKEY_OEM_6));
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), b);
  // A number with no Workspace does nothing.
  EXPECT_TRUE(CtrlShift(ui::VKEY_9));
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), b);
  EXPECT_TRUE(CtrlShift(ui::VKEY_1));
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
}

// The frame tint and the focus ring of the address field (the mixer's accent)
// follow the window's active Workspace at once (docs/sidebar-design.md
// "Switching"): a switch by shortcut to a Workspace of another colour paints
// the frame in that colour, and back.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       FrameAndAccentFollowTheActiveWorkspace) {
  FrameTintView* tint = browser_view()->frame_tint_view_for_testing();
  ASSERT_TRUE(tint);
  ASSERT_EQ(model()->home_workspace().colour, "dusk");
  const std::string work = AddWorkspace("Work");
  ASSERT_EQ(model()->GetWorkspace(work)->colour, "tide");
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  EXPECT_EQ(tint->inputs_for_testing().colour, "dusk");
  EXPECT_EQ(aerie_color::GetActiveLook().colour, "dusk");
  const SkColor dusk_ring = browser_view()->GetColorProvider()->GetColor(
      ui::kColorFocusableBorderFocused);

  EXPECT_TRUE(CtrlShift(ui::VKEY_2));
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), work);
  EXPECT_EQ(tint->inputs_for_testing().colour, "tide");
  EXPECT_EQ(aerie_color::GetActiveLook().colour, "tide");
  EXPECT_NE(browser_view()->GetColorProvider()->GetColor(
                ui::kColorFocusableBorderFocused),
            dusk_ring);

  EXPECT_TRUE(CtrlShift(ui::VKEY_1));
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  EXPECT_EQ(tint->inputs_for_testing().colour, "dusk");
  EXPECT_EQ(aerie_color::GetActiveLook().colour, "dusk");
  EXPECT_EQ(browser_view()->GetColorProvider()->GetColor(
                ui::kColorFocusableBorderFocused),
            dusk_ring);
}

// Mouse back and forward and Alt+Left and Alt+Right are page Back and
// Forward; they never switch Workspace.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       BackAndForwardNeverSwitch) {
  const std::string work = AddWorkspace("Work");
  OpenIn(work, "/title1.html");
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return sidebar()->ActiveWorkspaceId() == work; }));
  ASSERT_TRUE(content::WaitForLoadStop(strip()->GetActiveWebContents()));
  ASSERT_TRUE(content::NavigateToURL(
      strip()->GetActiveWebContents(),
      embedded_test_server()->GetURL("/title2.html")));
  // Alt+Left and Alt+Right, as keys.
  PressKey(ui::VKEY_LEFT, ui::EF_ALT_DOWN);
  content::WaitForLoadStop(strip()->GetActiveWebContents());
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), work);
  PressKey(ui::VKEY_RIGHT, ui::EF_ALT_DOWN);
  content::WaitForLoadStop(strip()->GetActiveWebContents());
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), work);
  // The mouse's back and forward buttons run the same commands.
  chrome::ExecuteCommand(browser(), IDC_BACK);
  content::WaitForLoadStop(strip()->GetActiveWebContents());
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), work);
  chrome::ExecuteCommand(browser(), IDC_FORWARD);
  content::WaitForLoadStop(strip()->GetActiveWebContents());
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), work);
  EXPECT_EQ(ActiveTabWorkspace(), work);
}

// The slide reads the animators: two layers animate a transform, the incoming
// pane and the copy of the outgoing one, and nothing else does.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       OnlyTheTwoPanesAnimateTheirTransform) {
  gfx::ScopedAnimationDurationScaleMode normal(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  const std::string work = AddWorkspace("Work");
  OpenIn(work, "/title2.html");
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return sidebar()->ActiveWorkspaceId() == work; }));
  sidebar()->EndPaneSlideForTesting();
  browser_view()->GetWidget()->LayoutRootViewIfNecessary();

  sidebar()->SwitchToWorkspace(home_);

  ASSERT_TRUE(sidebar()->pane_slide_running());
  ui::Layer* incoming = sidebar()->workspace_pane()->layer();
  ui::Layer* outgoing = sidebar()->outgoing_pane_layer_for_testing();
  ASSERT_TRUE(incoming);
  ASSERT_TRUE(outgoing);
  ui::Layer* root = browser_view()->GetWidget()->GetLayer();
  EXPECT_EQ(LayersAnimating(root, ui::LayerAnimationElement::TRANSFORM),
            (std::set<ui::Layer*>{incoming, outgoing}));
  // A transform only: no opacity moves. Home comes before Work, so the strip
  // moves right by one pane width.
  EXPECT_TRUE(
      LayersAnimating(root, ui::LayerAnimationElement::OPACITY).empty());
  EXPECT_EQ(outgoing->GetTargetTransform().To2dTranslation().x(),
            sidebar()->workspace_pane()->width());
  EXPECT_TRUE(incoming->GetTargetTransform().IsIdentity());
  // When it ends, the copy is gone and the pane is back in place.
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !sidebar()->pane_slide_running(); }));
  EXPECT_TRUE(incoming->transform().IsIdentity());
}

// A restored archived tab goes back to its own Workspace, and the window
// switches there first.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       ARestoredArchivedTabGoesBackToItsWorkspace) {
  const std::string work = AddWorkspace("Work");
  const std::string tab = OpenIn(work, "/title1.html");
  tabs::TabInterface* live = service_->adapter()->TabForRecord(tab);
  ASSERT_TRUE(live);
  ASSERT_TRUE(content::WaitForLoadStop(live->GetContents()));
  // Back home, so that the tab is in a Workspace the window does not show.
  sidebar()->SwitchToWorkspace(home_);
  sidebar()->EndPaneSlideForTesting();
  aerie_tab_model::TabArchiver* archiver =
      aerie_tab_model::TabArchiverFactory::GetForProfile(
          browser()->GetProfile());
  ASSERT_TRUE(archiver);
  ASSERT_TRUE(archiver->Archive(live));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !service_->adapter()->TabForRecord(tab); }));
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), home_);

  content::WebContents* restored = archiver->Restore(tab, browser());
  ASSERT_TRUE(restored);
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), work);
  ASSERT_TRUE(model()->GetTab(tab));
  EXPECT_EQ(model()->GetTab(tab)->workspace_id, work);
  EXPECT_EQ(service_->WorkspaceOfTab(
                tabs::TabInterface::GetFromContents(restored)),
            work);
  EXPECT_EQ(ActiveTabWorkspace(), work);
}

// Removing a Workspace closes its tabs and goes through EraseWorkspaceData:
// no tab, record, list entry or Workspace record is left.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       RemovingAWorkspaceLeavesNothingBehind) {
  const std::string work = AddWorkspace("Work");
  const std::string tab = OpenIn(work, "/title1.html");
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return sidebar()->ActiveWorkspaceId() == work; }));
  sidebar()->EndPaneSlideForTesting();
  const aerie_workspaces::WorkspaceId id =
      *aerie_workspaces::WorkspaceId::FromString(work);
  ASSERT_TRUE(
      aerie_workspaces::WorkspaceList(browser()->GetProfile()->GetPrefs())
          .Contains(id));

  // Never the home Workspace.
  EXPECT_FALSE(service_->RemoveWorkspace(home_, base::DoNothing()));
  base::test::TestFuture<void> done;
  ASSERT_TRUE(service_->RemoveWorkspace(work, done.GetCallback()));
  ASSERT_TRUE(done.Wait());

  // The window went to the neighbour first.
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  EXPECT_EQ(model()->GetWorkspace(work), nullptr);
  EXPECT_EQ(model()->GetTab(tab), nullptr);
  EXPECT_EQ(service_->adapter()->TabForRecord(tab), nullptr);
  for (int i = 0; i < strip()->count(); ++i) {
    EXPECT_NE(service_->WorkspaceOfTab(strip()->GetTabAtIndex(i)), work);
  }
  EXPECT_FALSE(
      aerie_workspaces::WorkspaceList(browser()->GetProfile()->GetPrefs())
          .Contains(id));
  EXPECT_FALSE(sidebar()->workspace_switcher()->icons()->GetVisible());
}
