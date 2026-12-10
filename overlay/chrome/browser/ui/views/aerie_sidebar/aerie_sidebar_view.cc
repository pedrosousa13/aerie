// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_view.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "base/auto_reset.h"
#include "base/i18n/rtl.h"
#include "base/functional/bind.h"
#include "base/functional/callback_helpers.h"
#include "base/memory/ptr_util.h"
#include "base/memory/scoped_refptr.h"
#include "base/memory/weak_ptr.h"
#include "base/no_destructor.h"
#include "base/strings/string_number_conversions.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/single_thread_task_runner.h"
#include "base/time/time.h"
#include "chrome/app/vector_icons/vector_icons.h"
#include "chrome/browser/aerie_tab_model/pinned_tabs_controller.h"
#include "chrome/browser/aerie_tab_model/sleep_controller.h"
#include "chrome/browser/aerie_tab_model/sleep_controller_factory.h"
#include "chrome/browser/aerie_tab_model/tab_model_service.h"
#include "chrome/browser/aerie_tab_model/tab_model_service_factory.h"
#include "chrome/browser/aerie_tab_model/tab_strip_adapter.h"
#include "chrome/browser/profiles/profile.h"
#include "chrome/browser/sessions/session_restore.h"
#include "chrome/browser/ui/browser_window/public/browser_window_interface.h"
#include "chrome/browser/ui/tabs/public/tab_features.h"
#include "chrome/browser/ui/tabs/tab_muted_utils.h"
#include "chrome/browser/ui/tabs/tab_strip_model.h"
#include "chrome/browser/ui/tabs/tab_strip_model_delegate.h"
#include "chrome/browser/ui/tabs/tab_strip_user_gesture_details.h"
#include "chrome/browser/ui/views/aerie_adblock/aerie_guard_image.h"
#include "chrome/browser/ui/views/aerie_adblock/aerie_guard_page_action_controller.h"
#include "chrome/browser/ui/views/aerie_look/aerie_look.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_context_menu.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_archive_button.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_drag_controller.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_drag_host.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_floating.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_focus_ring.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_folder_controller.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_folder_group.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_folder_row_view.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_folder_sheet.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_card_fade.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_media_card.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_audio_watcher.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_media_controller.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_hover_card.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_recent_tabs.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_peek_driver.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_peek_surface.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_regions.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_rename_popover.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_row_view.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_tile_view.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_top_row.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_workspace_switcher.h"
#include "chrome/common/webui_url_constants.h"
#include "chrome/grit/generated_resources.h"
#include "components/aerie_tab_model/archive.h"
#include "components/aerie_design_tokens/aerie_appearance_prefs.h"
#include "components/aerie_design_tokens/aerie_motion.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "components/aerie_frame/aerie_frame_palette.h"
#include "components/aerie_sidebar/aerie_sidebar_density.h"
#include "components/aerie_sidebar/aerie_sidebar_drag.h"
#include "components/aerie_sidebar/aerie_sidebar_layout.h"
#include "components/aerie_sidebar/aerie_sidebar_motion.h"
#include "components/aerie_sidebar/aerie_sidebar_pane_strip.h"
#include "components/aerie_sidebar/aerie_sidebar_prefs.h"
#include "components/aerie_sidebar/aerie_sidebar_tree.h"
#include "components/aerie_sidebar/aerie_workspace_switcher_model.h"
#include "components/aerie_tab_model/folder_behaviour.h"
#include "components/aerie_tab_model/folder_rules.h"
#include "components/aerie_tab_model/folder_tree.h"
#include "components/aerie_tab_model/pinned_tabs.h"
#include "components/aerie_tab_model/sleep_summary.h"
#include "components/aerie_tab_model/tab_model.h"
#include "components/aerie_tab_model/tab_model_prefs.h"
#include "components/aerie_tab_model/title_resolver.h"
#include "components/aerie_tab_model/title_settings.h"
#include "components/aerie_tab_model/title_tidier.h"
#include "components/constrained_window/constrained_window_views.h"
#include "components/favicon/content/content_favicon_driver.h"
#include "components/prefs/pref_service.h"
#include "components/tabs/public/tab_interface.h"
#include "components/vector_icons/vector_icons.h"
#include "content/public/browser/web_contents.h"
#include "net/base/url_util.h"
#include "ui/base/accelerators/accelerator.h"
#include "ui/base/base_window.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/dialog_model.h"
#include "ui/base/models/image_model.h"
#include "ui/base/window_open_disposition.h"
#include "ui/color/color_provider_key.h"
#include "ui/compositor/layer.h"
#include "ui/compositor/layer_animation_observer.h"
#include "ui/compositor/layer_animator.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/native_theme/native_theme.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/background.h"
#include "ui/views/border.h"
#include "ui/views/bubble/bubble_anchor.h"
#include "ui/views/controls/button/image_button.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/focus/focus_manager.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/layout/fill_layout.h"
#include "ui/views/style/typography.h"
#include "ui/views/view_class_properties.h"
#include "ui/views/widget/widget.h"
#include "url/gurl.h"

namespace {

// How long after the sidebar is built the sleep controller is created (issue
// #179: nothing at startup).
constexpr base::TimeDelta kSleepControllerDelay = base::Seconds(5);
// How long the first Delete on a selection waits for the second (issue #265).
constexpr base::TimeDelta kCloseSelectionConfirmWindow = base::Seconds(4);

// How many pinned rows show before the Pinned list scrolls (`size-pinned-max-rows`).
constexpr int kPinnedMaxVisibleRows = aerie::tokens::kSizePinnedMaxRows;

// The tooltip of the close button of a pinned row: it names the action.
int CloseTooltipMessageId(aerie_tab_model::PinnedCloseAction action) {
  switch (action) {
    case aerie_tab_model::PinnedCloseAction::kResetSleepSwitch:
      return IDS_AERIE_SIDEBAR_CLOSE_RESET_SLEEP;
    case aerie_tab_model::PinnedCloseAction::kSleepSwitch:
      return IDS_AERIE_SIDEBAR_CLOSE_SLEEP;
    case aerie_tab_model::PinnedCloseAction::kUnpinClose:
      return IDS_AERIE_SIDEBAR_CLOSE_CLOSE;
  }
}

// "Can't nest deeper than 5 levels": the tooltip of New folder and of Move to
// new folder when the folder they would make is too deep.
std::u16string TooDeepTooltip() {
  return l10n_util::GetStringFUTF16(
      IDS_AERIE_SIDEBAR_FOLDER_TOO_DEEP,
      base::NumberToString16(aerie_tab_model::kMaxFolderDepth));
}

// The record id of the tab that a row stands for: the id itself, or, for a row
// inside a smart folder (issue #140), the id of the real tab.
std::string RealTabId(const std::string& row_id) {
  if (std::optional<aerie_tab_model::SmartRowRef> ref =
          aerie_tab_model::ParseSmartRowId(row_id)) {
    return ref->tab_id;
  }
  return row_id;
}

// The address and title that a smart folder's rules are matched against.
std::optional<aerie_tab_model::TabFacts> FactsFromTab(tabs::TabInterface* tab) {
  content::WebContents* contents = tab->GetContents();
  if (!contents) {
    return std::nullopt;
  }
  aerie_tab_model::TabFacts facts;
  facts.url = contents->GetLastCommittedURL();
  if (facts.url.is_empty()) {
    // A tab that has not loaded yet (a restored Pinned tab) still knows its
    // page.
    facts.url = contents->GetVisibleURL();
  }
  facts.title = base::UTF16ToUTF8(tab->GetTitle());
  return facts;
}

ui::ImageModel FaviconFor(tabs::TabInterface* tab, SkColor icon_color) {
  content::WebContents* contents = tab->GetContents();
  if (contents) {
    if (auto* driver =
            favicon::ContentFaviconDriver::FromWebContents(contents)) {
      gfx::Image image = driver->GetFavicon();
      if (!image.IsEmpty()) {
        return ui::ImageModel::FromImage(image);
      }
    }
  }
  return ui::ImageModel::FromVectorIcon(vector_icons::kGlobeIcon, icon_color,
                                        aerie::tokens::kSizeIcon);
}

// The most tabs whose resolved title is kept (issue #146).
constexpr size_t kMaxCachedTitles = 2000;

// Settings, Sidebar section, where the rename rules are edited.
constexpr char kRuleEditorSettingsUrl[] = "chrome://settings/appearance";

}  // namespace

const AerieSidebarView::ShownTitle& AerieSidebarView::ShownTitleFor(
    tabs::TabInterface* tab,
    const aerie_tab_model::TabRecord* record) const {
  // A tab with a manual name needs neither the rules nor the tidy: answer
  // before anything is converted, built or looked up (issue #146).
  if (record && record->manual_name) {
    const std::u16string page_title = tab->GetTitle();
    manual_title_ = ShownTitle();
    manual_title_.text = base::UTF8ToUTF16(*record->manual_name);
    manual_title_.source = aerie_tab_model::TitleSource::kManual;
    manual_title_.renamed = true;
    manual_title_.tooltip =
        l10n_util::GetStringFUTF16(
            IDS_AERIE_SIDEBAR_RENAMED_TOOLTIP,
            std::u16string(aerie_tab_model::BoundTitleUtf16(page_title))) +
        u"\n" + l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_RENAMED_PRECEDENCE);
    return manual_title_;
  }
  const std::u16string page_title = tab->GetTitle();
  if (!record) {
    plain_title_ = ShownTitle();
    plain_title_.text = page_title;
    return plain_title_;
  }
  // Resolve only when something the answer depends on changed: the page title,
  // the address. The settings drop the cache. A hit compares what is already
  // held and builds nothing.
  static const GURL kNoUrl;
  const GURL& url = tab->GetContents()
                        ? tab->GetContents()->GetLastCommittedURL()
                        : kNoUrl;
  auto cached = title_cache_.find(record->id);
  if (cached == title_cache_.end() ||
      cached->second.key !=
          aerie_tab_model::BoundTitleUtf16(page_title) ||
      cached->second.url != url) {
    if (title_cache_.size() >= kMaxCachedTitles) {
      title_cache_.clear();
    }
    CachedTitle entry;
    entry.key = std::u16string(aerie_tab_model::BoundTitleUtf16(page_title));
    entry.url = url;
    const std::string utf8 = base::UTF16ToUTF8(page_title);
    const aerie_tab_model::ResolvedTitle resolved =
        title_resolver_.ResolveTitle(*record, utf8, url);
    // What the tooltip calls the original is cut at the bound too.
    const std::u16string original(
        aerie_tab_model::BoundTitleUtf16(page_title));
    ShownTitle& shown = entry.shown;
    shown.source = resolved.source;
    if (resolved.source == aerie_tab_model::TitleSource::kRule) {
      // The rule's name; a rule with no name shows what it matches.
      shown.text = base::UTF8ToUTF16(resolved.text);
      shown.note = l10n_util::GetStringFUTF16(
          IDS_AERIE_SIDEBAR_RULE_RENAMED_TOOLTIP,
          base::UTF8ToUTF16(resolved.detail), original);
    } else if (resolved.source == aerie_tab_model::TitleSource::kTidy) {
      shown.text = base::UTF8ToUTF16(resolved.text);
      shown.note = l10n_util::GetStringFUTF16(IDS_AERIE_SIDEBAR_TIDIED_TOOLTIP,
                                              original);
    }
    cached = title_cache_.insert_or_assign(record->id, std::move(entry)).first;
  }
  ShownTitle& shown = cached->second.shown;
  if (shown.source == aerie_tab_model::TitleSource::kPage &&
      shown.text != page_title) {
    // The page title itself is shown whole; it is only copied when it differs.
    shown.text = page_title;
  }
  return shown;
}

void AerieSidebarView::OnTitleSettingsChanged() {
  title_settings_ =
      aerie_tab_model::GetTitleSettings(*browser_->GetProfile()->GetPrefs());
  title_cache_.clear();
  UpdateRows();
}

void AerieSidebarView::MakeRuleFromTab(const std::string& tab_id) {
  tabs::TabInterface* tab = FindTab(tab_id);
  if (!tab) {
    return;
  }
  // The editor opens in Settings with the tab's host and title filled in. Both
  // come from a page, so they travel as query values (escaped) and the page
  // only ever sets them as the text of two fields.
  const GURL page_url =
      tab->GetContents() ? tab->GetContents()->GetLastCommittedURL() : GURL();
  const std::u16string title =
      aerie_tab_model::CutToManualNameLength(tab->GetTitle());
  const bool has_host = page_url.is_valid() && page_url.has_host();
  GURL settings(kRuleEditorSettingsUrl);
  settings = net::AppendQueryParameter(
      settings, "aerieRuleHost",
      has_host ? std::string(page_url.host()) : std::string());
  settings = net::AppendQueryParameter(settings, "aerieRuleTitle",
                                       base::UTF16ToUTF8(title));
  browser_->OpenGURL(settings, WindowOpenDisposition::kNewForegroundTab);
}

// The Favorites and Pinned lists tell the view that they changed; the view
// syncs every section in one task.
class AerieSidebarView::SectionNotifier
    : public aerie_sidebar::TodayList::Delegate {
 public:
  explicit SectionNotifier(AerieSidebarView* view) : view_(view) {}
  void OnRowInserted(int, const std::string&) override { view_->ScheduleSync(); }
  void OnRowRemoved(int, const std::string&) override { view_->ScheduleSync(); }
  void OnRowsReset() override { view_->ScheduleSync(); }

 private:
  const raw_ptr<AerieSidebarView> view_;
};

// Tells the view when the region's layer starts and stops animating. The slide
// of a show, of a hide and of a peek is one animation of that layer, and the
// opaque card and the rows are under it: they move and fade as one only if the
// card is there for the whole of it (issue #248).
class AerieSidebarView::SlideObserver : public ui::LayerAnimationObserver {
 public:
  explicit SlideObserver(AerieSidebarView* view) : view_(view) {}
  ~SlideObserver() override { Reset(); }

  // Observes the animator of `layer`; the same animator again is a no-op, and a
  // layer that was recreated (a new animator) is picked up the next time this
  // runs. Sequences already running are reported at once.
  void Observe(ui::Layer* layer) {
    if (!layer) {
      Reset();
      return;
    }
    if (animator_.get() == layer->GetAnimator()) {
      return;
    }
    Reset();
    // `animator_` is set before AddObserver on purpose: AddObserver reports the
    // running sequences at once, that reaches UpdatePeekSurface, and
    // UpdatePeekSurface calls Observe again. With the animator already held,
    // that inner call finds the same animator and returns, which ends the cycle.
    animator_ = layer->GetAnimator();
    animator_->AddObserver(this);
  }
  void Reset() {
    weak_factory_.InvalidateWeakPtrs();
    sliding_ = false;
    if (animator_) {
      // Leaving the animator tells this observer about each sequence it drops;
      // the view is on its way out or does not need to hear it.
      quiet_ = true;
      animator_->RemoveObserver(this);
      animator_.reset();
      quiet_ = false;
    }
  }
  // True from the first sequence to the end of the last one. A show that
  // interrupts a hide (or the reverse) aborts the old sequences before it
  // schedules the new ones, so "none" is only believed once a task has run
  // and no sequence came: the card stays up across the hand-over.
  bool sliding() const { return sliding_; }

 private:
  void OnLayerAnimationEnded(ui::LayerAnimationSequence*) override {}
  void OnLayerAnimationAborted(ui::LayerAnimationSequence*) override {}
  void OnLayerAnimationScheduled(ui::LayerAnimationSequence*) override {}
  void OnAttachedToSequence(ui::LayerAnimationSequence*) override {
    if (quiet_) {
      return;
    }
    sliding_ = true;
    // Only the card's visibility and the sidebar's layer change here: the card
    // is added once, in a task of its own, so that no view is added from
    // inside a layout walk (this runs from AnimateLayer).
    view_->UpdatePeekSurface();
  }
  void OnDetachedFromSequence(ui::LayerAnimationSequence*) override {
    if (quiet_ || !attached_sequences().empty()) {
      return;
    }
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&SlideObserver::Settle,
                                  weak_factory_.GetWeakPtr()));
  }
  void Settle() {
    if (!attached_sequences().empty()) {
      return;
    }
    sliding_ = false;
    view_->UpdatePeekSurface();
  }

  raw_ptr<AerieSidebarView> view_;
  bool quiet_ = false;
  bool sliding_ = false;
  scoped_refptr<ui::LayerAnimator> animator_;
  base::WeakPtrFactory<SlideObserver> weak_factory_{this};
};

// Ctrl+Shift+1 to 9 and Ctrl+Shift+[ and ] (docs/sidebar-design.md,
// "Shortcuts"; the Linux and Windows map, macOS waits for #132). Registered
// with the window's focus manager, like Ctrl+Tab, so that they work wherever
// the focus is and while the sidebar is hidden. Mouse back and forward and
// Alt+Left and Alt+Right are not here: they are page Back and Forward and never
// switch Workspace.
//
// With them, Ctrl+PageDown and Ctrl+PageUp, so that they stay inside the
// shown Workspace: at the high priority, so they come before Chromium's own
// commands, which the window registers after the sidebar. Ctrl+Tab and
// Ctrl+Shift+Tab are the recent tabs switcher's high-priority keys; it hands
// them to OnTabCycleKey. Only a window with Workspaces registers any of these.
class AerieSidebarView::WorkspaceKeys : public ui::AcceleratorTarget {
 public:
  explicit WorkspaceKeys(AerieSidebarView* view) : view_(view) {}
  WorkspaceKeys(const WorkspaceKeys&) = delete;
  WorkspaceKeys& operator=(const WorkspaceKeys&) = delete;
  ~WorkspaceKeys() override { Detach(); }

  void Attach(views::FocusManager* focus_manager) {
    if (!focus_manager || focus_manager_ == focus_manager) {
      return;
    }
    Detach();
    if (!view_->WorkspaceService()) {
      return;
    }
    focus_manager_ = focus_manager;
    for (const ui::Accelerator& key : aerie_workspace_keys::All()) {
      focus_manager_->RegisterAccelerator(
          key, ui::AcceleratorManager::kNormalPriority, this);
    }
    for (const ui::Accelerator& key : TabCycleKeys()) {
      focus_manager_->RegisterAccelerator(
          key, ui::AcceleratorManager::kHighPriority, this);
    }
  }

  void Detach() {
    if (focus_manager_) {
      focus_manager_->UnregisterAccelerators(this);
      focus_manager_ = nullptr;
    }
  }

  // ui::AcceleratorTarget:
  bool AcceleratorPressed(const ui::Accelerator& accelerator) override {
    if (std::ranges::find(TabCycleKeys(), accelerator) !=
        TabCycleKeys().end()) {
      return view_->OnTabCycleKey(accelerator);
    }
    return view_->OnWorkspaceKey(accelerator);
  }
  bool CanHandleAccelerators() const override {
    return view_->model_ != nullptr && view_->WorkspaceService() != nullptr;
  }

 private:
  // Ctrl+PageDown goes to the next tab, Ctrl+PageUp to the one before:
  // Chromium's IDC_SELECT_NEXT_TAB and IDC_SELECT_PREVIOUS_TAB keys.
  static const std::vector<ui::Accelerator>& TabCycleKeys() {
    static const base::NoDestructor<std::vector<ui::Accelerator>> keys(
        std::vector<ui::Accelerator>{
            ui::Accelerator(ui::VKEY_NEXT, ui::EF_CONTROL_DOWN),
            ui::Accelerator(ui::VKEY_PRIOR, ui::EF_CONTROL_DOWN)});
    return *keys;
  }

  const raw_ptr<AerieSidebarView> view_;
  raw_ptr<views::FocusManager> focus_manager_ = nullptr;
};

