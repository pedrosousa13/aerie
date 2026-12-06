// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_sidebar/aerie_sidebar_pane_strip.h"

#include "components/aerie_design_tokens/aerie_tokens.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_sidebar {
namespace {

using aerie::tokens::MotionDuration;
using aerie::tokens::MotionEasing;

// docs/sidebar-design.md, "Switching": both panes move one pane width over
// `workspace-switch` (250 ms) on `spring-settle`.
TEST(AerieSidebarPaneStripTest, ASwitchToALaterWorkspaceMovesTheStripOneWidthLeft) {
  const PaneStripMotion m = WorkspaceSwitchMotion(280, +1, /*reduced=*/false);
  EXPECT_EQ(m.duration, MotionDuration::kWorkspaceSwitch);
  EXPECT_EQ(m.easing, MotionEasing::kSpringSettle);
  EXPECT_EQ(m.duration_ms, 250);
  EXPECT_TRUE(m.animate_transform);
  EXPECT_FALSE(m.animate_opacity);
  EXPECT_EQ(m.outgoing_from_x, 0);
  EXPECT_EQ(m.outgoing_to_x, -280);
  EXPECT_EQ(m.incoming_from_x, 280);
  EXPECT_EQ(m.incoming_to_x, 0);
}

TEST(AerieSidebarPaneStripTest, ASwitchToAnEarlierWorkspaceMovesTheStripRight) {
  const PaneStripMotion m = WorkspaceSwitchMotion(280, -1, /*reduced=*/false);
  EXPECT_EQ(m.outgoing_to_x, 280);
  EXPECT_EQ(m.incoming_from_x, -280);
  EXPECT_EQ(m.incoming_to_x, 0);
}

// The two panes stay side by side the whole way: the incoming pane is always
// one width from the outgoing one.
TEST(AerieSidebarPaneStripTest, ThePanesStayOneWidthApart) {
  for (int direction : {-1, +1}) {
    const PaneStripMotion m = WorkspaceSwitchMotion(300, direction, false);
    EXPECT_EQ(m.incoming_from_x - m.outgoing_from_x, direction * 300);
    EXPECT_EQ(m.incoming_to_x - m.outgoing_to_x, direction * 300);
  }
}

// Reduced motion: a 140 ms crossfade, nothing moves.
TEST(AerieSidebarPaneStripTest, ReducedMotionIsA140MsCrossfadeThatMovesNothing) {
  const PaneStripMotion m = WorkspaceSwitchMotion(280, +1, /*reduced=*/true);
  EXPECT_EQ(m.duration, MotionDuration::kWorkspaceSwitch);
  EXPECT_EQ(m.duration_ms, 140);
  EXPECT_FALSE(m.animate_transform);
  EXPECT_TRUE(m.animate_opacity);
  EXPECT_EQ(m.outgoing_from_x, 0);
  EXPECT_EQ(m.outgoing_to_x, 0);
  EXPECT_EQ(m.incoming_from_x, 0);
  EXPECT_EQ(m.incoming_to_x, 0);
  EXPECT_EQ(m.outgoing_to_opacity, 0.f);
  EXPECT_EQ(m.incoming_from_opacity, 0.f);
}

TEST(AerieSidebarPaneStripTest, NormalMotionLeavesOpacityAlone) {
  const PaneStripMotion m = WorkspaceSwitchMotion(280, +1, false);
  EXPECT_EQ(m.outgoing_to_opacity, 1.f);
  EXPECT_EQ(m.incoming_from_opacity, 1.f);
}

// No direction (the same Workspace) is no motion at all.
TEST(AerieSidebarPaneStripTest, NoDirectionMovesNothing) {
  const PaneStripMotion m = WorkspaceSwitchMotion(280, 0, false);
  EXPECT_FALSE(m.animate_transform);
  EXPECT_FALSE(m.animate_opacity);
}

// The slide direction follows the Workspace order, mirrored when the strip is
// drawn right to left.
TEST(AerieSidebarPaneStripTest, TheDirectionFollowsTheOrderAndMirrors) {
  EXPECT_EQ(StripDirection(0, 2, /*mirrored=*/false), +1);
  EXPECT_EQ(StripDirection(2, 0, false), -1);
  EXPECT_EQ(StripDirection(1, 1, false), 0);
  EXPECT_EQ(StripDirection(0, 2, /*mirrored=*/true), -1);
  EXPECT_EQ(StripDirection(2, 0, true), +1);
}

}  // namespace
}  // namespace aerie_sidebar
