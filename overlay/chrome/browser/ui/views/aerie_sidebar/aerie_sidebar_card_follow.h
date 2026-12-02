// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#ifndef CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_SIDEBAR_CARD_FOLLOW_H_
#define CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_SIDEBAR_CARD_FOLLOW_H_

#include "base/memory/raw_ptr.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/scoped_observation.h"
#include "base/timer/timer.h"
#include "components/aerie_design_tokens/aerie_motion.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "ui/compositor/layer_animation_observer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/views/view.h"
#include "ui/views/view_observer.h"

class PrefService;

// The page card follows the sidebar when it shows or hides (issues #215, #219,
// docs/sidebar-design.md, "Page card follow"). The layout gives the card its
// new bounds in one step, as for any width change, and the card then follows
// with a transform from where it was to where it is now. Nothing lays out per
// frame, and only the transform animates.
//
// Follow() before the layout that moves the card. The first change of the
// card's bounds that moves the edge facing the sidebar starts the animation,
// from the distance the edge moved. Under reduced motion the card snaps.
//
// The page is a native view whose layer sits under the card's layer, so it moves
// with the card's transform. NativeViewHost::Layout places it with the card's
// transform folded in, though, which is wrong for a layer that moves with the
// card (the first try of #215 left the page a column width off). So the card is
// untransformed whenever the layout runs: Follow() takes the transform off, the
// layout (and the native view hosts' queued one, which the follower flushes at
// once with a layout of the card) place the page, and only then does the transform start. When the animation ends or
// is aborted, whatever its length, the card gives up its layer and the hosts lay
// out once more.
class AerieSidebarCardFollow : public views::ViewObserver,
                               public ui::LayerAnimationObserver {
 public:
  AerieSidebarCardFollow();
  AerieSidebarCardFollow(const AerieSidebarCardFollow&) = delete;
  AerieSidebarCardFollow& operator=(const AerieSidebarCardFollow&) = delete;
  ~AerieSidebarCardFollow() override;

  // Makes the card follow the sidebar in the next layout that moves it.
  // `card` is the view the window layout sizes (the multi contents view); the
  // first call starts observing it. `outer_edge_sign` is -1 for a sidebar on
  // the left, +1 on the right: it tells which edge of the card faces the
  // sidebar. With `reduced` set the card snaps instead.
  void Follow(views::View* card,
              bool reduced,
              int outer_edge_sign,
              aerie::tokens::MotionDuration duration,
              aerie::tokens::MotionEasing easing,
              const PrefService* prefs);

  // views::ViewObserver:
  void OnViewBoundsChanged(views::View* observed_view) override;
  void OnViewIsDeleting(views::View* observed_view) override;

  // ui::LayerAnimationObserver:
  void OnLayerAnimationEnded(ui::LayerAnimationSequence* sequence) override;
  void OnLayerAnimationAborted(ui::LayerAnimationSequence* sequence) override;
  void OnLayerAnimationScheduled(ui::LayerAnimationSequence* sequence) override {}

 private:
  void Arm(int outer_edge_sign,
           aerie::tokens::MotionDuration duration,
           aerie::tokens::MotionEasing easing,
           const PrefService* prefs);
  // Stops following: the card is untransformed, keeps no layer of ours and
  // stays where the layout put it.
  void Cancel();
  void Start(float start_offset_x);
  // Gives up the layer of the card and lays the page out for the resting card.
  // Runs after the animation, not inside its notification.
  void Finish();
  void PostFinish();
  void StopObservingAnimator();
  int EdgeOf(const gfx::Rect& bounds) const;

  raw_ptr<views::View> card_ = nullptr;
  base::ScopedObservation<views::View, views::ViewObserver> observation_{this};
  scoped_refptr<ui::LayerAnimator> animator_;
  bool armed_ = false;
  // True while this class itself stops an animation, whose abort is not the end
  // of the slide.
  bool stopping_ = false;
  int outer_edge_sign_ = -1;
  aerie::tokens::MotionDuration duration_ = aerie::tokens::MotionDuration::kBase;
  aerie::tokens::MotionEasing easing_ = aerie::tokens::MotionEasing::kStandard;
  raw_ptr<const PrefService> prefs_ = nullptr;
  // The edge of the card facing the sidebar, in the parent's coordinates, as
  // the layout last put it.
  int last_edge_ = 0;
  // What the card still had to travel when Follow() took its transform off.
  float carried_x_ = 0;
  bool owns_layer_ = false;
  aerie::motion::MotionHandle motion_;
  // An arm that no layout has used by then belongs to something else (a drag
  // resize), so it lapses.
  base::OneShotTimer arm_timer_;
  base::WeakPtrFactory<AerieSidebarCardFollow> weak_factory_{this};
};

#endif  // CHROME_BROWSER_UI_VIEWS_AERIE_SIDEBAR_AERIE_SIDEBAR_CARD_FOLLOW_H_
