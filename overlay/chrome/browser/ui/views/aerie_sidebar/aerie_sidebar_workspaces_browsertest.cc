// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Browser tests of switching between many Workspaces from the sidebar (issue
// #349, docs/sidebar-design.md "Switcher" and "Switching"): tabs in two
// Workspaces; a switch by click, by Ctrl+Shift+1 to 9 and by Ctrl+Shift+[ and
// ]; no wrap-around; page Back and Forward, and the mouse's back and forward
// buttons, never switch; the rail stacks the switcher in its column; only the
// two tab-list panes animate a transform; a restored archived tab goes back to
// its Workspace, or stays in the window's when its own is gone; the tabs of a
// Workspace the window does not show load nothing at startup; and removing a
// Workspace leaves nothing behind. "Move to workspace" in a tab's menu and in
// the menu of a selection (issue #351): hidden with one Workspace, and a move
// lands the tabs at the end of the target's Today as new tabs in its partition.
// The Workspace badge on the Recent tabs cards and the Archive rows only.

#include <optional>
#include <set>
#include <string>
#include <vector>

#include "base/functional/callback_helpers.h"
#include "base/test/run_until.h"
#include "base/test/test_future.h"
#include "base/time/time.h"
#include "base/uuid.h"
#include "chrome/app/chrome_command_ids.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/restore_pass.h"
#include "chrome/browser/aerie_tab_model/tab_archiver.h"
#include "chrome/browser/aerie_tab_model/tab_archiver_factory.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/prefs/session_startup_pref.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/browser_commands.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/color/aerie/aerie_color_mixer.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/aerie_frame/frame_tint_view.h"
#include "chrome/browser/ui/views/aerie_look/sidebar_look_controller.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_archive_button.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_archive_controller.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_archive_panel.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_context_menu.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_recent_tabs.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_recent_tabs_overlay.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_view.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_workspace_badge.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_workspace_switcher.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "components/aerie_sidebar/aerie_sidebar_prefs.h"
#include "components/aerie_tab_model/archive.h"
#include "components/aerie_tab_model/folder_tree.h"
#include "components/aerie_tab_model/pinned_tabs.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_types.h"
#include "components/aerie_workspaces/workspace_id.h"
#include "components/aerie_workspaces/workspace_list.h"
#include "components/aerie_workspaces/workspace_partition.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/security_principal.h"
#include "content/public/browser/site_instance.h"
#include "content/public/browser/storage_partition_config.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "content/public/test/browser_test_utils.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/aura/window.h"
#include "ui/aura/window_tree_host.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_element.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/test/layer_animator_test_controller.h"
#include "ui/events/event.h"
#include "ui/events/event_utils.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/events/test/event_generator.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/controls/button/button.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/menu/menu_item_view.h"
#include "ui/views/controls/menu/submenu_view.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/test/views_test_utils.h"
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

  // The mouse's back or forward button (`button` is ui::EF_BACK_MOUSE_BUTTON
  // or ui::EF_FORWARD_MOUSE_BUTTON), pressed and released over the middle of
  // `view`: real events through the window, as a mouse sends them.
  // The headless test window is a few hundred px wide and a few tall, too
  // small for a column of rows; a real window size is what the layout is for.
  void UseARealWindowSize() {
    browser_view()->GetWidget()->SetBounds(gfx::Rect(0, 0, 1100, 750));
    views::test::RunScheduledLayout(browser_view());
  }

  void PressMouseButtonOver(views::View* view, int button) {
    views::Widget* widget = browser_view()->GetWidget();
    ui::test::EventGenerator generator(
        widget->GetNativeWindow()->GetRootWindow(), widget->GetNativeWindow());
    generator.MoveMouseRelativeTo(
        widget->GetNativeWindow(),
        view->GetBoundsInScreen().CenterPoint() -
            widget->GetWindowBoundsInScreen().OffsetFromOrigin());
    generator.PressButton(button);
    generator.ReleaseButton(button);
    base::RunLoop().RunUntilIdle();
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
  // Selecting a tab never switches the window (maintainer, 2026-12-09): it
  // goes to Work by the switcher.
  sidebar()->SwitchToWorkspace(work);
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), work);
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

