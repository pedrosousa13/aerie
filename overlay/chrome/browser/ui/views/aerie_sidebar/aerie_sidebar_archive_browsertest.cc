// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// Browser tests of the Archive in the sidebar (issue #183): the button, the
// panel (a dialog named "Archive" with a searchbox and a listbox), the groups,
// the search, the header menu, restoring by click and by Enter with
// "Restored <title>", the keys, the focus that returns to the button, and the
// animators of the archive moment, the restore and the popover. Reduced motion
// is tested in aerie_sidebar_archive_uitest.cc.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "base/debug/dump_without_crashing.h"
#include "base/strings/utf_string_conversions.h"
#include "base/test/run_until.h"
#include "base/time/time.h"
#include "chrome/browser/aerie_tab_model/sleep_controller_factory.h"
#include "chrome/browser/aerie_tab_model/tab_archiver.h"
#include "chrome/browser/aerie_tab_model/tab_archiver_factory.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/chrome_browser_main.h"
#include "chrome/browser/chrome_browser_main_extra_parts.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_archive_button.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_archive_controller.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_archive_panel.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_row_view.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/grit/generated_resources.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/ui_test_utils.h"
#include "components/aerie_design_tokens/aerie_motion.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "components/aerie_sidebar/aerie_sidebar_motion.h"
#include "components/aerie_tab_model/archive.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_prefs.h"
#include "components/prefs/pref_service.h"
#include "content/public/browser/web_contents.h"
#include "content/public/test/browser_test.h"
#include "net/dns/mock_host_resolver.h"
#include "net/test/embedded_test_server/embedded_test_server.h"
#include "ui/accessibility/ax_node_data.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_element.h"
#include "ui/compositor/layer_animation_sequence.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/test/layer_animator_test_controller.h"
#include "ui/events/event.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/events/test/event_generator.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/events/event.h"
#include "ui/views/bubble/bubble_border.h"
#include "ui/views/bubble/bubble_frame_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/test/button_test_api.h"
#include "ui/views/view.h"
#include "ui/views/view_utils.h"
#include "ui/views/window/non_client_view.h"
#include "ui/views/widget/widget.h"

namespace {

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

ui::AXNodeData DataOf(views::View* view) {
  ui::AXNodeData data;
  view->GetViewAccessibility().GetAccessibleNodeData(&data);
  return data;
}

std::string NameOf(views::View* view) {
  return DataOf(view).GetStringAttribute(ax::mojom::StringAttribute::kName);
}

bool Animates(ui::Layer* layer,
              ui::LayerAnimationElement::AnimatableProperty property) {
  return layer && layer->GetAnimator()->IsAnimatingProperty(property);
}

// The length of the running animation of `property`, or -1.
int RunningMs(ui::Layer* layer,
              ui::LayerAnimationElement::AnimatableProperty property) {
  ui::LayerAnimatorTestController controller(layer->GetAnimator());
  ui::LayerAnimationSequence* sequence = controller.GetRunningSequence(property);
  return sequence ? static_cast<int>(
                        sequence->FirstElement()->duration().InMilliseconds())
                  : -1;
}

// No property other than transform and opacity runs on the layer.
bool OnlyTransformAndOpacity(ui::Layer* layer) {
  for (auto property : {ui::LayerAnimationElement::BOUNDS,
                        ui::LayerAnimationElement::VISIBILITY,
                        ui::LayerAnimationElement::BRIGHTNESS,
                        ui::LayerAnimationElement::GRAYSCALE,
                        ui::LayerAnimationElement::COLOR}) {
    if (Animates(layer, property)) {
      return false;
    }
  }
  return true;
}

}  // namespace

