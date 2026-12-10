// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_archive_panel.h"

#include <algorithm>
#include <memory>
#include <utility>

#include "base/functional/bind.h"
#include "base/i18n/case_conversion.h"
#include "base/memory/ptr_util.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_bubble_lifetime.h"
#include "chrome/browser/ui/views/aerie_sidebar/aerie_sidebar_focus_ring.h"
#include "chrome/grit/generated_resources.h"
#include "components/aerie_design_tokens/aerie_tokens.h"
#include "components/aerie_sidebar/aerie_sidebar_motion.h"
#include "components/aerie_tab_model/tab_model_prefs.h"
#include "components/vector_icons/vector_icons.h"
#include "ui/base/l10n/l10n_util.h"
#include "ui/base/menu_source_utils.h"
#include "ui/base/metadata/metadata_impl_macros.h"
#include "ui/base/models/image_model.h"
#include "ui/base/mojom/dialog_button.mojom.h"
#include "ui/base/mojom/menu_source_type.mojom.h"
#include "ui/compositor/layer.h"
#include "ui/events/event.h"
#include "ui/gfx/canvas.h"
#include "ui/gfx/geometry/insets.h"
#include "ui/gfx/geometry/transform.h"
#include "ui/views/accessibility/view_accessibility.h"
#include "ui/views/controls/button/label_button.h"
#include "ui/views/controls/image_view.h"
#include "ui/views/controls/label.h"
#include "ui/views/controls/menu/menu_runner.h"
#include "ui/views/controls/scroll_view.h"
#include "ui/views/controls/textfield/textfield.h"
#include "ui/views/layout/box_layout.h"
#include "ui/views/layout/box_layout_view.h"
#include "ui/views/widget/widget.h"

namespace {

constexpr int kPanelWidth = aerie::tokens::kSizeSidebarWidth - 2 * aerie::tokens::kSpace16;
// Not a design token (docs/sidebar-design.md, "Values that are not design
// tokens"): the height after which the list scrolls.
constexpr int kListMaxHeight = 320;

// The label of each value in aerie_tab_model::kArchiveAfterOptions, in the same
// order. The menu command of an option is its index plus one.
constexpr int kTimeoutLabels[] = {
    IDS_AERIE_SIDEBAR_ARCHIVE_AFTER_12H,
    IDS_AERIE_SIDEBAR_ARCHIVE_AFTER_24H,
    IDS_AERIE_SIDEBAR_ARCHIVE_AFTER_7D,
    IDS_AERIE_SIDEBAR_ARCHIVE_AFTER_NEVER,
};
static_assert(std::size(kTimeoutLabels) ==
              std::size(aerie_tab_model::kArchiveAfterOptions));

// The index in kArchiveAfterOptions of a pref value; unknown is the first.
size_t OptionIndexFor(const std::string& value) {
  for (size_t i = 0; i < std::size(aerie_tab_model::kArchiveAfterOptions);
       ++i) {
    if (value == aerie_tab_model::kArchiveAfterOptions[i].value) {
      return i;
    }
  }
  return 0;
}

int GroupTitleId(aerie_tab_model::ArchiveGroup group) {
  switch (group) {
    case aerie_tab_model::ArchiveGroup::kToday:
      return IDS_AERIE_SIDEBAR_ARCHIVE_GROUP_TODAY;
    case aerie_tab_model::ArchiveGroup::kYesterday:
      return IDS_AERIE_SIDEBAR_ARCHIVE_GROUP_YESTERDAY;
    case aerie_tab_model::ArchiveGroup::kLastWeek:
      return IDS_AERIE_SIDEBAR_ARCHIVE_GROUP_LAST_WEEK;
    case aerie_tab_model::ArchiveGroup::kEarlier:
      return IDS_AERIE_SIDEBAR_ARCHIVE_GROUP_EARLIER;
  }
}

std::u16string TitleOf(const aerie_tab_model::ArchivedRow& row) {
  return base::UTF8ToUTF16(row.title.empty() ? row.url : row.title);
}

}  // namespace

// ---- AerieSidebarArchiveRow -------------------------------------------------