// Workspaces are off in an Incognito window (ADR 0006, constraint 9): the
// sidebar does not take Ctrl+Shift+[ and ], and the window does not switch,
// even though the off-the-record profile has a Tab Model of its own.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       IncognitoWindowGetsNoWorkspaceKeys) {
  BrowserWindowInterface* incognito = CreateIncognitoBrowser();
  TabModelService* incognito_service =
      aerie_tab_model::TabModelServiceFactory::GetForProfile(
          incognito->GetProfile());
  ASSERT_TRUE(incognito_service);
  TabModel* incognito_model = incognito_service->model();
  ASSERT_TRUE(base::test::RunUntil([&] { return incognito_service->loaded(); }));
  // A second Workspace in that model, so that ] would have somewhere to go.
  ASSERT_FALSE(incognito_service->AddWorkspace("Other", "tide").empty());
  const std::string before =
      incognito_model->active_workspace_id(incognito->GetSessionID().id());

  views::FocusManager* focus =
      BrowserView::GetBrowserViewForBrowser(incognito)->GetFocusManager();
  const int ctrl_shift = ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN;
  EXPECT_FALSE(focus->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_OEM_6, ctrl_shift)));
  EXPECT_FALSE(focus->ProcessAccelerator(
      ui::Accelerator(ui::VKEY_OEM_4, ctrl_shift)));
  EXPECT_EQ(
      incognito_model->active_workspace_id(incognito->GetSessionID().id()),
      before);
  // Nor does its sidebar show the switcher.
  AerieSidebarView* incognito_sidebar = FindDescendant<AerieSidebarView>(
      BrowserView::GetBrowserViewForBrowser(incognito)
          ->vertical_tab_strip_region_view_for_testing());
  if (incognito_sidebar) {
    EXPECT_FALSE(incognito_sidebar->workspace_switcher()->GetVisible());
  }
  // The regular window still has the keys.
  AddWorkspace("Work");
  EXPECT_TRUE(CtrlShift(ui::VKEY_OEM_6));
}

// Tab cycling stays inside the Workspace the window shows (maintainer,
// 2026-12-09): Ctrl+Tab, Ctrl+Shift+Tab, Ctrl+PageDown and Ctrl+PageUp go
// round the shown Workspace's tabs in the strip order, step over the tabs of
// another Workspace and never switch the window. The recent tabs switcher
// shows only the shown Workspace's tabs.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       TabCyclingStaysInsideTheActiveWorkspace) {
  const std::string work = AddWorkspace("Work");
  OpenIn(work, "/title1.html");
  OpenIn(home_, "/title2.html");
  OpenIn(work, "/title3.html");
  sidebar()->SwitchToWorkspace(home_);
  sidebar()->EndPaneSlideForTesting();
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  std::vector<int> home_tabs;
  for (int i = 0; i < strip()->count(); ++i) {
    if (service_->WorkspaceOfTab(strip()->GetTabAtIndex(i)) == home_) {
      home_tabs.push_back(i);
    }
  }
  ASSERT_EQ(home_tabs.size(), 2u);
  ASSERT_EQ(strip()->count(), 4);
  strip()->ActivateTabAt(home_tabs[0]);

  // Along the tab order, as with the recent tabs switcher off.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      aerie_sidebar::kRecentTabSwitcherPref, false);
  const struct {
    ui::KeyboardCode key;
    int flags;
  } kKeys[] = {
      {ui::VKEY_TAB, ui::EF_CONTROL_DOWN},
      {ui::VKEY_TAB, ui::EF_CONTROL_DOWN | ui::EF_SHIFT_DOWN},
      {ui::VKEY_NEXT, ui::EF_CONTROL_DOWN},
      {ui::VKEY_PRIOR, ui::EF_CONTROL_DOWN},
  };
  for (const auto& press : kKeys) {
    for (int round = 0; round < 3; ++round) {
      SCOPED_TRACE(testing::Message() << press.key << " " << press.flags
                                      << " round " << round);
      const int before = strip()->active_index();
      EXPECT_TRUE(PressKey(press.key, press.flags));
      // The other home tab, every time: never a tab of Work.
      EXPECT_NE(strip()->active_index(), before);
      EXPECT_NE(std::ranges::find(home_tabs, strip()->active_index()),
                home_tabs.end());
      EXPECT_EQ(ActiveTabWorkspace(), home_);
      EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
    }
  }

  // In Work, the same keys stay among Work's tabs.
  sidebar()->SwitchToWorkspace(work);
  sidebar()->EndPaneSlideForTesting();
  for (int round = 0; round < 3; ++round) {
    EXPECT_TRUE(PressKey(ui::VKEY_NEXT, ui::EF_CONTROL_DOWN));
    EXPECT_EQ(ActiveTabWorkspace(), work);
    EXPECT_EQ(sidebar()->ActiveWorkspaceId(), work);
  }

  // The recent tabs switcher: its cards are Work's two tabs only.
  browser()->GetProfile()->GetPrefs()->SetBoolean(
      aerie_sidebar::kRecentTabSwitcherPref, true);
  EXPECT_TRUE(PressKey(ui::VKEY_TAB, ui::EF_CONTROL_DOWN));
  ASSERT_TRUE(sidebar()->recent_tabs()->showing());
  ASSERT_TRUE(sidebar()->recent_tabs()->overlay());
  EXPECT_EQ(sidebar()->recent_tabs()->overlay()->card_count(), 2u);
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
  sidebar()->SwitchToWorkspace(work);
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), work);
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
  EXPECT_EQ(ActiveTabWorkspace(), work);
}