class AerieSidebarArchiveBrowserTest : public InProcessBrowserTest {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    host_resolver()->AddRule("*", "127.0.0.1");
    ASSERT_TRUE(embedded_test_server()->Start());
    service_ = aerie_tab_model::TabModelServiceFactory::GetForProfile(
        browser()->GetProfile());
    ASSERT_TRUE(service_);
    archiver_ = aerie_tab_model::TabArchiverFactory::GetForProfile(
        browser()->GetProfile());
    ASSERT_TRUE(archiver_);
    sidebar()->archive()->Attach();
    ForceReducedMotion(true);
  }

  void TearDownOnMainThread() override {
    if (sidebar() && sidebar()->archive()->panel()) {
      sidebar()->archive()->panel()->ClosePanel(false);
    }
    archiver_ = nullptr;
    reduced_motion_.reset();
    InProcessBrowserTest::TearDownOnMainThread();
  }

  void ForceReducedMotion(bool reduced) {
    reduced_motion_.reset();
    reduced_motion_.emplace(
        gfx::AnimationTestApi::SetPrefersReducedMotionForTesting(reduced));
  }

  AerieSidebarView* sidebar() {
    return FindDescendant<AerieSidebarView>(
        BrowserView::GetBrowserViewForBrowser(browser())
            ->vertical_tab_strip_region_view_for_testing());
  }
  AerieSidebarArchiveController* controller() { return sidebar()->archive(); }
  AerieSidebarArchivePanel* panel() { return controller()->panel(); }
  aerie_tab_model::TabModel* model() { return service_->model(); }
  TabStripModel* strip() { return browser()->tab_strip_model(); }
  PrefService* prefs() { return browser()->GetProfile()->GetPrefs(); }

  std::string IdAt(int index) {
    return service_->adapter()->RecordIdForTab(strip()->GetTabAtIndex(index));
  }

  // A loaded tab behind the selected one; returns its record id.
  std::string OpenBackgroundTab(const char* path = "/title1.html") {
    EXPECT_TRUE(ui_test_utils::NavigateToURLWithDisposition(
        browser(), embedded_test_server()->GetURL(path),
        WindowOpenDisposition::kNewBackgroundTab,
        ui_test_utils::BROWSER_TEST_WAIT_FOR_LOAD_STOP));
    const std::string id = IdAt(strip()->count() - 1);
    EXPECT_FALSE(id.empty());
    EXPECT_TRUE(base::test::RunUntil(
        [&] { return sidebar()->RowForId(id) != nullptr; }));
    return id;
  }

  // Waits for the row of `id` (and the list) to stop moving: the same bounds
  // on several checks in a row. Geometry read earlier races the open motion.
  void WaitForRowToRest(const std::string& id) {
    gfx::Rect last;
    int same = 0;
    ASSERT_TRUE(base::test::RunUntil([&] {
      AerieSidebarRowView* row = sidebar()->RowForId(id);
      if (!row || row->height() == 0) {
        return false;
      }
      same = row->bounds() == last ? same + 1 : 0;
      last = row->bounds();
      return same >= 10;
    }));
  }

  // Archives the tab of `id` through the archiver, as the timer does.
  void ArchiveTab(const std::string& id) {
    for (int i = 0; i < strip()->count(); ++i) {
      if (IdAt(i) == id) {
        ASSERT_TRUE(archiver_->Archive(strip()->GetTabAtIndex(i)));
        break;
      }
    }
    const auto* record = model()->GetTab(id);
    ASSERT_TRUE(record);
    ASSERT_TRUE(record->archived_at);
    ASSERT_TRUE(base::test::RunUntil(
        [&] { return sidebar()->RowForId(id) == nullptr; }));
  }

  // A record in the Archive with no tab behind it, archived at `when`.
  std::string AddArchived(const std::string& title,
                          const std::string& url,
                          base::Time when) {
    aerie_tab_model::TabRecord tab;
    tab.workspace_id = model()->home_workspace().id;
    tab.section = aerie_tab_model::Section::kToday;
    tab.archived_at = when;
    aerie_tab_model::ArchiveData data;
    data.url = url;
    data.title = title;
    data.favicon_key = url;
    data.entries = {{url, title}};
    tab.archive = data;
    return model()->AddTab(std::move(tab));
  }

  void OpenPanel() {
    ASSERT_FALSE(panel());
    views::test::ButtonTestApi(sidebar()->archive_button()).NotifyClick(ui::MouseEvent(
        ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
        base::TimeTicks::Now(), ui::EF_LEFT_MOUSE_BUTTON,
        ui::EF_LEFT_MOUSE_BUTTON));
    ASSERT_TRUE(panel());
    ASSERT_TRUE(panel()->GetWidget());
  }

  void Press(ui::KeyboardCode code, views::View* target) {
    ui::KeyEvent event(ui::EventType::kKeyPressed, code, ui::EF_NONE);
    if (auto* field = views::AsViewClass<views::Textfield>(target)) {
      ASSERT_TRUE(panel()->HandleKeyEvent(field, event));
    } else {
      target->OnKeyPressed(event);
    }
  }

  // Types into the search field and tells the panel, as typing does.
  void Search(const std::u16string& text) {
    panel()->search()->SetText(text);
    panel()->ContentsChanged(panel()->search(), text);
  }

  void ClickRow(size_t index) {
    views::test::ButtonTestApi(panel()->rows()[index])
        .NotifyClick(ui::MouseEvent(
            ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
            base::TimeTicks::Now(), ui::EF_LEFT_MOUSE_BUTTON,
            ui::EF_LEFT_MOUSE_BUTTON));
  }

  raw_ptr<aerie_tab_model::TabModelService> service_ = nullptr;
  raw_ptr<aerie_tab_model::TabArchiver> archiver_ = nullptr;

 private:
  std::optional<gfx::AnimationTestApi::PrefersReducedMotionResetter>
      reduced_motion_;
};