AerieSidebarView::AerieSidebarView(BrowserWindowInterface* browser,
                                   base::RepeatingClosure new_tab)
    : browser_(browser),
      new_tab_(std::move(new_tab)),
      title_resolver_(
          aerie_tab_model::TitleResolver::CreateDefault(&title_settings_)) {
  if (auto* service = aerie_tab_model::TabModelServiceFactory::GetForProfile(
          browser_->GetProfile())) {
    model_ = service->model();
    model_->AddObserver(this);
    auto_file_ = service->auto_file();
    if (auto_file_) {
      auto_file_->AddObserver(this);
    }
  }
  palette_ = ResolvePalette();
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kVertical,
      gfx::Insets::VH(aerie::tokens::kSpace8, aerie::tokens::kSpace8),
      aerie::tokens::kSpace4));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);
  box_layout_ = layout;

  GetViewAccessibility().SetRole(ax::mojom::Role::kNavigation);
  GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_NAME));

  // Top row: window controls, the sidebar toggle, Back, Forward, Reload.
  AerieSidebarTopRow::Callbacks top_row_callbacks;
  top_row_callbacks.toggle_sidebar = base::BindRepeating(
      &AerieSidebarView::ToggleSidebar, base::Unretained(this));
  top_row_callbacks.close_window = base::BindRepeating(
      [](BrowserWindowInterface* browser) { browser->GetWindow()->Close(); },
      base::Unretained(browser_.get()));
  top_row_callbacks.minimize_window = base::BindRepeating(
      [](BrowserWindowInterface* browser) { browser->GetWindow()->Minimize(); },
      base::Unretained(browser_.get()));
  top_row_callbacks.toggle_maximize_window = base::BindRepeating(
      [](BrowserWindowInterface* browser) {
        ui::BaseWindow* window = browser->GetWindow();
        if (window->IsMaximized()) {
          window->Restore();
        } else {
          window->Maximize();
        }
      },
      base::Unretained(browser_.get()));
  top_row_ = AddChildView(std::make_unique<AerieSidebarTopRow>(
      std::move(top_row_callbacks), palette_));

  // Address pill: the real location bar goes in when the toolbar has made it.
  pill_ = AddChildView(std::make_unique<AerieSidebarPill>());
  pill_->SetLayoutManager(std::make_unique<views::FillLayout>());
  pill_->GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
  pill_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_ADDRESS));

  // The tab-list pane of the Workspace (issue #349): Favorites, Pinned, the
  // New Tab row and Today. It is what slides when the window switches
  // Workspace, inside a host that clips it while it does. Both have layers of
  // their own from the start, so that the pane's pixels are there to keep when
  // a switch begins.
  pane_host_ = AddChildView(std::make_unique<views::View>());
  pane_host_->SetLayoutManager(std::make_unique<views::FillLayout>());
  pane_host_->SetPaintToLayer();
  pane_host_->layer()->SetFillsBoundsOpaquely(false);
  auto pane_view = std::make_unique<views::BoxLayoutView>();
  pane_view->SetOrientation(views::BoxLayout::Orientation::kVertical);
  pane_view->SetCrossAxisAlignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);
  pane_view->SetBetweenChildSpacing(aerie::tokens::kSpace4);
  views::BoxLayoutView* pane = pane_host_->AddChildView(std::move(pane_view));
  pane_ = pane;
  pane_->SetPaintToLayer();
  pane_->layer()->SetFillsBoundsOpaquely(false);
  layout->SetFlexForView(pane_host_, 1);

  // Favorites (issue #180): a grid of tiles, hidden while it has none.
  favorites_grid_ =
      pane->AddChildView(std::make_unique<AerieSidebarFavoritesGrid>());
  favorites_grid_->SetFocusHandler(base::BindRepeating(
      &AerieSidebarView::FocusTileStop, base::Unretained(this)));
  favorites_grid_->GetViewAccessibility().SetRole(ax::mojom::Role::kGrid);
  favorites_grid_->GetViewAccessibility().SetIsMultiselectable(true);
  favorites_grid_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_FAVORITES));
  favorites_grid_->SetVisible(false);
  // The hairline under Favorites: the drop target for "the end of Favorites"
  // when the grid is empty or not (issue #182).
  favorites_divider_ = pane->AddChildView(std::make_unique<AerieSidebarSectionDivider>(
      palette_, l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_FAVORITES)));

  // Pinned (issue #180): a flat list of rows above the New Tab row. It scrolls
  // on its own after a few rows, so that twenty pinned tabs do not push the
  // Today list off the sidebar.
  constexpr int kPinnedRingRoom = static_cast<int>(
      aerie::tokens::kSizeFocusRingOffset + aerie::tokens::kSizeFocusRingWidth);
  pinned_scroll_ = pane->AddChildView(std::make_unique<views::ScrollView>(
      views::ScrollView::ScrollWithLayers::kDisabled));
  pinned_scroll_->SetBackgroundColor(std::nullopt);
  pinned_scroll_->ClipHeightTo(
      0, kPinnedMaxVisibleRows *
                 (aerie::tokens::kSizeRowHeightComfortable + kPinnedRingRoom) +
             2 * kPinnedRingRoom);
  pinned_scroll_->SetDrawOverflowIndicator(false);
  pinned_scroll_->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  auto pinned = std::make_unique<AerieSidebarTodayTree>();
  pinned->SetOrientation(views::BoxLayout::Orientation::kVertical);
  pinned->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
  pinned->SetBetweenChildSpacing(kPinnedRingRoom);
  pinned->SetInsideBorderInsets(gfx::Insets(kPinnedRingRoom));
  pinned->SetFocusHandler(base::BindRepeating(
      &AerieSidebarView::FocusPinnedTabStop, base::Unretained(this)));
  pinned->GetViewAccessibility().SetRole(ax::mojom::Role::kTree);
  pinned->GetViewAccessibility().SetIsMultiselectable(true);
  pinned->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_PINNED));
  pinned_list_ = pinned_scroll_->SetContents(std::move(pinned));
  pinned_scroll_->SetVisible(false);
  // The hairline under Pinned, above the New Tab row and Today.
  pinned_divider_ = pane->AddChildView(std::make_unique<AerieSidebarSectionDivider>(
      palette_, l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_PINNED)));

  // New Tab row.
  new_tab_row_ = pane->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(
          [](AerieSidebarView* self) { self->new_tab_.Run(); },
          base::Unretained(this)),
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_NEW_TAB)));
  new_tab_label_ = l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_NEW_TAB);
  new_tab_row_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  new_tab_row_->SetImageLabelSpacing(aerie::tokens::kSpace8);
  new_tab_row_->SetPreferredSize(
      gfx::Size(0, aerie::tokens::kSizeRowHeightComfortable));
  new_tab_row_->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_NEW_TAB));
  AerieSidebarFocusRing::InstallOnButton(new_tab_row_, aerie::tokens::kRadiusMd);

  // Today.
  // The heading, and at its end the number of sleeping tabs with an estimate of
  // the memory they freed (issue #179). The estimate's tooltip says it is one.
  auto* today_header =
      pane->AddChildView(std::make_unique<views::BoxLayoutView>());
  today_header_ = today_header;
  today_header->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
  today_heading_ = today_header->AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_TODAY),
      views::style::CONTEXT_LABEL, views::style::STYLE_BODY_5));
  today_heading_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  today_heading_->SetBorder(views::CreateEmptyBorder(
      gfx::Insets::TLBR(aerie::tokens::kSpace8, aerie::tokens::kSpace8, 0, 0)));
  today_header->SetFlexForView(today_heading_, 1);
  sleeping_summary_ = today_header->AddChildView(std::make_unique<views::Label>(
      std::u16string(), views::style::CONTEXT_LABEL,
      views::style::STYLE_BODY_5));
  sleeping_summary_->SetHorizontalAlignment(gfx::ALIGN_RIGHT);
  sleeping_summary_->SetElideBehavior(gfx::ELIDE_TAIL);
  sleeping_summary_->SetBorder(views::CreateEmptyBorder(
      gfx::Insets::TLBR(aerie::tokens::kSpace8, 0, 0, aerie::tokens::kSpace8)));
  sleeping_summary_->SetVisible(false);
  // Clear (issue #266): archives the Today tabs; Alt+click or "Close all" in
  // its menu closes them.
  clear_button_ = today_header->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(&AerieSidebarView::OnClearPressed,
                          base::Unretained(this)),
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_CLEAR_BUTTON)));
  clear_button_->SetTooltipText(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_CLEAR_TOOLTIP));
  clear_button_->SetHorizontalAlignment(gfx::ALIGN_RIGHT);
  clear_button_->SetBorder(views::CreateEmptyBorder(gfx::Insets::TLBR(
      aerie::tokens::kSpace4, aerie::tokens::kSpace8, aerie::tokens::kSpace4,
      aerie::tokens::kSpace8)));
  AerieSidebarFocusRing::InstallOnButton(clear_button_, aerie::tokens::kRadiusMd);
  clear_button_->set_context_menu_controller(this);

  scroll_ = pane->AddChildView(std::make_unique<views::ScrollView>(
      views::ScrollView::ScrollWithLayers::kDisabled));
  scroll_->SetBackgroundColor(std::nullopt);
  // A bounded scroll view sizes its contents to its width; the box layout
  // gives it the room that is left.
  scroll_->ClipHeightTo(0, 1 << 20);
  scroll_->SetDrawOverflowIndicator(false);
  scroll_->SetHorizontalScrollBarMode(
      views::ScrollView::ScrollBarMode::kDisabled);
  auto list = std::make_unique<AerieSidebarTodayTree>();
  list->SetOrientation(views::BoxLayout::Orientation::kVertical);
  list->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
  // The focus ring of a row is size-focus-ring-offset plus its width outside
  // the row, so the rows keep that much room from each other and from the
  // edges of the scrolling list, which would clip the ring.
  list->SetBetweenChildSpacing(aerie_sidebar::kFocusRingRoom);
  list->SetInsideBorderInsets(gfx::Insets(aerie_sidebar::kFocusRingRoom));
  list->SetFocusHandler(base::BindRepeating(&AerieSidebarView::FocusTabStop,
                                            base::Unretained(this)));
  list->GetViewAccessibility().SetRole(ax::mojom::Role::kTree);
  list->GetViewAccessibility().SetIsMultiselectable(true);
  list->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_TODAY));
  list_ = scroll_->SetContents(std::move(list));
  // A long list keeps views for the rows near the viewport only (issue #227).
  scrolled_subscription_ = scroll_->AddContentsScrolledCallback(
      base::BindRepeating(&AerieSidebarView::ApplyBand,
                          base::Unretained(this), /*force=*/false));
  scroll_->RegisterPostLayoutCallback(base::BindRepeating(
      [](AerieSidebarView* self, views::ScrollView*) {
        self->OnTodayScrollLaidOut();
      },
      base::Unretained(this)));
  // Right-click on the empty part of a section offers New folder.
  list_->set_context_menu_controller(this);
  pinned_list_->set_context_menu_controller(this);
  scroll_->set_context_menu_controller(this);
  pinned_scroll_->set_context_menu_controller(this);
  today_header->set_context_menu_controller(this);
  pane->SetFlexForView(scroll_, 1);

  // The toast: one short message, polite for a screen reader (docs/sidebar-
  // design.md, "Roles and names").
  auto card = std::make_unique<views::BoxLayoutView>();
  card->SetOrientation(views::BoxLayout::Orientation::kVertical);
  card->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
  toast_ = card->AddChildView(std::make_unique<views::Label>(
      std::u16string(), views::style::CONTEXT_LABEL, views::style::STYLE_BODY_4));
  toast_->SetMultiLine(true);
  toast_->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  toast_->GetViewAccessibility().SetRole(ax::mojom::Role::kStatus);
  toast_->SetBorder(views::CreateEmptyBorder(gfx::Insets::VH(
      aerie::tokens::kSpace8, aerie::tokens::kSpace12)));
  // The buttons of a toast that offers a choice (issue #139).
  auto actions = std::make_unique<views::BoxLayoutView>();
  actions->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
  actions->SetBetweenChildSpacing(aerie::tokens::kSpace8);
  actions->SetInsideBorderInsets(gfx::Insets::TLBR(
      0, aerie::tokens::kSpace8, aerie::tokens::kSpace8, aerie::tokens::kSpace8));
  toast_undo_ = actions->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(&AerieSidebarView::OnToastUndo,
                          base::Unretained(this)),
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_FILED_UNDO)));
  toast_dont_file_ = actions->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(&AerieSidebarView::DontFileThisSite,
                          base::Unretained(this)),
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_FILED_DONT_FILE_SITE)));
  actions->SetVisible(false);
  toast_actions_ = card->AddChildView(std::move(actions));
  card->SetVisible(false);
  toast_card_ = AddChildView(std::move(card));

  // The media card (issue #263): the tab of this window that plays audio or
  // video, with Play or Pause, Next track and Go to tab. It sits above the
  // bottom bar and is hidden while nothing plays.
  media_card_ = AddChildView(std::make_unique<AerieSidebarMediaCard>());
  media_card_->SetPalette(palette_);
  media_ = std::make_unique<AerieSidebarMediaController>(browser_, media_card_);
  recent_tabs_ = std::make_unique<AerieSidebarRecentTabs>(this, browser_);
  hover_card_ = std::make_unique<AerieSidebarHoverCard>(this);
  audio_ = std::make_unique<AerieSidebarAudioWatcher>(
      browser_->GetTabStripModel(),
      base::BindRepeating(&AerieSidebarView::UpdateRows,
                          base::Unretained(this)));

  // The Workspace switcher (issue #349): one icon per Workspace and "New
  // workspace", in a row of its own just above the bottom bar, so that nine
  // icons fit beside nothing else at the narrowest width.
  workspace_switcher_ = AddChildView(std::make_unique<AerieWorkspaceSwitcher>(
      base::BindRepeating(&AerieSidebarView::SwitchToWorkspace,
                          base::Unretained(this)),
      base::BindRepeating(&AerieSidebarView::CreateWorkspace,
                          base::Unretained(this))));
  workspace_switcher_->SetVisible(model_ != nullptr &&
                                  WorkspaceService() != nullptr);

  // Bottom bar: the Archive button, then the toolbar's remaining buttons
  // (extensions, profile, menu), which sit here so that they stay reachable.
  bottom_bar_ = AddChildView(std::make_unique<views::View>());
  auto* bottom_layout =
      bottom_bar_->SetLayoutManager(std::make_unique<views::BoxLayout>(
          views::BoxLayout::Orientation::kHorizontal, gfx::Insets(),
          aerie::tokens::kSpace4));
  bottom_layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  // The Archive button (issue #183) takes the room the toolbar's buttons leave.
  archive_button_ =
      bottom_bar_->AddChildView(std::make_unique<AerieSidebarArchiveButton>(
          base::BindRepeating(
              [](base::WeakPtr<AerieSidebarView> self) {
                if (self && self->archive_) {
                  self->archive_->TogglePanel();
                }
              },
              weak_factory_.GetWeakPtr())));
  bottom_layout->SetFlexForView(archive_button_, 1);
  // An off-the-record window has no Archive: its tabs are never archived, so
  // there is nothing to show and no record that could outlive the session. The
  // button is hidden, not inert, so the bar does not offer what it cannot do.
  archive_button_->SetVisible(!browser_->GetProfile()->IsOffTheRecord());
  // The conversion is made here, where the private base is reachable.
  AerieSidebarArchiveController::ViewHost* archive_host = this;
  archive_ = std::make_unique<AerieSidebarArchiveController>(archive_host);

  browser_->GetTabStripModel()->AddObserver(this);

  workspace_keys_ = std::make_unique<WorkspaceKeys>(this);
  if (model_) {
    today_list_ = std::make_unique<aerie_sidebar::TodayList>(model_, this);
    favorites_notifier_ = std::make_unique<SectionNotifier>(this);
    favorites_list_ = std::make_unique<aerie_sidebar::TodayList>(
        model_, favorites_notifier_.get(), aerie_tab_model::Section::kFavorite);
    pinned_notifier_ = std::make_unique<SectionNotifier>(this);
    pinned_list_model_ = std::make_unique<aerie_sidebar::TodayList>(
        model_, pinned_notifier_.get(), aerie_tab_model::Section::kPinned);
    // The lists show the window's active Workspace (issue #349).
    ShowWorkspaceInLists(ActiveWorkspaceId());
  }
  // The close tooltip of a pinned row names what the setting does now.
  pref_registrar_.Init(browser_->GetProfile()->GetPrefs());
  pref_registrar_.Add(
      aerie_tab_model::kPinnedClose,
      base::BindRepeating(&AerieSidebarView::UpdateRows, base::Unretained(this)));
  // The global "Folder rules everywhere" switch empties every smart folder
  // (issue #140).
  pref_registrar_.Add(
      aerie_tab_model::kFolderRulesEnabled,
      base::BindRepeating(&AerieSidebarView::ScheduleSync,
                          base::Unretained(this)));

  // The tidy switches and the rename rules (issue #146).
  title_settings_ =
      aerie_tab_model::GetTitleSettings(*browser_->GetProfile()->GetPrefs());
  for (const char* pref :
       {aerie_tab_model::kTidyTitles, aerie_tab_model::kTidyOffSites,
        aerie_tab_model::kRenameRulesEnabled, aerie_tab_model::kRenameRules}) {
    pref_registrar_.Add(
        pref, base::BindRepeating(&AerieSidebarView::OnTitleSettingsChanged,
                                  base::Unretained(this)));
  }
  // Density, side and the dock state (issue #184). The peek driver exists from
  // the start and does nothing until the sidebar is auto-hidden.
  peek_ = std::make_unique<AerieSidebarPeekDriver>(this);
  for (const char* pref : {aerie_sidebar::kDensityPref, aerie_sidebar::kSidePref,
                           aerie_sidebar::kVisiblePref}) {
    pref_registrar_.Add(
        pref, base::BindRepeating(&AerieSidebarView::OnLayoutPrefsChanged,
                                  base::Unretained(this)));
  }
  // The Theme and Mode (issue #185): the palette is read again when either
  // changes. The effective look itself is a pure function of the prefs, the
  // Workspace and the native theme (aerie_look::ComputeEffectiveLook).
  for (const char* pref :
       {aerie::appearance::kThemePref, aerie::appearance::kModePref}) {
    pref_registrar_.Add(pref,
                        base::BindRepeating(&AerieSidebarView::ApplyPalette,
                                            base::Unretained(this)));
  }
  ApplyDensity();
  ApplyPalette();
  SyncAll();
  ScheduleSync();

  // The sleep controller is built a few seconds after the window opens, not at
  // startup (issue #179: no startup cost). Asking for it builds it.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostDelayedTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<AerieSidebarView> self) {
            if (self) {
              aerie_tab_model::SleepControllerFactory::GetForProfile(
                  self->browser_->GetProfile());
              // The archiver is built now too, and not before: it costs
              // nothing at startup (issue #183).
              self->archive_->Attach();
            }
          },
          weak_factory_.GetWeakPtr()),
      kSleepControllerDelay);
}

AerieSidebarView::~AerieSidebarView() {
  // The peek goes first: it holds the window's pointer monitor and the holds
  // on the busy sources.
  peek_.reset();
  // The peek's card is a sibling of this view in the column that holds it, so
  // it goes with the view (a parent that is itself being destroyed has
  // detached its children already, and has the card in its own list).
  if (views::View* card = surface_tracker_.view(); card && parent()) {
    parent()->RemoveChildViewT(card);
  }
  audio_.reset();
  media_.reset();
  archive_.reset();
  // A drag that is still running ends with the window: the controller goes
  // first, so that a capture loss that follows finds none.
  drag_controller_.reset();
  drag_host_.reset();
  // The popover of a tile goes with the sidebar, and keeps nothing.
  if (rename_popover_) {
    rename_popover_->CancelRename();
  }
  EndPaneSlide();
  if (model_) {
    // The window is gone: so is its active Workspace (issue #349).
    model_->ForgetWindow(browser_->GetSessionID().id());
    model_->RemoveObserver(this);
  }
  if (auto_file_) {
    auto_file_->RemoveObserver(this);
  }
  // The toolbar outlives nothing here, but its members point at the views that
  // moved out of it. Give them back so that none points at a view that is
  // gone.
  if (adopted_toolbar_) {
    for (views::View* part : adopted_parts_) {
      if (part && part->parent() && part->parent() != adopted_toolbar_) {
        adopted_toolbar_->AddChildView(part->parent()->RemoveChildViewT(part));
      }
    }
  }
}

views::View* AerieSidebarView::new_tab_row_for_testing() const {
  return new_tab_row_;
}

bool AerieSidebarView::side_on_right() const {
  return aerie_sidebar::IsOnRight(*profile_prefs());
}

int AerieSidebarView::column_width() const {
  return aerie_sidebar::EffectiveWidth(*profile_prefs());
}

const PrefService* AerieSidebarView::profile_prefs() const {
  return browser_->GetProfile()->GetPrefs();
}

bool AerieSidebarView::any_row_renaming() const {
  for (const std::vector<Row>* rows : {&rows_, &pinned_rows_}) {
    for (const Row& row : *rows) {
      if (row.view && row.view->renaming()) {
        return true;
      }
    }
  }
  return false;
}

bool AerieSidebarView::omnibox_has_focus() const {
  const views::FocusManager* fm = GetFocusManager();
  const views::View* focused = fm ? fm->GetFocusedView() : nullptr;
  return focused && pill_ && pill_->Contains(focused);
}

aerie_sidebar::ScopedBusy AerieSidebarView::HoldPeek(
    aerie_sidebar::PeekBusy source) {
  return peek_ ? peek_->controller().AcquireBusy(source)
               : aerie_sidebar::ScopedBusy();
}

void AerieSidebarView::SetHold(aerie_sidebar::ScopedBusy& hold,
                               aerie_sidebar::PeekBusy source,
                               bool wanted) {
  if (wanted && !hold.holds()) {
    hold = HoldPeek(source);
  } else if (!wanted) {
    hold.Reset();
  }
}

void AerieSidebarView::OnRenameStateChanged() {
  SetHold(rename_hold_, aerie_sidebar::PeekBusy::kRename, any_row_renaming());
}

void AerieSidebarView::SetResizing(bool resizing) {
  resizing_ = resizing;
  SetHold(resize_hold_, aerie_sidebar::PeekBusy::kResize, resizing);
}

void AerieSidebarView::PeekForPaneFocus() {
  if (peek_ && peek_->active()) {
    peek_->OnF6();
  }
}

void AerieSidebarView::ShowPeekToast(bool kept_open) {
  ShowToast(l10n_util::GetStringUTF16(kept_open
                                          ? IDS_AERIE_SIDEBAR_PEEK_KEPT_OPEN
                                          : IDS_AERIE_SIDEBAR_PEEK_RELEASED));
}

void AerieSidebarView::AddedToWidget() {
  views::View::AddedToWidget();
  recent_tabs_->Attach();
  workspace_keys_->Attach(GetFocusManager());
  // AerieSidebarView -> the content area of the region -> the region.
  if (parent() && parent()->parent()) {
    region_observation_.Observe(parent()->parent());
    if (!slide_observer_) {
      slide_observer_ = std::make_unique<SlideObserver>(this);
    }
    slide_observer_->Observe(parent()->parent()->layer());
    // The card is added once, now and not at the first show, so that a show
    // only has to make it visible (issue #248). The parent may be walking its
    // children: a task of its own adds it.
    if (!surface_tracker_.view()) {
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE, base::BindOnce(&AerieSidebarView::AddPeekSurface,
                                    weak_factory_.GetWeakPtr()));
    }
  }
  UpdatePeekSurface();
  OnLayoutPrefsChanged();
}

void AerieSidebarView::RemovedFromWidget() {
  recent_tabs_->Detach();
  workspace_keys_->Detach();
  EndPaneSlide();
  hover_card_->Hide();
  region_observation_.Reset();
  if (slide_observer_) {
    slide_observer_->Reset();
  }
  if (peek_) {
    peek_->SetActive(false);
  }
  views::View::RemovedFromWidget();
}

void AerieSidebarView::OnLayoutPrefsChanged() {
  ApplyDensity();
  // Choosing auto-hide in Settings also undocks the sidebar, and choosing
  // another density docks it. That write is made once, where the density pref
  // is set (the settings_private setter, patch 0044), not here, where every
  // window would repeat it from inside the pref's own notification.
  PrefService* prefs = browser_->GetProfile()->GetPrefs();
  if (peek_) {
    peek_->SetActive(GetWidget() && aerie_sidebar::IsAutoHidden(*prefs));
  }
  UpdatePeekSurface();
}

bool AerieSidebarView::RegionSlides() const {
  return slide_observer_ && slide_observer_->sliding();
}

bool AerieSidebarView::RegionFloats() const {
  const views::View* region = region_observation_.GetSource();
  return region && region->GetProperty(aerie_sidebar::kFloatingWidth) > 0;
}

void AerieSidebarView::OnViewPropertyChanged(
    views::View* observed_view,
    const void* key,
    int64_t old_value) {
  if (key == aerie_sidebar::kFloatingWidth) {
    UpdatePeekSurface(/*immediate=*/true);
  }
}

void AerieSidebarView::OnViewIsDeleting(views::View* observed_view) {
  region_observation_.Reset();
  if (slide_observer_) {
    slide_observer_->Reset();
  }
}

void AerieSidebarView::AddPeekSurface() {
  views::View* parent_view = parent();
  if (surface_tracker_.view() || !parent_view) {
    return;
  }
  auto card = std::make_unique<AerieSidebarPeekSurface>();
  surface_tracker_.SetView(card.get());
  parent_view->AddChildViewAt(std::move(card), *parent_view->GetIndexOf(this));
  UpdatePeekSurface();
}

void AerieSidebarView::UpdatePeekSurface(bool immediate) {
  // The region's layer is there when the view is attached (the region makes it
  // in its constructor), but follow it if it is ever recreated.
  if (slide_observer_) {
    if (views::View* region = region_observation_.GetSource()) {
      slide_observer_->Observe(region->layer());
    }
  }
  // A peek floats the column, and so does a hide while it slides out: both set
  // the region's kFloatingWidth, and both need the opaque card under the rows.
  // A show does not float (the layout gives the column its room at once), but
  // the frame behind it is already at its final place: without the card the
  // rows would slide over it on a clock of their own (issue #248). So the card
  // is there whenever the region's layer is animating.
  const bool floating =
      (peek_ && peek_->active() && aerie_sidebar::IsAutoHidden(*profile_prefs())) ||
      RegionFloats() || RegionSlides();
  // The card is a sibling under this view, in the column that holds it: a child
  // layer would paint over the rows that have no layer of their own, and the
  // shadow has to fall outside this view's bounds. This view paints to a layer
  // while it floats, so that it stays above the card.
  views::View* parent_view = parent();
  views::View* surface = surface_tracker_.view();
  if (!surface && floating && parent_view && immediate) {
    AddPeekSurface();
    return;
  }
  if (!surface && floating && parent_view) {
    // The parent may be walking its children (this runs from AddedToWidget):
    // the card is added in a task of its own.
    base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(&AerieSidebarView::AddPeekSurface,
                                  weak_factory_.GetWeakPtr()));
    return;
  }
  if (!surface) {
    return;
  }
  auto* card = static_cast<AerieSidebarPeekSurface*>(surface);
  card->SetVisible(floating);
  if (floating) {
    if (!layer()) {
      SetPaintToLayer();
      layer()->SetFillsBoundsOpaquely(false);
    }
    card->SetColours(palette_);
    gfx::Rect rect = bounds();
    rect.Outset(AerieSidebarPeekSurface::ShadowRoom());
    card->SetBoundsRect(rect);
  } else if (layer()) {
    DestroyLayer();
  }
}

void AerieSidebarView::OnBoundsChanged(const gfx::Rect& previous_bounds) {
  UpdatePeekSurface();
  UpdateRailInset();
}

void AerieSidebarView::UpdateRailInset() {
  if (!sizes_.icons_only || width() <= 0) {
    return;
  }
  // The rail centres its square tiles in whatever the region leaves of the
  // 56 px column (the region keeps a small margin of its own). A width that is
  // not the rail's yet (the density just changed) is corrected by the bounds
  // change that follows.
  // The lists keep room for the focus ring around their rows, so their rows
  // are narrower than the column by that room on each side. The other
  // children make up for it with a margin of the same size, so that every
  // tile in the rail is the same square.
  const int inset =
      std::max(0, (width() - sizes_.tile) / 2 - aerie_sidebar::kFocusRingRoom);
  if (box_layout_->inside_border_insets().left() != inset) {
    box_layout_->set_inside_border_insets(
        gfx::Insets::VH(aerie::tokens::kSpace8, inset));
  }
  SetRailMargins(true);
}