// The mouse's back and forward buttons (3 and 4), as real mouse events over
// the sidebar and over the switcher's icons, never switch Workspace: not even
// over the icon of another Workspace, which a left click would pick.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       MouseBackAndForwardButtonsNeverSwitch) {
  const std::string work = AddWorkspace("Work");
  AddWorkspace("Side");
  OpenIn(work, "/title1.html");
  sidebar()->SwitchToWorkspace(work);
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), work);
  sidebar()->EndPaneSlideForTesting();
  UseARealWindowSize();
  AerieWorkspaceSwitcher* switcher = sidebar()->workspace_switcher();
  ASSERT_EQ(switcher->icon_buttons().size(), 3u);

  std::vector<views::View*> targets = {sidebar(), switcher};
  for (views::Button* icon : switcher->icon_buttons()) {
    targets.push_back(icon);
  }
  for (views::View* target : targets) {
    for (int button : {ui::EF_BACK_MOUSE_BUTTON, ui::EF_FORWARD_MOUSE_BUTTON}) {
      SCOPED_TRACE(std::string(target->GetClassName()) + " " +
                   (button == ui::EF_BACK_MOUSE_BUTTON ? "back" : "forward"));
      ASSERT_FALSE(target->GetBoundsInScreen().IsEmpty());
      PressMouseButtonOver(target, button);
      EXPECT_EQ(sidebar()->ActiveWorkspaceId(), work);
      EXPECT_EQ(ActiveTabWorkspace(), work);
      EXPECT_EQ(switcher->active_id(), work);
    }
  }
}

// In the collapsed rail the switcher is a column inside the 56 px sidebar: one
// icon per row and "New workspace" after them, even with nine Workspaces
// (docs/sidebar-design.md, "Densities").
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       TheRailStacksTheSwitcherInsideTheColumn) {
  while (model()->workspaces().size() < aerie_tab_model::kMaxWorkspaces) {
    AddWorkspace("More");
  }
  UseARealWindowSize();
  PrefService* prefs = browser()->GetProfile()->GetPrefs();
  prefs->SetBoolean(aerie_sidebar::kVisiblePref, true);
  prefs->SetString(aerie_sidebar::kDensityPref, "rail");
  ASSERT_TRUE(base::test::RunUntil([&] {
    views::test::RunScheduledLayout(browser_view());
    return browser_view()->vertical_tab_strip_region_view_for_testing()
               ->width() == aerie::tokens::kSizeRailWidth;
  }));
  views::test::RunScheduledLayout(browser_view());

  AerieWorkspaceSwitcher* switcher = sidebar()->workspace_switcher();
  EXPECT_TRUE(switcher->vertical());
  const gfx::Rect column = sidebar()->GetBoundsInScreen();
  EXPECT_LE(column.width(), aerie::tokens::kSizeRailWidth);
  std::vector<views::View*> buttons;
  for (views::Button* icon : switcher->icon_buttons()) {
    buttons.push_back(icon);
  }
  ASSERT_EQ(buttons.size(), aerie_tab_model::kMaxWorkspaces);
  buttons.push_back(switcher->new_button());
  for (size_t i = 0; i < buttons.size(); ++i) {
    SCOPED_TRACE(i);
    const gfx::Rect bounds = buttons[i]->GetBoundsInScreen();
    EXPECT_TRUE(buttons[i]->GetVisible());
    EXPECT_FALSE(bounds.IsEmpty());
    EXPECT_TRUE(column.Contains(bounds))
        << bounds.ToString() << " not in " << column.ToString();
    if (i > 0) {
      // One per row, in order.
      EXPECT_GE(bounds.y(), buttons[i - 1]->GetBoundsInScreen().bottom());
    }
  }

  // Out of the rail it is a row again.
  prefs->SetString(aerie_sidebar::kDensityPref, "comfortable");
  views::test::RunScheduledLayout(browser_view());
  EXPECT_FALSE(switcher->vertical());
}