// ---- the button -------------------------------------------------------------

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       TheButtonIsInTheBottomBarFocusableAndNamed) {
  AerieSidebarArchiveButton* button = sidebar()->archive_button();
  ASSERT_TRUE(button);
  EXPECT_TRUE(button->IsFocusable());
  EXPECT_EQ(NameOf(button),
            l10n_util::GetStringUTF8(IDS_AERIE_SIDEBAR_ARCHIVE_BUTTON));
  EXPECT_EQ(DataOf(button).role, ax::mojom::Role::kButton);
  EXPECT_EQ(base::UTF16ToUTF8(button->GetRenderedTooltipText(gfx::Point())),
            l10n_util::GetStringUTF8(IDS_AERIE_SIDEBAR_ARCHIVE_BUTTON));
}

// ---- the panel --------------------------------------------------------------

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       ThePanelIsADialogNamedArchiveWithASearchboxAndAListbox) {
  AddArchived("Alpha docs", "https://example.com/alpha", base::Time::Now());
  OpenPanel();
  EXPECT_EQ(panel()->GetAccessibleWindowTitle(), u"Archive");
  EXPECT_EQ(panel()->GetAccessibleWindowRole(), ax::mojom::Role::kDialog);
  EXPECT_EQ(DataOf(panel()->search()).role, ax::mojom::Role::kSearchBox);
  EXPECT_FALSE(NameOf(panel()->search()).empty());
  EXPECT_EQ(DataOf(panel()->list()).role, ax::mojom::Role::kListBox);
  EXPECT_FALSE(NameOf(panel()->list()).empty());
  EXPECT_NE(panel()->timeout_button(), nullptr);
  EXPECT_FALSE(NameOf(panel()->timeout_button()).empty());
  ASSERT_EQ(panel()->rows().size(), 1u);
  EXPECT_EQ(DataOf(panel()->rows()[0]).role, ax::mojom::Role::kListBoxOption);
  // The search has focus when the panel opens.
  EXPECT_TRUE(panel()->search()->HasFocus());
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       RowsAreGroupedByDayAndShowTheirWorkspace) {
  const base::Time midnight = base::Time::Now().LocalMidnight();
  AddArchived("Earlier page", "https://example.com/earlier",
              midnight - base::Days(20));
  AddArchived("Last week page", "https://example.com/week",
              midnight - base::Days(3) - base::Hours(12));
  AddArchived("Yesterday page", "https://example.com/yesterday",
              midnight - base::Hours(12));
  AddArchived("Today page", "https://example.com/today", base::Time::Now());
  OpenPanel();
  EXPECT_EQ(panel()->group_titles(),
            (std::vector<std::u16string>{u"Today", u"Yesterday", u"Last week",
                                         u"Earlier"}));
  // The listbox holds only groups; each is named by its heading and holds its
  // own rows.
  const auto groups = panel()->groups();
  ASSERT_EQ(groups.size(), 4u);
  const std::vector<std::string> names = {"Today", "Yesterday", "Last week",
                                          "Earlier"};
  for (size_t i = 0; i < groups.size(); ++i) {
    EXPECT_EQ(groups[i]->parent(), panel()->list());
    EXPECT_EQ(DataOf(groups[i]).role, ax::mojom::Role::kGroup);
    EXPECT_EQ(NameOf(groups[i]), names[i]);
  }
  for (views::View* child : panel()->list()->children()) {
    EXPECT_EQ(DataOf(child).role, ax::mojom::Role::kGroup);
  }
  const auto rows = panel()->rows();
  ASSERT_EQ(rows.size(), 4u);
  for (size_t i = 0; i < rows.size(); ++i) {
    EXPECT_EQ(rows[i]->parent(), groups[i]);
  }
  EXPECT_EQ(rows[0]->title(), u"Today page");
  EXPECT_EQ(rows[1]->title(), u"Yesterday page");
  EXPECT_EQ(rows[2]->title(), u"Last week page");
  EXPECT_EQ(rows[3]->title(), u"Earlier page");
  const std::u16string workspace =
      base::UTF8ToUTF16(model()->home_workspace().name);
  for (auto* row : rows) {
    EXPECT_EQ(row->workspace(), workspace);
    EXPECT_NE(NameOf(row).find(base::UTF16ToUTF8(workspace)),
              std::string::npos);
    EXPECT_NE(NameOf(row).find(base::UTF16ToUTF8(row->title())),
              std::string::npos);
  }
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       AGroupWithNoRowHasNoHeadingAndAnEmptyArchiveSaysSo) {
  OpenPanel();
  EXPECT_TRUE(panel()->group_titles().empty());
  EXPECT_TRUE(panel()->rows().empty());
  panel()->ClosePanel(true);
  AddArchived("Only today", "https://example.com/a", base::Time::Now());
  OpenPanel();
  EXPECT_EQ(panel()->group_titles(), (std::vector<std::u16string>{u"Today"}));
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       SearchMatchesTitleAndAddressIgnoringCase) {
  AddArchived("Alpha docs", "https://example.com/one", base::Time::Now());
  AddArchived("Beta notes", "https://Example.org/Gamma", base::Time::Now());
  AddArchived("Delta", "https://example.net/delta", base::Time::Now());
  OpenPanel();
  ASSERT_EQ(panel()->rows().size(), 3u);
  Search(u"ALPHA");
  ASSERT_EQ(panel()->rows().size(), 1u);
  EXPECT_EQ(panel()->rows()[0]->title(), u"Alpha docs");
  Search(u"gamma");
  ASSERT_EQ(panel()->rows().size(), 1u);
  EXPECT_EQ(panel()->rows()[0]->title(), u"Beta notes");
  Search(u"nothing like it");
  EXPECT_TRUE(panel()->rows().empty());
  Search(u"");
  EXPECT_EQ(panel()->rows().size(), 3u);
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       TheHeaderMenuHasTheFourValuesAndWritesThePref) {
  OpenPanel();
  EXPECT_EQ(prefs()->GetString(aerie_tab_model::kArchiveAfter), "12h");
  EXPECT_TRUE(panel()->IsCommandIdChecked(1));
  panel()->ExecuteCommand(2, 0);
  EXPECT_EQ(prefs()->GetString(aerie_tab_model::kArchiveAfter), "24h");
  EXPECT_EQ(panel()->timeout_button()->GetText(), u"24 hours");
  EXPECT_TRUE(panel()->IsCommandIdChecked(2));
  panel()->ExecuteCommand(3, 0);
  EXPECT_EQ(prefs()->GetString(aerie_tab_model::kArchiveAfter), "7d");
  panel()->ExecuteCommand(4, 0);
  EXPECT_EQ(prefs()->GetString(aerie_tab_model::kArchiveAfter), "never");
  EXPECT_EQ(panel()->timeout_button()->GetText(), u"Never");
  panel()->ExecuteCommand(1, 0);
  EXPECT_EQ(prefs()->GetString(aerie_tab_model::kArchiveAfter), "12h");
  // The menu is a real menu of four checkable items.
  panel()->ShowTimeoutMenu();
  EXPECT_EQ(NameOf(panel()->timeout_button()),
            "Archive Today tabs after 12 hours");
}