void AerieSidebarView::SetRailMargins(bool rail) {
  for (views::View* child :
       {static_cast<views::View*>(top_row_.get()),
        static_cast<views::View*>(pill_.get()),
        static_cast<views::View*>(favorites_grid_.get()),
        static_cast<views::View*>(favorites_divider_.get()),
        static_cast<views::View*>(new_tab_row_.get()),
        static_cast<views::View*>(workspace_switcher_.get()),
        static_cast<views::View*>(bottom_bar_.get())}) {
    if (!child) {
      continue;
    }
    if (rail) {
      child->SetProperty(
          views::kMarginsKey,
          gfx::Insets::VH(0, aerie_sidebar::kFocusRingRoom));
    } else {
      child->ClearProperty(views::kMarginsKey);
    }
  }
}

void AerieSidebarView::ApplyDensity() {
  const PrefService* prefs = profile_prefs();
  density_ = aerie_sidebar::GetDensity(*prefs);
  sizes_ = aerie_sidebar::SizesFor(density_);
  box_layout_->set_inside_border_insets(
      gfx::Insets::VH(aerie::tokens::kSpace8, sizes_.inset));
  for (const std::vector<Row>* rows : {&rows_, &pinned_rows_}) {
    for (const Row& row : *rows) {
      if (row.view) {
        row.view->SetDensity(sizes_);
      }
    }
  }
  for (AerieSidebarRowView* row : closing_rows_) {
    if (row) {
      row->SetDensity(sizes_);
    }
  }
  for (const Tile& tile : tiles_) {
    tile.view->SetDensity(sizes_);
  }
  favorites_grid_->SetDensity(sizes_);
  constexpr int kPinnedRingRoom = static_cast<int>(
      aerie::tokens::kSizeFocusRingOffset + aerie::tokens::kSizeFocusRingWidth);
  pinned_scroll_->ClipHeightTo(
      0, kPinnedMaxVisibleRows * (sizes_.row_height + kPinnedRingRoom) +
             2 * kPinnedRingRoom);
  new_tab_row_->SetPreferredSize(gfx::Size(0, sizes_.row_height));
  // The spacers of the rows that have no view are as high as those rows were
  // at the old density.
  if (list_ && !spacers_.empty()) {
    OrderRows(list_, rows_);
    list_->InvalidateLayout();
  }
  band_key_ = BandKey();
  ApplyBand(/*force=*/true);
  UpdateRail(sizes_.icons_only);
  UpdateRailInset();
  InvalidateLayout();
}

void AerieSidebarView::UpdateRail(bool rail) {
  if (!rail) {
    SetRailMargins(false);
  }
  top_row_->SetVertical(rail);
  if (media_card_) {
    media_card_->SetRail(rail);
  }
  today_header_->SetVisible(!rail);
  // The Workspace switcher is a column in the rail: nine icons do not fit
  // across size-rail-width (issue #349).
  if (workspace_switcher_) {
    workspace_switcher_->SetVertical(rail);
  }
  // The New Tab row keeps its name for a screen reader and its tooltip.
  new_tab_row_->SetText(rail ? std::u16string() : new_tab_label_);
  new_tab_row_->GetViewAccessibility().SetName(new_tab_label_);
  new_tab_row_->SetHorizontalAlignment(rail ? gfx::ALIGN_CENTER
                                            : gfx::ALIGN_LEFT);
  // The address pill becomes a square Guard button in the rail.
  if (rail && !guard_button_) {
    auto button = std::make_unique<views::ImageButton>(base::BindRepeating(
        [](base::WeakPtr<AerieSidebarView> self) {
          if (!self) {
            return;
          }
          tabs::TabInterface* tab = self->browser_->GetActiveTabInterface();
          if (!tab) {
            return;
          }
          if (auto* guard = tab->GetTabFeatures()
                                ->aerie_guard_page_action_controller()) {
            guard->ShowPanel(views::BubbleAnchor(self->guard_button_));
          }
        },
        weak_factory_.GetWeakPtr()));
    button->SetImageModel(views::Button::STATE_NORMAL,
                          aerie_guard::GuardImage(false, std::u16string()));
    button->SetImageHorizontalAlignment(views::ImageButton::ALIGN_CENTER);
    button->SetImageVerticalAlignment(views::ImageButton::ALIGN_MIDDLE);
    button->SetPreferredSize(
        gfx::Size(aerie::tokens::kSizeRailTile, aerie::tokens::kSizeRailTile));
    button->GetViewAccessibility().SetName(
        l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_GUARD_BUTTON));
    button->SetTooltipText(
        l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_GUARD_BUTTON));
    guard_button_ = pill_->AddChildView(std::move(button));
  }
  if (guard_button_) {
    guard_button_->SetVisible(rail);
  }
  if (location_bar_) {
    location_bar_->SetVisible(!rail);
  }
}

void AerieSidebarView::AdoptToolbar(const AerieSidebarToolbarParts& parts) {
  CHECK(!adopted_toolbar_);
  CHECK(parts.toolbar);
  adopted_toolbar_ = parts.toolbar;
  for (views::View* part :
       {parts.back.get(), parts.forward.get(), parts.reload.get()}) {
    if (part && part->parent()) {
      adopted_parts_.push_back(part);
      top_row_->AdoptNavigationButton(part);
    }
  }
  if (parts.location_bar && parts.location_bar->parent()) {
    adopted_parts_.push_back(parts.location_bar);
    location_bar_ = parts.location_bar;
    pill_->AddChildView(
        parts.location_bar->parent()->RemoveChildViewT(parts.location_bar));
  }
  // What is left of the toolbar goes in the bottom bar.
  if (views::View* old_parent = parts.toolbar->parent()) {
    bottom_bar_->AddChildView(old_parent->RemoveChildViewT(parts.toolbar));
  }
  // The toolbar paints its own fill; here the frame tint shows through.
  parts.toolbar->SetBackground(nullptr);
  UpdateRail(sizes_.icons_only);
  InvalidateLayout();
}

void AerieSidebarView::SetWindowControls(int leading_inset,
                                         bool draw_window_controls) {
  // The sidebar's own inset already gives some of the room.
  top_row_->SetLeadingInset(
      std::max(0, leading_inset - static_cast<int>(aerie::tokens::kSpace8)));
  top_row_->ShowWindowControls(draw_window_controls);
}

bool AerieSidebarView::IsPositionInWindowCaption(
    const gfx::Point& point) const {
  gfx::Point in_row = point;
  ConvertPointToTarget(this, top_row_, &in_row);
  return top_row_->GetVisible() && top_row_->IsPositionInWindowCaption(in_row);
}

aerie_sidebar::SidebarPalette AerieSidebarView::ResolvePalette() const {
  // The Workspace the window shows gives the colour (issue #349).
  const aerie_tab_model::Workspace* workspace =
      model_ ? model_->GetWorkspace(ActiveWorkspaceId()) : nullptr;
  // The constructor asks before the view is in a window, and View::
  // GetNativeTheme() then reports the fall-through to the global theme with
  // DumpWithoutCrashing() (issue #247).
  const ui::NativeTheme& native_theme =
      GetWidget() ? *GetNativeTheme()
                  : *ui::NativeTheme::GetInstanceForNativeUi();
  const aerie::tokens::EffectiveLook look = aerie_look::ComputeEffectiveLook(
      *browser_->GetProfile()->GetPrefs(), workspace, native_theme,
      GetWidget());
  // Forced colours: the operating system's colours, and nothing of the tint.
  if (look.system_colours && GetWidget()) {
    return aerie_sidebar::ResolveSystemSidebarPalette(
        aerie_look::ReadSystemColours(*GetWidget()->GetColorProvider()));
  }
  return aerie_sidebar::ResolveSidebarPalette(
      look.theme, look.mode, aerie_look::WorkspaceColour(workspace));
}

void AerieSidebarView::ApplyPalette() {
  palette_ = ResolvePalette();
  top_row_->SetPalette(palette_);
  if (drag_controller_) {
    drag_controller_->RefreshColours();
  }
  favorites_divider_->SetPalette(palette_);
  pinned_divider_->SetPalette(palette_);
  today_heading_->SetEnabledColor(palette_.text_muted);
  sleeping_summary_->SetEnabledColor(palette_.text_muted);
  archive_button_->SetPalette(palette_);
  new_tab_row_->SetEnabledTextColors(palette_.text);
  new_tab_row_->SetImageModel(
      views::Button::STATE_NORMAL,
      ui::ImageModel::FromVectorIcon(kAddIcon, palette_.text_muted,
                                     aerie::tokens::kSizeIcon));
  AerieSidebarFocusRing::Get(new_tab_row_)
      ->SetStyle(palette_.accent, palette_.focus_ring_width);
  for (const Row& row : rows_) {
    if (row.view) {
      row.view->SetPalette(palette_);
    }
  }
  for (AerieSidebarRowView* row : closing_rows_) {
    row->SetPalette(palette_);
  }
  for (const Row& row : pinned_rows_) {
    row.view->SetPalette(palette_);
  }
  for (const Row& row : folders_.collapsing_rows()) {
    row.view->SetPalette(palette_);
  }
  for (const Tile& tile : tiles_) {
    tile.view->SetPalette(palette_);
  }
  if (media_card_) {
    media_card_->SetPalette(palette_);
  }
  toast_->SetEnabledColor(palette_.text);
  toast_card_->SetBackground(views::CreateRoundedRectBackground(
      palette_.row_selected, aerie::tokens::kRadiusMd));
  toast_undo_->SetEnabledTextColors(palette_.text);
  toast_dont_file_->SetEnabledTextColors(palette_.text);
  clear_button_->SetEnabledTextColors(palette_.text_muted);
  UpdateWorkspaceSwitcher();
  // The favicon of a tab without one is drawn in the muted text colour.
  UpdateRows();
}

void AerieSidebarView::OnThemeChanged() {
  views::View::OnThemeChanged();
  // A change of the window's colour mode arrives here.
  ApplyPalette();
}

void AerieSidebarView::OnWorkspaceChanged(const aerie_tab_model::Workspace&) {
  ApplyPalette();
}

void AerieSidebarView::OnModelLoaded() {
  // The stored Workspaces replaced the fresh one: the lists follow the
  // window's active Workspace as read.
  if (model_ && today_list_) {
    ShowWorkspaceInLists(ActiveWorkspaceId());
  }
  smart_all_dirty_ = true;
  ScheduleSync();
  ApplyPalette();
}

void AerieSidebarView::ToggleSidebar() {
  aerie_sidebar::ToggleVisible(browser_->GetProfile()->GetPrefs());
}

std::map<std::string, tabs::TabInterface*> AerieSidebarView::BuildTabLookup()
    const {
  std::map<std::string, tabs::TabInterface*> lookup;
  auto* service = aerie_tab_model::TabModelServiceFactory::GetForProfile(
      browser_->GetProfile());
  if (!service || !service->adapter()) {
    return lookup;
  }
  TabStripModel* model = browser_->GetTabStripModel();
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    const std::string id = service->adapter()->RecordIdForTab(tab);
    if (!id.empty()) {
      lookup[id] = tab;
    }
  }
  return lookup;
}

std::u16string AerieSidebarView::ShownTitleOfTab(
    tabs::TabInterface* tab) const {
  const aerie_tab_model::TabRecord* record = nullptr;
  auto* service = aerie_tab_model::TabModelServiceFactory::GetForProfile(
      browser_->GetProfile());
  if (model_ && service && service->adapter()) {
    record = model_->GetTab(service->adapter()->RecordIdForTab(tab));
  }
  return ShownTitleFor(tab, record).text;
}

tabs::TabInterface* AerieSidebarView::FindTab(
    const std::string& row_id) const {
  // A row inside a smart folder stands for a real tab (issue #140).
  const std::string tab_id = RealTabId(row_id);
  // Inside a sync or a refresh the map is built once for all the rows.
  if (tab_lookup_) {
    auto it = tab_lookup_->find(tab_id);
    return it == tab_lookup_->end() ? nullptr : it->second;
  }
  auto* service = aerie_tab_model::TabModelServiceFactory::GetForProfile(
      browser_->GetProfile());
  if (!service || !service->adapter()) {
    return nullptr;
  }
  TabStripModel* model = browser_->GetTabStripModel();
  for (int i = 0; i < model->count(); ++i) {
    tabs::TabInterface* tab = model->GetTabAtIndex(i);
    if (service->adapter()->RecordIdForTab(tab) == tab_id) {
      return tab;
    }
  }
  return nullptr;
}

std::vector<aerie_tab_model::TreeRow> AerieSidebarView::WantedRows(
    aerie_tab_model::Section section) const {
  if (!model_) {
    return {};
  }
  auto listed = [this](const std::string& id) {
    return FindTab(id) != nullptr;
  };
  std::vector<aerie_tab_model::TreeRow> rows =
      aerie_tab_model::BuildVisibleRows(*model_, section, listed,
                                        ActiveWorkspaceId());
  // Smart folders (issue #140) show tabs that are not their children in the
  // model.
  if (smart_index_.HasSmartFolders()) {
    rows = aerie_tab_model::ExpandSmartFolders(
        *model_, smart_index_,
        aerie_tab_model::AreFolderRulesEnabled(
            *browser_->GetProfile()->GetPrefs()),
        section, std::move(rows), listed);
  }
  return rows;
}

std::optional<aerie_tab_model::TabFacts> AerieSidebarView::SmartFactsFor(
    const std::string& tab_id) const {
  tabs::TabInterface* tab = FindTab(tab_id);
  return tab ? FactsFromTab(tab) : std::nullopt;
}

void AerieSidebarView::RefreshSmartIndex() {
  if (!model_) {
    return;
  }
  auto facts = [this](const std::string& id) { return SmartFactsFor(id); };
  // A folder is matched against every tab only when it is new or its rules
  // changed (or after the model loaded); one tab change never does that.
  if (smart_all_dirty_) {
    smart_all_dirty_ = false;
    for (const auto& [id, folder] : model_->folders()) {
      smart_index_.RefreshFolder(*model_, id, facts);
    }
  }
  for (const std::string& id : std::exchange(smart_dirty_folders_, {})) {
    smart_index_.RefreshFolder(*model_, id, facts);
  }
  std::set<std::string> tabs = std::exchange(smart_dirty_tabs_, {});
  if (!smart_index_.HasSmartFolders()) {
    return;
  }
  for (const std::string& id : tabs) {
    smart_index_.UpdateTab(*model_, id, facts(id));
  }
}

void AerieSidebarView::UpdateSmartTab(tabs::TabInterface* tab) {
  if (!model_ || !smart_index_.HasSmartFolders()) {
    return;
  }
  auto* service = aerie_tab_model::TabModelServiceFactory::GetForProfile(
      browser_->GetProfile());
  if (!service || !service->adapter()) {
    return;
  }
  const std::string id = service->adapter()->RecordIdForTab(tab);
  if (id.empty()) {
    return;
  }
  if (smart_index_.UpdateTab(*model_, id, FactsFromTab(tab))) {
    ScheduleSync();
  }
}

void AerieSidebarView::OnTabsMovedOutOfFolder(const std::string& folder_id,
                                              int moved) {
  const aerie_tab_model::FolderRecord* folder =
      model_ ? model_->GetFolder(folder_id) : nullptr;
  if (!folder || moved <= 0) {
    return;
  }
  ShowToast(l10n_util::GetStringFUTF16(
      IDS_AERIE_SIDEBAR_SMART_MOVED_OUT,
      l10n_util::GetPluralStringFUTF16(IDS_AERIE_SIDEBAR_SMART_TABS, moved),
      base::UTF8ToUTF16(folder->name)));
}

bool AerieSidebarView::TreeChanged(
    const std::vector<aerie_tab_model::TreeRow>& wanted,
    const std::vector<Row>& rows) const {
  if (wanted.size() != rows.size()) {
    return true;
  }
  for (size_t i = 0; i < rows.size(); ++i) {
    if (wanted[i].id != rows[i].tab_id) {
      return true;
    }
  }
  return false;
}

AerieSidebarRowView* AerieSidebarView::MakeRow(
    const aerie_tab_model::TreeRow& entry,
    AerieSidebarTodayTree* list,
    bool today) {
  const std::string id = entry.id;
  AerieSidebarRowView::Callbacks callbacks;
  if (entry.smart_member) {
    // A row inside a smart folder (issue #140) stands for a real tab: it selects
    // and closes that tab, and takes the same context menu. It cannot be
    // dragged and has no rename, no Alt+Arrow move and no way back to a pinned
    // page.
    callbacks.select = base::BindRepeating(&AerieSidebarView::ActivateTab,
                                           base::Unretained(this), id);
    callbacks.close = base::BindRepeating(&AerieSidebarView::CloseTab,
                                          base::Unretained(this), id);
    callbacks.toggle_audio = base::BindRepeating(
        &AerieSidebarView::ToggleTabAudio, base::Unretained(this), id);
    callbacks.key = base::BindRepeating(&AerieSidebarView::OnTreeRowKey,
                                        base::Unretained(this), today, id);
    callbacks.focused = today ? base::BindRepeating(
                                    &AerieSidebarView::OnRowFocused,
                                    base::Unretained(this))
                              : base::BindRepeating(
                                    &AerieSidebarView::OnPinnedRowFocused,
                                    base::Unretained(this));
    callbacks.hover_card = base::BindRepeating(
        &AerieSidebarView::OnHoverCardTrigger, base::Unretained(this), id);
    callbacks.hover_card_shown = base::BindRepeating(
        &AerieSidebarView::HoverCardShownFor, base::Unretained(this));
    callbacks.drag_begin = base::BindRepeating([] { return false; });
    callbacks.drag_update = base::DoNothing();
    callbacks.drag_end = base::DoNothing();
    callbacks.context_menu = base::BindRepeating(
        &AerieSidebarView::ShowRowContextMenu, base::Unretained(this), id);
    callbacks.rename_state_changed = base::BindRepeating(
        &AerieSidebarView::OnRenameStateChanged, weak_factory_.GetWeakPtr());
    AerieSidebarRowView* member = list->AddChildView(
        std::make_unique<AerieSidebarRowView>(std::move(callbacks), palette_));
    member->SetDensity(sizes_);
    // Known now, so that the open motion is the smart one.
    member->SetSmartMember(l10n_util::GetStringUTF16(
        entry.origin == aerie_tab_model::Section::kPinned
            ? IDS_AERIE_SIDEBAR_SMART_ORIGIN_PINNED
            : IDS_AERIE_SIDEBAR_SMART_ORIGIN_TODAY));
    return member;
  }
  if (entry.is_folder) {
    // A folder row: a click, Enter or Space opens or shuts it. It cannot close.
    callbacks.select = base::BindRepeating(&AerieSidebarView::ToggleFolder,
                                           base::Unretained(this), id);
    callbacks.close = base::DoNothing();
  } else {
    callbacks.select = base::BindRepeating(&AerieSidebarView::ActivateTab,
                                           base::Unretained(this), id);
    callbacks.close = base::BindRepeating(&AerieSidebarView::CloseTab,
                                          base::Unretained(this), id);
    callbacks.modified_click = base::BindRepeating(
        &AerieSidebarView::OnModifiedClick, base::Unretained(this), id);
    callbacks.toggle_audio = base::BindRepeating(
        &AerieSidebarView::ToggleTabAudio, base::Unretained(this), id);
  }
  callbacks.selection_key = base::BindRepeating(
      &AerieSidebarView::OnSelectionKey, base::Unretained(this), id);
  callbacks.selection_active = base::BindRepeating(
      [](AerieSidebarView* self) { return !self->selection_.empty(); },
      base::Unretained(this));
  callbacks.key = base::BindRepeating(&AerieSidebarView::OnTreeRowKey,
                                      base::Unretained(this), today, id);
  callbacks.focused = today ? base::BindRepeating(
                                  &AerieSidebarView::OnRowFocused,
                                  base::Unretained(this))
                            : base::BindRepeating(
                                  &AerieSidebarView::OnPinnedRowFocused,
                                  base::Unretained(this));
  if (!entry.is_folder) {
    callbacks.hover_card = base::BindRepeating(
        &AerieSidebarView::OnHoverCardTrigger, base::Unretained(this), id);
    callbacks.hover_card_shown = base::BindRepeating(
        &AerieSidebarView::HoverCardShownFor, base::Unretained(this));
  }
  callbacks.drag_begin = base::BindRepeating(
      &AerieSidebarView::OnItemDragBegin, base::Unretained(this), id,
      entry.is_folder);
  callbacks.drag_update = base::BindRepeating(
      &AerieSidebarView::OnItemDragUpdate, base::Unretained(this));
  callbacks.drag_end = base::BindRepeating(&AerieSidebarView::OnItemDragEnd,
                                           base::Unretained(this));
  callbacks.move = base::BindRepeating(
      &AerieSidebarView::OnMoveKey, base::Unretained(this),
      today ? aerie_tab_model::Section::kToday
            : aerie_tab_model::Section::kPinned,
      id);
  callbacks.context_menu = base::BindRepeating(
      &AerieSidebarView::ShowRowContextMenu, base::Unretained(this), id);
  if (!today && !entry.is_folder) {
    callbacks.back_to_pinned = base::BindRepeating(
        &AerieSidebarView::GoBackToPinnedPage, base::Unretained(this), id);
  }
  callbacks.begin_rename =
      base::BindRepeating(base::IgnoreResult(&AerieSidebarView::StartRename),
                          base::Unretained(this), id);
  callbacks.commit_rename = base::BindRepeating(
      &AerieSidebarView::CommitRename, base::Unretained(this), id);
  callbacks.reset_name = base::BindRepeating(&AerieSidebarView::ResetName,
                                             base::Unretained(this), id);
  if (entry.is_folder) {
    callbacks.edit_folder = base::BindRepeating(
        &AerieSidebarView::OpenFolderSheet, base::Unretained(this), id);
  }
  callbacks.rename_state_changed = base::BindRepeating(
      &AerieSidebarView::OnRenameStateChanged, weak_factory_.GetWeakPtr());
  AerieSidebarRowView* row;
  if (entry.is_folder) {
    row = list->AddChildView(std::make_unique<AerieSidebarFolderRowView>(
        std::move(callbacks), palette_));
  } else {
    row = list->AddChildView(
        std::make_unique<AerieSidebarRowView>(std::move(callbacks), palette_));
  }
  row->SetDensity(sizes_);
  return row;
}

AerieSidebarView::Reconciled AerieSidebarView::ReconcileRows(
    const std::vector<Row>& current,
    const std::vector<aerie_tab_model::TreeRow>& wanted,
    AerieSidebarTodayTree* list,
    bool today) {
  Reconciled result;
  // A long list of Today makes the views of the rows near the viewport only
  // (issue #227); every other row is an entry with no view.
  std::vector<bool> band;
  if (today) {
    band = BandFor(wanted);
  }
  size_t index = 0;
  // Keep the views of rows that stay, drop the others, add the new ones.
  std::map<std::string, Row> existing;
  for (size_t i = 0; i < current.size(); ++i) {
    existing[current[i].tab_id] = current[i];
    result.old_index[current[i].tab_id] = static_cast<int>(i);
  }
  // A folder that was shutting and is opened again takes its rows back: they go
  // on from where they got to.
  for (const Row& row : folders_.TakeReopenedRows(list, wanted)) {
    existing[row.tab_id] = row;
  }
  for (const aerie_tab_model::TreeRow& entry : wanted) {
    const bool in_band = !today || band[index];
    ++index;
    auto it = existing.find(entry.id);
    if (it != existing.end()) {
      Row row = it->second;
      row.item_count = entry.item_count;
      if (row.view) {
        row.view->SetLevel(entry.level);
      } else if (in_band) {
        // A row that comes into the band: a view, and no motion.
        row.view = MakeRow(entry, list, today);
        row.view->SetLevel(entry.level);
      }
      result.next.push_back(row);
      existing.erase(it);
      continue;
    }
    if (!in_band) {
      result.next.push_back(
          {entry.id, nullptr, entry.is_folder, entry.item_count});
      continue;
    }
    AerieSidebarRowView* view = MakeRow(entry, list, today);
    view->SetLevel(entry.level);
    result.next.push_back(
        {entry.id, view, entry.is_folder, entry.item_count});
    if (!folders_.NoteRevealedRow(view, entry.id)) {
      result.added.push_back(view);
    }
  }
  for (auto& [id, row] : existing) {
    result.gone.push_back(row);
  }
  return result;
}