// The slide reads the animators: two layers animate a transform, the incoming
// pane and the copy of the outgoing one, and nothing else does.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       OnlyTheTwoPanesAnimateTheirTransform) {
  gfx::ScopedAnimationDurationScaleMode normal(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  const std::string work = AddWorkspace("Work");
  OpenIn(work, "/title2.html");
  sidebar()->SwitchToWorkspace(work);
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), work);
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
  // A transform only: no pane's opacity moves. The one layer that fades is the
  // copy of the whole window that the look crossfade keeps (issue #351), as
  // the two Workspaces have different colours. Home comes before Work, so the
  // strip moves right by one pane width.
  ui::Layer* look_copy = browser_view()
                             ->frame_tint_view_for_testing()
                             ->look_controller()
                             ->crossfade_for_testing()
                             .snapshot_layer_for_testing();
  ASSERT_TRUE(look_copy);
  EXPECT_EQ(LayersAnimating(root, ui::LayerAnimationElement::OPACITY),
            (std::set<ui::Layer*>{look_copy}));
  EXPECT_EQ(outgoing->GetTargetTransform().To2dTranslation().x(),
            sidebar()->workspace_pane()->width());
  EXPECT_TRUE(incoming->GetTargetTransform().IsIdentity());
  // Step both animators past the slide's duration (a step to exactly the
  // duration can fall short by a few microseconds): the pane is back in place
  // and no layer animates a transform any more. The copy can already be gone
  // if the slide's timer fired, so it is read again.
  const base::TimeDelta past_the_end =
      base::Milliseconds(aerie::tokens::GetDurationMs(
          aerie::tokens::MotionDuration::kWorkspaceSwitch, false)) +
      base::Milliseconds(50);
  ui::LayerAnimatorTestController incoming_controller(incoming->GetAnimator());
  incoming_controller.StartThreadedAnimationsIfNeeded();
  incoming_controller.Step(past_the_end);
  if (ui::Layer* copy = sidebar()->outgoing_pane_layer_for_testing()) {
    ui::LayerAnimatorTestController outgoing_controller(copy->GetAnimator());
    outgoing_controller.StartThreadedAnimationsIfNeeded();
    outgoing_controller.Step(past_the_end);
    EXPECT_EQ(copy->transform().To2dTranslation().x(),
              sidebar()->workspace_pane()->width());
  }
  EXPECT_TRUE(incoming->transform().IsIdentity());
  EXPECT_TRUE(
      LayersAnimating(root, ui::LayerAnimationElement::TRANSFORM).empty());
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

// An archived tab whose Workspace is gone (data from elsewhere: removing a
// Workspace removes its archived records too) opens in the window's current
// Workspace: the window does not switch, the tab is made in the storage
// partition of the Workspace the window shows, and its record moves to that
// Workspace, so its row shows in the sidebar's list.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       AnArchivedTabOfAGoneWorkspaceOpensInTheCurrentOne) {
  const std::string work = AddWorkspace("Work");
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  content::WebContents* home_contents = strip()->GetActiveWebContents();
  ASSERT_TRUE(home_contents);
  ASSERT_EQ(ActiveTabWorkspace(), home_);

  const std::string gone = base::Uuid::GenerateRandomV4().AsLowercaseString();
  ASSERT_FALSE(model()->GetWorkspace(gone));
  aerie_tab_model::TabRecord record;
  record.workspace_id = gone;
  record.section = Section::kToday;
  const std::string tab = model()->AddTab(std::move(record));
  ASSERT_FALSE(tab.empty());
  const std::string url = embedded_test_server()->GetURL("/title1.html").spec();
  aerie_tab_model::ArchiveData data;
  data.url = url;
  data.title = "Title 1";
  data.entries = {{url, "Title 1"}};
  ASSERT_TRUE(
      aerie_tab_model::ArchiveTab(*model(), tab, data, base::Time::Now()));

  aerie_tab_model::TabArchiver* archiver =
      aerie_tab_model::TabArchiverFactory::GetForProfile(
          browser()->GetProfile());
  ASSERT_TRUE(archiver);
  content::WebContents* restored = archiver->Restore(tab, browser());
  ASSERT_TRUE(restored);
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  EXPECT_NE(sidebar()->ActiveWorkspaceId(), work);
  EXPECT_EQ(strip()->GetActiveWebContents(), restored);
  EXPECT_EQ(restored->GetSiteInstance()
                ->GetSecurityPrincipal()
                .GetStoragePartitionConfig(),
            home_contents->GetSiteInstance()
                ->GetSecurityPrincipal()
                .GetStoragePartitionConfig());
  const aerie_tab_model::TabRecord* restored_record = model()->GetTab(tab);
  ASSERT_TRUE(restored_record);
  EXPECT_EQ(restored_record->workspace_id, home_);
  EXPECT_FALSE(restored_record->archived_at);
  const std::vector<std::string> rows = TodayRows();
  EXPECT_NE(std::ranges::find(rows, tab), rows.end());
}