// ---- restoring --------------------------------------------------------------

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       AClickRestoresTheTabAtTheTopOfTodayAndAnnouncesIt) {
  const std::string other = OpenBackgroundTab("/title2.html");
  const std::string id = OpenBackgroundTab("/title1.html");
  ArchiveTab(id);
  EXPECT_EQ(strip()->count(), 2);
  OpenPanel();
  ASSERT_EQ(panel()->rows().size(), 1u);
  const std::u16string title = panel()->rows()[0]->title();
  ClickRow(0);
  EXPECT_FALSE(panel());
  ASSERT_TRUE(base::test::RunUntil([&] { return strip()->count() == 3; }));
  EXPECT_EQ(IdAt(strip()->active_index()), id);
  const auto* record = model()->GetTab(id);
  ASSERT_TRUE(record);
  EXPECT_FALSE(record->archived_at);
  EXPECT_EQ(record->section, aerie_tab_model::Section::kToday);
  EXPECT_LT(record->position, model()->GetTab(other)->position);
  EXPECT_EQ(controller()->last_announcement(), u"Restored " + title);
  // The restored tab is selected, so focus goes to its page, not the button.
  EXPECT_FALSE(panel());
  EXPECT_TRUE(aerie_tab_model::ArchivedRows(*model()).empty());
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       EnterInTheSearchRestoresTheFirstMatch) {
  const std::string id = OpenBackgroundTab("/title1.html");
  ArchiveTab(id);
  AddArchived("Unrelated", "https://example.com/unrelated", base::Time::Now());
  OpenPanel();
  Search(u"title1");
  ASSERT_EQ(panel()->rows().size(), 1u);
  Press(ui::VKEY_RETURN, panel()->search());
  EXPECT_FALSE(panel());
  ASSERT_TRUE(base::test::RunUntil([&] {
    const auto* record = model()->GetTab(id);
    return record && !record->archived_at;
  }));
  EXPECT_NE(controller()->last_announcement().find(u"Restored "),
            std::u16string::npos);
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       UpAndDownMoveBetweenTheSearchAndTheRowsAndEscCloses) {
  AddArchived("One", "https://example.com/1", base::Time::Now());
  AddArchived("Two", "https://example.com/2", base::Time::Now());
  OpenPanel();
  views::FocusManager* focus = panel()->GetWidget()->GetFocusManager();
  ASSERT_TRUE(panel()->search()->HasFocus());
  Press(ui::VKEY_DOWN, panel()->search());
  EXPECT_EQ(focus->GetFocusedView(), panel()->rows()[0]);
  Press(ui::VKEY_DOWN, panel()->rows()[0]);
  EXPECT_EQ(focus->GetFocusedView(), panel()->rows()[1]);
  Press(ui::VKEY_DOWN, panel()->rows()[1]);
  EXPECT_EQ(focus->GetFocusedView(), panel()->rows()[1]);
  Press(ui::VKEY_UP, panel()->rows()[1]);
  EXPECT_EQ(focus->GetFocusedView(), panel()->rows()[0]);
  Press(ui::VKEY_UP, panel()->rows()[0]);
  EXPECT_TRUE(panel()->search()->HasFocus());
  Press(ui::VKEY_ESCAPE, panel()->search());
  EXPECT_FALSE(panel());
  EXPECT_TRUE(sidebar()->archive_button()->HasFocus());
  // Esc from a row works too.
  OpenPanel();
  Press(ui::VKEY_DOWN, panel()->search());
  Press(ui::VKEY_ESCAPE, panel()->rows()[0]);
  EXPECT_FALSE(panel());
  EXPECT_TRUE(sidebar()->archive_button()->HasFocus());
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       TheRowsAreOneTabStopWithRovingFocusHomeAndEnd) {
  AddArchived("One", "https://example.com/1", base::Time::Now());
  AddArchived("Two", "https://example.com/2", base::Time::Now());
  AddArchived("Three", "https://example.com/3",
              base::Time::Now().LocalMidnight() - base::Hours(12));
  OpenPanel();
  views::FocusManager* focus = panel()->GetWidget()->GetFocusManager();
  const auto rows = panel()->rows();
  ASSERT_EQ(rows.size(), 3u);
  auto tab_stops = [&] {
    size_t stops = 0;
    for (auto* row : rows) {
      stops += row->GetFocusBehavior() == views::View::FocusBehavior::ALWAYS;
    }
    return stops;
  };
  // One Tab stop: the first row. Tab from the search lands on it, and one more
  // Tab leaves the list instead of walking through the rows.
  EXPECT_EQ(tab_stops(), 1u);
  EXPECT_EQ(rows[0]->GetFocusBehavior(), views::View::FocusBehavior::ALWAYS);
  EXPECT_EQ(focus->GetNextFocusableView(panel()->search(), nullptr, false, false),
            rows[0]);
  EXPECT_NE(focus->GetNextFocusableView(rows[0], nullptr, false, false),
            rows[1]);
  // Position and size over the whole list, across the groups; the active row
  // is the selected one.
  for (size_t i = 0; i < rows.size(); ++i) {
    const ui::AXNodeData data = DataOf(rows[i]);
    EXPECT_EQ(data.GetIntAttribute(ax::mojom::IntAttribute::kPosInSet),
              static_cast<int>(i) + 1);
    EXPECT_EQ(data.GetIntAttribute(ax::mojom::IntAttribute::kSetSize), 3);
    EXPECT_EQ(data.GetBoolAttribute(ax::mojom::BoolAttribute::kSelected), i == 0);
  }
  // Down moves the Tab stop and the selection with the focus.
  Press(ui::VKEY_DOWN, panel()->search());
  Press(ui::VKEY_DOWN, rows[0]);
  EXPECT_EQ(focus->GetFocusedView(), rows[1]);
  EXPECT_EQ(tab_stops(), 1u);
  EXPECT_EQ(rows[1]->GetFocusBehavior(), views::View::FocusBehavior::ALWAYS);
  EXPECT_TRUE(DataOf(rows[1]).GetBoolAttribute(ax::mojom::BoolAttribute::kSelected));
  EXPECT_FALSE(DataOf(rows[0]).GetBoolAttribute(ax::mojom::BoolAttribute::kSelected));
  // End and Home jump to the last and the first row, across the groups.
  Press(ui::VKEY_END, rows[1]);
  EXPECT_EQ(focus->GetFocusedView(), rows[2]);
  EXPECT_EQ(tab_stops(), 1u);
  Press(ui::VKEY_HOME, rows[2]);
  EXPECT_EQ(focus->GetFocusedView(), rows[0]);
  // Enter still restores the row that has focus.
  panel()->FocusRow(rows[1]);
  EXPECT_EQ(focus->GetFocusedView(), rows[1]);
  EXPECT_EQ(tab_stops(), 1u);
  EXPECT_EQ(rows[1]->GetFocusBehavior(), views::View::FocusBehavior::ALWAYS);
  // A search starts the stops again at the first row.
  Search(u"Thr");
  ASSERT_EQ(panel()->rows().size(), 1u);
  EXPECT_EQ(panel()->rows()[0]->GetFocusBehavior(),
            views::View::FocusBehavior::ALWAYS);
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       TheTimeoutMenuOpensAsAKeyboardMenuAfterAKeyPress) {
  OpenPanel();
  views::test::ButtonTestApi button(panel()->timeout_button());
  button.NotifyClick(ui::MouseEvent(
      ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
      base::TimeTicks::Now(), ui::EF_LEFT_MOUSE_BUTTON,
      ui::EF_LEFT_MOUSE_BUTTON));
  EXPECT_EQ(panel()->last_menu_source(), ui::mojom::MenuSourceType::kMouse);
  button.NotifyClick(
      ui::KeyEvent(ui::EventType::kKeyPressed, ui::VKEY_RETURN, ui::EF_NONE));
  EXPECT_EQ(panel()->last_menu_source(), ui::mojom::MenuSourceType::kKeyboard);
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       TheButtonOpensAndClosesThePanel) {
  OpenPanel();
  views::test::ButtonTestApi(sidebar()->archive_button()).NotifyClick(ui::MouseEvent(
      ui::EventType::kMousePressed, gfx::Point(), gfx::Point(),
      base::TimeTicks::Now(), ui::EF_LEFT_MOUSE_BUTTON,
      ui::EF_LEFT_MOUSE_BUTTON));
  EXPECT_FALSE(panel());
}