AerieSidebarArchiveRow::AerieSidebarArchiveRow(
    const aerie_tab_model::ArchivedRow& row,
    const std::u16string& workspace_name,
    const std::optional<AerieWorkspaceBadge::Data>& badge,
    const aerie_sidebar::SidebarPalette& palette,
    PressedCallback callback,
    AerieSidebarArchivePanel* panel)
    : views::Button(std::move(callback)),
      row_(row),
      title_text_(TitleOf(row)),
      workspace_text_(workspace_name),
      palette_(palette),
      panel_(panel) {
  auto* layout = SetLayoutManager(std::make_unique<views::BoxLayout>(
      views::BoxLayout::Orientation::kHorizontal,
      gfx::Insets::VH(aerie::tokens::kSpace4, aerie::tokens::kSpace8),
      aerie::tokens::kSpace8));
  layout->set_cross_axis_alignment(
      views::BoxLayout::CrossAxisAlignment::kCenter);
  auto* icon = AddChildView(std::make_unique<views::ImageView>());
  icon->SetImage(ui::ImageModel::FromVectorIcon(
      vector_icons::kGlobeIcon, palette_.text_muted, aerie::tokens::kSizeIcon));
  icon->GetViewAccessibility().SetIsIgnored(true);
  auto* title = AddChildView(std::make_unique<views::Label>(title_text_));
  title->SetEnabledColor(palette_.text);
  title->SetHorizontalAlignment(gfx::ALIGN_LEFT);
  title->SetElideBehavior(gfx::ELIDE_TAIL);
  title->GetViewAccessibility().SetIsIgnored(true);
  layout->SetFlexForView(title, 1);
  // A tab archived by the Clear button says so (issue #266).
  const bool cleared = row.reason == aerie_tab_model::kArchiveReasonCleared;
  if (cleared) {
    auto* cleared_label = AddChildView(std::make_unique<views::Label>(
        l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_ARCHIVE_ROW_CLEARED)));
    cleared_label->SetEnabledColor(palette_.text_muted);
    cleared_label->SetFontList(cleared_label->font_list().DeriveWithSizeDelta(
        aerie::tokens::kTypeSizeCaption -
        cleared_label->font_list().GetFontSize()));
    cleared_label->GetViewAccessibility().SetIsIgnored(true);
  }
  // The Workspace's badge (issue #351): the list holds tabs of every
  // Workspace. The row's name already says the Workspace.
  if (badge) {
    badge_ = AddChildView(std::make_unique<AerieWorkspaceBadge>(*badge));
    badge_->GetViewAccessibility().SetIsIgnored(true);
  }
  auto* workspace =
      AddChildView(std::make_unique<views::Label>(workspace_text_));
  workspace->SetEnabledColor(palette_.text_muted);
  workspace->SetFontList(workspace->font_list().DeriveWithSizeDelta(
      aerie::tokens::kTypeSizeCaption - workspace->font_list().GetFontSize()));
  workspace->GetViewAccessibility().SetIsIgnored(true);

  SetFocusBehavior(views::View::FocusBehavior::ALWAYS);
  SetInstallFocusRingOnFocus(false);
  views::FocusRing::Remove(this);
  AerieSidebarFocusRing::Install(this, aerie::tokens::kRadiusMd)
      ->SetColor(palette_.accent);
  SetTooltipText(base::UTF8ToUTF16(row.url));
  GetViewAccessibility().SetRole(ax::mojom::Role::kListBoxOption);
  GetViewAccessibility().SetName(l10n_util::GetStringFUTF16(
      cleared ? IDS_AERIE_SIDEBAR_ARCHIVE_ROW_NAME_CLEARED
              : IDS_AERIE_SIDEBAR_ARCHIVE_ROW_NAME,
      title_text_, workspace_text_));
}

AerieSidebarArchiveRow::~AerieSidebarArchiveRow() = default;