void AerieSidebarView::OrderRows(AerieSidebarTodayTree* list,
                                 const std::vector<Row>& rows) {
  // What takes a place in the list, in order: the view of a row, or one spacer
  // for a run of rows that have no view (issue #227). The spacer is as high as
  // the run, rows and the room between them: `list` spaces its children by
  // `kFocusRingRoom`.
  std::vector<views::View*> slots;
  if (list == list_) {
    for (const Spacer& spacer : spacers_) {
      list->RemoveChildViewT(spacer.view.get());
    }
    spacers_.clear();
  }
  for (size_t i = 0; i < rows.size();) {
    if (rows[i].view) {
      slots.push_back(rows[i].view);
      ++i;
      continue;
    }
    CHECK(list == list_);
    size_t end = i;
    while (end < rows.size() && !rows[end].view) {
      ++end;
    }
    const size_t count = end - i;
    const int height =
        static_cast<int>(count) * sizes_.row_height +
        static_cast<int>(count - 1) * aerie_sidebar::kFocusRingRoom;
    auto spacer = std::make_unique<views::View>();
    spacer->SetPreferredSize(gfx::Size(1, height));
    spacer->GetViewAccessibility().SetIsIgnored(true);
    views::View* added = list->AddChildView(std::move(spacer));
    spacers_.push_back({added, i, count});
    slots.push_back(added);
    i = end;
  }
  // The live rows in order; a row that still closes or collapses keeps its
  // place.
  std::vector<views::View*> order;
  size_t next_live = 0;
  const std::vector<views::View*> children(list->children().begin(),
                                           list->children().end());
  for (views::View* child : children) {
    const bool keeps_place =
        std::find(closing_rows_.begin(), closing_rows_.end(), child) !=
            closing_rows_.end() ||
        folders_.IsCollapsingView(child);
    if (!keeps_place) {
      CHECK_LT(next_live, slots.size());
    }
    order.push_back(keeps_place ? child : slots[next_live++]);
  }
  for (size_t i = 0; i < order.size(); ++i) {
    list->ReorderChildView(order[i], i);
  }
}

void AerieSidebarView::SyncRows(
    const std::vector<aerie_tab_model::TreeRow>& wanted) {
  const bool animate = CanAnimateRows();
  const PrefService* prefs = browser_->GetProfile()->GetPrefs();
  const int old_count = static_cast<int>(rows_.size());
  Reconciled result = ReconcileRows(rows_, wanted, list_, /*today=*/true);

  // A removed row that has keyboard focus hands it to the row that takes its
  // place (HandleListKey: the same index, or the new last row).
  int refocus_index = -1;
  for (Row& row : result.gone) {
    // A row that had no view leaves nothing behind (issue #227).
    if (!row.view) {
      continue;
    }
    if (folders_.KeepAsCollapsing(row)) {
      continue;
    }
    AerieSidebarRowView* view = row.view;
    // A tab that went to Pinned or Favorites (issue #180) leaves the list at
    // once: the FLIP motion moves its new row from here, so it does not play
    // the close motion as well.
    const aerie_tab_model::TabRecord* moved_record =
        model_ ? model_->GetTab(row.tab_id) : nullptr;
    const bool changed_section =
        moved_record &&
        moved_record->section != aerie_tab_model::Section::kToday;
    if (view->HasFocus() || row.tab_id == refocus_after_close_id_) {
      refocus_index =
          aerie_sidebar::HandleListKey(old_count,
                                       result.old_index[row.tab_id],
                                       aerie_sidebar::ListKey::kDelete)
              .focus_index;
    }
    if (animate && !changed_section) {
      closing_rows_.push_back(view);
      view->PlayClose(
          prefs, OuterEdgeSign(),
          base::BindOnce(
              [](base::WeakPtr<AerieSidebarView> self,
                 AerieSidebarRowView* row) {
                // Not from inside the row's own animation.
                base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
                    FROM_HERE,
                    base::BindOnce(
                        [](base::WeakPtr<AerieSidebarView> self,
                           AerieSidebarRowView* row) {
                          if (self) {
                            self->RemoveClosedRow(row);
                          }
                        },
                        self, row));
              },
              weak_factory_.GetWeakPtr(), view));
    } else {
      list_->RemoveChildViewT(view);
    }
  }
  rows_ = std::move(result.next);
  today_tree_rows_ = wanted;
  if (refocus_index >= 0) {
    refocus_after_close_id_.clear();
  }
  today_places_ = PlacesOf(wanted);
  OrderRows(list_, rows_);
  ApplyPlaces(rows_, today_places_);
  UpdateRows();
  UpdateTabStop();
  list_->InvalidateLayout();
  // The rows that left the band lose their views, once no motion runs.
  ApplyBand(/*force=*/true);

  if (refocus_index >= 0 && !rows_.empty()) {
    FocusRow(std::min(refocus_index, static_cast<int>(rows_.size()) - 1));
  }
  if (animate) {
    for (AerieSidebarRowView* view : result.added) {
      view->PlayOpen(prefs);
    }
  }
}

std::vector<AerieSidebarView::SiblingPlace> AerieSidebarView::PlacesOf(
    const std::vector<aerie_tab_model::TreeRow>& tree) {
  // The place of a row among the rows that share its folder: what a screen
  // reader says as "3 of 300", and what it needs for rows that do not exist.
  std::map<std::string, int> sizes;
  std::vector<SiblingPlace> places;
  places.reserve(tree.size());
  for (const aerie_tab_model::TreeRow& row : tree) {
    places.push_back({++sizes[row.parent], 0});
  }
  for (size_t i = 0; i < tree.size(); ++i) {
    places[i].set_size = sizes[tree[i].parent];
  }
  return places;
}

void AerieSidebarView::ApplyPlace(AerieSidebarRowView* view,
                                  const SiblingPlace& place) {
  views::ViewAccessibility& ax = view->GetViewAccessibility();
  ax.SetPosInSet(place.position);
  ax.SetSetSize(place.set_size);
}

void AerieSidebarView::ApplyPlaces(const std::vector<Row>& rows,
                                   const std::vector<SiblingPlace>& places) {
  if (rows.size() != places.size()) {
    return;
  }
  for (size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].view) {
      ApplyPlace(rows[i].view, places[i]);
    }
  }
}

bool AerieSidebarView::FocusIsIn(const views::View* view) const {
  const views::FocusManager* focus = view ? view->GetFocusManager() : nullptr;
  const views::View* focused = focus ? focus->GetFocusedView() : nullptr;
  return focused && view->Contains(focused);
}

std::vector<bool> AerieSidebarView::BandFor(
    const std::vector<aerie_tab_model::TreeRow>& wanted) const {
  std::vector<bool> band(wanted.size(), true);
  if (wanted.size() <= kVirtualiseRowsAbove || !scroll_ || !list_) {
    return band;
  }
  constexpr int kUnsizedViewportRows = 20;
  const int pitch = sizes_.row_height + aerie_sidebar::kFocusRingRoom;
  const int viewport = scroll_->height() > 0
                           ? scroll_->height()
                           : kUnsizedViewportRows * pitch;
  const int scrolled = std::max(0, -list_->y());
  const int first =
      std::max(0, (scrolled - aerie_sidebar::kFocusRingRoom) / pitch);
  const int last = std::max(
      first, (scrolled + viewport - aerie_sidebar::kFocusRingRoom) / pitch);
  // The band moves in quarter-screen steps and keeps a step on each side, so
  // that a scroll of a few rows changes nothing.
  const int step = std::max(2, ((viewport + pitch - 1) / pitch) / 4);
  const int begin = std::max(0, (first / step) * step - step);
  const int end = (last / step) * step + 2 * step;
  std::fill(band.begin(), band.end(), false);
  for (int i = begin; i <= end && i < static_cast<int>(band.size()); ++i) {
    band[i] = true;
  }
  // A row that the keyboard, the open tab, a rename or a drag still needs keeps
  // its view wherever it is.
  std::set<std::string> keep;
  if (const std::string active = ActiveRecordId(); !active.empty()) {
    keep.insert(active);
  }
  if (drag_controller_ && drag_controller_->active()) {
    keep.insert(drag_controller_->dragged_id());
  }
  if (folder_sheet_) {
    keep.insert(folder_sheet_->folder_id());  // The sheet's anchor.
  }
  for (const Row& row : rows_) {
    if (row.view &&
        (FocusIsIn(row.view) || row.view->is_tab_stop() ||
         row.view->renaming() || row.view->height_animating() ||
         row.view->is_closing())) {
      keep.insert(row.tab_id);
    }
  }
  for (size_t i = 0; i < wanted.size(); ++i) {
    if (keep.count(wanted[i].id)) {
      band[i] = true;
    }
  }
  return band;
}

void AerieSidebarView::FillNewRow(Row* row, size_t index) {
  const aerie_tab_model::TreeRow& entry = today_tree_rows_[index];
  AerieSidebarRowView* view = MakeRow(entry, list_, /*today=*/true);
  view->SetLevel(entry.level);
  row->view = view;
  UpdateRow(*row);
  view->SetMultiSelected(selection_.IsSelected(row->tab_id));
  if (index < today_places_.size()) {
    ApplyPlace(view, today_places_[index]);
  }
}

AerieSidebarRowView* AerieSidebarView::MaterialiseRow(size_t index) {
  Row& row = rows_[index];
  if (row.view) {
    return row.view;
  }
  {
    const std::map<std::string, tabs::TabInterface*> lookup = BuildTabLookup();
    base::AutoReset<raw_ptr<const std::map<std::string, tabs::TabInterface*>>>
        use_lookup(&tab_lookup_, &lookup);
    FillNewRow(&row, index);
  }
  OrderRows(list_, rows_);
  // The row has its place now, for the scroll that follows.
  list_->DeprecatedLayoutImmediately();
  return row.view;
}

void AerieSidebarView::ApplyBand(bool force) {
  if (!list_ || !scroll_ || applying_band_ ||
      rows_.size() != today_tree_rows_.size()) {
    return;
  }
  const BandKey key{std::max(0, -list_->y()), scroll_->height(),
                    sizes_.row_height, rows_.size()};
  if (!force && key == band_key_) {
    return;
  }
  band_key_ = key;
  if (rows_.size() <= kVirtualiseRowsAbove && spacers_.empty()) {
    return;
  }
  base::AutoReset<bool> applying(&applying_band_, true);
  const std::vector<bool> band = BandFor(today_tree_rows_);
  // The views go only when nothing moves: a motion holds the rows it plays.
  const bool may_drop = !(folders_.group() && folders_.group()->running()) &&
                        folders_.collapsing_row_count() == 0u;
  std::vector<size_t> to_make;
  bool changed = false;
  for (size_t i = 0; i < rows_.size(); ++i) {
    Row& row = rows_[i];
    if (band[i] && !row.view) {
      to_make.push_back(i);
    } else if (!band[i] && row.view && may_drop &&
               !row.view->height_animating() && !row.view->is_closing()) {
      list_->RemoveChildViewT(row.view.get());
      row.view = nullptr;
      changed = true;
    }
  }
  if (!to_make.empty()) {
    const std::map<std::string, tabs::TabInterface*> lookup = BuildTabLookup();
    base::AutoReset<raw_ptr<const std::map<std::string, tabs::TabInterface*>>>
        use_lookup(&tab_lookup_, &lookup);
    for (size_t i : to_make) {
      FillNewRow(&rows_[i], i);
    }
    changed = true;
  }
  if (!changed) {
    return;
  }
  OrderRows(list_, rows_);
  UpdateTabStop();
  list_->InvalidateLayout();
}

void AerieSidebarView::OnTodayScrollLaidOut() {
  ApplyBand(/*force=*/false);
}

gfx::Rect AerieSidebarView::TodayRowRect(size_t index) const {
  if (index >= rows_.size()) {
    return gfx::Rect();
  }
  if (const AerieSidebarRowView* view = rows_[index].view) {
    return views::View::ConvertRectToTarget(list_, this, view->bounds());
  }
  for (const Spacer& spacer : spacers_) {
    if (index >= spacer.first && index < spacer.first + spacer.count) {
      const int pitch = sizes_.row_height + aerie_sidebar::kFocusRingRoom;
      const gfx::Rect bounds = spacer.view->bounds();
      return views::View::ConvertRectToTarget(
          list_, this,
          gfx::Rect(bounds.x(),
                    bounds.y() + static_cast<int>(index - spacer.first) * pitch,
                    bounds.width(), sizes_.row_height));
    }
  }
  return gfx::Rect();
}

void AerieSidebarView::SyncAll(bool allow_flip) {
  // One pass over the strip serves every row (issue #181: 300 tabs).
  const std::map<std::string, tabs::TabInterface*> lookup = BuildTabLookup();
  base::AutoReset<raw_ptr<const std::map<std::string, tabs::TabInterface*>>>
      use_lookup(&tab_lookup_, &lookup);
  // The smart folders' lists first (issue #140): the trees below include them.
  RefreshSmartIndex();
  // The two trees are walked once for the whole sync.
  const std::vector<aerie_tab_model::TreeRow> today =
      WantedRows(aerie_tab_model::Section::kToday);
  const std::vector<aerie_tab_model::TreeRow> pinned =
      WantedRows(aerie_tab_model::Section::kPinned);
  // A folder motion that runs goes on only when the sync is the turn-around of
  // the same folder or changes no row. Anything else ends it at once, so that
  // no row is moved under it.
  CancelDragIfListsChange(today, pinned);
  folders_.PrepareForSync([&] {
    return TreeChanged(today, rows_) || TreeChanged(pinned, pinned_rows_);
  });
  // FLIP (issue #180): when a tab changed section, remember where every row is,
  // sync, lay out, and move each row from where it was.
  const bool flip = flip_pending_;
  flip_pending_ = false;
  const std::string moved_id = std::move(flip_moved_id_);
  flip_moved_id_.clear();
  const bool play_flip =
      flip && allow_flip && CanAnimateRows() &&
      !aerie::motion::ShouldReduceMotion(browser_->GetProfile()->GetPrefs());
  std::map<std::string, gfx::Point> before = std::move(flip_before_);
  flip_before_.clear();
  SyncFavorites();
  SyncPinned(pinned);
  SyncRows(today);
  folders_.StartGroup();
  ApplySelection();
  if (play_flip) {
    DeprecatedLayoutImmediately();
    PlayFlip(before, moved_id);
  }
}

std::map<std::string, gfx::Point> AerieSidebarView::CapturePositions() const {
  std::map<std::string, gfx::Point> positions;
  auto record = [&](const std::string& id, views::View* view) {
    gfx::Point origin;
    views::View::ConvertPointToTarget(view, this, &origin);
    positions[id] = origin;
  };
  for (const Tile& tile : tiles_) {
    record(tile.tab_id, tile.view);
  }
  for (const Row& row : pinned_rows_) {
    record(row.tab_id, row.view);
  }
  for (const Row& row : rows_) {
    if (row.view) {
      record(row.tab_id, row.view);
    }
  }
  return positions;
}

void AerieSidebarView::PlayFlip(const std::map<std::string, gfx::Point>& before,
                                const std::string& moved_id) {
  const PrefService* prefs = browser_->GetProfile()->GetPrefs();
  auto delta_of = [&](const std::string& id, views::View* view,
                      gfx::Vector2d* delta) {
    auto it = before.find(id);
    if (it == before.end()) {
      return false;
    }
    gfx::Point now;
    views::View::ConvertPointToTarget(view, this, &now);
    *delta = it->second - now;
    return !delta->IsZero();
  };
  auto play_rows = [&](const std::vector<Row>& rows) {
    for (const Row& row : rows) {
      gfx::Vector2d delta;
      if (!row.view || !delta_of(row.tab_id, row.view, &delta)) {
        continue;
      }
      if (row.tab_id == moved_id) {
        // The tab that moved goes on the spring.
        row.view->Settle(delta.y(), prefs);
      } else {
        // The rows around it close the gap on `base` and `standard`.
        row.view->SetDragOffset(delta.y());
        row.view->ShiftTo(0, prefs);
      }
    }
  };
  play_rows(pinned_rows_);
  play_rows(rows_);
  for (const Tile& tile : tiles_) {
    gfx::Vector2d delta;
    if (delta_of(tile.tab_id, tile.view, &delta)) {
      tile.view->PlayFlipFrom(delta, prefs);
    }
  }
}

void AerieSidebarView::SyncFavorites() {
  std::vector<std::string> wanted;
  if (favorites_list_) {
    for (const std::string& id : favorites_list_->rows()) {
      if (FindTab(id)) {
        wanted.push_back(id);
      }
    }
  }
  std::map<std::string, raw_ptr<AerieSidebarTileView>> existing;
  for (const Tile& tile : tiles_) {
    existing[tile.tab_id] = tile.view;
  }
  std::vector<Tile> next;
  for (const std::string& id : wanted) {
    auto it = existing.find(id);
    if (it != existing.end()) {
      next.push_back({id, it->second});
      existing.erase(it);
      continue;
    }
    AerieSidebarTileView::Callbacks callbacks;
    callbacks.select = base::BindRepeating(&AerieSidebarView::ActivateTab,
                                           base::Unretained(this), id);
    callbacks.modified_click = base::BindRepeating(
        &AerieSidebarView::OnModifiedClick, base::Unretained(this), id);
    callbacks.selection_key = base::BindRepeating(
        &AerieSidebarView::OnSelectionKey, base::Unretained(this), id);
    callbacks.selection_active = base::BindRepeating(
        [](AerieSidebarView* self) { return !self->selection_.empty(); },
        base::Unretained(this));
    callbacks.close = base::BindRepeating(&AerieSidebarView::CloseTab,
                                          base::Unretained(this), id);
    callbacks.key = base::BindRepeating(&AerieSidebarView::OnTileKey,
                                        base::Unretained(this), id);
    callbacks.focused = base::BindRepeating(&AerieSidebarView::OnTileFocused,
                                            base::Unretained(this));
    callbacks.hover_card = base::BindRepeating(
        &AerieSidebarView::OnHoverCardTrigger, base::Unretained(this), id);
    callbacks.hover_card_shown = base::BindRepeating(
        &AerieSidebarView::HoverCardShownFor, base::Unretained(this));
    callbacks.begin_rename =
        base::BindRepeating(base::IgnoreResult(&AerieSidebarView::StartRename),
                            base::Unretained(this), id);
    callbacks.context_menu = base::BindRepeating(
        &AerieSidebarView::ShowRowContextMenu, base::Unretained(this), id);
    callbacks.drag_begin = base::BindRepeating(
        &AerieSidebarView::OnItemDragBegin, base::Unretained(this), id,
        /*is_folder=*/false);
    callbacks.drag_update = base::BindRepeating(
        &AerieSidebarView::OnItemDragUpdate, base::Unretained(this));
    callbacks.drag_end = base::BindRepeating(&AerieSidebarView::OnItemDragEnd,
                                             base::Unretained(this));
    auto* view = favorites_grid_->AddChildView(
        std::make_unique<AerieSidebarTileView>(std::move(callbacks), palette_));
    view->SetDensity(sizes_);
    next.push_back({id, view});
  }
  int refocus_index = -1;
  for (auto& [id, view] : existing) {
    if (view->HasFocus()) {
      refocus_index = IndexOfTile(id);
    }
    favorites_grid_->RemoveChildViewT(view.get());
  }
  tiles_ = std::move(next);
  for (size_t i = 0; i < tiles_.size(); ++i) {
    favorites_grid_->ReorderChildView(tiles_[i].view, i);
  }
  favorites_grid_->SetVisible(!tiles_.empty());
  favorites_grid_->InvalidateLayout();
  for (const Tile& tile : tiles_) {
    UpdateTile(tile);
  }
  UpdateTileTabStop();
  // The popover of a tile that is gone (the tab closed, or it left Favorites)
  // closes and keeps nothing.
  if (rename_popover_) {
    bool has_tile = false;
    for (const Tile& tile : tiles_) {
      has_tile = has_tile || tile.tab_id == rename_popover_tab_id_;
    }
    if (!has_tile) {
      rename_popover_->CancelRename();
    }
  }
  if (refocus_index >= 0 && !tiles_.empty()) {
    FocusTile(std::min(refocus_index, static_cast<int>(tiles_.size()) - 1));
  }
}

void AerieSidebarView::SyncPinned(
    const std::vector<aerie_tab_model::TreeRow>& wanted) {
  const int old_count = static_cast<int>(pinned_rows_.size());
  Reconciled result =
      ReconcileRows(pinned_rows_, wanted, pinned_list_, /*today=*/false);
  int refocus_index = -1;
  for (Row& row : result.gone) {
    if (folders_.KeepAsCollapsing(row)) {
      continue;
    }
    if (row.view->HasFocus() || row.tab_id == pinned_refocus_after_close_id_) {
      refocus_index = aerie_sidebar::HandleListKey(
                          old_count, result.old_index[row.tab_id],
                          aerie_sidebar::ListKey::kDelete)
                          .focus_index;
    }
    pinned_list_->RemoveChildViewT(row.view.get());
  }
  pinned_rows_ = std::move(result.next);
  pinned_tree_rows_ = wanted;
  OrderRows(pinned_list_, pinned_rows_);
  ApplyPlaces(pinned_rows_, PlacesOf(wanted));
  pinned_scroll_->SetVisible(
      !pinned_rows_.empty() ||
      folders_.HasCollapsingRowIn(pinned_list_));
  pinned_list_->InvalidateLayout();
  for (const Row& row : pinned_rows_) {
    UpdateRow(row);
  }
  UpdatePinnedTabStop();
  if (refocus_index >= 0) {
    pinned_refocus_after_close_id_.clear();
    if (!pinned_rows_.empty()) {
      FocusPinnedRow(
          std::min(refocus_index, static_cast<int>(pinned_rows_.size()) - 1));
    } else {
      FocusTabStop();
    }
  }
}

void AerieSidebarView::ShowRowContextMenuForTesting(const std::string& tab_id) {
  ShowRowContextMenu(tab_id, GetBoundsInScreen().CenterPoint(),
                     ui::mojom::MenuSourceType::kMouse);
}

bool AerieSidebarView::BeginDragForTesting(const std::string& tab_id) {
  return OnItemDragBegin(tab_id, /*is_folder=*/false);
}

void AerieSidebarView::EndDragForTesting() {
  OnItemDragEnd(GetBoundsInScreen().CenterPoint(), /*cancelled=*/true,
                /*outside=*/false);
}

bool AerieSidebarView::dragging() const {
  return drag_controller_ && drag_controller_->active();
}

AerieSidebarDragController* AerieSidebarView::EnsureDragController() {
  if (!drag_controller_) {
    if (!drag_host_) {
      drag_host_ = std::make_unique<AerieSidebarDragHost>(this);
    }
    drag_controller_ =
        std::make_unique<AerieSidebarDragController>(drag_host_.get());
  }
  return drag_controller_.get();
}

