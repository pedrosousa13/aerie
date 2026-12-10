// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/aerie_look/aerie_look.h"

#include "components/aerie_design_tokens/aerie_appearance_prefs.h"
#include "components/aerie_frame/aerie_frame_palette.h"
#include "components/aerie_tab_model/tab_model_types.h"
#include "components/prefs/pref_service.h"
#include "ui/color/color_id.h"
#include "ui/color/color_provider.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/widget/widget.h"

namespace aerie_look {

aerie::tokens::EffectiveLookInputs ReadLookInputs(
    const PrefService& prefs,
    const aerie_tab_model::Workspace* workspace,
    const ui::NativeTheme& native_theme,
    const views::Widget* widget) {
  aerie::tokens::EffectiveLookInputs inputs =
      workspace ? aerie::appearance::ReadLookChoice(prefs, workspace->theme,
                                                    workspace->mode)
                : aerie::appearance::ReadGlobalChoice(prefs);
  // A window that a Workspace's own mode pins (WindowColorModeOverride)
  // reports that mode, not the operating system's, so the native theme answers
  // for a Workspace with a mode of its own and for a window still pinned by
  // the one it showed before. The system's answer only matters for Mode
  // "System", and the browser's colour scheme is then "System" too, which
  // follows the native theme.
  const bool window_answers = widget && !inputs.workspace_mode &&
                              !widget->color_mode_override();
  inputs.os_dark =
      window_answers
          ? widget->GetColorMode() == ui::ColorProviderKey::ColorMode::kDark
          : native_theme.preferred_color_scheme() ==
                ui::NativeTheme::PreferredColorScheme::kDark;
  inputs.os_contrast_more = native_theme.preferred_contrast() ==
                            ui::NativeTheme::PreferredContrast::kMore;
  inputs.forced_colors =
      native_theme.forced_colors() != ui::ColorProviderKey::ForcedColors::kNone;
  return inputs;
}

aerie::tokens::EffectiveLook ComputeEffectiveLook(
    const PrefService& prefs,
    const aerie_tab_model::Workspace* workspace,
    const ui::NativeTheme& native_theme,
    const views::Widget* widget) {
  return aerie::tokens::ResolveEffectiveLook(
      ReadLookInputs(prefs, workspace, native_theme, widget));
}

std::string WorkspaceColour(const aerie_tab_model::Workspace* workspace) {
  return workspace ? workspace->colour
                   : std::string(aerie_frame::kFallbackColour);
}

aerie_frame::SystemColours ReadSystemColours(
    const ui::ColorProvider& provider) {
  return {provider.GetColor(ui::kColorCssSystemWindow),
          provider.GetColor(ui::kColorCssSystemWindowText),
          provider.GetColor(ui::kColorCssSystemHighlight)};
}

}  // namespace aerie_look