// Removing a Workspace closes its tabs and goes through EraseWorkspaceData:
// no tab, record, list entry or Workspace record is left.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       RemovingAWorkspaceLeavesNothingBehind) {
  const std::string work = AddWorkspace("Work");
  const std::string tab = OpenIn(work, "/title1.html");
  sidebar()->SwitchToWorkspace(work);
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), work);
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

// The tabs of a Workspace that the window does not show load nothing at
// startup (issue #349): session restore loads the visible tab only, so the
// Today tabs of Work and of Side come back unloaded while the window shows
// home. Three Workspaces, as the Bench's startup with Workspaces has (issue
// #351). The PRE_ run is the first run; the next one is the restart.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       PRE_InactiveWorkspaceTabsAreNotLoadedAtStartup) {
  SessionStartupPref::SetStartupPref(
      browser()->GetProfile(), SessionStartupPref(SessionStartupPref::LAST));
  const std::string work = AddWorkspace("Work");
  const std::string side = AddWorkspace("Side");
  for (const auto& [workspace, path] :
       std::vector<std::pair<std::string, std::string>>{
           {work, "/title1.html"}, {work, "/title2.html"},
           {side, "/title3.html"}, {side, "/title1.html"},
           {home_, "/simple.html"}}) {
    tabs::TabInterface* tab =
        service_->adapter()->TabForRecord(OpenIn(workspace, path));
    ASSERT_TRUE(tab);
    // Committed, so that the session has the page to bring back.
    ASSERT_TRUE(base::test::RunUntil([&] {
      return tab->GetContents()->GetLastCommittedURL().path() == path;
    }));
  }
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return sidebar()->ActiveWorkspaceId() == home_; }));
  ASSERT_EQ(ActiveTabWorkspace(), home_);
  // Let the ids reach the session service before the browser is shut down.
  base::RunLoop().RunUntilIdle();
}

IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       InactiveWorkspaceTabsAreNotLoadedAtStartup) {
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return service_->restore_pass()->finished(); }));
  std::string work;
  std::string side;
  for (const aerie_tab_model::Workspace& workspace : model()->workspaces()) {
    if (workspace.name == "Work") {
      work = workspace.id;
    } else if (workspace.name == "Side") {
      side = workspace.id;
    }
  }
  ASSERT_FALSE(work.empty());
  ASSERT_FALSE(side.empty());
  // A restart starts on the home Workspace, where the selected tab is.
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  EXPECT_EQ(ActiveTabWorkspace(), home_);

  std::vector<tabs::TabInterface*> work_tabs;
  std::vector<tabs::TabInterface*> side_tabs;
  for (int i = 0; i < strip()->count(); ++i) {
    tabs::TabInterface* tab = strip()->GetTabAtIndex(i);
    if (service_->WorkspaceOfTab(tab) == work) {
      work_tabs.push_back(tab);
    } else if (service_->WorkspaceOfTab(tab) == side) {
      side_tabs.push_back(tab);
    }
  }
  ASSERT_EQ(work_tabs.size(), 2u);
  ASSERT_EQ(side_tabs.size(), 2u);
  // Give a loader that would start them the time to do it.
  base::RunLoop().RunUntilIdle();
  for (const auto* tabs_of : {&work_tabs, &side_tabs}) {
    for (tabs::TabInterface* tab : *tabs_of) {
      // Never loaded: the restored entries wait for a reload, and nothing
      // loads.
      EXPECT_TRUE(tab->GetContents()->GetController().NeedsReload());
      EXPECT_FALSE(tab->GetContents()->IsLoading());
    }
  }

  // Switching there loads the tab it selects, and only that one.
  sidebar()->SwitchToWorkspace(work);
  sidebar()->EndPaneSlideForTesting();
  tabs::TabInterface* selected = strip()->GetActiveTab();
  ASSERT_NE(std::ranges::find(work_tabs, selected), work_tabs.end());
  ASSERT_TRUE(base::test::RunUntil([&] {
    return !selected->GetContents()->GetController().NeedsReload();
  }));
  for (tabs::TabInterface* tab : work_tabs) {
    if (tab != selected) {
      EXPECT_TRUE(tab->GetContents()->GetController().NeedsReload());
    }
  }
  // Side's tabs still wait.
  for (tabs::TabInterface* tab : side_tabs) {
    EXPECT_TRUE(tab->GetContents()->GetController().NeedsReload());
  }
}

