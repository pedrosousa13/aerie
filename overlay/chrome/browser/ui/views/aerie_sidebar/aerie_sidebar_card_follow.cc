// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_card_follow.h"

#include "base/auto_reset.h"
#include "base/functional/bind.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "ui/compositor/layer.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/controls/native/native_view_host.h"
#include "ui/views/view_utils.h"

namespace {
// The layout runs in the frame after the pref changes.
constexpr base::TimeDelta kArmWindow = base::Milliseconds(300);

// Asks every native view host under `view` to lay out in the next layout.
void InvalidateNativeViewHosts(views::View* view) {
  if (auto* host = views::AsViewClass<views::NativeViewHost>(view)) {
    host->InvalidateLayout();
  }
  for (views::View* child : view->children()) {
    InvalidateNativeViewHosts(child);
  }
}
}  // namespace

AerieSidebarCardFollow::AerieSidebarCardFollow() = default;

AerieSidebarCardFollow::~AerieSidebarCardFollow() {
  // A card that is still alive is left as the layout put it.
  Cancel();
  StopObservingAnimator();
}

void AerieSidebarCardFollow::Follow(views::View* card,
                                    bool reduced,
                                    int outer_edge_sign,
                                    aerie::tokens::MotionDuration duration,
                                    aerie::tokens::MotionEasing easing,
                                    const PrefService* prefs) {
  if (!card_) {
    card_ = card;
    observation_.Observe(card);
    last_edge_ = EdgeOf(card->bounds());
  }
  if (reduced) {
    Cancel();
    return;
  }
  Arm(outer_edge_sign, duration, easing, prefs);
}

int AerieSidebarCardFollow::EdgeOf(const gfx::Rect& bounds) const {
  // The edge that faces the sidebar: the left one of a card with the sidebar on
  // its left.
  return outer_edge_sign_ < 0 ? bounds.x() : bounds.right();
}

void AerieSidebarCardFollow::Arm(int outer_edge_sign,
                                 aerie::tokens::MotionDuration duration,
                                 aerie::tokens::MotionEasing easing,
                                 const PrefService* prefs) {
  outer_edge_sign_ = outer_edge_sign;
  duration_ = duration;
  easing_ = easing;
  prefs_ = prefs;
  last_edge_ = EdgeOf(card_->bounds());
  // The layout that moves the card places the page with the card's transform
  // folded in (NativeViewHost::Layout), so the card must be untransformed while
  // it runs. What the card still had to travel is carried to the next follow.
  carried_x_ = 0;
  if (card_->layer()) {
    carried_x_ = card_->layer()->transform().To2dTranslation().x();
    base::AutoReset<bool> stopping(&stopping_, true);
    motion_.Abort();
    card_->layer()->SetTransform(gfx::Transform());
  }
  armed_ = true;
  arm_timer_.Start(FROM_HERE, kArmWindow,
                   base::BindOnce(&AerieSidebarCardFollow::Cancel,
                                  base::Unretained(this)));
}

void AerieSidebarCardFollow::Cancel() {
  armed_ = false;
  arm_timer_.Stop();
  carried_x_ = 0;
  if (!card_) {
    return;
  }
  {
    base::AutoReset<bool> stopping(&stopping_, true);
    motion_.Abort();
  }
  if (card_->layer()) {
    card_->layer()->SetTransform(gfx::Transform());
  }
  Finish();
}

void AerieSidebarCardFollow::OnViewBoundsChanged(views::View* observed_view) {
  const int edge = EdgeOf(observed_view->bounds());
  const int delta = last_edge_ - edge;
  last_edge_ = edge;
  if (armed_ && delta != 0) {
    armed_ = false;
    arm_timer_.Stop();
    // The card's own layout has run, but the native view hosts under it only
    // queue theirs (NativeViewHost::OnVisibleBoundsChanged), and that queued
    // layout would run in the next frame with the transform on, which folds
    // the offset into the page a second time. Laying out the hosts alone does
    // not help: it leaves the needs-layout flag of the host and of every view
    // between it and the card set, so the next layout pass runs the host again.
    // Measured: with only the hosts laid out here, the page layer was 260 px off
    // on every sampled frame of ThePageIsUnderTheCardAfterHideAndShowWithMotion.
    // A layout of the card clears those flags. It is safe here: this notification
    // comes after View::SetBoundsRect has finished the card's own layout, so the
    // card is not in the middle of one.
    observed_view->DeprecatedLayoutImmediately();
    const float offset = static_cast<float>(delta) + carried_x_;
    carried_x_ = 0;
    Start(offset);
  }
}

void AerieSidebarCardFollow::OnViewIsDeleting(views::View* observed_view) {
  // The card takes its layer with it.
  StopObservingAnimator();
  motion_.Abort();
  arm_timer_.Stop();
  armed_ = false;
  owns_layer_ = false;
  carried_x_ = 0;
  observation_.Reset();
  card_ = nullptr;
}

void AerieSidebarCardFollow::Start(float start_offset_x) {
  {
    base::AutoReset<bool> stopping(&stopping_, true);
    motion_.Abort();
  }
  if (!card_->layer()) {
    card_->SetPaintToLayer();
    card_->layer()->SetFillsBoundsOpaquely(false);
    owns_layer_ = true;
  }
  ui::Layer* layer = card_->layer();
  // The card is drawn where the layout had it, plus what it still had to
  // travel from an earlier follow. It starts there and ends at its new bounds.
  layer->SetTransform(gfx::Transform::MakeTranslation(start_offset_x, 0));
  if (animator_ != layer->GetAnimator()) {
    StopObservingAnimator();
    animator_ = layer->GetAnimator();
    animator_->AddObserver(this);
  }
  aerie::motion::LayerMotion target;
  target.transform = gfx::Transform();
  motion_ = aerie::motion::AnimateLayer(layer, target, duration_, easing_,
                                        prefs_);
  // A motion that did not start (animations off) has already ended.
  if (!motion_.IsAnimating()) {
    PostFinish();
  }
}

void AerieSidebarCardFollow::OnLayerAnimationEnded(
    ui::LayerAnimationSequence* sequence) {
  // Not inside the animator's own notification: the layer goes away.
  PostFinish();
}

void AerieSidebarCardFollow::OnLayerAnimationAborted(
    ui::LayerAnimationSequence* sequence) {
  if (!stopping_) {
    PostFinish();
  }
}

void AerieSidebarCardFollow::PostFinish() {
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(&AerieSidebarCardFollow::Finish,
                                weak_factory_.GetWeakPtr()));
}

void AerieSidebarCardFollow::StopObservingAnimator() {
  if (animator_) {
    animator_->RemoveObserver(this);
    animator_.reset();
  }
}

void AerieSidebarCardFollow::Finish() {
  // A follow that began after the end was posted keeps its layer.
  if (!card_ || armed_ || motion_.IsAnimating()) {
    return;
  }
  StopObservingAnimator();
  if (owns_layer_ && card_->layer()) {
    card_->layer()->SetTransform(gfx::Transform());
    card_->DestroyLayer();
    owns_layer_ = false;
    // Whatever laid the page out during the slide, place it for the resting
    // card.
    InvalidateNativeViewHosts(card_);
  }
}