void AerieSidebarView::OnMoveKey(aerie_tab_model::Section section,
                                 const std::string& id,
                                 aerie_sidebar::MoveKey key) {
  if (!model_ || dragging()) {
    return;
  }
  const bool today = section == aerie_tab_model::Section::kToday;
  const std::vector<aerie_tab_model::TreeRow>& tree =
      today ? today_tree_rows_ : pinned_tree_rows_;
  int focused = -1;
  for (size_t i = 0; i < tree.size(); ++i) {
    if (tree[i].id == id) {
      focused = static_cast<int>(i);
    }
  }
  const aerie_sidebar::KeyboardMove move =
      aerie_sidebar::ComputeKeyboardMove(*model_, section, tree, focused, key);
  if (move.too_deep) {
    const std::u16string hint = TooDeepTooltip();
    ShowToast(hint);
    last_announcement_ = hint;
    GetViewAccessibility().AnnouncePolitely(hint);
    return;
  }
  if (move.smart_refused) {
    const std::u16string hint =
        l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_SMART_NO_DROP);
    ShowToast(hint);
    last_announcement_ = hint;
    GetViewAccessibility().AnnouncePolitely(hint);
    return;
  }
  if (!move.applies) {
    return;
  }
  if (!drag_host_) {
    drag_host_ = std::make_unique<AerieSidebarDragHost>(this);
  }
  if (drag_host_->ApplyMove(move.request) != aerie_sidebar::MoveResult::kMoved) {
    return;
  }
  // The row keeps the keyboard focus (or the folder that now holds it does).
  if (RowForId(id)) {
    FocusRowById(id);
  } else {
    FocusRowById(move.request.container);
  }
  std::u16string container;
  if (const aerie_tab_model::FolderRecord* folder =
          model_->GetFolder(move.announce_container)) {
    container = base::UTF8ToUTF16(folder->name);
  } else {
    container = l10n_util::GetStringUTF16(today ? IDS_AERIE_SIDEBAR_TODAY
                                                : IDS_AERIE_SIDEBAR_PINNED);
  }
  last_announcement_ = l10n_util::GetStringFUTF16(
      IDS_AERIE_SIDEBAR_MOVED_TO, container,
      base::NumberToString16(move.announce_position),
      base::NumberToString16(move.announce_count));
  GetViewAccessibility().AnnouncePolitely(last_announcement_);
}

bool AerieSidebarView::OnItemDragBegin(const std::string& id, bool is_folder) {
  // A row of a smart folder only shows a tab: it is not dragged (issue #140).
  if (aerie_tab_model::ParseSmartRowId(id)) {
    return false;
  }
  // A drag of a selected row carries the whole selection (issue #265). A drag
  // of a row outside it leaves the selection.
  std::vector<std::string> carried;
  if (!is_folder && IsInMultiSelection(id)) {
    carried = selection_.Selected();
  } else if (!selection_.empty() && !selection_.IsSelected(id)) {
    ClearSelection();
  }
  const bool began = EnsureDragController()->Begin(id, is_folder, carried);
  SetHold(drag_hold_, aerie_sidebar::PeekBusy::kDrag, dragging());
  return began;
}

void AerieSidebarView::OnItemDragUpdate(const gfx::Point& widget_point) {
  if (drag_controller_) {
    drag_controller_->Update(widget_point);
  }
}

void AerieSidebarView::OnItemDragEnd(const gfx::Point& widget_point,
                                     bool cancelled,
                                     bool outside) {
  if (drag_controller_) {
    drag_controller_->End(widget_point, cancelled, outside);
  }
  SetHold(drag_hold_, aerie_sidebar::PeekBusy::kDrag, dragging());
}

void AerieSidebarView::CancelDragIfListsChange(
    const std::vector<aerie_tab_model::TreeRow>& today,
    const std::vector<aerie_tab_model::TreeRow>& pinned) {
  if (!drag_controller_ ||
      (!drag_controller_->active() && !drag_controller_->settling())) {
    return;
  }
  bool changed = TreeChanged(today, rows_) || TreeChanged(pinned, pinned_rows_);
  if (!changed) {
    std::vector<std::string> favorites;
    if (favorites_list_) {
      for (const std::string& id : favorites_list_->rows()) {
        if (FindTab(id)) {
          favorites.push_back(id);
        }
      }
    }
    changed = favorites.size() != tiles_.size();
    for (size_t i = 0; !changed && i < tiles_.size(); ++i) {
      changed = favorites[i] != tiles_[i].tab_id;
    }
  }
  if (changed) {
    drag_controller_->Cancel();
    SetHold(drag_hold_, aerie_sidebar::PeekBusy::kDrag, dragging());
  }
}

void AerieSidebarView::VisibilityChanged(views::View* starting_from,
                                         bool is_visible) {
  views::View::VisibilityChanged(starting_from, is_visible);
  // A sidebar that hides under a drag ends it.
  if (!is_visible && drag_controller_) {
    drag_controller_->Cancel();
    drag_hold_.Reset();
  }
}

void AerieSidebarView::RemoveClosedRow(AerieSidebarRowView* row) {
  auto it = std::find(closing_rows_.begin(), closing_rows_.end(), row);
  if (it == closing_rows_.end()) {
    return;
  }
  closing_rows_.erase(it);
  list_->RemoveChildViewT(row);
  list_->InvalidateLayout();
}

views::View* AerieSidebarView::SidebarView() {
  return this;
}

AerieSidebarArchiveButton* AerieSidebarView::ArchiveButton() {
  return archive_button_;
}

const aerie_sidebar::SidebarPalette& AerieSidebarView::Palette() const {
  return palette_;
}

bool AerieSidebarView::Dark() const {
  return GetWidget() && GetWidget()->GetColorMode() ==
                            ui::ColorProviderKey::ColorMode::kDark;
}

PrefService* AerieSidebarView::Prefs() const {
  return browser_->GetProfile()->GetPrefs();
}

BrowserWindowInterface* AerieSidebarView::Browser() const {
  return browser_;
}

aerie_tab_model::TabModel* AerieSidebarView::Model() const {
  return model_;
}

bool AerieSidebarView::CanAnimate() const {
  return CanAnimateRows();
}

std::optional<AerieSidebarDragContent> AerieSidebarView::RowContent(
    const std::string& id) const {
  AerieSidebarRowView* row = RowForId(id);
  if (!row) {
    return std::nullopt;
  }
  return row->GetDragContent();
}

std::optional<gfx::Rect> AerieSidebarView::RowBounds(
    const std::string& id) const {
  AerieSidebarRowView* row = RowForId(id);
  if (!row || !row->parent()) {
    return std::nullopt;
  }
  return views::View::ConvertRectToTarget(row->parent(), this, row->bounds());
}

gfx::Rect AerieSidebarView::TodayTopSlotForTesting() const {
  return TodayTopSlot();
}

gfx::Rect AerieSidebarView::TodayTopSlot() const {
  // The first row of Today, or where it will be: the top of the list, one
  // row high, as wide as the list.
  const views::View* contents = scroll_->contents();
  if (!rows_.empty() && rows_.front().view && rows_.front().view->parent()) {
    return views::View::ConvertRectToTarget(rows_.front().view->parent(), this,
                                            rows_.front().view->bounds());
  }
  return views::View::ConvertRectToTarget(
      contents, this,
      gfx::Rect(0, 0, contents->width(), sizes_.row_height));
}

bool AerieSidebarView::CanAnimateRows() const {
  // No animation before the window is interactive, and none while a session
  // comes back: those rows appear as they are.
  // Nor while the window switches Workspace (issue #349): the new pane slides
  // in whole, and only the two panes move.
  return GetWidget() && GetWidget()->IsVisible() && !switching_workspace_ &&
         !SessionRestore::IsRestoring(browser_->GetProfile());
}

int AerieSidebarView::OuterEdgeSign() const {
  const views::Widget* widget = GetWidget();
  if (!widget) {
    return -1;
  }
  gfx::Point middle(width() / 2, 0);
  views::View::ConvertPointToWidget(this, &middle);
  return middle.x() > widget->GetRootView()->width() / 2 ? 1 : -1;
}

int AerieSidebarView::IndexOfRow(const std::string& tab_id) const {
  for (size_t i = 0; i < rows_.size(); ++i) {
    if (rows_[i].tab_id == tab_id) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

AerieSidebarRowView* AerieSidebarView::row_at(size_t index) const {
  return index < rows_.size() ? rows_[index].view.get() : nullptr;
}

std::string AerieSidebarView::tab_id_at(size_t index) const {
  return index < rows_.size() ? rows_[index].tab_id : std::string();
}

AerieSidebarRowView* AerieSidebarView::closing_row_at(size_t index) const {
  return index < closing_rows_.size() ? closing_rows_[index].get() : nullptr;
}

AerieSidebarRowView* AerieSidebarView::tab_stop_row() const {
  for (const Row& row : rows_) {
    if (row.view && row.view->is_tab_stop()) {
      return row.view;
    }
  }
  return nullptr;
}

void AerieSidebarView::OnTreeRowKey(bool today,
                                    const std::string& id,
                                    aerie_sidebar::ListKey key) {
  const std::vector<Row>& rows = today ? rows_ : pinned_rows_;
  const std::vector<aerie_tab_model::TreeRow>& tree =
      today ? today_tree_rows_ : pinned_tree_rows_;
  int focused = -1;
  for (size_t i = 0; i < rows.size(); ++i) {
    if (rows[i].tab_id == id) {
      focused = static_cast<int>(i);
    }
  }
  if (focused < 0 || tree.size() != rows.size()) {
    return;
  }
  const aerie_sidebar::TreeKeyResult result =
      aerie_sidebar::HandleTreeKey(tree, focused, key);
  if (result.close_focused) {
    // Focus moves when the row has gone (the sync), to the row that takes its
    // place.
    (today ? refocus_after_close_id_ : pinned_refocus_after_close_id_) = id;
    if (IsInMultiSelection(id)) {
      // Delete on a selection asks first (issue #265).
      RequestCloseSelection();
      return;
    }
    CloseTab(id);
    return;
  }
  if (!result.toggle_folder_id.empty()) {
    SetFolderExpanded(result.toggle_folder_id, result.expand);
    return;
  }
  if (today) {
    FocusRow(result.focus_index);
  } else {
    FocusPinnedRow(result.focus_index);
  }
}

void AerieSidebarView::OnRowFocused() {
  refocus_after_close_id_.clear();
  UpdateTabStop();
}

void AerieSidebarView::UpdateTabStop() {
  // The row that has focus is the stop; with focus outside the list it is the
  // selected row, so that Tab enters the list at the open tab; else the first.
  AerieSidebarRowView* stop = nullptr;
  for (const Row& row : rows_) {
    if (row.view && row.view->HasFocus()) {
      stop = row.view;
      break;
    }
  }
  if (!stop) {
    for (const Row& row : rows_) {
      if (row.view && row.view->selected()) {
        stop = row.view;
        break;
      }
    }
  }
  if (!stop) {
    // The first row that has a view (the first row, unless the list is long
    // and scrolled).
    for (const Row& row : rows_) {
      if (row.view) {
        stop = row.view;
        break;
      }
    }
  }
  for (const Row& row : rows_) {
    if (row.view) {
      row.view->SetTabStop(row.view == stop);
    }
  }
}

void AerieSidebarView::FocusRow(int index) {
  if (index < 0 || index >= static_cast<int>(rows_.size())) {
    return;
  }
  // A row that has no view yet (issue #227) gets it now, and its place in the
  // layout, so that it can be scrolled to.
  AerieSidebarRowView* target = MaterialiseRow(index);
  // Roving: only the row that is the stop can be focused by RequestFocus, so
  // the stop moves first.
  for (const Row& row : rows_) {
    if (row.view) {
      row.view->SetTabStop(row.view == target);
    }
  }
  target->RequestFocus();
  target->ScrollViewToVisible();
}

void AerieSidebarView::FocusTabStop() {
  if (rows_.empty()) {
    return;
  }
  UpdateTabStop();
  for (size_t i = 0; i < rows_.size(); ++i) {
    if (rows_[i].view && rows_[i].view->is_tab_stop()) {
      FocusRow(static_cast<int>(i));
      return;
    }
  }
}

void AerieSidebarView::GetAccessiblePanes(std::vector<views::View*>* panes) {
  if (!GetVisible()) {
    return;
  }
  panes->push_back(top_row_);
  panes->push_back(pill_);
  if (favorites_grid_->GetVisible()) {
    panes->push_back(favorites_grid_);
  }
  if (pinned_scroll_->GetVisible()) {
    panes->push_back(pinned_list_);
  }
  panes->push_back(list_);
  if (adopted_toolbar_) {
    panes->push_back(adopted_toolbar_);
  }
}

bool AerieSidebarView::HoverCardShownFor(views::View* anchor) {
  return hover_card_->ShowsFor(anchor);
}

void AerieSidebarView::OnHoverCardTrigger(
    const std::string& tab_id,
    views::View* anchor,
    aerie_sidebar::HoverCardTrigger trigger) {
  hover_card_->OnTrigger(anchor, FindTab(tab_id), trigger);
}

void AerieSidebarView::ToggleTabAudio(const std::string& tab_id) {
  tabs::TabInterface* tab = FindTab(tab_id);
  content::WebContents* contents = tab ? tab->GetContents() : nullptr;
  if (!contents) {
    return;
  }
  // The call and the reason of the stock tab strip's audio indicator
  // (BrowserTabStripController::ToggleTabAudioMute).
  SetTabAudioMuted(contents, !contents->IsAudioMuted(),
                   TabMutedReason::kAudioIndicator, std::string());
}

void AerieSidebarView::UpdateRows() {
  const std::map<std::string, tabs::TabInterface*> lookup = BuildTabLookup();
  base::AutoReset<raw_ptr<const std::map<std::string, tabs::TabInterface*>>>
      use_lookup(&tab_lookup_, &lookup);
  for (const Row& row : rows_) {
    UpdateRow(row);
  }
  for (const Row& row : pinned_rows_) {
    UpdateRow(row);
  }
  for (const Tile& tile : tiles_) {
    UpdateTile(tile);
  }
}

std::string AerieSidebarView::ActiveRecordId() const {
  auto* service = aerie_tab_model::TabModelServiceFactory::GetForProfile(
      browser_->GetProfile());
  if (!service || !service->adapter()) {
    return std::string();
  }
  tabs::TabInterface* active = browser_->GetTabStripModel()->GetActiveTab();
  return active ? service->adapter()->RecordIdForTab(active) : std::string();
}

void AerieSidebarView::UpdateFolderRow(const Row& row) {
  const aerie_tab_model::FolderRecord* folder =
      model_ ? model_->GetFolder(row.tab_id) : nullptr;
  if (!folder) {
    return;
  }
  const std::u16string name = base::UTF8ToUTF16(folder->name);
  const std::u16string items = l10n_util::GetPluralStringFUTF16(
      IDS_AERIE_SIDEBAR_FOLDER_ITEMS, row.item_count);
  const std::string active = ActiveRecordId();
  const bool holds_selected =
      !active.empty() &&
      aerie_tab_model::FolderContainsTab(*model_, folder->id, active);
  const bool auto_filing = aerie_tab_model::IsAutoFiling(*folder);
  const bool smart = folder->kind == aerie_tab_model::FolderKind::kSmart;
  // An auto-filing folder says so in its name: "Trips, auto-filing folder, ...".
  // So does a smart folder (issue #140).
  std::u16string accessible_name = l10n_util::GetStringFUTF16(
      smart ? IDS_AERIE_SIDEBAR_SMART_FOLDER_NAME
      : auto_filing ? (folder->expanded
                         ? IDS_AERIE_SIDEBAR_AUTO_FOLDER_NAME_EXPANDED
                         : IDS_AERIE_SIDEBAR_AUTO_FOLDER_NAME_COLLAPSED)
                  : (folder->expanded
                         ? IDS_AERIE_SIDEBAR_FOLDER_NAME_EXPANDED
                         : IDS_AERIE_SIDEBAR_FOLDER_NAME_COLLAPSED),
      name, items);
  if (holds_selected && !folder->expanded) {
    accessible_name = l10n_util::GetStringFUTF16(
        IDS_AERIE_SIDEBAR_FOLDER_HAS_SELECTED, accessible_name);
  }
  AerieSidebarFolderRowView* folder_row =
      AerieSidebarFolderRowView::From(row.view);
  CHECK(folder_row);
  folder_row->SetFolderState(
      name, accessible_name, folder->expanded, holds_selected,
      CanAnimateRows() ? browser_->GetProfile()->GetPrefs() : nullptr);
  folder_row->SetSmart(smart, smart ? base::NumberToString16(row.item_count)
                                    : std::u16string());
  folder_row->SetAutoFiling(
      auto_filing, l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_FOLDER_RULES_BUTTON));
}

void AerieSidebarView::UpdateRow(const Row& row) {
  // A row with no view (issue #227) is read when it gets one.
  if (!row.view) {
    return;
  }
  if (row.is_folder) {
    UpdateFolderRow(row);
    return;
  }
  tabs::TabInterface* tab = FindTab(row.tab_id);
  if (!tab) {
    return;
  }
  const bool smart_member = aerie_tab_model::ParseSmartRowId(row.tab_id).has_value();
  const aerie_tab_model::TabRecord* record =
      model_ ? model_->GetTab(RealTabId(row.tab_id)) : nullptr;
  UpdateRowTitle(row, tab, record);
  row.view->SetFavicon(FaviconFor(tab, palette_.text_muted));
  row.view->SetSelected(tab->IsActivated());
  row.view->SetSleeping(record && record->sleeping,
                        browser_->GetProfile()->GetPrefs());
  row.view->SetKeptLoaded(record && record->keep_loaded);
  row.view->SetAudioState(AerieSidebarAudioWatcher::StateOf(tab));
  if (smart_member) {
    // The row only shows the tab: the hover hint says where it is, and the
    // close button says that it acts on the real tab.
    const bool pinned_origin =
        record && record->section == aerie_tab_model::Section::kPinned;
    const std::u16string origin = l10n_util::GetStringUTF16(
        pinned_origin ? IDS_AERIE_SIDEBAR_SMART_ORIGIN_PINNED
                      : IDS_AERIE_SIDEBAR_SMART_ORIGIN_TODAY);
    row.view->SetSmartMember(origin);
    auto* controller = PinnedController();
    const int action_id =
        pinned_origin && controller
            ? CloseTooltipMessageId(controller->ActionFor(tab))
            : IDS_AERIE_SIDEBAR_CLOSE_TAB;
    row.view->SetCloseTooltip(l10n_util::GetStringFUTF16(
        IDS_AERIE_SIDEBAR_SMART_CLOSE_TOOLTIP,
        l10n_util::GetStringUTF16(action_id), origin));
    row.view->SetBackToPinnedVisible(false);
    return;
  }
  // A pinned row names what its close button does and offers the way back to
  // the pinned page (issue #180).
  auto* controller = PinnedController();
  const bool pinned =
      record && record->section == aerie_tab_model::Section::kPinned;
  if (pinned && controller) {
    row.view->SetCloseTooltip(l10n_util::GetStringUTF16(
        CloseTooltipMessageId(controller->ActionFor(tab))));
    row.view->SetBackToPinnedVisible(controller->IsAwayFromPinnedPage(tab));
  } else {
    row.view->SetCloseTooltip(
        l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_CLOSE_TAB));
    row.view->SetBackToPinnedVisible(false);
  }
}

void AerieSidebarView::UpdateRowTitle(
    const Row& row,
    tabs::TabInterface* tab,
    const aerie_tab_model::TabRecord* record) {
  const ShownTitle& shown = ShownTitleFor(tab, record);
  row.view->SetTitle(shown.text);
  row.view->SetTitleNote(shown.note);
  row.view->SetRenamed(shown.renamed, shown.tooltip,
                       browser_->GetProfile()->GetPrefs());
}

void AerieSidebarView::UpdateTileTitle(
    const Tile& tile,
    tabs::TabInterface* tab,
    const aerie_tab_model::TabRecord* record) {
  const ShownTitle& shown = ShownTitleFor(tab, record);
  tile.view->SetTitle(shown.text);
  tile.view->SetRenamed(shown.renamed, shown.tooltip);
}

void AerieSidebarView::UpdateTile(const Tile& tile) {
  tabs::TabInterface* tab = FindTab(tile.tab_id);
  if (!tab) {
    return;
  }
  const aerie_tab_model::TabRecord* record =
      model_ ? model_->GetTab(tile.tab_id) : nullptr;
  UpdateTileTitle(tile, tab, record);
  tile.view->SetFavicon(FaviconFor(tab, palette_.text_muted));
  tile.view->SetSelected(tab->IsActivated());
  tile.view->SetSleeping(record && record->sleeping,
                         browser_->GetProfile()->GetPrefs());
}

void AerieSidebarView::OnTabAdded(const aerie_tab_model::TabRecord& tab) {
  if (smart_index_.HasSmartFolders()) {
    smart_dirty_tabs_.insert(tab.id);
    ScheduleSync();
  }
  UpdateSleepingSummary();
}

void AerieSidebarView::OnTabMoved(const aerie_tab_model::TabRecord& tab,
                                  const aerie_tab_model::Placement& from) {
  smart_dirty_tabs_.insert(tab.id);
  // A change of section plays the FLIP motion for this tab (issue #180).
  if (from.section != tab.section) {
    flip_pending_ = true;
    flip_moved_id_ = tab.id;
    // The positions before the change are the ones on screen now.
    flip_before_ = CapturePositions();
  }
  ScheduleSync();
}

void AerieSidebarView::UpdateKeptMarks(
    const aerie_tab_model::TabRecord& record) {
  // Every row of the tab: its own, and the rows it has inside smart folders.
  for (const std::vector<Row>* rows : {&rows_, &pinned_rows_}) {
    for (const Row& row : *rows) {
      if (row.view && !row.is_folder && RealTabId(row.tab_id) == record.id) {
        row.view->SetKeptLoaded(record.keep_loaded);
      }
    }
  }
}

void AerieSidebarView::OnTabChanged(const aerie_tab_model::TabRecord& record) {
  // A tab that went to sleep or into the archive may enter or leave a smart
  // folder (issue #140): only this tab is matched again.
  if (smart_index_.HasSmartFolders() && model_ &&
      smart_index_.UpdateTab(*model_, record.id, SmartFactsFor(record.id))) {
    ScheduleSync();
  }
  // The Tab Model reports every change of a record, title and favicon churn
  // included; `sleeping` is the only field this view needs. The title and
  // favicon reach the rows from OnTabChangedAt. So only the sleeping state of
  // this one row is updated, and the Today summary is computed again only when
  // that state changes.
  // A manual name set or cleared is seen here (issue #145).
  // The rows of this tab inside smart folders follow its sleeping state too
  // (issue #140).
  UpdateKeptMarks(record);
  for (const std::vector<Row>* rows : {&rows_, &pinned_rows_}) {
    for (const Row& row : *rows) {
      std::optional<aerie_tab_model::SmartRowRef> ref =
          aerie_tab_model::ParseSmartRowId(row.tab_id);
      if (row.view && ref && ref->tab_id == record.id) {
        row.view->SetSleeping(record.sleeping,
                              browser_->GetProfile()->GetPrefs());
      }
    }
  }
  for (const Tile& tile : tiles_) {
    if (tile.tab_id == record.id) {
      if (tabs::TabInterface* tab = FindTab(record.id)) {
        UpdateTileTitle(tile, tab, &record);
      }
      if (tile.view->sleeping() != record.sleeping) {
        tile.view->SetSleeping(record.sleeping,
                               browser_->GetProfile()->GetPrefs());
        UpdateSleepingSummary();
      }
      return;
    }
  }
  for (const Row& row : pinned_rows_) {
    if (row.tab_id == record.id) {
      if (tabs::TabInterface* tab = FindTab(record.id)) {
        UpdateRowTitle(row, tab, &record);
      }
      if (row.view->sleeping() != record.sleeping) {
        row.view->SetSleeping(record.sleeping,
                              browser_->GetProfile()->GetPrefs());
        UpdateSleepingSummary();
      }
      return;
    }
  }
  for (const Row& row : rows_) {
    if (row.tab_id != record.id) {
      continue;
    }
    if (!row.view) {
      // No view yet (issue #227): it reads the record when it is made, and the
      // summary counts records.
      break;
    }
    if (tabs::TabInterface* tab = FindTab(record.id)) {
      UpdateRowTitle(row, tab, &record);
    }
    if (row.view->sleeping() != record.sleeping) {
      row.view->SetSleeping(record.sleeping,
                            browser_->GetProfile()->GetPrefs());
      UpdateSleepingSummary();
    }
    return;
  }
  // No row yet: the row reads the field when it is made; the summary counts
  // records.
  UpdateSleepingSummary();
}

void AerieSidebarView::OnTabRemoved(const aerie_tab_model::TabRecord& tab) {
  if (smart_index_.HasSmartFolders()) {
    smart_dirty_tabs_.insert(tab.id);
    ScheduleSync();
  }
  UpdateSleepingSummary();
}