// The switcher is one Tab stop, on the selected icon, and the arrow keys move
// between the icons (docs/sidebar-design.md, "Focus order").
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       TabPassesTheSwitcherInOneStopAndArrowsMoveInside) {
  const std::string work = AddWorkspace("Work");
  AddWorkspace("Side");
  sidebar()->SwitchToWorkspace(work);
  sidebar()->EndPaneSlideForTesting();
  UseARealWindowSize();
  AerieWorkspaceSwitcher* switcher = sidebar()->workspace_switcher();
  const std::vector<views::Button*> icons = switcher->icon_buttons();
  ASSERT_EQ(icons.size(), 3u);
  views::FocusManager* focus = browser_view()->GetFocusManager();
  auto press = [&](ui::KeyboardCode key, int flags) {
    ui::KeyEvent event(ui::EventType::kKeyPressed, key, flags);
    focus->OnKeyEvent(event);
  };

  // Shift+Tab from "New workspace" lands on the selected icon, the second,
  // and the next Shift+Tab leaves the switcher.
  switcher->new_button()->RequestFocus();
  ASSERT_EQ(focus->GetFocusedView(), switcher->new_button());
  press(ui::VKEY_TAB, ui::EF_SHIFT_DOWN);
  EXPECT_EQ(focus->GetFocusedView(), icons[1]);
  press(ui::VKEY_TAB, ui::EF_SHIFT_DOWN);
  views::View* before = focus->GetFocusedView();
  ASSERT_TRUE(before);
  EXPECT_FALSE(switcher->Contains(before));

  // Tab from there comes in on the selected icon and leaves on the next press.
  press(ui::VKEY_TAB, ui::EF_NONE);
  EXPECT_EQ(focus->GetFocusedView(), icons[1]);
  press(ui::VKEY_TAB, ui::EF_NONE);
  EXPECT_EQ(focus->GetFocusedView(), switcher->new_button());

  // The arrows move between the icons and do not switch.
  icons[1]->RequestFocus();
  press(ui::VKEY_RIGHT, ui::EF_NONE);
  EXPECT_EQ(focus->GetFocusedView(), icons[2]);
  press(ui::VKEY_LEFT, ui::EF_NONE);
  EXPECT_EQ(focus->GetFocusedView(), icons[1]);
  press(ui::VKEY_LEFT, ui::EF_NONE);
  EXPECT_EQ(focus->GetFocusedView(), icons[0]);
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), work);

  // Tab from an icon that is not the selected one leaves the switcher too.
  press(ui::VKEY_TAB, ui::EF_NONE);
  EXPECT_EQ(focus->GetFocusedView(), switcher->new_button());
}

// "Move to workspace" (issue #351).
using MenuCommand = AerieSidebarContextMenu::Command;

// The Workspace whose storage partition `contents` runs in; nullopt for the
// default partition.
std::optional<std::string> PartitionWorkspaceOf(content::WebContents* contents) {
  return aerie_workspaces::AerieWorkspacePartition::WorkspaceIdOf(
      contents->GetSiteInstance()
          ->GetSecurityPrincipal()
          .GetStoragePartitionConfig());
}

// The single-Workspace rule: a tab's menu has no "Move to workspace" with one
// Workspace. With two, the list has the other one, by name.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       MoveToWorkspaceIsHiddenWithOneWorkspace) {
  const std::string tab = OpenIn(home_, "/title1.html");
  sidebar()->ShowRowContextMenuForTesting(tab);
  ASSERT_TRUE(sidebar()->context_menu());
  EXPECT_FALSE(sidebar()->context_menu()->item(MenuCommand::kMoveToWorkspaceList));
  EXPECT_TRUE(sidebar()->context_menu()->item(MenuCommand::kClose));
  sidebar()->CloseContextMenuForTesting();

  const std::string work = AddWorkspace("Work");
  sidebar()->ShowRowContextMenuForTesting(tab);
  AerieSidebarContextMenu* menu = sidebar()->context_menu();
  ASSERT_TRUE(menu);
  views::MenuItemView* list = menu->item(MenuCommand::kMoveToWorkspaceList);
  ASSERT_TRUE(list);
  EXPECT_TRUE(menu->IsCommandEnabled(MenuCommand::kMoveToWorkspaceList));
  ASSERT_TRUE(list->HasSubmenu());
  ASSERT_EQ(list->GetSubmenu()->GetMenuItems().size(), 1u);
  EXPECT_EQ(list->GetSubmenu()->GetMenuItems()[0]->title(), u"Work");
  EXPECT_EQ(menu->WorkspaceIdForCommand(
                AerieSidebarContextMenu::MoveToWorkspaceCommand(0)),
            work);
  sidebar()->CloseContextMenuForTesting();
}