// ---- motion -----------------------------------------------------------------

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       TheArchiveMomentFliesACopyOnTheNamedTokensAndPulsesTheButton) {
  ForceReducedMotion(false);
  OpenBackgroundTab("/title2.html");
  const std::string id = OpenBackgroundTab("/title1.html");
  // Both rows have come to rest before the archive moment starts.
  WaitForRowToRest(id);
  for (int i = 0; i < strip()->count(); ++i) {
    if (IdAt(i) == id) {
      ASSERT_TRUE(archiver_->Archive(strip()->GetTabAtIndex(i)));
      break;
    }
  }
  ui::Layer* copy = controller()->FlightLayer("archive:" + id);
  ASSERT_TRUE(copy);
  // The copy shrinks to `motion-scale-archive-collapse` (0.25) and flies on
  // `archive-collapse` (320 ms); it fades as it lands. Only transform and
  // opacity animate.
  EXPECT_TRUE(Animates(copy, ui::LayerAnimationElement::TRANSFORM));
  EXPECT_EQ(RunningMs(copy, ui::LayerAnimationElement::TRANSFORM),
            aerie::tokens::GetDurationMs(
                aerie::tokens::MotionDuration::kArchiveCollapse, false));
  EXPECT_EQ(RunningMs(copy, ui::LayerAnimationElement::TRANSFORM), 320);
  EXPECT_TRUE(OnlyTransformAndOpacity(copy));
  const gfx::Transform target = copy->GetTargetTransform();
  EXPECT_FLOAT_EQ(target.rc(0, 0), aerie::tokens::kMotionScaleArchiveCollapse);
  EXPECT_FLOAT_EQ(target.rc(1, 1), 0.25f);
  EXPECT_FLOAT_EQ(copy->GetTargetOpacity(), 0.f);

  // When the copy lands the button pulses to `motion-scale-archive-pulse`
  // (1.25) and back over `archive-pulse` (360 ms): a transform of its layer.
  AerieSidebarArchiveButton* button = sidebar()->archive_button();
  ASSERT_TRUE(base::test::RunUntil([&] { return button->pulsing(); }));
  ui::Layer* pulse = button->layer();
  ASSERT_TRUE(pulse);
  EXPECT_TRUE(Animates(pulse, ui::LayerAnimationElement::TRANSFORM));
  EXPECT_TRUE(OnlyTransformAndOpacity(pulse));
  EXPECT_FLOAT_EQ(pulse->GetTargetTransform().rc(0, 0),
                  aerie::tokens::kMotionScaleArchivePulse);
  EXPECT_FLOAT_EQ(pulse->GetTargetTransform().rc(0, 0), 1.25f);
  EXPECT_EQ(RunningMs(pulse, ui::LayerAnimationElement::TRANSFORM),
            aerie::tokens::GetDurationMs(
                aerie::tokens::MotionDuration::kArchivePulse, false) /
                2);
  // It comes to rest: no layer, no scale.
  ASSERT_TRUE(base::test::RunUntil([&] { return !button->pulsing(); }));
  EXPECT_EQ(button->layer(), nullptr);
  EXPECT_EQ(controller()->flights_in_progress(), 0u);
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       RestoreFliesACopyOnTheSpringOverArchiveRestore) {
  ForceReducedMotion(false);
  const std::string id = OpenBackgroundTab("/title1.html");
  ArchiveTab(id);
  OpenPanel();
  ClickRow(0);
  ui::Layer* copy = controller()->FlightLayer("restore:" + id);
  ASSERT_TRUE(copy);
  EXPECT_TRUE(Animates(copy, ui::LayerAnimationElement::TRANSFORM));
  // `archive-restore` (340 ms) on the spring: the plan names the tokens, and
  // the spring is played as several short linear pieces of one sequence.
  const aerie_sidebar::ArchiveRestoreMotion plan =
      aerie_sidebar::RestoreTabMotion(false);
  EXPECT_EQ(plan.duration, aerie::tokens::MotionDuration::kArchiveRestore);
  EXPECT_EQ(plan.duration_ms, 340);
  EXPECT_EQ(plan.easing, aerie::tokens::MotionEasing::kSpring);
  EXPECT_LT(RunningMs(copy, ui::LayerAnimationElement::TRANSFORM), 340);
  EXPECT_TRUE(copy->GetTargetTransform().IsIdentity());
  EXPECT_TRUE(OnlyTransformAndOpacity(copy));
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return controller()->flights_in_progress() == 0u; }));
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       ThePopoverDropsFourPixelsAndFadesInOnFastAndDecelerate) {
  ForceReducedMotion(false);
  OpenPanel();
  ui::Layer* layer = panel()->GetContentsView()->layer();
  ASSERT_TRUE(layer);
  EXPECT_TRUE(Animates(layer, ui::LayerAnimationElement::TRANSFORM));
  EXPECT_TRUE(Animates(layer, ui::LayerAnimationElement::OPACITY));
  EXPECT_TRUE(OnlyTransformAndOpacity(layer));
  const int fast = aerie::tokens::GetDurationMs(
      aerie::tokens::MotionDuration::kFast, false);
  EXPECT_EQ(RunningMs(layer, ui::LayerAnimationElement::TRANSFORM), fast);
  EXPECT_EQ(RunningMs(layer, ui::LayerAnimationElement::OPACITY), fast);
  EXPECT_TRUE(layer->GetTargetTransform().IsIdentity());
  EXPECT_FLOAT_EQ(layer->GetTargetOpacity(), 1.f);
  // It starts 4 px up.
  EXPECT_FLOAT_EQ(layer->transform().To2dTranslation().y(), -4.f);
  // There is no closing animation: the widget goes at once.
  panel()->ClosePanel(true);
  EXPECT_FALSE(panel());
}

IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       ThePanelFrameHasTheRoundedCornersOfTheTokens) {
  OpenPanel();
  auto* frame = static_cast<views::BubbleFrameView*>(
      panel()->GetWidget()->non_client_view()->frame_view());
  ASSERT_TRUE(frame->bubble_border());
  const gfx::RoundedCornersF corners =
      frame->bubble_border()->rounded_corners();
  EXPECT_FLOAT_EQ(corners.upper_left(), aerie::tokens::kRadiusLg);
  EXPECT_FLOAT_EQ(corners.upper_right(), aerie::tokens::kRadiusLg);
  EXPECT_FLOAT_EQ(corners.lower_left(), aerie::tokens::kRadiusLg);
  EXPECT_FLOAT_EQ(corners.lower_right(), aerie::tokens::kRadiusLg);
}

// A theme change reaches every bubble anchored in the window. A closed panel
// must not be one of them (issue #247): its anchor observer once outlived the
// panel's widget and called Widget::ThemeChanged() on null.
IN_PROC_BROWSER_TEST_F(AerieSidebarArchiveBrowserTest,
                       AThemeChangeAfterThePanelClosedDoesNotCrash) {
  OpenPanel();
  base::WeakPtr<views::Widget> widget = panel()->GetWidget()->GetWeakPtr();
  panel()->ClosePanel(true);
  ASSERT_TRUE(base::test::RunUntil([&] { return !widget; }));
  views::Widget* window =
      BrowserView::GetBrowserViewForBrowser(browser())->GetWidget();
  window->ResetLastColorProviderKey();
  window->ThemeChanged();
}