void AerieSidebarView::OnFolderAdded(
    const aerie_tab_model::FolderRecord& folder) {
  smart_dirty_folders_.insert(folder.id);
  ScheduleSync();
}

void AerieSidebarView::OnFolderChanged(
    const aerie_tab_model::FolderRecord& folder) {
  // A rule or a kind may have changed (issue #140): the folder is matched
  // again, against the tabs, at the next sync.
  smart_dirty_folders_.insert(folder.id);
  // A name, a state or a count: the sync updates the folder rows.
  ScheduleSync();
}

void AerieSidebarView::OnFolderMoved(const aerie_tab_model::FolderRecord&,
                                     const aerie_tab_model::Placement&) {
  ScheduleSync();
}

void AerieSidebarView::OnFolderRemoved(
    const aerie_tab_model::FolderRecord& folder) {
  smart_dirty_folders_.insert(folder.id);
  ScheduleSync();
}

void AerieSidebarView::UpdateSleepingSummary() {
  const int count = model_ ? aerie_tab_model::CountSleepingTabs(*model_) : 0;
  if (count == 0) {
    sleeping_summary_->SetVisible(false);
    sleeping_summary_->SetText(std::u16string());
    return;
  }
  int megabytes = 0;
  if (auto* controller =
          aerie_tab_model::SleepControllerFactory::GetForProfileIfExists(
              browser_->GetProfile())) {
    megabytes = aerie_tab_model::RoundMemoryEstimateMb(
        controller->sleeping_memory_estimate_bytes());
  }
  sleeping_summary_->SetText(
      megabytes > 0
          ? l10n_util::GetStringFUTF16(
                IDS_AERIE_SIDEBAR_SLEEPING_COUNT_AND_MEMORY,
                base::NumberToString16(count),
                base::NumberToString16(megabytes))
          : l10n_util::GetStringFUTF16(IDS_AERIE_SIDEBAR_SLEEPING_COUNT,
                                       base::NumberToString16(count)));
  // A Label owns its tooltip: it computes it again on every layout, so a plain
  // View::SetTooltipText() is wiped by the next layout (issue #324).
  sleeping_summary_->SetCustomTooltipText(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_SLEEPING_TOOLTIP));
  sleeping_summary_->SetVisible(true);
}

// --- Folders (issue #181) ---

bool AerieSidebarView::IsInsideFolder(const std::string& folder_id,
                                      const std::string& id) const {
  if (!model_) {
    return false;
  }
  // A row of a smart folder is inside the smart folder, and inside whatever
  // that folder is inside (issue #140).
  if (std::optional<aerie_tab_model::SmartRowRef> ref =
          aerie_tab_model::ParseSmartRowId(id)) {
    return ref->folder_id == folder_id ||
           IsInsideFolder(folder_id, ref->folder_id);
  }
  if (model_->GetTab(id)) {
    return aerie_tab_model::FolderContainsTab(*model_, folder_id, id);
  }
  const aerie_tab_model::FolderRecord* walk = model_->GetFolder(id);
  // A folder is not inside itself.
  walk = walk && !walk->parent.empty() ? model_->GetFolder(walk->parent)
                                       : nullptr;
  for (int steps = 0; walk && steps <= aerie_tab_model::kWalkBound; ++steps) {
    if (walk->id == folder_id) {
      return true;
    }
    walk = walk->parent.empty() ? nullptr : model_->GetFolder(walk->parent);
  }
  return false;
}

std::optional<AerieSidebarView::RowPlace> AerieSidebarView::FindRow(
    const std::string& id) const {
  for (size_t i = 0; i < rows_.size(); ++i) {
    if (rows_[i].tab_id == id) {
      return RowPlace{true, i};
    }
  }
  for (size_t i = 0; i < pinned_rows_.size(); ++i) {
    if (pinned_rows_[i].tab_id == id) {
      return RowPlace{false, i};
    }
  }
  return std::nullopt;
}

AerieSidebarRowView* AerieSidebarView::RowForId(const std::string& id) const {
  const std::optional<RowPlace> place = FindRow(id);
  if (!place) {
    return nullptr;
  }
  return (place->today ? rows_ : pinned_rows_)[place->index].view;
}

AerieSidebarRowView* AerieSidebarView::EnsureRowForId(const std::string& id) {
  const std::optional<RowPlace> place = FindRow(id);
  if (!place) {
    return nullptr;
  }
  AerieSidebarRowView* row = place->today ? MaterialiseRow(place->index)
                                          : pinned_rows_[place->index].view.get();
  if (row) {
    row->ScrollViewToVisible();
  }
  return row;
}

AerieSidebarFolderRowView* AerieSidebarView::FolderRowForId(
    const std::string& id) const {
  return AerieSidebarFolderRowView::From(RowForId(id));
}

const std::vector<aerie_tab_model::TreeRow>& AerieSidebarView::tree_rows(
    aerie_tab_model::Section section) const {
  return section == aerie_tab_model::Section::kPinned ? pinned_tree_rows_
                                                      : today_tree_rows_;
}

void AerieSidebarView::FocusRowById(const std::string& id) {
  if (const std::optional<RowPlace> place = FindRow(id)) {
    const int index = static_cast<int>(place->index);
    place->today ? FocusRow(index) : FocusPinnedRow(index);
  }
}

void AerieSidebarView::ToggleFolder(const std::string& folder_id) {
  const aerie_tab_model::FolderRecord* folder =
      model_ ? model_->GetFolder(folder_id) : nullptr;
  if (folder) {
    SetFolderExpanded(folder_id, !folder->expanded);
  }
}

void AerieSidebarView::SetFolderExpanded(const std::string& folder_id,
                                         bool expanded) {
  const aerie_tab_model::FolderRecord* folder =
      model_ ? model_->GetFolder(folder_id) : nullptr;
  if (!folder || folder->expanded == expanded) {
    return;
  }
  // Keyboard focus on a row that is about to be hidden goes to the folder row.
  refocus_folder_id_.clear();
  if (!expanded) {
    for (const std::vector<Row>* rows : {&rows_, &pinned_rows_}) {
      for (const Row& row : *rows) {
        if (row.view && FocusIsIn(row.view) &&
            IsInsideFolder(folder_id, row.tab_id)) {
          refocus_folder_id_ = folder_id;
        }
      }
    }
  }
  folders_.BeginToggle(folder_id, expanded);
  // The sync runs now, with the toggle known, instead of in a task: a second
  // sync after it would end the motion.
  const bool was_pending = sync_pending_;
  sync_pending_ = true;
  aerie_tab_model::SetFolderExpanded(*model_, folder_id, expanded);
  sync_pending_ = was_pending;
  SyncAll();
  folders_.EndToggle();
  if (!refocus_folder_id_.empty()) {
    FocusRowById(refocus_folder_id_);
    refocus_folder_id_.clear();
  }
}

bool AerieSidebarView::IsTreeRow(const AerieSidebarRowView* row) const {
  for (const std::vector<Row>* rows : {&rows_, &pinned_rows_}) {
    for (const Row& entry : *rows) {
      if (entry.view == row) {
        return true;
      }
    }
  }
  return false;
}

const PrefService* AerieSidebarView::GetPrefs() const {
  return browser_->GetProfile()->GetPrefs();
}

void AerieSidebarView::OnCollapsedRowsRemoved() {
  if (!pinned_scroll_ || !pinned_list_) {
    return;
  }
  pinned_scroll_->SetVisible(!pinned_rows_.empty());
}

std::string AerieSidebarView::CreateFolderIn(
    aerie_tab_model::Section section,
    const std::string& parent_folder_id) {
  if (!model_ || !aerie_tab_model::CanCreateFolderIn(*model_, parent_folder_id)) {
    return std::string();
  }
  // A folder made inside a shut folder shows: open the parent first.
  if (!parent_folder_id.empty()) {
    aerie_tab_model::SetFolderExpanded(*model_, parent_folder_id, true);
  }
  const std::string id = aerie_tab_model::CreateFolder(
      *model_, section, parent_folder_id,
      l10n_util::GetStringUTF8(IDS_AERIE_SIDEBAR_NEW_FOLDER),
      ActiveWorkspaceId());
  if (!id.empty()) {
    RenameNewFolderSoon(id);
  }
  return id;
}

void AerieSidebarView::RenameNewFolderSoon(const std::string& folder_id) {
  // After the sync that makes the row, and after a menu that is closing has
  // given focus back.
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE,
      base::BindOnce(
          [](base::WeakPtr<AerieSidebarView> self, std::string id) {
            if (self) {
              self->StartRename(id);
            }
          },
          weak_factory_.GetWeakPtr(), folder_id));
}

bool AerieSidebarView::RequestDeleteFolder(const std::string& folder_id) {
  if (!model_ || !model_->GetFolder(folder_id)) {
    return false;
  }
  if (aerie_tab_model::FolderIsEmpty(*model_, folder_id)) {
    DeleteFolderNow(folder_id);
    return false;
  }
  int items = 0;
  for (const auto& [id, tab] : model_->tabs()) {
    items += tab.parent == folder_id && !model_->IsAwaitingRestore(id) ? 1 : 0;
  }
  for (const auto& [id, folder] : model_->folders()) {
    items += folder.parent == folder_id ? 1 : 0;
  }
  // Without a window there is nothing to show the question in: nothing is
  // asked and the flag stays clear.
  if (!GetWidget()) {
    return false;
  }
  auto closed = base::BindOnce(
      [](base::WeakPtr<AerieSidebarView> self) {
        if (self) {
          self->delete_question_open_ = false;
        }
      },
      weak_factory_.GetWeakPtr());
  auto accepted = base::BindOnce(
      [](base::WeakPtr<AerieSidebarView> self, std::string id) {
        if (self) {
          self->DeleteFolderNow(id);
        }
      },
      weak_factory_.GetWeakPtr(), folder_id);
  ui::DialogModel::Builder builder;
  builder
      .SetTitle(l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_FOLDER_DELETE_TITLE))
      .AddParagraph(ui::DialogModelLabel(l10n_util::GetStringFUTF16(
          IDS_AERIE_SIDEBAR_FOLDER_DELETE_BODY,
          l10n_util::GetPluralStringFUTF16(IDS_AERIE_SIDEBAR_FOLDER_ITEMS,
                                           items))))
      .AddOkButton(
          std::move(accepted),
          ui::DialogModel::Button::Params().SetLabel(
              l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_DELETE_FOLDER)))
      .AddCancelButton(base::DoNothing())
      .SetDialogDestroyingCallback(std::move(closed));
  views::Widget* dialog = constrained_window::ShowBrowserModal(
      builder.Build(), GetWidget()->GetNativeWindow());
  // The flag says a question is on screen, so it is set once it is.
  delete_question_open_ = dialog != nullptr;
  return delete_question_open_;
}

void AerieSidebarView::DeleteFolderNow(const std::string& folder_id) {
  if (model_) {
    aerie_tab_model::DeleteFolder(*model_, folder_id);
  }
}

void AerieSidebarView::ShowContextMenuForViewImpl(
    views::View* source,
    const gfx::Point& point,
    ui::mojom::MenuSourceType source_type) {
  if (source == clear_button_) {
    ShowClearMenu(point, source_type);
    return;
  }
  const bool pinned = source == pinned_list_ || source == pinned_scroll_;
  ShowSectionContextMenu(pinned ? aerie_tab_model::Section::kPinned
                                : aerie_tab_model::Section::kToday,
                         point, source_type);
}

void AerieSidebarView::ShowSectionContextMenu(
    aerie_tab_model::Section section,
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  if (!model_ || !GetWidget()) {
    return;
  }
  AerieSidebarContextMenu::Options options;
  options.target = AerieSidebarContextMenu::Target::kSection;
  options.section = section;
  options.new_folder.shown = true;
  context_menu_ = std::make_unique<AerieSidebarContextMenu>(
      std::move(options),
      base::BindRepeating(&AerieSidebarView::OnSectionContextCommand,
                          weak_factory_.GetWeakPtr(), section));
  RunContextMenu(screen_point, source_type);
}

void AerieSidebarView::OnSectionContextCommand(
    aerie_tab_model::Section section,
    AerieSidebarContextMenu::Command command) {
  if (command == AerieSidebarContextMenu::Command::kNewFolder) {
    CreateFolderIn(section, std::string());
  }
}

void AerieSidebarView::ShowFolderContextMenu(
    const std::string& folder_id,
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  if (!model_ || !GetWidget() || !model_->GetFolder(folder_id)) {
    return;
  }
  AerieSidebarContextMenu::Options options;
  options.target = AerieSidebarContextMenu::Target::kFolder;
  options.section = model_->GetFolder(folder_id)->section;
  options.new_folder.shown = true;
  options.new_folder.enabled =
      aerie_tab_model::CanCreateFolderIn(*model_, folder_id);
  if (!options.new_folder.enabled) {
    options.new_folder.tooltip = TooDeepTooltip();
  }
  context_menu_ = std::make_unique<AerieSidebarContextMenu>(
      std::move(options),
      base::BindRepeating(&AerieSidebarView::OnFolderContextCommand,
                          weak_factory_.GetWeakPtr(), folder_id));
  RunContextMenu(screen_point, source_type);
}

void AerieSidebarView::RunContextMenu(const gfx::Point& screen_point,
                                      ui::mojom::MenuSourceType source_type) {
  // The hold is taken before the menu runs, so that a menu that closes at once
  // has released it by the time this returns.
  menu_hold_ = HoldPeek(aerie_sidebar::PeekBusy::kMenu);
  context_menu_->set_closed_callback(base::BindRepeating(
      [](base::WeakPtr<AerieSidebarView> self) {
        if (self) {
          self->menu_hold_.Reset();
        }
      },
      weak_factory_.GetWeakPtr()));
  context_menu_->Run(GetWidget(), screen_point, source_type,
                     browser_->GetProfile()->GetPrefs());
  if (!context_menu_->IsOpen()) {
    menu_hold_.Reset();
  }
}

void AerieSidebarView::OnFolderContextCommand(
    const std::string& folder_id,
    AerieSidebarContextMenu::Command command) {
  if (!model_ || !model_->GetFolder(folder_id)) {
    return;
  }
  switch (command) {
    case AerieSidebarContextMenu::Command::kNewFolder:
      CreateFolderIn(model_->GetFolder(folder_id)->section, folder_id);
      break;
    case AerieSidebarContextMenu::Command::kRenameFolder:
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<AerieSidebarView> self, std::string id) {
                if (self) {
                  self->StartRename(id);
                }
              },
              weak_factory_.GetWeakPtr(), folder_id));
      break;
    case AerieSidebarContextMenu::Command::kEditFolder:
      // Open the sheet after this menu command returns, so that the menu has
      // closed and given up its grab: the sheet anchors on the row and takes
      // focus, and neither works while the menu still owns them.
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<AerieSidebarView> self, std::string id) {
                if (self) {
                  self->OpenFolderSheet(id);
                }
              },
              weak_factory_.GetWeakPtr(), folder_id));
      break;
    case AerieSidebarContextMenu::Command::kDeleteFolder:
      RequestDeleteFolder(folder_id);
      break;
    default:
      break;
  }
}

aerie_tab_model::PinnedTabsController* AerieSidebarView::PinnedController()
    const {
  auto* service = aerie_tab_model::TabModelServiceFactory::GetForProfile(
      browser_->GetProfile());
  return service ? service->pinned_tabs() : nullptr;
}

void AerieSidebarView::ShowRowContextMenu(
    const std::string& tab_id,
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  if (model_ && model_->GetFolder(tab_id)) {
    ShowFolderContextMenu(tab_id, screen_point, source_type);
    return;
  }
  // The batch menu: right-click on one of several selected rows (issue #265).
  if (IsInMultiSelection(tab_id)) {
    ShowSelectionContextMenu(screen_point, source_type);
    return;
  }
  tabs::TabInterface* tab = FindTab(tab_id);
  auto* controller = aerie_tab_model::SleepControllerFactory::GetForProfile(
      browser_->GetProfile());
  const aerie_tab_model::TabRecord* record =
      model_ ? model_->GetTab(RealTabId(tab_id)) : nullptr;
  if (!tab || !controller || !record || !GetWidget()) {
    return;
  }
  using Eligibility = aerie_tab_model::SleepController::Eligibility;
  const Eligibility eligibility = controller->GetEligibility(tab);
  AerieSidebarContextMenu::Options options;
  options.section = record->section;
  if (auto* pinned = PinnedController()) {
    options.away_from_pinned = pinned->IsAwayFromPinnedPage(tab);
  }
  // A row of a smart folder has no rename (issue #140): the real row has it.
  options.can_rename = !aerie_tab_model::ParseSmartRowId(tab_id);
  options.has_manual_name =
      options.can_rename && record->manual_name.has_value();
  options.sleep.enabled = eligibility.state == Eligibility::State::kCanSleep;
  if (!options.sleep.enabled) {
    options.sleep.tooltip =
        l10n_util::GetStringUTF16(eligibility.tooltip_message_id);
  }
  options.keep_loaded = record->keep_loaded;
  // A row of a smart folder offers no folder items (issue #140): the real tab's
  // own row has them.
  if (record->section != aerie_tab_model::Section::kFavorite &&
      !aerie_tab_model::ParseSmartRowId(tab_id)) {
    const aerie_tab_model::Section section = record->section;
    const bool in_folder = !record->parent.empty();
    options.new_folder.shown = true;
    // Both items make a folder where the tab is, so one test serves both.
    const bool can_make_folder =
        aerie_tab_model::CanCreateFolderIn(*model_, record->parent);
    options.new_folder.enabled = can_make_folder;
    options.move_to_new_folder.shown = true;
    options.move_to_new_folder.enabled = can_make_folder;
    if (!can_make_folder) {
      options.new_folder.tooltip = TooDeepTooltip();
      options.move_to_new_folder.tooltip = TooDeepTooltip();
    }
    options.move_out.shown = in_folder;
    options.stop_rule.shown = record->filed_by.has_value();
    for (const aerie_tab_model::FolderChoice& choice :
         aerie_tab_model::FolderChoices(*model_, section,
                                        record->workspace_id)) {
      if (choice.id == record->parent) {
        continue;
      }
      AerieSidebarContextMenu::MoveTarget target;
      target.folder_id = choice.id;
      target.label = std::u16string(choice.level > 1 ? 2 * (choice.level - 1) : 0,
                                    u' ') +
                     base::UTF8ToUTF16(choice.name);
      options.move_targets.push_back(std::move(target));
    }
  }
  // A row of a smart folder has no "Move to workspace" either: the real row
  // has it.
  if (!aerie_tab_model::ParseSmartRowId(tab_id)) {
    options.move_workspaces =
        MoveToWorkspaceItems(record->section, {record->id});
  }
  // While rows are selected, the menu of another row can extend the selection
  // to it or end it, which is also the way for a screen reader (issue #265).
  if (!selection_.empty()) {
    options.clear_selection.shown = true;
    options.select_range.shown =
        !selection_.IsSelected(tab_id) && !selection_.anchor().empty() &&
        selection_.section() == record->section &&
        !aerie_tab_model::ParseSmartRowId(tab_id);
  }
  context_menu_ = std::make_unique<AerieSidebarContextMenu>(
      std::move(options),
      base::BindRepeating(&AerieSidebarView::OnContextCommand,
                          weak_factory_.GetWeakPtr(), tab_id));
  RunContextMenu(screen_point, source_type);
}

void AerieSidebarView::OnContextCommand(
    const std::string& tab_id,
    AerieSidebarContextMenu::Command command) {
  tabs::TabInterface* tab = FindTab(tab_id);
  if (!tab) {
    return;
  }
  auto* pinned = PinnedController();
  switch (command) {
    case AerieSidebarContextMenu::Command::kSleepTab:
      if (auto* sleep = aerie_tab_model::SleepControllerFactory::GetForProfile(
              browser_->GetProfile())) {
        sleep->Sleep(tab);
      }
      break;
    case AerieSidebarContextMenu::Command::kKeepLoaded:
      // A toggle: the check item shows the state the menu opened with.
      if (model_) {
        if (const aerie_tab_model::TabRecord* record =
                model_->GetTab(RealTabId(tab_id))) {
          aerie_tab_model::SetTabKeepLoaded(*model_, record->id,
                                            !record->keep_loaded);
        }
      }
      break;
    case AerieSidebarContextMenu::Command::kBackToPinned:
      GoBackToPinnedPage(tab_id);
      break;
    case AerieSidebarContextMenu::Command::kPin:
      if (pinned) {
        pinned->Pin(tab);
      }
      break;
    case AerieSidebarContextMenu::Command::kUnpin:
      if (pinned) {
        pinned->Unpin(tab);
      }
      break;
    case AerieSidebarContextMenu::Command::kAddToFavorites:
      if (pinned && pinned->AddToFavorites(tab) ==
                        aerie_tab_model::FavoriteResult::kFull) {
        ShowToast(l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_FAVORITES_FULL));
      }
      break;
    case AerieSidebarContextMenu::Command::kRemoveFromFavorites:
      if (pinned) {
        pinned->RemoveFromFavorites(tab);
      }
      break;
    case AerieSidebarContextMenu::Command::kClose:
      CloseTab(tab_id);
      break;
    case AerieSidebarContextMenu::Command::kRename:
      // The menu is still closing and giving focus back: the field takes focus
      // after that.
      base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
          FROM_HERE,
          base::BindOnce(
              [](base::WeakPtr<AerieSidebarView> self, std::string id) {
                if (self) {
                  self->StartRename(id);
                }
              },
              weak_factory_.GetWeakPtr(), tab_id));
      break;
    case AerieSidebarContextMenu::Command::kResetName:
      ResetName(tab_id);
      break;
    case AerieSidebarContextMenu::Command::kMakeRule:
      MakeRuleFromTab(tab_id);
      break;
    case AerieSidebarContextMenu::Command::kSelectRange:
      SelectRangeTo(tab_id);
      break;
    case AerieSidebarContextMenu::Command::kClearSelection:
      ClearSelection();
      break;
    case AerieSidebarContextMenu::Command::kNewFolder: {
      const aerie_tab_model::TabRecord* record =
          model_ ? model_->GetTab(tab_id) : nullptr;
      if (record) {
        CreateFolderIn(record->section, record->parent);
      }
      break;
    }
    case AerieSidebarContextMenu::Command::kMoveToNewFolder:
      if (model_) {
        const std::string id = aerie_tab_model::MoveTabToNewFolder(
            *model_, tab_id,
            l10n_util::GetStringUTF8(IDS_AERIE_SIDEBAR_NEW_FOLDER));
        if (!id.empty()) {
          RenameNewFolderSoon(id);
        }
      }
      break;
    case AerieSidebarContextMenu::Command::kStopRuleMatching:
      // The tab is an exception of its folder from now on, and it leaves the
      // folder (the user said the rule is wrong for it).
      if (model_ && aerie_tab_model::StopRuleMatchingTab(*model_, tab_id)) {
        aerie_tab_model::UndoFiling(*model_, tab_id);
      }
      break;
    case AerieSidebarContextMenu::Command::kMoveOutOfFolder:
      if (model_) {
        aerie_tab_model::MoveTabToFolder(*model_, tab_id, std::string());
      }
      break;
    default: {
      const std::string workspace =
          context_menu_ ? context_menu_->WorkspaceIdForCommand(command)
                        : std::string();
      if (!workspace.empty()) {
        MoveTabsToWorkspace({RealTabId(tab_id)}, workspace);
        break;
      }
      const std::string folder =
          context_menu_ ? context_menu_->FolderIdForCommand(command)
                        : std::string();
      if (model_ && !folder.empty()) {
        aerie_tab_model::MoveTabToFolder(*model_, tab_id, folder);
      }
    }
  }
}