// A move through the menu: the tab lands at the end of the target Workspace's
// Today as a new tab made in that Workspace's partition, and the old tab, with
// its WebContents, is closed: nothing is re-parented (ADR 0006, constraint 2).
// The window stays on the Workspace it shows.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       MoveThroughTheMenuLandsAtTheEndOfTheTargetsToday) {
  const std::string work = AddWorkspace("Work");
  const std::string work_tab = OpenIn(work, "/title3.html");
  const std::string moving = OpenIn(home_, "/title1.html");
  const std::string staying = OpenIn(home_, "/title2.html");
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  // The rows of home without the tab that moves: the window's first tab and
  // `staying`.
  std::vector<std::string> rows_after = TodayRows();
  std::erase(rows_after, moving);
  ASSERT_EQ(rows_after.size(), 2u);
  tabs::TabInterface* old_tab = service_->adapter()->TabForRecord(moving);
  ASSERT_TRUE(old_tab);
  content::WebContents* old_contents = old_tab->GetContents();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return old_contents->GetLastCommittedURL().path() == "/title1.html";
  }));
  ASSERT_EQ(PartitionWorkspaceOf(old_contents), home_);
  content::WebContentsDestroyedWatcher destroyed(old_contents);

  sidebar()->ShowRowContextMenuForTesting(moving);
  AerieSidebarContextMenu* menu = sidebar()->context_menu();
  ASSERT_TRUE(menu);
  ASSERT_EQ(menu->WorkspaceIdForCommand(
                AerieSidebarContextMenu::MoveToWorkspaceCommand(0)),
            work);
  menu->ExecuteCommand(AerieSidebarContextMenu::MoveToWorkspaceCommand(0));
  sidebar()->CloseContextMenuForTesting();
  destroyed.Wait();

  // The old record is gone; the window still shows home, without the tab.
  EXPECT_EQ(model()->GetTab(moving), nullptr);
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  ASSERT_TRUE(base::test::RunUntil([&] { return TodayRows() == rows_after; }));

  // The target's Today ends with the new tab.
  const std::vector<std::string> work_today = aerie_tab_model::SectionTabIds(
      *model(), Section::kToday, work);
  ASSERT_EQ(work_today.size(), 2u);
  EXPECT_EQ(work_today[0], work_tab);
  const std::string landed = work_today[1];
  EXPECT_NE(landed, moving);
  tabs::TabInterface* new_tab = service_->adapter()->TabForRecord(landed);
  ASSERT_TRUE(new_tab);
  content::WebContents* new_contents = new_tab->GetContents();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return new_contents->GetLastCommittedURL().path() == "/title1.html";
  }));
  EXPECT_EQ(PartitionWorkspaceOf(new_contents), work);
  EXPECT_EQ(model()->GetTab(landed)->workspace_id, work);
  // The window never selects a tab of another Workspace.
  EXPECT_EQ(ActiveTabWorkspace(), home_);
}

// The menu of a selection (issue #265) moves every selected tab, in order, to
// the end of the target's Today. The selected tab is one of them: the window
// selects a tab of the Workspace it shows instead.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       MoveToWorkspaceWorksOnASelection) {
  const std::string work = AddWorkspace("Work");
  const std::string first = OpenIn(home_, "/title1.html");
  const std::string second = OpenIn(home_, "/title2.html");
  const std::string third = OpenIn(home_, "/title3.html");
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  // A move reopens the address a tab shows: let the pages commit.
  for (const std::string& id : {first, second, third}) {
    tabs::TabInterface* tab = service_->adapter()->TabForRecord(id);
    ASSERT_TRUE(tab);
    ASSERT_TRUE(content::WaitForLoadStop(tab->GetContents()));
  }
  // The selected tab is `third`; a Shift+click on `second` selects both. The
  // rows are there first (the window's first tab and the three).
  ASSERT_EQ(service_->adapter()->RecordIdForTab(strip()->GetActiveTab()),
            third);
  ASSERT_TRUE(
      base::test::RunUntil([&] { return sidebar()->row_count() == 4u; }));
  sidebar()->SelectRangeTo(second);
  ASSERT_EQ(sidebar()->selected_ids(),
            (std::vector<std::string>{second, third}));

  sidebar()->ShowRowContextMenuForTesting(second);
  AerieSidebarContextMenu* menu = sidebar()->context_menu();
  ASSERT_TRUE(menu);
  ASSERT_TRUE(menu->item(MenuCommand::kMoveToWorkspaceList));
  ASSERT_EQ(menu->WorkspaceIdForCommand(
                AerieSidebarContextMenu::MoveToWorkspaceCommand(0)),
            work);
  menu->ExecuteCommand(AerieSidebarContextMenu::MoveToWorkspaceCommand(0));
  sidebar()->CloseContextMenuForTesting();

  ASSERT_TRUE(base::test::RunUntil([&] {
    return !model()->GetTab(second) && !model()->GetTab(third);
  }));
  EXPECT_TRUE(sidebar()->selected_ids().empty());
  const std::vector<std::string> work_today = aerie_tab_model::SectionTabIds(
      *model(), Section::kToday, work);
  ASSERT_EQ(work_today.size(), 2u);
  std::vector<std::string> paths;
  for (const std::string& id : work_today) {
    tabs::TabInterface* tab = service_->adapter()->TabForRecord(id);
    ASSERT_TRUE(tab);
    ASSERT_TRUE(base::test::RunUntil([&] {
      return !tab->GetContents()->GetLastCommittedURL().is_empty();
    }));
    EXPECT_EQ(PartitionWorkspaceOf(tab->GetContents()), work);
    paths.emplace_back(tab->GetContents()->GetLastCommittedURL().path());
  }
  EXPECT_EQ(paths, (std::vector<std::string>{"/title2.html", "/title3.html"}));
  // The window selected the tab of home it used last of those that stay.
  EXPECT_EQ(sidebar()->ActiveWorkspaceId(), home_);
  EXPECT_EQ(service_->adapter()->RecordIdForTab(strip()->GetActiveTab()),
            first);
}