bool AerieSidebarArchiveRow::OnKeyPressed(const ui::KeyEvent& event) {
  if (event.key_code() == ui::VKEY_DOWN) {
    panel_->FocusNeighbour(this, +1);
    return true;
  }
  if (event.key_code() == ui::VKEY_UP) {
    panel_->FocusNeighbour(this, -1);
    return true;
  }
  if (event.key_code() == ui::VKEY_HOME) {
    panel_->FocusEdge(/*last=*/false);
    return true;
  }
  if (event.key_code() == ui::VKEY_END) {
    panel_->FocusEdge(/*last=*/true);
    return true;
  }
  if (event.key_code() == ui::VKEY_ESCAPE) {
    panel_->ClosePanel(/*refocus_button=*/true);
    return true;
  }
  return views::Button::OnKeyPressed(event);
}

void AerieSidebarArchiveRow::OnPaintBackground(gfx::Canvas* canvas) {
  const bool hot = GetState() == STATE_HOVERED || GetState() == STATE_PRESSED ||
                   HasFocus();
  if (!hot) {
    return;
  }
  cc::PaintFlags flags;
  flags.setAntiAlias(true);
  flags.setColor(palette_.row_hover);
  canvas->DrawRoundRect(gfx::RectF(GetLocalBounds()), aerie::tokens::kRadiusMd,
                        flags);
}

void AerieSidebarArchiveRow::StateChanged(ButtonState old_state) {
  views::Button::StateChanged(old_state);
  SchedulePaint();
}

void AerieSidebarArchiveRow::OnFocus() {
  views::Button::OnFocus();
  // Whichever way the focus came (a key, a click, a screen reader), this is
  // now the one Tab stop and the selected row.
  panel_->SetActiveRow(this);
  ScrollViewToVisible();
  SchedulePaint();
}

void AerieSidebarArchiveRow::OnBlur() {
  views::Button::OnBlur();
  SchedulePaint();
}

BEGIN_METADATA(AerieSidebarArchiveRow)
END_METADATA

// ---- AerieSidebarArchivePanel -----------------------------------------------

// static
AerieSidebarArchivePanel* AerieSidebarArchivePanel::Show(
    views::View* anchor,
    Host* host,
    const aerie_sidebar::SidebarPalette& palette) {
  auto panel =
      base::WrapUnique(new AerieSidebarArchivePanel(anchor, host, palette));
  AerieSidebarArchivePanel* raw = panel.get();
  views::Widget* widget = views::BubbleDialogDelegate::CreateBubbleDeprecated(
      std::move(panel), views::Widget::InitParams::NATIVE_WIDGET_OWNS_WIDGET);
  aerie_sidebar::DeleteDelegateWithWidget(raw, widget);
  widget->Show();
  // The popover motion: a 4 px drop and a fade on `fast`, `decelerate`. Only
  // the transform and the opacity of the contents' layer change.
  views::View* contents = raw->GetContentsView();
  const bool reduced = aerie::motion::ShouldReduceMotion(host->Prefs());
  const aerie_sidebar::PopoverMotion motion =
      aerie_sidebar::PopoverOpenMotion(reduced);
  contents->SetPaintToLayer();
  contents->layer()->SetFillsBoundsOpaquely(false);
  contents->layer()->SetOpacity(motion.from_opacity);
  aerie::motion::LayerMotion target;
  target.opacity = 1.f;
  if (motion.animate_slide) {
    contents->layer()->SetTransform(
        gfx::Transform::MakeTranslation(0, -motion.drop_px));
    target.transform = gfx::Transform();
  }
  raw->open_motion_ = aerie::motion::AnimateLayer(
      contents->layer(), target, motion.duration, motion.easing, host->Prefs());
  raw->search_->RequestFocus();
  return raw;
}