bool AerieSidebarView::StartRename(const std::string& tab_id) {
  if (const aerie_tab_model::FolderRecord* folder =
          model_ ? model_->GetFolder(tab_id) : nullptr) {
    // A folder row renames in place with the field of a tab row.
    if (AerieSidebarRowView* row = EnsureRowForId(tab_id)) {
      row->BeginRename(base::UTF8ToUTF16(folder->name),
                       browser_->GetProfile()->GetPrefs());
      return row->renaming();
    }
    return false;
  }
  tabs::TabInterface* tab = FindTab(tab_id);
  const aerie_tab_model::TabRecord* record =
      model_ ? model_->GetTab(tab_id) : nullptr;
  if (!tab || !record) {
    return false;
  }
  const PrefService* prefs = browser_->GetProfile()->GetPrefs();
  // The field opens with what the row shows: the name, or the page title.
  // A tidied or rule-renamed title is not a name of the user's: the field
  // starts from the page title then, so Enter on it changes nothing.
  const ShownTitle& shown_title = ShownTitleFor(tab, record);
  const std::u16string initial =
      shown_title.source == aerie_tab_model::TitleSource::kManual
          ? shown_title.text
          : tab->GetTitle();
  if (AerieSidebarRowView* row = EnsureRowForId(tab_id)) {
    row->BeginRename(initial, prefs);
    return row->renaming();
  }
  for (const Tile& tile : tiles_) {
    if (tile.tab_id != tab_id) {
      continue;
    }
    // A tile has no title: the field is in a popover beside it.
    if (rename_popover_) {
      return true;
    }
    rename_popover_tab_id_ = tab_id;
    rename_popover_ = AerieSidebarRenamePopover::Show(
                          tile.view, initial, prefs,
                          base::BindOnce(&AerieSidebarView::OnTilePopoverDone,
                                         weak_factory_.GetWeakPtr(), tab_id))
                          ->GetWeakPtr();
    SetHold(popover_hold_, aerie_sidebar::PeekBusy::kPopover, true);
    return true;
  }
  return false;
}

void AerieSidebarView::OnTilePopoverDone(const std::string& tab_id,
                                         std::optional<std::u16string> text,
                                         bool refocus_anchor) {
  rename_popover_.reset();
  rename_popover_tab_id_.clear();
  popover_hold_.Reset();
  if (text) {
    CommitRename(tab_id, *text);
  }
  if (refocus_anchor) {
    for (const Tile& tile : tiles_) {
      if (tile.tab_id == tab_id) {
        tile.view->RequestFocus();
      }
    }
  }
}

void AerieSidebarView::CommitRename(const std::string& tab_id,
                                    const std::u16string& text) {
  if (model_ && model_->GetFolder(tab_id)) {
    // An empty name keeps the old one.
    aerie_tab_model::RenameFolder(*model_, tab_id, base::UTF16ToUTF8(text));
    return;
  }
  tabs::TabInterface* tab = FindTab(tab_id);
  if (!tab || !model_) {
    return;
  }
  // Only the Tab Model changes: the page, its history and the window title keep
  // the real title.
  aerie_tab_model::ApplyManualName(*model_, tab_id, base::UTF16ToUTF8(text),
                                   base::UTF16ToUTF8(tab->GetTitle()));
}

void AerieSidebarView::ResetName(const std::string& tab_id) {
  CommitRename(tab_id, std::u16string());
}

ui::Layer* AerieSidebarView::toast_layer() const {
  return toast_card_->layer();
}

bool AerieSidebarView::toast_visible() const {
  return toast_card_->GetVisible();
}

void AerieSidebarView::ShowToast(const std::u16string& text,
                                 bool has_actions,
                                 const std::u16string& announcement) {
  toast_motion_.Abort();
  toast_timer_.Stop();
  // Any toast replaces the one before it, and with it the chance to undo a
  // Clear (ClearToday sets the list again after its own toast).
  clear_undo_tabs_.clear();
  toast_->SetText(text);
  toast_actions_->SetVisible(has_actions);
  toast_card_->SetVisible(true);
  // A polite announcement: the label has the status role, and its text change
  // is what a screen reader reads.
  if (announcement.empty()) {
    toast_->NotifyAccessibilityEventDeprecated(ax::mojom::Event::kAlert, true);
  } else {
    toast_->GetViewAccessibility().AnnounceText(announcement);
    last_toast_announcement_ = announcement;
  }
  const PrefService* prefs = browser_->GetProfile()->GetPrefs();
  const aerie_sidebar::ToastMotion motion = aerie_sidebar::ToastShowMotion(
      aerie::motion::ShouldReduceMotion(prefs), has_actions);
  toast_motion_ = aerie_sidebar::StartCardFadeIn(toast_card_, motion, prefs);
  toast_timer_.Start(FROM_HERE, base::Milliseconds(motion.hold_ms),
                     base::BindOnce(&AerieSidebarView::HideToast,
                                    base::Unretained(this)));
}

void AerieSidebarView::HideToast() {
  toast_motion_.Abort();
  toast_timer_.Stop();
  if (!toast_card_->GetVisible() || !toast_card_->layer()) {
    return;
  }
  const PrefService* prefs = browser_->GetProfile()->GetPrefs();
  const aerie_sidebar::ToastMotion motion = aerie_sidebar::ToastHideMotion(
      aerie::motion::ShouldReduceMotion(prefs), toast_actions_->GetVisible());
  toast_motion_ = aerie_sidebar::StartCardFadeOut(toast_card_, motion, prefs);
  // The card goes when the fade has ended.
  toast_timer_.Start(
      FROM_HERE, base::Milliseconds(motion.duration_ms),
      base::BindOnce(&AerieSidebarView::FinishToastHide,
                     base::Unretained(this)));
}

void AerieSidebarView::FinishToastHide() {
  toast_motion_.Abort();
  aerie_sidebar::EndCardFade(toast_card_);
  toast_actions_->SetVisible(false);
  toast_->SetText(std::u16string());
  clear_undo_tabs_.clear();
  last_filed_ = aerie_tab_model::AutoFileController::Filed();
}

void AerieSidebarView::OnAutoFileControllerDestroyed() {
  // The service shuts down (and drops the controller) before this window is
  // gone in some orders, such as a profile that is deleted: let go of it.
  auto_file_ = nullptr;
}

void AerieSidebarView::OnTabFiled(
    const aerie_tab_model::AutoFileController::Filed& filed) {
  // Only the window that holds the tab shows the notice and the pulse.
  if (!FindTab(filed.tab_id) || !model_) {
    return;
  }
  const aerie_tab_model::FolderRecord* folder =
      model_->GetFolder(filed.folder_id);
  if (!folder) {
    return;
  }
  const PrefService* prefs = browser_->GetProfile()->GetPrefs();
  if (AerieSidebarFolderRowView* row = FolderRowForId(filed.folder_id)) {
    row->PlayFilingPulse(prefs);
  }
  last_filed_ = filed;
  toast_dont_file_->SetVisible(true);
  ShowToast(l10n_util::GetStringFUTF16(IDS_AERIE_SIDEBAR_FILED_INTO,
                                       base::UTF8ToUTF16(folder->name)),
            /*has_actions=*/true);
}

std::vector<std::string> AerieSidebarView::cleared_ids_for_testing() const {
  std::vector<std::string> ids;
  for (const ClearedTab& tab : clear_undo_tabs_) {
    ids.push_back(tab.id);
  }
  return ids;
}

void AerieSidebarView::OnClearPressed(const ui::Event& event) {
  // Alt closes the tabs and keeps nothing.
  ClearToday(/*close_only=*/event.IsAltDown());
}

void AerieSidebarView::ShowClearMenuForTesting(const gfx::Point& screen_point) {
  ShowClearMenu(screen_point, ui::mojom::MenuSourceType::kKeyboard);
}

void AerieSidebarView::ShowClearMenu(const gfx::Point& screen_point,
                                     ui::mojom::MenuSourceType source_type) {
  if (!model_ || !GetWidget()) {
    return;
  }
  AerieSidebarContextMenu::Options options;
  options.target = AerieSidebarContextMenu::Target::kClear;
  options.section = aerie_tab_model::Section::kToday;
  options.clear_can_archive = archive_ && archive_->CanArchive();
  context_menu_ = std::make_unique<AerieSidebarContextMenu>(
      std::move(options),
      base::BindRepeating(&AerieSidebarView::OnClearMenuCommand,
                          weak_factory_.GetWeakPtr()));
  RunContextMenu(screen_point, source_type);
}

void AerieSidebarView::OnClearMenuCommand(
    AerieSidebarContextMenu::Command command) {
  if (command == AerieSidebarContextMenu::Command::kClearArchive) {
    ClearToday(/*close_only=*/false);
  } else if (command == AerieSidebarContextMenu::Command::kClearClose) {
    ClearToday(/*close_only=*/true);
  }
}

void AerieSidebarView::ClearToday(bool close_only) {
  if (!model_ || !archive_) {
    return;
  }
  // The unpinned Today tabs of this window, top to bottom, folders open or
  // shut. Pinned and Favorites are other sections and are never listed.
  auto listed = [this](const std::string& id) { return FindTab(id) != nullptr; };
  std::vector<ClearedTab> tabs;
  for (const aerie_tab_model::TreeRow& row : aerie_tab_model::BuildAllRows(
           *model_, aerie_tab_model::Section::kToday, listed,
           ActiveWorkspaceId())) {
    if (row.is_folder || row.smart_member) {
      continue;
    }
    const aerie_tab_model::TabRecord* record = model_->GetTab(row.id);
    if (record && !record->archived_at) {
      tabs.push_back({row.id, record->parent, record->position});
    }
  }
  if (tabs.empty()) {
    return;
  }
  // A private window keeps no Archive (issue #183): there Clear closes.
  const bool archive_them = !close_only && archive_->CanArchive();
  if (archive_them) {
    // Only the tabs that the Archive takes: the others stay open as they are.
    std::erase_if(tabs, [this](const ClearedTab& tab) {
      return !archive_->CanArchiveTab(FindTab(tab.id));
    });
    if (tabs.empty()) {
      return;
    }
  }
  ResetSelection();
  // A window with nothing left after Clear would close: keep it with a new tab.
  if (browser_->GetTabStripModel()->count() <=
      static_cast<int>(tabs.size())) {
    browser_->OpenGURL(GURL(chrome::kChromeUINewTabURL),
                       WindowOpenDisposition::kNewForegroundTab);
  }
  if (!archive_them) {
    for (const ClearedTab& tab : tabs) {
      CloseTab(tab.id);
    }
    return;
  }
  std::vector<ClearedTab> archived;
  for (const ClearedTab& tab : tabs) {
    if (archive_->ArchiveTab(FindTab(tab.id),
                             aerie_tab_model::kArchiveReasonCleared)) {
      archived.push_back(tab);
    }
  }
  if (archived.empty()) {
    return;
  }
  const int count = static_cast<int>(archived.size());
  toast_dont_file_->SetVisible(false);
  last_filed_ = aerie_tab_model::AutoFileController::Filed();
  // The label says the count; a screen reader also hears that Undo is there.
  ShowToast(l10n_util::GetPluralStringFUTF16(IDS_AERIE_SIDEBAR_CLEARED_TOAST,
                                             count),
            /*has_actions=*/true,
            l10n_util::GetPluralStringFUTF16(
                IDS_AERIE_SIDEBAR_CLEARED_TOAST_READ, count));
  // After the toast: showing it dropped the list of any earlier Clear.
  clear_undo_tabs_ = std::move(archived);
}

void AerieSidebarView::OnToastUndo() {
  if (!clear_undo_tabs_.empty()) {
    UndoClear();
  } else {
    UndoFiling();
  }
}

void AerieSidebarView::UndoClear() {
  std::vector<ClearedTab> tabs = std::move(clear_undo_tabs_);
  HideToast();
  if (!model_ || !archive_) {
    return;
  }
  for (const ClearedTab& tab : tabs) {
    // Only what Clear archived and is still archived: a tab the user already
    // restored from the Archive panel is not opened a second time.
    const aerie_tab_model::TabRecord* record = model_->GetTab(tab.id);
    if (!record || !record->archived_at || !record->archive ||
        record->archive->reason != aerie_tab_model::kArchiveReasonCleared) {
      continue;
    }
    if (!archive_->RestoreRecord(tab.id)) {
      continue;
    }
    // Restore puts a tab at the top of its folder; put it back where it was.
    record = model_->GetTab(tab.id);
    if (record && record->parent == tab.parent) {
      model_->MoveTab(tab.id, aerie_tab_model::Section::kToday, tab.parent,
                      tab.position);
    }
  }
}

void AerieSidebarView::UndoFiling() {
  if (model_ && !last_filed_.tab_id.empty()) {
    aerie_tab_model::UndoFiling(*model_, last_filed_.tab_id);
  }
  HideToast();
}

void AerieSidebarView::DontFileThisSite() {
  if (model_ && !last_filed_.folder_id.empty() && !last_filed_.host.empty()) {
    aerie_tab_model::AddExcludedHost(*model_, last_filed_.folder_id,
                                     last_filed_.host);
  }
  HideToast();
}

void AerieSidebarView::OpenFolderSheet(const std::string& folder_id) {
  if (!model_ || !GetWidget() || !model_->GetFolder(folder_id)) {
    return;
  }
  if (folder_sheet_) {
    const bool same = folder_sheet_->folder_id() == folder_id;
    folder_sheet_->Dismiss(/*refocus=*/false);
    if (same) {
      return;
    }
  }
  AerieSidebarRowView* row = EnsureRowForId(folder_id);
  if (!row) {
    return;
  }
  AerieSidebarFolderSheet::Params params;
  params.anchor = row;
  params.model = model_;
  params.prefs = browser_->GetProfile()->GetPrefs();
  params.folder_id = folder_id;
  params.palette = palette_;
  params.sidebar_on_right = OuterEdgeSign() > 0;
  params.tabs_moved_out = base::BindRepeating(
      [](base::WeakPtr<AerieSidebarView> self, const std::string& id,
         int moved) {
        if (self) {
          self->OnTabsMovedOutOfFolder(id, moved);
        }
      },
      weak_factory_.GetWeakPtr());
  params.closed = base::BindOnce(
      [](base::WeakPtr<AerieSidebarView> self, std::string id, bool refocus) {
        if (!self) {
          return;
        }
        // The window is closing: the sheet is gone as far as the sidebar goes,
        // whenever the window object itself is destroyed.
        self->folder_sheet_.reset();
        self->folder_sheet_hold_.Reset();
        if (refocus) {
          self->FocusRowById(id);
        }
      },
      weak_factory_.GetWeakPtr(), folder_id);
  if (AerieSidebarFolderSheet* sheet =
          AerieSidebarFolderSheet::Show(std::move(params))) {
    folder_sheet_ = sheet->GetWeakPtr();
    SetHold(folder_sheet_hold_, aerie_sidebar::PeekBusy::kFolderSheet, true);
  }
}

void AerieSidebarView::GoBackToPinnedPage(const std::string& tab_id) {
  if (tabs::TabInterface* tab = FindTab(tab_id)) {
    if (auto* pinned = PinnedController()) {
      pinned->GoBackToPinnedPage(tab);
    }
  }
}

AerieSidebarRowView* AerieSidebarView::pinned_row_at(size_t index) const {
  return pinned_rows_[index].view;
}

std::string AerieSidebarView::pinned_tab_id_at(size_t index) const {
  return pinned_rows_[index].tab_id;
}

AerieSidebarRowView* AerieSidebarView::pinned_tab_stop_row() const {
  for (const Row& row : pinned_rows_) {
    if (row.view->is_tab_stop()) {
      return row.view;
    }
  }
  return nullptr;
}

AerieSidebarTileView* AerieSidebarView::tile_at(size_t index) const {
  return tiles_[index].view;
}

std::string AerieSidebarView::favorite_tab_id_at(size_t index) const {
  return tiles_[index].tab_id;
}

AerieSidebarTileView* AerieSidebarView::tile_stop() const {
  for (const Tile& tile : tiles_) {
    if (tile.view->is_tab_stop()) {
      return tile.view;
    }
  }
  return nullptr;
}

