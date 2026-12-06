// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef COMPONENTS_AERIE_SIDEBAR_AERIE_SIDEBAR_PANE_STRIP_H_
#define COMPONENTS_AERIE_SIDEBAR_AERIE_SIDEBAR_PANE_STRIP_H_

#include "components/aerie_design_tokens/aerie_tokens.h"

// The Workspace switch slide (issue #349, docs/sidebar-design.md,
// "Switching"), as data next to aerie_sidebar_motion.h. The outgoing and the
// incoming tab-list panes sit side by side as a strip, and both move one pane
// width over `motion-duration-workspace-switch` (250 ms) on
// `motion-easing-spring-settle`. Only those two panes move, and only their
// transform. Reduced motion: a crossfade over the reduced duration (140 ms),
// and nothing moves.
namespace aerie_sidebar {

struct PaneStripMotion {
  aerie::tokens::MotionDuration duration;
  aerie::tokens::MotionEasing easing;
  int duration_ms = 0;
  // Normal motion: the x translation of each pane, in px, at the start and at
  // the end. The outgoing pane starts at 0; the incoming one ends at 0.
  bool animate_transform = false;
  int outgoing_from_x = 0;
  int outgoing_to_x = 0;
  int incoming_from_x = 0;
  int incoming_to_x = 0;
  // Reduced motion: the outgoing pane fades out while the incoming one fades
  // in. Normal motion leaves opacity at 1.
  bool animate_opacity = false;
  float outgoing_to_opacity = 1.f;
  float incoming_from_opacity = 1.f;
};

// `direction` is +1 when the incoming Workspace comes after the outgoing one in
// the strip as drawn (it enters from the right), -1 when it comes before, and
// 0 for no switch (no motion). `pane_width` is the width of one pane.
PaneStripMotion WorkspaceSwitchMotion(int pane_width,
                                      int direction,
                                      bool reduced);

// The direction of a switch from the Workspace at `from_index` to the one at
// `to_index`: +1, -1 or 0. `mirrored` flips it, for a strip drawn right to
// left.
int StripDirection(int from_index, int to_index, bool mirrored);

}  // namespace aerie_sidebar

#endif  // COMPONENTS_AERIE_SIDEBAR_AERIE_SIDEBAR_PANE_STRIP_H_
