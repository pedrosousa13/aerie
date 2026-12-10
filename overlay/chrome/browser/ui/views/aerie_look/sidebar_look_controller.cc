// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/aerie_look/sidebar_look_controller.h"

#include <optional>
#include <string>

#include "base/functional/bind.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/themes/theme_service.h"
#include "chrome/browser/themes/theme_service_factory.h"
#include "chrome/browser/ui/color/aerie/aerie_color_mixer.h"
#include "chrome/browser/ui/views/aerie_look/aerie_look.h"
#include "chrome/common/pref_names.h"
#include "components/aerie_design_tokens/aerie_appearance_prefs.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/prefs/pref_service.h"
#include "ui/color/color_provider_key.h"
#include "ui/color/color_provider_manager.h"
#include "ui/views/widget/widget.h"

namespace {

using aerie::tokens::ModeChoice;

ThemeService::BrowserColorScheme SchemeOf(ModeChoice choice) {
  switch (choice) {
    case ModeChoice::kLight:
      return ThemeService::BrowserColorScheme::kLight;
    case ModeChoice::kDark:
      return ThemeService::BrowserColorScheme::kDark;
    case ModeChoice::kSystem:
      break;
  }
  return ThemeService::BrowserColorScheme::kSystem;
}

ModeChoice ChoiceOf(ThemeService::BrowserColorScheme scheme) {
  switch (scheme) {
    case ThemeService::BrowserColorScheme::kLight:
      return ModeChoice::kLight;
    case ThemeService::BrowserColorScheme::kDark:
      return ModeChoice::kDark;
    case ThemeService::BrowserColorScheme::kSystem:
      break;
  }
  return ModeChoice::kSystem;
}

ModeChoice ModePref(const PrefService& prefs) {
  return aerie::appearance::ParseModeChoice(
             prefs.GetString(aerie::appearance::kModePref))
      .value_or(ModeChoice::kSystem);
}

}  // namespace

SidebarLookController::SidebarLookController(Profile* profile,
                                             aerie_tab_model::TabModel* model,
                                             Client* client)
    : profile_(profile),
      model_(model),
      client_(client),
      crossfade_(profile->GetPrefs()) {
  PrefService* prefs = profile_->GetPrefs();
  ThemeService* themes = ThemeServiceFactory::GetForProfile(profile_);

  // The first window of the session settles which of the two holds the Mode:
  // the Aerie pref when the user has set it, else the browser's colour scheme
  // (a person who chose Dark before Aerie keeps it). Nothing is animated, and
  // it is done before the first colour provider of the window is built.
  if (themes) {
    if (prefs->GetUserPrefValue(aerie::appearance::kModePref)) {
      SyncBrowserColorSchemeFromMode();
    } else if (themes->GetBrowserColorScheme() !=
               ThemeService::BrowserColorScheme::kSystem) {
      prefs->SetString(aerie::appearance::kModePref,
                       aerie::appearance::ModeChoiceName(
                           ChoiceOf(themes->GetBrowserColorScheme())));
    }
  }

  pref_registrar_.Init(prefs);
  const auto on_appearance = base::BindRepeating(
      &SidebarLookController::OnAppearancePrefChanged, base::Unretained(this));
  pref_registrar_.Add(aerie::appearance::kThemePref, on_appearance);
  pref_registrar_.Add(aerie::appearance::kModePref, on_appearance);
  pref_registrar_.Add(
      prefs::kBrowserColorScheme,
      base::BindRepeating(&SidebarLookController::OnBrowserColorSchemeChanged,
                          base::Unretained(this)));

  native_theme_observations_.AddObservation(
      ui::NativeTheme::GetInstanceForNativeUi());
  // The client is still being made: it reads the look when it is ready.
  Apply(/*notify_client=*/false);
}

SidebarLookController::~SidebarLookController() {
  // Nothing of the fade outlives the controller, in any order of teardown.
  crossfade_.Cancel();
}

const ui::NativeTheme& SidebarLookController::native_theme() const {
  views::Widget* widget = client_->GetLookWidget();
  return widget ? *widget->GetNativeTheme()
                : *ui::NativeTheme::GetInstanceForNativeUi();
}

aerie::tokens::EffectiveLook SidebarLookController::look() const {
  return aerie_look::ComputeEffectiveLook(
      *profile_->GetPrefs(), ActiveWorkspace(), native_theme(),
      client_->GetLookWidget());
}

void SidebarLookController::SetWindow(aerie_tab_model::WindowId window) {
  window_ = window;
}

const aerie_tab_model::Workspace* SidebarLookController::ActiveWorkspace()
    const {
  if (!model_) {
    return nullptr;
  }
  if (!window_) {
    return &model_->home_workspace();
  }
  const aerie_tab_model::Workspace* active =
      model_->GetWorkspace(model_->active_workspace_id(*window_));
  return active ? active : &model_->home_workspace();
}

void SidebarLookController::OnWorkspaceChanged() {
  Apply();
}