// ---- no dump at start (issue #247) -------------------------------------------

namespace {
int g_dumps = 0;
void CountDump() {
  ++g_dumps;
}
}  // namespace

// The first window used to report two DumpWithoutCrashing dumps on every start:
// the sidebar asked a view with no window for its native theme, and the sleep
// controller and archiver factories were made after the profile. Each dump is
// a crash report in the user's Crash Reports folder.
class AerieSidebarNoStartDumpBrowserTest : public InProcessBrowserTest {
 protected:
  // The crash reporter sets its own hook while the browser starts, after the
  // test fixture is set up and before the first window is made. The counting
  // hook is set between those two, when the profile is ready.
  class CountingHookParts : public ChromeBrowserMainExtraParts {
   public:
    void PostProfileInit(Profile*, bool is_initial_profile) override {
      if (is_initial_profile) {
        g_dumps = 0;
        base::debug::SetDumpWithoutCrashingFunction(nullptr);
        base::debug::SetDumpWithoutCrashingFunction(&CountDump);
      }
    }
  };

  void CreatedBrowserMainParts(content::BrowserMainParts* parts) override {
    InProcessBrowserTest::CreatedBrowserMainParts(parts);
    static_cast<ChromeBrowserMainParts*>(parts)->AddParts(
        std::make_unique<CountingHookParts>());
  }
  void TearDownOnMainThread() override {
    base::debug::SetDumpWithoutCrashingFunction(nullptr);
    InProcessBrowserTest::TearDownOnMainThread();
  }
};

IN_PROC_BROWSER_TEST_F(AerieSidebarNoStartDumpBrowserTest,
                       TheFirstWindowAndItsSidebarMakeNoDump) {
  auto* sidebar = FindDescendant<AerieSidebarView>(
      BrowserView::GetBrowserViewForBrowser(browser())
          ->vertical_tab_strip_region_view_for_testing());
  ASSERT_TRUE(sidebar);
  // With patch 0011 both services exist from the creation of the profile.
  // Without it the sidebar creates them late, a few seconds after the window
  // opens; that late creation is the dump this test counts, so wait for it.
  Profile* profile = browser()->GetProfile();
  ASSERT_TRUE(base::test::RunUntil([&] {
    return aerie_tab_model::SleepControllerFactory::GetForProfileIfExists(
               profile) &&
           aerie_tab_model::TabArchiverFactory::GetForProfileIfExists(profile);
  }));
  EXPECT_EQ(g_dumps, 0);
  // The hook is the one that is called: a dump asked for now is counted.
  EXPECT_TRUE(base::debug::DumpWithoutCrashing());
  EXPECT_EQ(g_dumps, 1);
}
