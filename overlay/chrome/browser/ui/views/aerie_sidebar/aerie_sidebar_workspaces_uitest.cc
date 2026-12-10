// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// The Workspace switch under reduced motion (issue #349, docs/sidebar-design.md
// "Switching"): with the operating system's flag or the in-app setting
// aerie.motion.reduce = on, the switch is a 140 ms crossfade of the two panes
// and no layer animates a transform. Run with ./aerie test-cpp --target
// aerie_interactive_ui_tests --gtest-filter='AerieSidebarWorkspacesUi*'.

#include <optional>
#include <string>
#include <vector>

#include "base/test/run_until.h"
#include "chrome/browser/aerie_tab_model/browser_workspace_tabs.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/ui/browser.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_view.h"
#include "chrome/browser/ui/views/frame/browser_view.h"
#include "chrome/browser/ui/views/frame/vertical_tab_strip_region_view.h"
#include "chrome/test/base/in_process_browser_test.h"
#include "chrome/test/base/interactive_test_utils.h"
#include "components/aerie_design_tokens/aerie_motion.h"
#include "components/aerie_design_tokens/aerie_motion_prefs.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/prefs/pref_service.h"
#include "content/public/test/browser_test.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_element.h"
#include "ui/compositor/layer_animation_sequence.h"
#include "ui/compositor/layer_animator.h"
#include "ui/compositor/test/layer_animator_test_controller.h"
#include "ui/events/keycodes/keyboard_codes.h"
#include "ui/gfx/animation/animation_test_api.h"
#include "ui/gfx/scoped_animation_duration_scale_mode.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/view_utils.h"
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

void CollectLayers(ui::Layer* layer, std::vector<ui::Layer*>& out) {
  out.push_back(layer);
  for (ui::Layer* child : layer->children()) {
    CollectLayers(child, out);
  }
}

int CountAnimating(ui::Layer* root,
                   ui::LayerAnimationElement::AnimatableProperty property) {
  std::vector<ui::Layer*> all;
  CollectLayers(root, all);
  int count = 0;
  for (ui::Layer* layer : all) {
    count += layer->GetAnimator()->IsAnimatingProperty(property);
  }
  return count;
}

enum class ReduceVia { kOsFlag, kPref };

}  // namespace

