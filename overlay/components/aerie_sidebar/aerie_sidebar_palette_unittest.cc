// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

// The sidebar palette (issue #215, item 7): every colour comes from the token
// tables, follows the colour mode and the Workspace colour, and the text stays
// readable on the row colours.

#include <string>

#include "components/aerie_sidebar/aerie_sidebar_palette.h"

#include "components/aerie_design_tokens/aerie_tokens.h"
#include "components/aerie_frame/aerie_frame_look.h"
#include "components/aerie_frame/aerie_frame_palette.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace aerie_sidebar {
namespace {

using aerie::tokens::ColorMode;
using aerie::tokens::ThemeId;

TEST(AerieSidebarPaletteTest, RowColoursAreTheThemeTokens) {
  for (ColorMode mode : {ColorMode::kLight, ColorMode::kDark}) {
    const SidebarPalette p = ResolveSidebarPalette(ThemeId::kVivid, mode, "dusk");
    const auto& t = aerie::tokens::GetThemeTokens(ThemeId::kVivid, mode);
    EXPECT_EQ(p.row_hover, t.color_row_hover);
    EXPECT_EQ(p.row_selected, t.color_row_selected);
    EXPECT_EQ(p.divider, t.color_divider);
    EXPECT_EQ(p.control_close_hover, t.color_status_danger);
  }
}

TEST(AerieSidebarPaletteTest, TextAndAccentAreTheFramesOwn) {
  for (ColorMode mode : {ColorMode::kLight, ColorMode::kDark}) {
    const SidebarPalette p =
        ResolveSidebarPalette(ThemeId::kVivid, mode, "tide");
    const aerie_frame::FramePalette f =
        aerie_frame::ResolveFramePalette(ThemeId::kVivid, mode, "tide");
    EXPECT_EQ(p.text, f.text);
    EXPECT_EQ(p.text_muted, f.text_muted);
    EXPECT_EQ(p.accent, f.accent);
  }
}

TEST(AerieSidebarPaletteTest, ThePeekedSidebarIsOpaqueAndHasTheTokenShadow) {
  for (aerie::tokens::ColorMode mode :
       {aerie::tokens::ColorMode::kLight, aerie::tokens::ColorMode::kDark}) {
    const SidebarPalette palette =
        ResolveSidebarPalette(aerie_frame::kDefaultTheme, mode, "dusk");
    EXPECT_EQ(SkColorGetA(palette.peek_surface), 255u);
    const aerie::tokens::Shadow& token =
        aerie::tokens::GetThemeTokens(aerie_frame::kDefaultTheme, mode)
            .shadow_peek;
    EXPECT_EQ(palette.peek_shadow.count, token.count);
    EXPECT_EQ(palette.peek_shadow.layers[0].blur, 40);
    EXPECT_EQ(palette.peek_shadow.layers[0].y, 12);
  }
}

TEST(AerieSidebarPaletteTest, TheModeChangesTheColours) {
  const SidebarPalette light =
      ResolveSidebarPalette(ThemeId::kVivid, ColorMode::kLight, "dusk");
  const SidebarPalette dark =
      ResolveSidebarPalette(ThemeId::kVivid, ColorMode::kDark, "dusk");
  EXPECT_NE(light.text, dark.text);
  EXPECT_NE(light.row_selected, dark.row_selected);
  EXPECT_NE(light.row_hover, dark.row_hover);
}

TEST(AerieSidebarPaletteTest, TheWorkspaceColourChangesTheAccentNotTheText) {
  const SidebarPalette dusk =
      ResolveSidebarPalette(ThemeId::kVivid, ColorMode::kLight, "dusk");
  const SidebarPalette tide =
      ResolveSidebarPalette(ThemeId::kVivid, ColorMode::kLight, "tide");
  EXPECT_NE(dusk.accent, tide.accent);
  EXPECT_EQ(dusk.text, tide.text);
  EXPECT_EQ(dusk.row_selected, tide.row_selected);
}

TEST(AerieSidebarPaletteTest, WindowControlsAreTheTextColourAtTheMockupShares) {
  for (ColorMode mode : {ColorMode::kLight, ColorMode::kDark}) {
    const SidebarPalette p = ResolveSidebarPalette(ThemeId::kVivid, mode, "dusk");
    EXPECT_EQ(SkColorSetA(p.control_rest, 255), SkColorSetA(p.text, 255));
    EXPECT_EQ(SkColorSetA(p.control_hover, 255), SkColorSetA(p.text, 255));
    EXPECT_NEAR(SkColorGetA(p.control_rest), 56, 1);
    EXPECT_NEAR(SkColorGetA(p.control_hover), 102, 1);
  }
}

// The text of a row has to stay readable on the row colours, over the frame
// the row is drawn on. The frame is sampled at the corner nearest the sidebar
// and at the far corner of the column, which are the lightest and darkest
// places (aerie_frame_unittest.cc has the same sample grid). The floor is 4.5:1,
// the WCAG AA floor for body text; check_contrast.py holds the same floor for
// every theme. (The dark `row-selected` token was once too bright for it on
// the sand and mint Workspaces and is lowered to pass.)
TEST(AerieSidebarPaletteTest, TextIsReadableOnTheRowColoursOverTheFrame) {
  const gfx::Size window(1440, 900);
  for (ThemeId theme : {ThemeId::kVivid, ThemeId::kClean}) {
    for (ColorMode mode : {ColorMode::kLight, ColorMode::kDark}) {
      for (int i = 0; i < aerie::tokens::kWorkspacePresetCount; ++i) {
        const char* colour = aerie::tokens::kWorkspacePresetIds[i];
        const SidebarPalette p = ResolveSidebarPalette(theme, mode, colour);
        const aerie_frame::FramePalette f =
            aerie_frame::ResolveFramePalette(theme, mode, colour);
        for (const gfx::PointF& point :
             {gfx::PointF(0, 0), gfx::PointF(aerie::tokens::kSizeSidebarWidth,
                                             window.height()),
              gfx::PointF(aerie::tokens::kSizeSidebarWidth / 2, 450)}) {
          const SkColor frame = aerie_frame::FrameColorAt(
              f, window, /*sidebar_on_right=*/false, point);
          for (SkColor row : {p.row_selected, p.row_hover}) {
            const SkColor under = aerie_frame::Over(row, frame);
            EXPECT_GE(aerie_frame::ContrastRatio(p.text, under), 4.5)
                << colour << " mode " << static_cast<int>(mode);
          }
        }
      }
    }
  }
}

// ---- Themes and forced colours (issue #185) ------------------------------

TEST(AerieSidebarPaletteTest, TheFocusRingIsWiderInHighContrastOnly) {
  for (ColorMode mode : {ColorMode::kLight, ColorMode::kDark}) {
    for (int t = 0; t < aerie::tokens::kThemeCount; ++t) {
      const ThemeId theme = static_cast<ThemeId>(t);
      const SidebarPalette p = ResolveSidebarPalette(theme, mode, "dusk");
      EXPECT_EQ(p.focus_ring_width,
                theme == ThemeId::kHighContrast
                    ? 3
                    : static_cast<int>(aerie::tokens::kSizeFocusRingWidth))
          << t;
    }
  }
}

TEST(AerieSidebarPaletteTest, EveryThemeKeepsTextReadableOnItsRowFills) {
  const gfx::Size window(1440, 900);
  for (int t = 0; t < aerie::tokens::kThemeCount; ++t) {
    const ThemeId theme = static_cast<ThemeId>(t);
    const double minimum = theme == ThemeId::kHighContrast ? 7.0 : 4.5;
    for (ColorMode mode : {ColorMode::kLight, ColorMode::kDark}) {
      const SidebarPalette p = ResolveSidebarPalette(theme, mode, "dusk");
      const aerie_frame::FramePalette f =
          aerie_frame::ResolveFramePalette(theme, mode, "dusk");
      for (const gfx::PointF& point :
           {gfx::PointF(0, 0), gfx::PointF(260, 900), gfx::PointF(130, 450)}) {
        const SkColor frame =
            aerie_frame::FrameColorAt(f, window, false, point);
        for (SkColor row : {p.row_selected, p.row_hover}) {
          EXPECT_GE(
              aerie_frame::ContrastRatio(p.text, aerie_frame::Over(row, frame)),
              minimum)
              << t << " " << static_cast<int>(mode);
        }
      }
    }
  }
}

TEST(AerieSidebarPaletteTest, ForcedColoursUseTheSystemColoursOnly) {
  const aerie_frame::SystemColours system{SK_ColorBLACK, SK_ColorWHITE,
                                          SkColorSetRGB(0x1A, 0xEB, 0xFF)};
  const SidebarPalette p = ResolveSystemSidebarPalette(system);
  EXPECT_EQ(p.text, SK_ColorWHITE);
  EXPECT_EQ(p.text_muted, SK_ColorWHITE);
  EXPECT_EQ(p.accent, system.accent);
  EXPECT_EQ(p.divider, SK_ColorWHITE);
  EXPECT_EQ(p.peek_surface, SK_ColorBLACK);
  EXPECT_EQ(SkColorGetA(p.row_selected), 255u);
  EXPECT_GE(p.focus_ring_width, 2);
  // The selected row is told apart from the others by more than hue.
  EXPECT_NE(p.row_selected, p.row_hover);
  EXPECT_GE(aerie_frame::ContrastRatio(p.text, p.row_selected), 3.0);
  EXPECT_GE(aerie_frame::ContrastRatio(p.text, p.row_hover), 3.0);
}

// The switcher overlay (issue #269) is a popover, like the command bar: it sits
// on the popover surface and takes the popover text colours. Its text must be
// readable there (4.5:1), and the fallback globe and the selection ring, which
// are graphics, must stand out (3:1), in every theme, colour mode and
// Workspace preset.
TEST(AerieSidebarPaletteTest, ThePopoverColoursAreReadableOnThePopoverSurface) {
  for (int t = 0; t < aerie::tokens::kThemeCount; ++t) {
    const ThemeId theme = static_cast<ThemeId>(t);
    const double text_floor = theme == ThemeId::kHighContrast ? 7.0 : 4.5;
    for (ColorMode mode : {ColorMode::kLight, ColorMode::kDark}) {
      for (int i = 0; i < aerie::tokens::kWorkspacePresetCount; ++i) {
        const char* colour = aerie::tokens::kWorkspacePresetIds[i];
        const SidebarPalette p = ResolveSidebarPalette(theme, mode, colour);
        const std::string where = std::to_string(t) + " " + colour + " mode " +
                                  std::to_string(static_cast<int>(mode));
        EXPECT_EQ(SkColorGetA(p.popover_surface), 255u) << where;
        EXPECT_GE(aerie_frame::ContrastRatio(p.popover_text, p.popover_surface),
                  text_floor)
            << where;
        EXPECT_GE(
            aerie_frame::ContrastRatio(p.popover_text_muted, p.popover_surface),
            text_floor)
            << where;
        // The selected card's fill, over the surface.
        EXPECT_GE(aerie_frame::ContrastRatio(
                      p.popover_text,
                      aerie_frame::Over(p.row_selected, p.popover_surface)),
                  text_floor)
            << where;
        EXPECT_GE(aerie_frame::ContrastRatio(p.popover_accent, p.popover_surface),
                                         3.0)
            << where;
      }
    }
  }
}

// The letter on a Workspace icon (issue #349) is `text-on-accent`, or the
// readable one of black and white where the token is not: it reads on the
// accent fill in every theme, mode and preset (ADR 0007, the contrast floor).
TEST(AerieSidebarPaletteTest, TheTextOnTheAccentIsReadableOnIt) {
  for (int t = 0; t < aerie::tokens::kThemeCount; ++t) {
    const ThemeId theme = static_cast<ThemeId>(t);
    const double floor = theme == ThemeId::kHighContrast ? 7.0 : 4.5;
    for (ColorMode mode : {ColorMode::kLight, ColorMode::kDark}) {
      for (int i = 0; i < aerie::tokens::kWorkspacePresetCount; ++i) {
        const char* colour = aerie::tokens::kWorkspacePresetIds[i];
        const SidebarPalette p = ResolveSidebarPalette(theme, mode, colour);
        EXPECT_EQ(p.on_accent,
                  aerie_frame::ResolveChromeColors(theme, mode, colour).on_accent)
            << t << " " << colour;
        EXPECT_GE(aerie_frame::ContrastRatio(p.on_accent, p.accent), floor)
            << t << " " << colour << " mode " << static_cast<int>(mode);
      }
    }
  }
}

TEST(AerieSidebarPaletteTest, ThePopoverSurfaceChangesWithTheColourMode) {
  const SidebarPalette light =
      ResolveSidebarPalette(ThemeId::kVivid, ColorMode::kLight, "dusk");
  const SidebarPalette dark =
      ResolveSidebarPalette(ThemeId::kVivid, ColorMode::kDark, "dusk");
  EXPECT_NE(light.popover_surface, dark.popover_surface);
  EXPECT_EQ(dark.popover_surface,
            aerie::tokens::GetThemeTokens(ThemeId::kVivid, ColorMode::kDark)
                .color_surface_popover);
}

}  // namespace
}  // namespace aerie_sidebar