int AerieSidebarView::IndexOfPinnedRow(const std::string& tab_id) const {
  for (size_t i = 0; i < pinned_rows_.size(); ++i) {
    if (pinned_rows_[i].tab_id == tab_id) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

int AerieSidebarView::IndexOfTile(const std::string& tab_id) const {
  for (size_t i = 0; i < tiles_.size(); ++i) {
    if (tiles_[i].tab_id == tab_id) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

void AerieSidebarView::OnPinnedRowFocused() {
  pinned_refocus_after_close_id_.clear();
  UpdatePinnedTabStop();
}

void AerieSidebarView::UpdatePinnedTabStop() {
  AerieSidebarRowView* stop = nullptr;
  for (const Row& row : pinned_rows_) {
    if (row.view->HasFocus()) {
      stop = row.view;
      break;
    }
  }
  if (!stop) {
    for (const Row& row : pinned_rows_) {
      if (row.view->selected()) {
        stop = row.view;
        break;
      }
    }
  }
  if (!stop && !pinned_rows_.empty()) {
    stop = pinned_rows_.front().view;
  }
  for (const Row& row : pinned_rows_) {
    row.view->SetTabStop(row.view == stop);
  }
}

void AerieSidebarView::FocusPinnedRow(int index) {
  if (index < 0 || index >= static_cast<int>(pinned_rows_.size())) {
    return;
  }
  AerieSidebarRowView* target = pinned_rows_[index].view;
  for (const Row& row : pinned_rows_) {
    row.view->SetTabStop(row.view == target);
  }
  target->RequestFocus();
  target->ScrollViewToVisible();
}

void AerieSidebarView::FocusPinnedTabStop() {
  if (pinned_rows_.empty()) {
    return;
  }
  UpdatePinnedTabStop();
  for (size_t i = 0; i < pinned_rows_.size(); ++i) {
    if (pinned_rows_[i].view->is_tab_stop()) {
      FocusPinnedRow(static_cast<int>(i));
      return;
    }
  }
}

void AerieSidebarView::OnTileKey(const std::string& tab_id,
                                 aerie_sidebar::GridKey key) {
  const int focused = IndexOfTile(tab_id);
  if (focused < 0) {
    return;
  }
  const aerie_sidebar::ListKeyResult result = aerie_sidebar::HandleGridKey(
      static_cast<int>(tiles_.size()), favorites_grid_->columns(), focused,
      key);
  if (result.close_focused) {
    if (IsInMultiSelection(tab_id)) {
      RequestCloseSelection();
      return;
    }
    CloseTab(tab_id);
    return;
  }
  FocusTile(result.focus_index);
}

void AerieSidebarView::OnTileFocused() {
  UpdateTileTabStop();
}

void AerieSidebarView::UpdateTileTabStop() {
  AerieSidebarTileView* stop = nullptr;
  for (const Tile& tile : tiles_) {
    if (tile.view->HasFocus()) {
      stop = tile.view;
      break;
    }
  }
  if (!stop) {
    for (const Tile& tile : tiles_) {
      if (tile.view->selected()) {
        stop = tile.view;
        break;
      }
    }
  }
  if (!stop && !tiles_.empty()) {
    stop = tiles_.front().view;
  }
  for (const Tile& tile : tiles_) {
    tile.view->SetTabStop(tile.view == stop);
  }
}

void AerieSidebarView::FocusTile(int index) {
  if (index < 0 || index >= static_cast<int>(tiles_.size())) {
    return;
  }
  AerieSidebarTileView* target = tiles_[index].view;
  for (const Tile& tile : tiles_) {
    tile.view->SetTabStop(tile.view == target);
  }
  target->RequestFocus();
}

void AerieSidebarView::FocusTileStop() {
  if (tiles_.empty()) {
    return;
  }
  UpdateTileTabStop();
  for (size_t i = 0; i < tiles_.size(); ++i) {
    if (tiles_[i].view->is_tab_stop()) {
      FocusTile(static_cast<int>(i));
      return;
    }
  }
}

// ---- Selecting several rows (issue #265) -----------------------------------

aerie_tab_model::Section AerieSidebarView::SectionOfId(
    const std::string& id) const {
  for (const Tile& tile : tiles_) {
    if (tile.tab_id == id) {
      return aerie_tab_model::Section::kFavorite;
    }
  }
  for (const Row& row : pinned_rows_) {
    if (row.tab_id == id) {
      return aerie_tab_model::Section::kPinned;
    }
  }
  return aerie_tab_model::Section::kToday;
}

void AerieSidebarView::ApplySelection() {
  // The rows the user can see, in the order of the sidebar. A folder row and a
  // row of a smart folder (which stands for a tab that has a row of its own)
  // are not selectable.
  std::vector<aerie_sidebar::SelectionRow> rows;
  for (const Tile& tile : tiles_) {
    rows.push_back({tile.tab_id, aerie_tab_model::Section::kFavorite, true});
  }
  auto add = [&](const std::vector<Row>& list, aerie_tab_model::Section s) {
    for (const Row& row : list) {
      rows.push_back({row.tab_id, s,
                      !row.is_folder &&
                          !aerie_tab_model::ParseSmartRowId(row.tab_id)});
    }
  };
  add(pinned_rows_, aerie_tab_model::Section::kPinned);
  add(rows_, aerie_tab_model::Section::kToday);
  selection_.SetRows(std::move(rows));
  for (const Tile& tile : tiles_) {
    tile.view->SetMultiSelected(selection_.IsSelected(tile.tab_id));
  }
  for (const std::vector<Row>* list : {&pinned_rows_, &rows_}) {
    for (const Row& row : *list) {
      if (row.view) {
        row.view->SetMultiSelected(selection_.IsSelected(row.tab_id));
      }
    }
  }
  if (selection_.size() < 2) {
    DisarmCloseSelection();
  }
}

void AerieSidebarView::AnnounceSelection() {
  last_announcement_ = l10n_util::GetPluralStringFUTF16(
      IDS_AERIE_SIDEBAR_SELECTED_COUNT, static_cast<int>(selection_.size()));
  GetViewAccessibility().AnnouncePolitely(last_announcement_);
}

void AerieSidebarView::FocusSelectableById(const std::string& id) {
  const int tile = IndexOfTile(id);
  if (tile >= 0) {
    FocusTile(tile);
    return;
  }
  FocusRowById(id);
}

void AerieSidebarView::ClearSelection() {
  if (selection_.empty()) {
    return;
  }
  ResetSelection();
  AnnounceSelection();
}

void AerieSidebarView::ResetSelection() {
  selection_.Clear();
  DisarmCloseSelection();
  ApplySelection();
}

bool AerieSidebarView::IsInMultiSelection(const std::string& id) const {
  return selection_.size() >= 2 && selection_.IsSelected(id);
}

void AerieSidebarView::ActivateTab(const std::string& id) {
  // A plain click or Enter on a row ends the selection and opens the tab.
  if (!selection_.empty()) {
    ResetSelection();
  }
  SelectTab(id);
}

void AerieSidebarView::SelectRangeTo(const std::string& id) {
  OnModifiedClick(id, /*range=*/true);
}

void AerieSidebarView::OnModifiedClick(const std::string& id, bool range) {
  DisarmCloseSelection();
  if (range) {
    // With nothing selected the range starts at the open tab, as in the tab
    // strip, when that tab is in the same section.
    if (selection_.empty()) {
      const std::string active = ActiveRecordId();
      if (!active.empty() && active != id &&
          SectionOfId(active) == SectionOfId(id)) {
        selection_.Toggle(active);
      }
    }
    selection_.SelectRange(id);
  } else {
    selection_.Toggle(id);
  }
  ApplySelection();
  FocusSelectableById(id);
  AnnounceSelection();
}

bool AerieSidebarView::OnSelectionKey(const std::string& id,
                                      AerieSidebarSelectionKey key) {
  switch (key) {
    case AerieSidebarSelectionKey::kClear:
      if (selection_.empty()) {
        return false;
      }
      ClearSelection();
      return true;
    case AerieSidebarSelectionKey::kSelectAll:
      DisarmCloseSelection();
      selection_.SelectAll(SectionOfId(id));
      ApplySelection();
      AnnounceSelection();
      return true;
    case AerieSidebarSelectionKey::kExtendBack:
    case AerieSidebarSelectionKey::kExtendForward: {
      DisarmCloseSelection();
      const std::string next = selection_.Extend(
          id, key == AerieSidebarSelectionKey::kExtendBack ? -1 : 1);
      ApplySelection();
      if (!next.empty()) {
        FocusSelectableById(next);
        AnnounceSelection();
      }
      return true;
    }
  }
  return false;
}

void AerieSidebarView::DisarmCloseSelection() {
  close_selection_armed_ = false;
  close_selection_timer_.Stop();
}

void AerieSidebarView::RequestCloseSelection() {
  if (!close_selection_armed_) {
    // The first Delete only asks. Any change of the selection, or a few
    // seconds, takes the question back.
    close_selection_armed_ = true;
    close_selection_timer_.Start(
        FROM_HERE, kCloseSelectionConfirmWindow,
        base::BindOnce(&AerieSidebarView::DisarmCloseSelection,
                       base::Unretained(this)));
    const std::u16string question = l10n_util::GetPluralStringFUTF16(
        IDS_AERIE_SIDEBAR_CONFIRM_CLOSE_SELECTION,
        static_cast<int>(selection_.size()));
    ShowToast(question);
    last_announcement_ = question;
    GetViewAccessibility().AnnouncePolitely(question);
    return;
  }
  DisarmCloseSelection();
  CloseSelectionNow(selection_.Selected());
}

void AerieSidebarView::CloseSelectionNow(const std::vector<std::string>& ids) {
  // Each tab closes as it would alone: a Pinned or Favorite tab follows the
  // pinned-close setting.
  selection_.Clear();
  DisarmCloseSelection();
  for (const std::string& id : ids) {
    CloseTab(id);
  }
  ApplySelection();
}

void AerieSidebarView::ShowSelectionContextMenu(
    const gfx::Point& screen_point,
    ui::mojom::MenuSourceType source_type) {
  const std::vector<std::string> ids = selection_.Selected();
  batch_menu_ids_ = ids;
  const std::optional<aerie_tab_model::Section> section = selection_.section();
  auto* sleep = aerie_tab_model::SleepControllerFactory::GetForProfile(
      browser_->GetProfile());
  if (ids.size() < 2 || !section || !model_ || !sleep || !GetWidget()) {
    return;
  }
  AerieSidebarContextMenu::Options options;
  options.target = AerieSidebarContextMenu::Target::kSelection;
  options.section = *section;
  options.selection_count = static_cast<int>(ids.size());
  // Sleep is on when at least one of the tabs can sleep; the others stay awake.
  using Eligibility = aerie_tab_model::SleepController::Eligibility;
  for (const std::string& id : ids) {
    if (tabs::TabInterface* tab = FindTab(id)) {
      if (sleep->GetEligibility(tab).state == Eligibility::State::kCanSleep) {
        options.sleep.enabled = true;
      }
    }
  }
  if (!options.sleep.enabled) {
    options.sleep.tooltip =
        l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_SLEEP_TAB_UNAVAILABLE);
  }
  if (*section != aerie_tab_model::Section::kFavorite) {
    const aerie_tab_model::TabRecord* first = model_->GetTab(ids.front());
    const bool can_make_folder = aerie_tab_model::CanCreateFolderIn(
        *model_, first ? first->parent : std::string());
    options.move_to_new_folder.shown = true;
    options.move_to_new_folder.enabled = can_make_folder;
    if (!can_make_folder) {
      options.move_to_new_folder.tooltip = TooDeepTooltip();
    }
    for (const aerie_tab_model::FolderChoice& choice :
         aerie_tab_model::FolderChoices(*model_, *section,
                                        ActiveWorkspaceId())) {
      AerieSidebarContextMenu::MoveTarget target;
      target.folder_id = choice.id;
      target.label = std::u16string(choice.level > 1 ? 2 * (choice.level - 1) : 0,
                                    u' ') +
                     base::UTF8ToUTF16(choice.name);
      options.move_targets.push_back(std::move(target));
    }
  }
  options.move_workspaces = MoveToWorkspaceItems(*section, ids);
  context_menu_ = std::make_unique<AerieSidebarContextMenu>(
      std::move(options),
      base::BindRepeating(&AerieSidebarView::OnSelectionCommand,
                          weak_factory_.GetWeakPtr()));
  RunContextMenu(screen_point, source_type);
}

void AerieSidebarView::OnSelectionCommand(
    AerieSidebarContextMenu::Command command) {
  using Command = AerieSidebarContextMenu::Command;
  if (!model_) {
    return;
  }
  // The tabs the menu was built for, as far as they are still there: a tab
  // that closed while the menu was open is skipped, and nothing is left to do
  // when all of them went.
  std::vector<std::string> ids;
  for (const std::string& id : batch_menu_ids_) {
    if (FindTab(id)) {
      ids.push_back(id);
    }
  }
  if (command == Command::kClearSelection) {
    ClearSelection();
    return;
  }
  if (ids.empty()) {
    return;
  }
  auto* pinned = PinnedController();
  switch (command) {
    case Command::kClose:
      CloseSelectionNow(ids);
      return;
    case Command::kArchive:
      for (const std::string& id : ids) {
        if (archive_) {
          archive_->ArchiveTab(FindTab(id));
        }
      }
      ResetSelection();
      return;
    case Command::kSleepTab:
      if (auto* sleep = aerie_tab_model::SleepControllerFactory::GetForProfile(
              browser_->GetProfile())) {
        using Eligibility = aerie_tab_model::SleepController::Eligibility;
        for (const std::string& id : ids) {
          tabs::TabInterface* tab = FindTab(id);
          if (tab && sleep->GetEligibility(tab).state ==
                         Eligibility::State::kCanSleep) {
            sleep->Sleep(tab);
          }
        }
      }
      return;
    case Command::kPin:
    case Command::kUnpin:
    case Command::kAddToFavorites:
    case Command::kRemoveFromFavorites: {
      if (!pinned) {
        return;
      }
      int refused = 0;
      for (const std::string& id : ids) {
        tabs::TabInterface* tab = FindTab(id);
        if (!tab) {
          continue;
        }
        if (command == Command::kPin) {
          pinned->Pin(tab);
        } else if (command == Command::kUnpin) {
          pinned->Unpin(tab);
        } else if (command == Command::kAddToFavorites) {
          if (pinned->AddToFavorites(tab) ==
              aerie_tab_model::FavoriteResult::kFull) {
            ++refused;
          }
        } else {
          pinned->RemoveFromFavorites(tab);
        }
      }
      if (refused > 0) {
        ShowToast(l10n_util::GetPluralStringFUTF16(
            IDS_AERIE_SIDEBAR_FAVORITES_PARTLY_FULL, refused));
      }
      return;
    }
    case Command::kMoveToNewFolder: {
      // The folder is made where the first tab is; the others follow it in.
      const std::string folder = aerie_tab_model::MoveTabToNewFolder(
          *model_, ids.front(),
          l10n_util::GetStringUTF8(IDS_AERIE_SIDEBAR_NEW_FOLDER));
      if (folder.empty()) {
        return;
      }
      for (size_t i = 1; i < ids.size(); ++i) {
        aerie_tab_model::MoveTabToFolder(*model_, ids[i], folder);
      }
      RenameNewFolderSoon(folder);
      return;
    }
    default: {
      const std::string workspace =
          context_menu_ ? context_menu_->WorkspaceIdForCommand(command)
                        : std::string();
      if (!workspace.empty()) {
        // The rows leave the list: the selection goes with them.
        ResetSelection();
        MoveTabsToWorkspace(ids, workspace);
        return;
      }
      const std::string folder =
          context_menu_ ? context_menu_->FolderIdForCommand(command)
                        : std::string();
      if (folder.empty()) {
        return;
      }
      for (const std::string& id : ids) {
        aerie_tab_model::MoveTabToFolder(*model_, id, folder);
      }
    }
  }
}

void AerieSidebarView::SelectTab(const std::string& tab_id) {
  if (tabs::TabInterface* tab = FindTab(tab_id)) {
    TabStripModel* model = browser_->GetTabStripModel();
    model->ActivateTabAt(model->GetIndexOfTab(tab));
  }
}

void AerieSidebarView::CloseTab(const std::string& tab_id) {
  tabs::TabInterface* tab = FindTab(tab_id);
  if (!tab) {
    return;
  }
  // A Pinned or Favorite tab closes as the pinned-close setting says (issue
  // #180): the controller decides, and returns false for any other tab.
  if (auto* pinned = PinnedController()) {
    if (pinned->HandleClose(tab)) {
      return;
    }
  }
  tab->Close();
}

void AerieSidebarView::ScheduleSync() {
  if (sync_pending_) {
    return;
  }
  sync_pending_ = true;
  base::SingleThreadTaskRunner::GetCurrentDefault()->PostTask(
      FROM_HERE, base::BindOnce(
                     [](base::WeakPtr<AerieSidebarView> self) {
                       if (self) {
                         self->sync_pending_ = false;
                         self->SyncAll();
                       }
                     },
                     weak_factory_.GetWeakPtr()));
}

void AerieSidebarView::OnRowInserted(int index, const std::string& tab_id) {
  ScheduleSync();
}

void AerieSidebarView::OnRowRemoved(int index, const std::string& tab_id) {
  ScheduleSync();
}

void AerieSidebarView::OnRowsReset() {
  ScheduleSync();
}

void AerieSidebarView::OnTabStripModelChanged(
    TabStripModel* tab_strip_model,
    const TabStripModelChange& change,
    const TabStripSelectionChange& selection) {
  // A tab that comes or goes shows up when the Tab Model says so; a new
  // selection only changes which row is marked.
  if (change.type() != TabStripModelChange::kSelectionOnly) {
    ScheduleSync();
  }
  if (selection.active_tab_changed()) {
    UpdateRows();
    UpdateTabStop();
  }
}

void AerieSidebarView::OnTabChangedAt(tabs::TabInterface* tab,
                                      TabChangeType change_type) {
  UpdateSmartTab(tab);
  UpdateRows();
}

// Workspaces (issue #349) -----------------------------------------------------

aerie_sidebar::WorkspaceSwitcherModel AerieSidebarView::SwitcherModel(
    const std::string& active_id) const {
  std::vector<std::string> ids;
  if (model_) {
    for (const aerie_tab_model::Workspace& workspace : model_->workspaces()) {
      ids.push_back(workspace.id);
    }
  }
  return aerie_sidebar::WorkspaceSwitcherModel(std::move(ids), active_id);
}

void AerieSidebarView::ShowWorkspaceInLists(const std::string& workspace_id) {
  shown_workspace_id_ = workspace_id;
  for (aerie_sidebar::TodayList* list :
       {today_list_.get(), favorites_list_.get(), pinned_list_model_.get()}) {
    list->SetWorkspace(workspace_id);
  }
}

std::string AerieSidebarView::ActiveWorkspaceId() const {
  if (!model_) {
    return std::string();
  }
  return model_->active_workspace_id(browser_->GetSessionID().id());
}

aerie_tab_model::TabModelService* AerieSidebarView::WorkspaceService() const {
  return aerie_tab_model::TabModelService::ForWorkspaceWindow(browser_);
}

bool AerieSidebarView::IsTabInActiveWorkspace(tabs::TabInterface* tab) const {
  aerie_tab_model::TabModelService* service = WorkspaceService();
  return !service || !model_ ||
         service->WorkspaceOfTab(tab) == ActiveWorkspaceId();
}

bool AerieSidebarView::OnTabCycleKey(const ui::Accelerator& accelerator) {
  if (!WorkspaceService() || !model_) {
    return false;
  }
  TabStripModel* strip = browser_->GetTabStripModel();
  std::vector<int> shown;
  for (int i = 0; i < strip->count(); ++i) {
    if (IsTabInActiveWorkspace(strip->GetTabAtIndex(i))) {
      shown.push_back(i);
    }
  }
  if (static_cast<int>(shown.size()) == strip->count()) {
    // Nothing of another Workspace to step over: Chromium's own command, with
    // its settings (the most-recently-used order among them).
    return false;
  }
  if (shown.empty()) {
    return true;
  }
  const bool forward = accelerator.key_code() == ui::VKEY_NEXT ||
                       (accelerator.key_code() == ui::VKEY_TAB &&
                        !accelerator.IsShiftDown());
  // Along the strip order and round at the ends, as Chromium's command goes,
  // over the shown Workspace's tabs only.
  const int active = strip->active_index();
  auto after = std::ranges::upper_bound(shown, active);
  int target;
  if (forward) {
    target = after == shown.end() ? shown.front() : *after;
  } else {
    auto before = std::ranges::lower_bound(shown, active);
    target = before == shown.begin() ? shown.back() : *std::prev(before);
  }
  if (target != active) {
    strip->ActivateTabAt(
        target, TabStripUserGestureDetails(
                    TabStripUserGestureDetails::GestureType::kKeyboard));
  }
  return true;
}

void AerieSidebarView::SwitchToWorkspace(const std::string& id) {
  if (aerie_tab_model::TabModelService* service = WorkspaceService()) {
    service->SwitchWorkspace(browser_, id);
  }
}

std::optional<AerieWorkspaceBadge::Data> AerieSidebarView::WorkspaceBadgeFor(
    const std::string& workspace_id) const {
  if (!model_ || !WorkspaceService() || model_->workspaces().size() < 2) {
    return std::nullopt;
  }
  const aerie_tab_model::Workspace* workspace =
      model_->GetWorkspace(workspace_id);
  if (!workspace) {
    return std::nullopt;
  }
  const ui::NativeTheme& native_theme =
      GetWidget() ? *GetNativeTheme()
                  : *ui::NativeTheme::GetInstanceForNativeUi();
  const aerie::tokens::EffectiveLook look = aerie_look::ComputeEffectiveLook(
      *browser_->GetProfile()->GetPrefs(), workspace, native_theme,
      GetWidget());
  const aerie_sidebar::SidebarPalette palette =
      aerie_sidebar::ResolveSidebarPalette(
          look.theme, look.mode, aerie_look::WorkspaceColour(workspace));
  AerieWorkspaceBadge::Data data;
  data.workspace_id = workspace->id;
  data.name = base::UTF8ToUTF16(workspace->name);
  data.accent = palette.accent;
  data.on_accent = palette.on_accent;
  return data;
}

std::optional<AerieWorkspaceBadge::Data> AerieSidebarView::WorkspaceBadgeOfTab(
    tabs::TabInterface* tab) const {
  aerie_tab_model::TabModelService* service = WorkspaceService();
  return service && tab ? WorkspaceBadgeFor(service->WorkspaceOfTab(tab))
                        : std::nullopt;
}

void AerieSidebarView::MoveTabsToWorkspace(
    const std::vector<std::string>& tab_ids,
    const std::string& workspace_id) {
  aerie_tab_model::TabModelService* service = WorkspaceService();
  const aerie_tab_model::Workspace* target =
      model_ ? model_->GetWorkspace(workspace_id) : nullptr;
  if (!service || !target) {
    return;
  }
  const std::u16string name = base::UTF8ToUTF16(target->name);
  if (service->MoveTabsToWorkspace(browser_, tab_ids, workspace_id).empty()) {
    return;
  }
  GetViewAccessibility().AnnounceText(
      l10n_util::GetStringFUTF16(IDS_AERIE_SIDEBAR_MOVED_TO_WORKSPACE, name));
}

std::vector<AerieSidebarContextMenu::WorkspaceTarget>
AerieSidebarView::MoveToWorkspaceItems(
    aerie_tab_model::Section section,
    const std::vector<std::string>& tab_ids) const {
  std::vector<AerieSidebarContextMenu::WorkspaceTarget> items;
  if (!model_ || !WorkspaceService()) {
    return items;
  }
  std::vector<aerie_sidebar::WorkspaceEntry> workspaces;
  for (const aerie_tab_model::Workspace& workspace : model_->workspaces()) {
    workspaces.push_back({workspace.id, workspace.name});
  }
  std::vector<std::string> tab_workspaces;
  for (const std::string& id : tab_ids) {
    if (const aerie_tab_model::TabRecord* record = model_->GetTab(id)) {
      tab_workspaces.push_back(record->workspace_id);
    }
  }
  for (aerie_sidebar::WorkspaceEntry& target :
       aerie_sidebar::MoveToWorkspaceTargets(workspaces, section,
                                             tab_workspaces)) {
    items.push_back({std::move(target.id), base::UTF8ToUTF16(target.name)});
  }
  return items;
}

void AerieSidebarView::CreateWorkspace() {
  aerie_tab_model::TabModelService* service = WorkspaceService();
  if (!service || !model_) {
    return;
  }
  const aerie_sidebar::WorkspaceSwitcherModel switcher =
      SwitcherModel(ActiveWorkspaceId());
  if (!switcher.CanCreate()) {
    return;
  }
  // Until the editor lands (docs/sidebar-design.md, "Switcher"): "Workspace N"
  // with the first free number, in the first free preset, and the window goes
  // there.
  auto default_name = [](int number) {
    return l10n_util::GetStringFUTF8(IDS_AERIE_WORKSPACE_DEFAULT_NAME,
                                     base::NumberToString16(number));
  };
  std::vector<std::string> names;
  std::vector<std::string> colours;
  for (const aerie_tab_model::Workspace& workspace : model_->workspaces()) {
    names.push_back(workspace.name);
    colours.push_back(workspace.colour);
  }
  const aerie_sidebar::NewWorkspaceDefaults defaults =
      aerie_sidebar::PickNewWorkspaceDefaults(names, colours, default_name);
  const std::string id =
      service->AddWorkspace(default_name(defaults.number), defaults.colour);
  if (!id.empty()) {
    SwitchToWorkspace(id);
  }
}

bool AerieSidebarView::OnWorkspaceKey(const ui::Accelerator& accelerator) {
  if (!model_ || !WorkspaceService()) {
    return false;
  }
  const std::optional<std::string> target = aerie_workspace_keys::Target(
      accelerator, SwitcherModel(ActiveWorkspaceId()));
  if (target) {
    SwitchToWorkspace(*target);
  }
  // The key is the switcher's even at the last Workspace: there is no
  // wrap-around, and nothing else gets it.
  return true;
}

void AerieSidebarView::UpdateWorkspaceSwitcher() {
  if (!workspace_switcher_ || !model_) {
    return;
  }
  const aerie_sidebar::WorkspaceSwitcherModel switcher =
      SwitcherModel(ActiveWorkspaceId());
  // Each icon in its own Workspace accent: the colour of the Workspace drawn in
  // the theme and mode the window has now.
  const ui::NativeTheme& native_theme =
      GetWidget() ? *GetNativeTheme()
                  : *ui::NativeTheme::GetInstanceForNativeUi();
  std::vector<AerieWorkspaceSwitcher::Entry> entries;
  for (const aerie_tab_model::Workspace& workspace : model_->workspaces()) {
    const aerie::tokens::EffectiveLook look = aerie_look::ComputeEffectiveLook(
        *browser_->GetProfile()->GetPrefs(), &workspace, native_theme,
        GetWidget());
    AerieWorkspaceSwitcher::Entry entry;
    entry.id = workspace.id;
    entry.name = base::UTF8ToUTF16(workspace.name);
    const aerie_sidebar::SidebarPalette palette =
        aerie_sidebar::ResolveSidebarPalette(
            look.theme, look.mode, aerie_look::WorkspaceColour(&workspace));
    entry.accent = palette.accent;
    entry.on_accent = palette.on_accent;
    entries.push_back(std::move(entry));
  }
  workspace_switcher_->Update(entries, ActiveWorkspaceId(),
                              switcher.ShowsIcons(), switcher.CanCreate(),
                              palette_);
}

void AerieSidebarView::OnWorkspaceAdded(const aerie_tab_model::Workspace&) {
  UpdateWorkspaceSwitcher();
}

void AerieSidebarView::OnWorkspaceRemoved(const aerie_tab_model::Workspace&) {
  UpdateWorkspaceSwitcher();
}

void AerieSidebarView::OnWorkspacesReordered() {
  UpdateWorkspaceSwitcher();
}

void AerieSidebarView::OnActiveWorkspaceChanged(
    aerie_tab_model::WindowId window,
    const std::string& workspace_id) {
  if (!model_ || window != browser_->GetSessionID().id() ||
      workspace_id == shown_workspace_id_) {
    return;
  }
  // The direction follows the Workspace order, as the strip is drawn: mirrored
  // in a right-to-left window.
  const aerie_sidebar::WorkspaceSwitcherModel order =
      SwitcherModel(workspace_id);
  const int direction = aerie_sidebar::StripDirection(
      order.IndexOf(shown_workspace_id_), order.IndexOf(workspace_id),
      base::i18n::IsRTL());
  // The outgoing pane's pixels are kept before the lists change.
  const bool slide = BeginPaneSlide();
  {
    base::AutoReset<bool> switching(&switching_workspace_, true);
    ShowWorkspaceInLists(workspace_id);
    // At once, not on the next task: the incoming pane is whole when it
    // starts to move.
    sync_pending_ = false;
    SyncAll(/*allow_flip=*/false);
  }
  ApplyPalette();
  if (slide) {
    RunPaneSlide(direction);
  }
  if (const aerie_tab_model::Workspace* shown =
          model_->GetWorkspace(workspace_id)) {
    GetViewAccessibility().AnnounceText(l10n_util::GetStringFUTF16(
        IDS_AERIE_WORKSPACE_SWITCHED, base::UTF8ToUTF16(shown->name)));
  }
}

bool AerieSidebarView::BeginPaneSlide() {
  EndPaneSlide();
  if (!pane_ || !pane_->layer() || !pane_host_->layer() || !GetWidget() ||
      !GetWidget()->IsVisible() || pane_->width() <= 0 ||
      SessionRestore::IsRestoring(browser_->GetProfile())) {
    return false;
  }
  // The pane's layer is handed over with the pixels it has; the pane gets a
  // fresh layer, painted with the incoming Workspace. The old one stays above
  // it, in the same place (ui::LayerOwner::RecreateLayer).
  outgoing_pane_ = pane_->RecreateLayer();
  if (!outgoing_pane_) {
    return false;
  }
  pane_host_->layer()->SetMasksToBounds(true);
  pane_->SchedulePaint();
  return true;
}

void AerieSidebarView::RunPaneSlide(int direction) {
  if (!outgoing_pane_ || !pane_->layer()) {
    EndPaneSlide();
    return;
  }
  const PrefService* prefs = browser_->GetProfile()->GetPrefs();
  const bool reduced = aerie::motion::ShouldReduceMotion(prefs);
  const aerie_sidebar::PaneStripMotion plan =
      aerie_sidebar::WorkspaceSwitchMotion(pane_->width(), direction, reduced);
  if (!plan.animate_transform && !plan.animate_opacity) {
    EndPaneSlide();
    return;
  }
  aerie::motion::LayerMotion out;
  aerie::motion::LayerMotion in;
  if (plan.animate_transform) {
    // The strip: both panes move one pane width, and nothing else moves.
    gfx::Transform out_to;
    out_to.Translate(plan.outgoing_to_x, 0);
    out.transform = out_to;
    gfx::Transform in_from;
    in_from.Translate(plan.incoming_from_x, 0);
    pane_->layer()->SetTransform(in_from);
    in.transform = gfx::Transform();
  } else {
    // Reduced motion: a crossfade, nothing moves.
    out.opacity = plan.outgoing_to_opacity;
    pane_->layer()->SetOpacity(plan.incoming_from_opacity);
    in.opacity = 1.f;
  }
  pane_out_motion_ = aerie::motion::AnimateLayer(
      outgoing_pane_.get(), out, plan.duration, plan.easing, prefs);
  pane_in_motion_ = aerie::motion::AnimateLayer(
      pane_->layer(), in, plan.duration, plan.easing, prefs);
  pane_slide_timer_.Start(
      FROM_HERE, base::Milliseconds(plan.duration_ms),
      base::BindOnce(&AerieSidebarView::EndPaneSlide, base::Unretained(this)));
}

void AerieSidebarView::EndPaneSlide() {
  pane_slide_timer_.Stop();
  pane_out_motion_.Abort();
  pane_in_motion_.Abort();
  if (pane_ && pane_->layer()) {
    pane_->layer()->SetTransform(gfx::Transform());
    pane_->layer()->SetOpacity(1.f);
  }
  if (pane_host_ && pane_host_->layer()) {
    pane_host_->layer()->SetMasksToBounds(false);
  }
  outgoing_pane_.reset();
}

BEGIN_METADATA(AerieSidebarView)
END_METADATA