class AerieSidebarWorkspacesUiTest
    : public InProcessBrowserTest,
      public testing::WithParamInterface<ReduceVia> {
 protected:
  void SetUpOnMainThread() override {
    InProcessBrowserTest::SetUpOnMainThread();
    ASSERT_TRUE(ui_test_utils::BringBrowserWindowToFront(browser()));
    browser_view()->GetWidget()->SetBounds(gfx::Rect(0, 0, 1200, 900));
    service_ = aerie_tab_model::TabModelServiceFactory::GetForProfile(
        browser()->GetProfile());
    ASSERT_TRUE(service_);
    ASSERT_TRUE(base::test::RunUntil([&] { return service_->loaded(); }));
    ASSERT_TRUE(base::test::RunUntil([&] { return sidebar() != nullptr; }));
    // Reduced motion the way the test is run; the OS flag is forced off for
    // the setting, so only the setting reduces it.
    reduced_motion_.emplace(
        gfx::AnimationTestApi::SetPrefersReducedMotionForTesting(
            GetParam() == ReduceVia::kOsFlag));
    if (GetParam() == ReduceVia::kPref) {
      browser()->GetProfile()->GetPrefs()->SetString(
          aerie::motion::kReduceMotionPref, aerie::motion::kReduceMotionOn);
    }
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

  raw_ptr<aerie_tab_model::TabModelService> service_ = nullptr;
  std::optional<gfx::AnimationTestApi::PrefersReducedMotionResetter>
      reduced_motion_;
};

INSTANTIATE_TEST_SUITE_P(
    AerieReduceVia,
    AerieSidebarWorkspacesUiTest,
    testing::Values(ReduceVia::kOsFlag, ReduceVia::kPref),
    [](const testing::TestParamInfo<ReduceVia>& info) {
      return info.param == ReduceVia::kOsFlag ? "OsFlag" : "Pref";
    });

IN_PROC_BROWSER_TEST_P(AerieSidebarWorkspacesUiTest,
                       ReducedMotionCrossfadesAndMovesNothing) {
  gfx::ScopedAnimationDurationScaleMode normal(
      gfx::ScopedAnimationDurationScaleMode::NORMAL_DURATION);
  const std::string work = service_->AddWorkspace("Work", "tide");
  ASSERT_FALSE(work.empty());
  browser_view()->GetWidget()->LayoutRootViewIfNecessary();

  // The shortcut, as a user presses it.
  ASSERT_TRUE(ui_test_utils::SendKeyPressSync(
      browser(), ui::VKEY_2, /*control=*/true, /*shift=*/true, /*alt=*/false,
      /*command=*/false));
  ASSERT_EQ(sidebar()->ActiveWorkspaceId(), work);

  ASSERT_TRUE(sidebar()->pane_slide_running());
  ui::Layer* incoming = sidebar()->workspace_pane()->layer();
  ui::Layer* outgoing = sidebar()->outgoing_pane_layer_for_testing();
  ASSERT_TRUE(incoming && outgoing);
  ui::Layer* root = browser_view()->GetWidget()->GetLayer();
  // Nothing moves.
  EXPECT_EQ(CountAnimating(root, ui::LayerAnimationElement::TRANSFORM), 0);
  EXPECT_TRUE(incoming->GetTargetTransform().IsIdentity());
  EXPECT_TRUE(outgoing->GetTargetTransform().IsIdentity());
  // The two panes crossfade: the outgoing one to 0, the incoming one to 1.
  EXPECT_TRUE(incoming->GetAnimator()->IsAnimatingProperty(
      ui::LayerAnimationElement::OPACITY));
  EXPECT_TRUE(outgoing->GetAnimator()->IsAnimatingProperty(
      ui::LayerAnimationElement::OPACITY));
  EXPECT_EQ(outgoing->GetTargetOpacity(), 0.f);
  EXPECT_EQ(incoming->GetTargetOpacity(), 1.f);
  // Over 140 ms: the fade the animators run is the reduced plan of
  // `workspace-switch` on `spring-settle`, whose pieces add up to 140 ms.
  aerie::motion::LayerMotion fade;
  fade.opacity = 1.f;
  const aerie::motion::MotionPlan plan = aerie::motion::PlanMotion(
      fade, aerie::tokens::MotionDuration::kWorkspaceSwitch,
      aerie::tokens::MotionEasing::kSpringSettle, /*reduced=*/true);
  EXPECT_EQ(plan.duration, base::Milliseconds(140));
  base::TimeDelta pieces;
  for (const aerie::motion::MotionSegment& segment : plan.segments) {
    pieces += segment.duration;
  }
  if (!plan.segments.empty()) {
    EXPECT_EQ(pieces, base::Milliseconds(140));
  }
  for (ui::Layer* layer : {incoming, outgoing}) {
    ui::LayerAnimatorTestController controller(layer->GetAnimator());
    ui::LayerAnimationSequence* sequence =
        controller.GetRunningSequence(ui::LayerAnimationElement::OPACITY);
    ASSERT_TRUE(sequence);
    EXPECT_EQ(sequence->size(),
              plan.segments.empty() ? 1u : plan.segments.size());
    EXPECT_EQ(sequence->FirstElement()->duration(),
              plan.segments.empty() ? plan.duration
                                    : plan.segments.front().duration);
  }
  const base::TimeTicks start = base::TimeTicks::Now();
  ASSERT_TRUE(base::test::RunUntil(
      [&] { return !sidebar()->pane_slide_running(); }));
  EXPECT_LT(base::TimeTicks::Now() - start, base::Milliseconds(1000));
  EXPECT_EQ(incoming->opacity(), 1.f);
}