AerieSidebarArchivePanel::AerieSidebarArchivePanel(
    views::View* anchor,
    Host* host,
    const aerie_sidebar::SidebarPalette& palette)
    : views::BubbleDialogDelegate(anchor,
                                  views::BubbleBorder::BOTTOM_LEFT,
                                  views::BubbleBorder::DIALOG_SHADOW),
      host_(host),
      palette_(palette) {
  SetButtons(static_cast<int>(ui::mojom::DialogButton::kNone));
  SetShowCloseButton(false);
  SetAccessibleTitle(l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_ARCHIVE_PANEL));
  set_fixed_width(kPanelWidth);
  set_corner_radius(aerie::tokens::kRadiusLg);
  set_margins(gfx::Insets(aerie::tokens::kSpace8));

  auto contents = std::make_unique<views::BoxLayoutView>();
  contents->SetOrientation(views::BoxLayout::Orientation::kVertical);
  contents->SetBetweenChildSpacing(aerie::tokens::kSpace8);
  contents->SetCrossAxisAlignment(
      views::BoxLayout::CrossAxisAlignment::kStretch);

  // Header: the sentence, with the time as a menu button.
  auto* header = contents->AddChildView(std::make_unique<views::BoxLayoutView>());
  header->SetOrientation(views::BoxLayout::Orientation::kHorizontal);
  header->SetBetweenChildSpacing(aerie::tokens::kSpace4);
  header->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kCenter);
  auto* lead = header->AddChildView(std::make_unique<views::Label>(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_ARCHIVE_HEADER)));
  lead->SetEnabledColor(palette_.text_muted);
  lead->GetViewAccessibility().SetIsIgnored(true);
  timeout_button_ = header->AddChildView(std::make_unique<views::LabelButton>(
      base::BindRepeating(&AerieSidebarArchivePanel::OnTimeoutPressed,
                          base::Unretained(this)),
      std::u16string()));
  timeout_button_->SetEnabledTextColors(palette_.text);
  timeout_button_->SetInstallFocusRingOnFocus(false);
  views::FocusRing::Remove(timeout_button_);
  AerieSidebarFocusRing::Install(timeout_button_, aerie::tokens::kRadiusMd)
      ->SetColor(palette_.accent);
  timeout_button_->GetViewAccessibility().SetHasPopup(ax::mojom::HasPopup::kMenu);
  UpdateTimeoutLabel();

  search_ = contents->AddChildView(std::make_unique<views::Textfield>());
  search_->set_controller(this);
  search_->SetPlaceholderText(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_ARCHIVE_SEARCH));
  search_->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_ARCHIVE_SEARCH));
  search_->GetViewAccessibility().SetRole(ax::mojom::Role::kSearchBox);

  auto list = std::make_unique<views::BoxLayoutView>();
  list->SetOrientation(views::BoxLayout::Orientation::kVertical);
  list->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
  list->GetViewAccessibility().SetRole(ax::mojom::Role::kListBox);
  list->GetViewAccessibility().SetName(
      l10n_util::GetStringUTF16(IDS_AERIE_SIDEBAR_ARCHIVE_LIST));
  scroll_ = contents->AddChildView(std::make_unique<views::ScrollView>());
  scroll_->SetBackgroundColor(std::nullopt);
  scroll_->ClipHeightTo(0, kListMaxHeight);
  list_ = scroll_->SetContents(std::move(list));
  SetContentsView(std::move(contents));
  SetInitiallyFocusedView(search_);
  BuildList();
  RegisterWindowClosingCallback(base::BindOnce(
      &AerieSidebarArchivePanel::OnClosing, base::Unretained(this)));
}

AerieSidebarArchivePanel::~AerieSidebarArchivePanel() {
  open_motion_.Abort();
}

void AerieSidebarArchivePanel::UpdateTimeoutLabel() {
  const std::u16string time = l10n_util::GetStringUTF16(
      kTimeoutLabels[OptionIndexFor(host_->ArchiveAfter())]);
  timeout_button_->SetText(time);
  timeout_button_->GetViewAccessibility().SetName(
      l10n_util::GetStringFUTF16(IDS_AERIE_SIDEBAR_ARCHIVE_AFTER_NAME, time));
}

