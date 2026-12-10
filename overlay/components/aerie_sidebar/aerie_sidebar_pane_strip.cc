// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "components/aerie_sidebar/aerie_sidebar_pane_strip.h"

namespace aerie_sidebar {

PaneStripMotion WorkspaceSwitchMotion(int pane_width,
                                      int direction,
                                      bool reduced) {
  PaneStripMotion motion;
  motion.duration = aerie::tokens::MotionDuration::kWorkspaceSwitch;
  motion.easing = aerie::tokens::MotionEasing::kSpringSettle;
  motion.duration_ms = aerie::tokens::GetDurationMs(motion.duration, reduced);
  if (direction == 0) {
    return motion;
  }
  direction = direction > 0 ? 1 : -1;
  if (reduced) {
    motion.animate_opacity = true;
    motion.outgoing_to_opacity = 0.f;
    motion.incoming_from_opacity = 0.f;
    return motion;
  }
  // The strip moves against the direction: a Workspace that comes after the
  // current one enters from the far side and pushes the current one out.
  motion.animate_transform = true;
  motion.outgoing_to_x = -direction * pane_width;
  motion.incoming_from_x = direction * pane_width;
  return motion;
}

int StripDirection(int from_index, int to_index, bool mirrored) {
  const int direction = to_index > from_index ? 1 : to_index < from_index ? -1 : 0;
  return mirrored ? -direction : direction;
}

}  // namespace aerie_sidebar