// The Workspace badge (issue #351): the Workspace's icon and colour on the rows
// of the lists that mix Workspaces, the Recent tabs cards (#269) and the
// Archive panel (#183), and nowhere in the sidebar itself. With one Workspace
// nothing mixes, and no list has a badge.
IN_PROC_BROWSER_TEST_F(AerieSidebarWorkspacesBrowserTest,
                       TheBadgeShowsInRecentTabsAndTheArchiveOnly) {
  OpenIn(home_, "/title1.html");
  OpenIn(home_, "/title2.html");
  // One Workspace: no badge on a card.
  ASSERT_TRUE(PressKey(ui::VKEY_TAB, ui::EF_CONTROL_DOWN));
  ASSERT_TRUE(sidebar()->recent_tabs()->overlay());
  ASSERT_GE(sidebar()->recent_tabs()->overlay()->card_count(), 2u);
  EXPECT_FALSE(sidebar()->recent_tabs()->overlay()->card_at(0)->workspace_badge());
  sidebar()->recent_tabs()->CancelForTesting();

  const std::string work = AddWorkspace("Work");
  ASSERT_TRUE(PressKey(ui::VKEY_TAB, ui::EF_CONTROL_DOWN));
  AerieSidebarRecentTabsOverlay* overlay = sidebar()->recent_tabs()->overlay();
  ASSERT_TRUE(overlay);
  for (size_t i = 0; i < overlay->card_count(); ++i) {
    AerieWorkspaceBadge* badge = overlay->card_at(i)->workspace_badge();
    ASSERT_TRUE(badge) << "card " << i;
    EXPECT_EQ(badge->data().workspace_id, home_);
    EXPECT_EQ(badge->data().name, u"Personal");
    EXPECT_TRUE(badge->GetVisible());
  }
  sidebar()->recent_tabs()->CancelForTesting();

  // The Archive holds tabs of both Workspaces; each row has its own badge.
  const std::string work_tab = OpenIn(work, "/title3.html");
  const std::string home_tab = OpenIn(home_, "/simple_page.html");
  aerie_tab_model::TabArchiver* archiver =
      aerie_tab_model::TabArchiverFactory::GetForProfile(
          browser()->GetProfile());
  ASSERT_TRUE(archiver);
  for (const std::string& id : {work_tab, home_tab}) {
    tabs::TabInterface* live = service_->adapter()->TabForRecord(id);
    ASSERT_TRUE(live);
    ASSERT_TRUE(content::WaitForLoadStop(live->GetContents()));
    ASSERT_TRUE(archiver->Archive(live));
  }
  sidebar()->archive()->Attach();
  views::test::ButtonTestApi(sidebar()->archive_button())
      .NotifyClick(ui::MouseEvent(ui::EventType::kMousePressed, gfx::Point(),
                                  gfx::Point(), base::TimeTicks::Now(),
                                  ui::EF_LEFT_MOUSE_BUTTON,
                                  ui::EF_LEFT_MOUSE_BUTTON));
  AerieSidebarArchivePanel* panel = sidebar()->archive()->panel();
  ASSERT_TRUE(panel);
  std::set<std::string> badged;
  for (AerieSidebarArchiveRow* row : panel->rows()) {
    AerieWorkspaceBadge* badge = row->workspace_badge();
    ASSERT_TRUE(badge);
    EXPECT_EQ(badge->data().workspace_id, row->archived().workspace_id);
    badged.insert(badge->data().workspace_id);
  }
  EXPECT_EQ(badged, (std::set<std::string>{home_, work}));
  panel->ClosePanel(false);

  // The sidebar's own lists show one Workspace: no badge anywhere in them.
  EXPECT_FALSE(FindDescendant<AerieWorkspaceBadge>(sidebar()));
}