void AerieSidebarArchivePanel::BuildList() {
  // The views are about to be destroyed.
  groups_.clear();
  row_views_.clear();
  headings_.clear();
  list_->RemoveAllChildViews();
  const std::string query = base::UTF16ToUTF8(query_);
  shown_ = aerie_tab_model::SearchArchive(host_->ArchivedRows(), query);
  const auto sections = aerie_tab_model::GroupArchive(shown_, host_->Now());
  if (sections.empty()) {
    auto* empty = list_->AddChildView(std::make_unique<views::Label>(
        l10n_util::GetStringUTF16(query.empty()
                                      ? IDS_AERIE_SIDEBAR_ARCHIVE_EMPTY
                                      : IDS_AERIE_SIDEBAR_ARCHIVE_NO_MATCHES)));
    empty->SetEnabledColor(palette_.text_muted);
    empty->SetMultiLine(true);
    empty->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    return;
  }
  for (const auto& section : sections) {
    // One group per day, named by its heading, so that the listbox holds only
    // groups and the groups hold the options.
    const std::u16string title =
        l10n_util::GetStringUTF16(GroupTitleId(section.group));
    auto* group =
        list_->AddChildView(std::make_unique<views::BoxLayoutView>());
    group->SetOrientation(views::BoxLayout::Orientation::kVertical);
    group->SetCrossAxisAlignment(views::BoxLayout::CrossAxisAlignment::kStretch);
    group->GetViewAccessibility().SetRole(ax::mojom::Role::kGroup);
    group->GetViewAccessibility().SetName(title);
    groups_.push_back(group);
    auto* heading = group->AddChildView(std::make_unique<views::Label>(title));
    heading->SetEnabledColor(palette_.text_muted);
    heading->SetHorizontalAlignment(gfx::ALIGN_LEFT);
    heading->SetFontList(heading->font_list().DeriveWithSizeDelta(
        aerie::tokens::kTypeSizeCaption - heading->font_list().GetFontSize()));
    heading->SetBorder(views::CreateEmptyBorder(
        gfx::Insets::TLBR(aerie::tokens::kSpace8, aerie::tokens::kSpace8, 0, 0)));
    // The group carries the name; the heading is the same text for the eye.
    heading->GetViewAccessibility().SetIsIgnored(true);
    headings_.push_back(heading);
    for (const auto& archived : section.rows) {
      auto* row = group->AddChildView(std::make_unique<AerieSidebarArchiveRow>(
          archived, host_->WorkspaceName(archived.workspace_id),
          host_->WorkspaceBadge(archived.workspace_id), palette_,
          views::Button::PressedCallback(), this));
      row->SetCallback(base::BindRepeating(
          &AerieSidebarArchivePanel::OnRowPressed, GetWeakPtr(),
          base::Unretained(row)));
      row_views_.push_back(row);
    }
  }
  // Position and size over the whole list; the first row is the Tab stop.
  const int size = static_cast<int>(row_views_.size());
  for (int i = 0; i < size; ++i) {
    row_views_[i]->GetViewAccessibility().SetPosInSet(i + 1);
    row_views_[i]->GetViewAccessibility().SetSetSize(size);
  }
  SetActiveRow(row_views_.front());
}

void AerieSidebarArchivePanel::SetActiveRow(AerieSidebarArchiveRow* row) {
  for (AerieSidebarArchiveRow* other : row_views_) {
    const bool active = other == row;
    // The others can still be focused by a screen reader or by code (Up, Down),
    // but are not Tab stops.
    other->SetFocusBehavior(active ? views::View::FocusBehavior::ALWAYS
                                   : views::View::FocusBehavior::ACCESSIBLE_ONLY);
    other->GetViewAccessibility().SetIsSelected(active);
  }
}

std::vector<views::View*> AerieSidebarArchivePanel::groups() const {
  return std::vector<views::View*>(groups_.begin(), groups_.end());
}

std::vector<AerieSidebarArchiveRow*> AerieSidebarArchivePanel::rows() const {
  return std::vector<AerieSidebarArchiveRow*>(row_views_.begin(),
                                              row_views_.end());
}

std::vector<std::u16string> AerieSidebarArchivePanel::group_titles() const {
  std::vector<std::u16string> out;
  for (const auto& heading : headings_) {
    out.emplace_back(heading->GetText());
  }
  return out;
}

void AerieSidebarArchivePanel::ChooseRow(size_t index) {
  const auto all = rows();
  if (index < all.size()) {
    RestoreRow(all[index]);
  }
}

void AerieSidebarArchivePanel::OnRowPressed(AerieSidebarArchiveRow* row,
                                            const ui::Event&) {
  RestoreRow(row);
}

void AerieSidebarArchivePanel::RestoreRow(AerieSidebarArchiveRow* row) {
  if (!row || closed_) {
    return;
  }
  const aerie_tab_model::ArchivedRow archived = row->archived();
  const gfx::Rect in_screen = row->GetBoundsInScreen();
  ClosePanel(/*refocus_button=*/true);
  host_->RestoreArchived(archived, in_screen);
}