void SidebarLookController::OnActiveWorkspaceWillChange(
    const std::string& workspace_id) {
  const aerie_tab_model::Workspace* next =
      model_ ? model_->GetWorkspace(workspace_id) : nullptr;
  if (!next || !has_applied_) {
    return;
  }
  const aerie::tokens::EffectiveLook next_look =
      aerie_look::ComputeEffectiveLook(*profile_->GetPrefs(), next,
                                       native_theme(),
                                       client_->GetLookWidget());
  if (next_look != applied_look_ ||
      aerie_look::WorkspaceColour(next) != applied_colour_) {
    crossfade_.Start(client_->GetLookWidget(),
                     LookCrossfade::Trigger::kWorkspaceSwitch);
  }
}

void SidebarLookController::OnAddedToWidget() {
  views::Widget* widget = client_->GetLookWidget();
  if (widget &&
      !native_theme_observations_.IsObservingSource(widget->GetNativeTheme())) {
    widget_native_theme_ = widget->GetNativeTheme();
    native_theme_observations_.AddObservation(widget_native_theme_);
  }
  Apply();
}

void SidebarLookController::OnRemovedFromWidget() {
  crossfade_.Cancel();
  if (widget_native_theme_ &&
      native_theme_observations_.IsObservingSource(widget_native_theme_)) {
    native_theme_observations_.RemoveObservation(widget_native_theme_);
  }
  widget_native_theme_ = nullptr;
}

void SidebarLookController::OnNativeThemeUpdated(
    ui::NativeTheme* observed_theme) {
  Apply();
}

void SidebarLookController::OnAppearancePrefChanged() {
  // The snapshot is taken first, while the window still has the old look. The
  // views paint in the next frame, so nothing of the new look is in it. A
  // change that leaves the effective look as it was (OLED in light mode, for
  // Clean) has nothing to fade.
  const aerie::tokens::EffectiveLook next = look();
  if (has_applied_ && next != applied_look_) {
    crossfade_.Start(client_->GetLookWidget(),
                     LookCrossfade::Trigger::kSettings);
  }
  SyncBrowserColorSchemeFromMode();
  Apply();
}

void SidebarLookController::OnBrowserColorSchemeChanged() {
  ThemeService* themes = ThemeServiceFactory::GetForProfile(profile_);
  if (!themes) {
    return;
  }
  const ModeChoice choice = ChoiceOf(themes->GetBrowserColorScheme());
  if (ModePref(*profile_->GetPrefs()) != choice) {
    // Written back, so the Settings page shows the mode the browser is in. This
    // runs OnAppearancePrefChanged().
    profile_->GetPrefs()->SetString(aerie::appearance::kModePref,
                                    aerie::appearance::ModeChoiceName(choice));
  }
}

void SidebarLookController::SyncBrowserColorSchemeFromMode() {
  ThemeService* themes = ThemeServiceFactory::GetForProfile(profile_);
  if (!themes) {
    return;
  }
  const ThemeService::BrowserColorScheme scheme =
      SchemeOf(ModePref(*profile_->GetPrefs()));
  if (themes->GetBrowserColorScheme() != scheme) {
    themes->SetBrowserColorScheme(scheme);
  }
}

void SidebarLookController::Apply(bool notify_client) {
  const aerie_tab_model::Workspace* workspace = ActiveWorkspace();
  views::Widget* widget = client_->GetLookWidget();
  // A pin this controller made for the Workspace shown before goes first, so
  // the window answers for the operating system again. A colour mode someone
  // else gave the window is left alone.
  if (widget && pinned_mode_ &&
      !(workspace &&
        aerie::appearance::ParseModeChoice(workspace->mode).has_value())) {
    widget->SetColorModeOverride(std::nullopt);
    pinned_mode_ = false;
  }
  const aerie::tokens::EffectiveLookInputs inputs = aerie_look::ReadLookInputs(
      *profile_->GetPrefs(), workspace, native_theme(), widget);
  const aerie::tokens::EffectiveLook next =
      aerie::tokens::ResolveEffectiveLook(inputs);
  const std::string colour = aerie_look::WorkspaceColour(workspace);
  const bool changed =
      !has_applied_ || next != applied_look_ || colour != applied_colour_;
  has_applied_ = true;
  applied_look_ = next;
  applied_colour_ = colour;

  // Chromium's own surfaces. The ColorProviderKey has no field for the Theme,
  // so a new Theme or Workspace colour empties the cache of providers, and the
  // window's views build theirs again.
  const bool mixer_changed = aerie_color::SetActiveLook(next.theme, colour);
  if (mixer_changed) {
    ui::ColorProviderManager::Get().ResetColorProviderCache();
  }
  // Chromium's surfaces of this window (menus, bubbles, dialogs) take the
  // Workspace's own mode; without one, the browser's colour scheme. The widget
  // schedules its theme change itself when the value is new.
  if (const std::optional<aerie::tokens::ColorMode> mode =
          aerie::tokens::WindowColorModeOverride(inputs);
      widget && mode) {
    widget->SetColorModeOverride(*mode == aerie::tokens::ColorMode::kDark
                                     ? ui::ColorProviderKey::ColorMode::kDark
                                     : ui::ColorProviderKey::ColorMode::kLight);
    pinned_mode_ = true;
  }
  if ((changed || mixer_changed) && widget) {
    widget->ResetLastColorProviderKey();
    widget->ThemeChanged();
  }
  if (changed && notify_client) {
    client_->OnEffectiveLookChanged();
  }
}