void AerieSidebarArchivePanel::ClosePanel(bool refocus_button) {
  if (closed_) {
    return;
  }
  refocus_ = refocus_button;
  views::Widget* widget = GetWidget();
  // The host hears of it now, not when the widget has finished closing.
  OnClosing();
  if (widget && !widget->IsClosed()) {
    // No closing animation: the widget goes at once.
    widget->Close();
  }
}

void AerieSidebarArchivePanel::OnClosing() {
  if (closed_) {
    return;
  }
  closed_ = true;
  host_->OnArchivePanelClosed(refocus_);
}

void AerieSidebarArchivePanel::ContentsChanged(
    views::Textfield*,
    const std::u16string& new_contents) {
  query_ = new_contents;
  BuildList();
  list_->InvalidateLayout();
}

bool AerieSidebarArchivePanel::HandleKeyEvent(views::Textfield*,
                                              const ui::KeyEvent& key_event) {
  if (key_event.type() != ui::EventType::kKeyPressed) {
    return false;
  }
  if (key_event.key_code() == ui::VKEY_ESCAPE) {
    ClosePanel(/*refocus_button=*/true);
    return true;
  }
  if (key_event.key_code() == ui::VKEY_DOWN) {
    FocusEdge(/*last=*/false);
    return true;
  }
  if (key_event.key_code() == ui::VKEY_RETURN) {
    ChooseRow(0);
    return true;
  }
  return false;
}

void AerieSidebarArchivePanel::FocusNeighbour(AerieSidebarArchiveRow* from,
                                              int direction) {
  const auto all = rows();
  const auto it = std::find(all.begin(), all.end(), from);
  if (it == all.end()) {
    return;
  }
  const int index = static_cast<int>(it - all.begin()) + direction;
  if (index < 0) {
    search_->RequestFocus();
  } else if (index < static_cast<int>(all.size())) {
    FocusRow(all[index]);
  }
}

void AerieSidebarArchivePanel::FocusEdge(bool last) {
  const auto all = rows();
  if (!all.empty()) {
    FocusRow(last ? all.back() : all.front());
  }
}

void AerieSidebarArchivePanel::FocusRow(AerieSidebarArchiveRow* row) {
  // A row that is not the Tab stop cannot take focus until it is the stop.
  SetActiveRow(row);
  row->RequestFocus();
}

void AerieSidebarArchivePanel::OnTimeoutPressed(const ui::Event& event) {
  // Enter or Space on the button is a key press: the menu opens as a keyboard
  // menu. A click or a touch keeps its own kind.
  ShowTimeoutMenu(ui::GetMenuSourceTypeForEvent(event));
}

void AerieSidebarArchivePanel::ShowTimeoutMenu(ui::mojom::MenuSourceType source) {
  last_menu_source_ = source;
  menu_model_ = std::make_unique<ui::SimpleMenuModel>(this);
  for (size_t i = 0; i < std::size(kTimeoutLabels); ++i) {
    menu_model_->AddCheckItem(static_cast<int>(i) + 1,
                              l10n_util::GetStringUTF16(kTimeoutLabels[i]));
  }
  menu_runner_ = std::make_unique<views::MenuRunner>(
      menu_model_.get(), views::MenuRunner::HAS_MNEMONICS);
  menu_runner_->RunMenuAt(GetWidget(), /*button_controller=*/nullptr,
                          timeout_button_->GetBoundsInScreen(),
                          views::MenuAnchorPosition::kTopLeft,
                          source);
}

bool AerieSidebarArchivePanel::IsCommandIdChecked(int command_id) const {
  return static_cast<int>(OptionIndexFor(host_->ArchiveAfter())) + 1 ==
         command_id;
}

void AerieSidebarArchivePanel::ExecuteCommand(int command_id, int) {
  if (command_id >= 1 &&
      command_id <= static_cast<int>(
                        std::size(aerie_tab_model::kArchiveAfterOptions))) {
    host_->SetArchiveAfter(
        aerie_tab_model::kArchiveAfterOptions[command_id - 1].value);
    UpdateTimeoutLabel();
  }
}
