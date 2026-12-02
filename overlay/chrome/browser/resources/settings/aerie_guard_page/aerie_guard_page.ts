// Copyright 2026 The Aerie Authors
// You can use, redistribute, and/or modify this source code under
// the terms of the GPL-3.0 license that can be found in the LICENSE file.

/**
 * @fileoverview
 * 'settings-aerie-guard-page' is the Aerie Guard section of Settings: whether
 * the Guard icon draws the number of blocked items, the default blocking
 * level, the automatic update of the filter lists, and the sites where
 * blocking is off. It is a top-level
 * route (/aerieGuard) and wired the way Aerie's Security hardening page is.
 * It also lists the filter lists with their rule counts, ignored exception
 * rules and update status, and switches a list on or off (#104). The
 * catalogue (#105) is a searchable set of lists from their publishers, grouped
 * by category; a switch names a list by its catalogue id and the browser
 * downloads it from the address the build ships. A list the user added by
 * address (#108) shows its title (or its address), when it was updated and
 * its error, with Update now, View source and Unsubscribe; the address is
 * typed into a field under the lists, with the warning that the list's server
 * learns the IP address. View source sends the list id and the browser opens
 * the saved text as plain text. The user's own rules (#107) are a text
 * box saved as the list 'custom'; the browser bounds and parses the text, and the page shows the
 * lines that were dropped or ignored with the reason. Every piece of the text
 * is rendered as text content only.
 */

import 'chrome://resources/cr_elements/cr_button/cr_button.js';
import 'chrome://resources/cr_elements/cr_input/cr_input.js';
import 'chrome://resources/cr_elements/cr_toggle/cr_toggle.js';
import '../controls/settings_toggle_button.js';
import '../i18n_setup.js';
import '../settings_page/settings_section.js';

import type {CrToggleElement} from 'chrome://resources/cr_elements/cr_toggle/cr_toggle.js';
import {addWebUiListener, removeWebUiListener} from 'chrome://resources/js/cr.js';
import type {WebUiListener} from 'chrome://resources/js/cr.js';
import {loadTimeData} from 'chrome://resources/js/load_time_data.js';
import {CrLitElement, css} from 'chrome://resources/lit/v3_0/lit.rollup.js';

import {getSearchManager} from '../search_settings.js';
import type {SettingsPlugin} from '../settings_main/settings_plugin.js';
import {SettingsViewMixinLit} from '../settings_page/settings_view_mixin_lit.js';
import {getCss as getSettingsSharedLit} from '../settings_shared_lit.css.js';
import {getCss as getCrSharedStyle} from 'chrome://resources/cr_elements/cr_shared_style_lit.css.js';
import {getCss as getMdSelectLitCss} from 'chrome://resources/cr_elements/md_select_lit.css.js';

import {AerieGuardBrowserProxyImpl} from './aerie_guard_browser_proxy.js';
import type {AerieGuardBrowserProxy, AerieGuardCatalogueGroup, AerieGuardCatalogueList, AerieGuardCustomIssue, AerieGuardCustomRules, AerieGuardList, AerieGuardState} from './aerie_guard_browser_proxy.js';
import {getHtml} from './aerie_guard_page.html.js';

// The name of the group of suggested lists. It is the `category` of that
// section and, in the page, the end of its id.
const SUGGESTED_SECTION = 'suggested';

interface CatalogueSection {
  category: string;
  lists: AerieGuardCatalogueList[];
}

const SettingsAerieGuardPageElementBase = SettingsViewMixinLit(CrLitElement);

export class SettingsAerieGuardPageElement extends
    SettingsAerieGuardPageElementBase implements SettingsPlugin {
  static get is() {
    return 'settings-aerie-guard-page';
  }

  static override get styles() {
    return [
      getCrSharedStyle(),
      getSettingsSharedLit(),
      getMdSelectLitCss(),
      css`
        .list-error {
          color: var(--cr-form-field-error-color, var(--google-red-600));
        }
        cr-button.list-update,
        cr-button.list-view-source {
          margin-inline-end: var(--cr-section-padding);
        }
        cr-button.list-unsubscribe {
          margin-inline-end: var(--cr-section-padding);
        }
        .list-address {
          font-family: var(--cr-monospace-font-family, monospace);
          font-size: 12px;
          overflow-wrap: anywhere;
        }
        textarea#customRules {
          background: var(--cr-input-background-color, transparent);
          border: 1px solid var(--cr-separator-color, #ccc);
          border-radius: 8px;
          box-sizing: border-box;
          color: var(--cr-primary-text-color);
          font-family: var(--cr-monospace-font-family, monospace);
          font-size: 12px;
          min-height: 120px;
          padding: 8px;
          resize: vertical;
          width: 100%;
        }
        textarea#customRules:focus-visible {
          outline: 2px solid var(--cr-focus-outline-color, currentColor);
        }
        .language-card {
          background: var(--cr-card-background-color, transparent);
          border: 1px solid var(--cr-separator-color, #ccc);
          border-radius: 12px;
          display: flex;
          flex-direction: column;
          gap: 0.5rem;
          padding: 0.75rem 1rem;
        }
        .language-card-actions {
          display: flex;
          gap: 0.5rem;
        }
        .catalogue-meta {
          display: flex;
          flex-wrap: wrap;
          gap: 4px 16px;
        }
        .catalogue-meta a {
          color: var(--cr-link-color);
        }
        .issue-rule {
          display: block;
          font-family: var(--cr-monospace-font-family, monospace);
          font-size: 12px;
          overflow-wrap: anywhere;
          white-space: pre-wrap;
        }
      `,
    ];
  }

  override render() {
    return getHtml.bind(this)();
  }

  static override get properties() {
    return {
      autoUpdate_: {type: Boolean},
      defaultLevel_: {type: String},
      exceptions_: {type: Array},
      lists_: {type: Array},
      catalogue_: {type: Array},
      catalogueQuery_: {type: String},
      suggested_: {type: Object},
      languageCardDismissed_: {type: Boolean},
      listsBusy_: {type: Boolean},
      listError_: {type: String},
      newListUrl_: {type: String},
      addListError_: {type: String},
      newSite_: {type: String},
      siteError_: {type: String},
      customDraft_: {type: String},
      customRules_: {type: Object},
      customError_: {type: String},
      customSaving_: {type: Boolean},
      customSaved_: {type: Boolean},
    };
  }

  protected accessor autoUpdate_: boolean = true;
  protected accessor defaultLevel_: string = 'aggressive';
  protected accessor exceptions_: string[] = [];
  protected accessor lists_: AerieGuardList[] = [];
  protected accessor catalogue_: AerieGuardCatalogueGroup[] = [];
  protected accessor catalogueQuery_: string = '';
  // The catalogue ids that fit the browser's languages (issue #106).
  protected accessor suggested_: Set<string> = new Set();
  // True until the state arrives, so the card never flashes for a user who
  // dismissed it.
  protected accessor languageCardDismissed_: boolean = true;
  protected accessor listsBusy_: boolean = false;
  protected accessor listError_: string = '';
  protected accessor newListUrl_: string = '';
  protected accessor addListError_: string = '';
  protected accessor newSite_: string = '';
  protected accessor siteError_: string = '';
  // What is in the text box. It follows the saved text until the user types.
  protected accessor customDraft_: string = '';
  protected accessor customRules_: AerieGuardCustomRules = {
    text: '',
    networkRules: 0,
    hideRules: 0,
    blockingRulesText: '',
    hidingRulesText: '',
    ignoredExceptions: 0,
    dropped: 0,
    issueCount: 0,
    issues: [],
  };
  protected accessor customError_: string = '';
  protected accessor customSaving_: boolean = false;
  protected accessor customSaved_: boolean = false;
  private customDirty_: boolean = false;

  private browserProxy_: AerieGuardBrowserProxy =
      AerieGuardBrowserProxyImpl.getInstance();
  private listener_: WebUiListener|null = null;

  override connectedCallback() {
    super.connectedCallback();
    // The lists and exceptions change from other places too (the Guard icon,
    // a list update), so the browser tells the page and the page also asks
    // once when it opens.
    this.listener_ = addWebUiListener(
        'aerie-guard-state-changed',
        (state: AerieGuardState) => this.applyState_(state));
    this.browserProxy_.getState().then(state => this.applyState_(state));
  }

  override disconnectedCallback() {
    super.disconnectedCallback();
    if (this.listener_) {
      removeWebUiListener(this.listener_);
      this.listener_ = null;
    }
  }

  private applyState_(state: AerieGuardState) {
    this.autoUpdate_ = state.autoUpdate;
    this.defaultLevel_ = state.defaultLevel;
    this.exceptions_ = state.exceptions;
    this.lists_ = state.lists;
    this.catalogue_ = state.catalogue;
    this.suggested_ = new Set(state.suggested);
    this.languageCardDismissed_ = state.languageCardDismissed;
    this.listsBusy_ = state.busy;
    this.customRules_ = state.customRules;
    // "Saved and in use" must not stay on screen once the entry is turned off
    // or its engine failed to build.
    const customEntry = state.lists.find(l => l.id === 'custom');
    if (!customEntry || !customEntry.enabled || customEntry.errorCode) {
      this.customSaved_ = false;
    }
    // A change from elsewhere (a restart reading the file, say) must not
    // replace what the user is typing.
    if (!this.customDirty_) {
      this.customDraft_ = state.customRules.text;
    }
    if (state.listError) {
      this.listError_ = this.listErrorText_(state.listError);
    }
  }

  // The user's own rules have no address and no title of their own. A list
  // added by address with no "! Title:" line shows its address (issue #108).
  protected listTitle_(list: AerieGuardList): string {
    return list.id === 'custom' ?
        loadTimeData.getString('aerieGuardCustomListTitle') :
        list.title || list.url;
  }

  // True for a list the user subscribed to by address: the lists that can be
  // unsubscribed from and whose saved text can be viewed.
  protected isSubscription_(list: AerieGuardList): boolean {
    return list.canViewSource;
  }

  protected canAddList_(): boolean {
    return this.newListUrl_.trim().length > 0;
  }

  protected onNewListValueChanged_(e: CustomEvent<{value: string}>) {
    this.newListUrl_ = e.detail.value;
    this.addListError_ = '';
  }

  protected onNewListKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter' && this.canAddList_()) {
      this.onAddListClick_();
    }
  }

  protected onAddListClick_() {
    if (!this.canAddList_()) {
      return;
    }
    this.addListError_ = '';
    this.browserProxy_.addList(this.newListUrl_.trim()).then(
        state => {
          this.applyState_(state);
          if (state.addErrorCode) {
            this.addListError_ = this.addListErrorText_(state.addErrorCode);
          } else if (state.addError) {
            this.addListError_ = loadTimeData.getString('aerieGuardErrorGeneric');
          } else {
            this.newListUrl_ = '';
          }
        },
        () => {
          this.addListError_ = loadTimeData.getString('aerieGuardErrorGeneric');
        });
  }

  // The code is a fixed word of the handler; the page owns the sentence.
  private addListErrorText_(code: string): string {
    switch (code) {
      case 'insecure_url':
        return loadTimeData.getString('aerieGuardListErrorInsecureUrl');
      case 'non_public_url':
        return loadTimeData.getString('aerieGuardListErrorNonPublicUrl');
      case 'duplicate':
        return loadTimeData.getString('aerieGuardAddListErrorDuplicate');
      case 'too_many':
        return loadTimeData.getString('aerieGuardAddListErrorTooMany');
      default:
        return loadTimeData.getString('aerieGuardErrorGeneric');
    }
  }

  protected listViewSourceLabel_(list: AerieGuardList): string {
    return loadTimeData.getStringF(
        'aerieGuardListViewSourceAria', this.listTitle_(list));
  }

  protected listUnsubscribeLabel_(list: AerieGuardList): string {
    return loadTimeData.getStringF(
        'aerieGuardListUnsubscribeAria', this.listTitle_(list));
  }

  protected onListViewSourceClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['id'];
    if (id) {
      this.listError_ = '';
      // The browser opens the saved text in a new tab. Only the id is sent.
      this.browserProxy_.viewSource(id).then(
          state => this.applyState_(state),
          () => {
            this.listError_ = loadTimeData.getString('aerieGuardErrorGeneric');
          });
    }
  }

  protected onListUnsubscribeClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['id'];
    if (id) {
      this.listError_ = '';
      this.browserProxy_.removeList(id).then(
          state => this.applyState_(state),
          () => {
            this.listError_ = loadTimeData.getString('aerieGuardErrorGeneric');
          });
    }
  }

  protected listRulesText_(list: AerieGuardList): string {
    // The shipped lists are counted when the browser starts; until then the
    // number is not known, and the page says so instead of showing 0.
    if (list.rules === 0 && this.listsBusy_ && list.updated === null &&
        list.url) {
      return loadTimeData.getString('aerieGuardListRulesCounting');
    }
    return loadTimeData.getStringF(
        'aerieGuardListRules', list.rules.toLocaleString());
  }

  protected listIgnoredText_(list: AerieGuardList): string {
    return loadTimeData.getStringF(
        'aerieGuardListIgnored', list.ignoredExceptions.toLocaleString());
  }

  protected listWhenText_(list: AerieGuardList): string {
    if (list.updated === null) {
      return loadTimeData.getString('aerieGuardListShipped');
    }
    return loadTimeData.getStringF(
        'aerieGuardListUpdated',
        new Date(list.updated).toLocaleDateString());
  }

  protected listStatusText_(list: AerieGuardList): string {
    switch (list.status) {
      case 'updating':
        return loadTimeData.getString('aerieGuardListStatusUpdating');
      case 'updated':
        return loadTimeData.getString('aerieGuardListStatusUpdated');
      case 'failed':
        return loadTimeData.getString('aerieGuardListStatusFailed');
      default:
        return '';
    }
  }

  // The code is a fixed word of the handler ('too_large'); the page owns the
  // sentence. An unknown code gets the generic one.
  protected listFailureText_(list: AerieGuardList): string {
    if (!list.errorCode) {
      return '';
    }
    const key = 'aerieGuardListError' +
        list.errorCode.split('_')
            .map(w => w.charAt(0).toUpperCase() + w.slice(1))
            .join('');
    return loadTimeData.valueExists(key) ?
        loadTimeData.getString(key) :
        loadTimeData.getString('aerieGuardErrorGeneric');
  }

  private listErrorText_(code: string): string {
    switch (code) {
      case 'required':
        return loadTimeData.getString('aerieGuardListErrorRequired');
      case 'too_many':
        return loadTimeData.getString('aerieGuardListErrorTooMany');
      case 'too_large':
        return loadTimeData.getString('aerieGuardListErrorTooLarge');
      default:
        return loadTimeData.getString('aerieGuardErrorGeneric');
    }
  }

  // The catalogue (issue #105). The name and description of a list are grd
  // strings found by its id; an id without one shows the id.
  private catalogueString_(prefix: string, id: string): string {
    const key = prefix + id;
    return loadTimeData.valueExists(key) ? loadTimeData.getString(key) : id;
  }

  protected catalogueTitle_(list: AerieGuardCatalogueList): string {
    return this.catalogueString_('aerieGuardCatTitle_', list.id);
  }

  protected catalogueDesc_(list: AerieGuardCatalogueList): string {
    return this.catalogueString_('aerieGuardCatDesc_', list.id);
  }

  protected categoryTitle_(category: string): string {
    const key = 'aerieGuardCatalogueCategory' +
        category.charAt(0).toUpperCase() + category.slice(1);
    return loadTimeData.valueExists(key) ? loadTimeData.getString(key) :
                                           category;
  }

  private languageNames_(list: AerieGuardCatalogueList): string[] {
    let names: Intl.DisplayNames|null = null;
    try {
      names = new Intl.DisplayNames([navigator.language], {type: 'language'});
    } catch {
      names = null;
    }
    return list.langs.map(code => {
      try {
        return names?.of(code) || code;
      } catch {
        return code;
      }
    });
  }

  protected catalogueLanguagesText_(list: AerieGuardCatalogueList): string {
    return list.langs.length ?
        loadTimeData.getStringF(
            'aerieGuardCatalogueLanguages',
            this.languageNames_(list).join(', ')) :
        '';
  }

  protected catalogueLicenceText_(list: AerieGuardCatalogueList): string {
    return loadTimeData.getStringF('aerieGuardCatalogueLicence', list.licence);
  }

  protected catalogueHomepageText_(): string {
    return loadTimeData.getString('aerieGuardCatalogueHomepage');
  }

  protected catalogueHomepageLabel_(list: AerieGuardCatalogueList): string {
    return loadTimeData.getStringF(
        'aerieGuardCatalogueHomepageAria', this.catalogueTitle_(list));
  }

  // Only an https address becomes a link, whatever the browser sent.
  protected catalogueHomepage_(list: AerieGuardCatalogueList): string {
    return list.homepage.startsWith('https://') ? list.homepage : '';
  }

  protected catalogueToggleLabel_(list: AerieGuardCatalogueList): string {
    return loadTimeData.getStringF(
        'aerieGuardCatalogueToggleAria', this.catalogueTitle_(list));
  }

  protected catalogueRulesText_(list: AerieGuardCatalogueList): string {
    if (!list.on) {
      return loadTimeData.getString('aerieGuardCatalogueNotDownloaded');
    }
    if (list.updated === null) {
      return '';  // The download has not finished: the status says so.
    }
    return loadTimeData.getStringF(
        'aerieGuardListRules', list.rules.toLocaleString());
  }

  protected catalogueStatusText_(list: AerieGuardCatalogueList): string {
    switch (list.status) {
      case 'updating':
        return loadTimeData.getString('aerieGuardListStatusUpdating');
      case 'failed':
        return loadTimeData.getString('aerieGuardListStatusFailed');
      default:
        return '';
    }
  }

  protected catalogueFailureText_(list: AerieGuardCatalogueList): string {
    return list.errorCode ?
        this.codeText_('aerieGuardListError', list.errorCode) :
        '';
  }

  // The groups that have a list matching the search, with only those lists.
  // The words searched are the ones the user sees: the name, the description,
  // the category, the licence and the languages.
  protected visibleCatalogue_(): AerieGuardCatalogueGroup[] {
    const query = this.catalogueQuery_.trim().toLowerCase();
    if (!query) {
      return this.catalogue_;
    }
    const out: AerieGuardCatalogueGroup[] = [];
    for (const group of this.catalogue_) {
      const category = this.categoryTitle_(group.category).toLowerCase();
      const lists = group.lists.filter(list => {
        const haystack = [
          this.catalogueTitle_(list), this.catalogueDesc_(list), category,
          list.licence, ...list.langs, ...this.languageNames_(list)
        ].join('\n').toLowerCase();
        return haystack.includes(query);
      });
      if (lists.length) {
        out.push({category: group.category, lists});
      }
    }
    return out;
  }

  // What the catalogue shows, top down (issue #106): the suggested lists that
  // match the search in a group of their own, then the categories without
  // them, so no list is on the page twice. Every row is drawn the same way
  // and has the one switch of issue #105.
  protected catalogueSections_(): CatalogueSection[] {
    const groups = this.visibleCatalogue_();
    const out: CatalogueSection[] = [];
    const suggested = groups.flatMap(
        g => g.lists.filter(l => this.suggested_.has(l.id)));
    if (suggested.length) {
      out.push({category: SUGGESTED_SECTION, lists: suggested});
    }
    for (const group of groups) {
      const lists = group.lists.filter(l => !this.suggested_.has(l.id));
      if (lists.length) {
        out.push({category: group.category, lists});
      }
    }
    return out;
  }

  protected isSuggestedSection_(section: CatalogueSection): boolean {
    return section.category === SUGGESTED_SECTION;
  }

  // The card shows once, and only while a suggested list is still off: a user
  // who already turned them all on has nothing left to be asked.
  protected languageCardVisible_(): boolean {
    if (this.languageCardDismissed_) {
      return false;
    }
    return this.catalogue_.some(
        group => group.lists.some(
            l => !l.on && this.suggested_.has(l.id)));
  }

  protected onLanguageCardDismissClick_() {
    this.languageCardDismissed_ = true;
    this.browserProxy_.dismissLanguageCard().then(
        state => this.applyState_(state));
  }

  protected onLanguageCardReviewClick_() {
    // Clear a search that hides the suggestions, then go to the first one.
    this.catalogueQuery_ = '';
    this.updateComplete.then(() => {
      const group = this.shadowRoot.querySelector<HTMLElement>(
          `#catalogue-${SUGGESTED_SECTION}`);
      group?.scrollIntoView({block: 'start'});
      group?.querySelector<CrToggleElement>('cr-toggle')?.focus();
    });
  }

  protected onCatalogueSearchValueChanged_(e: CustomEvent<{value: string}>) {
    this.catalogueQuery_ = e.detail.value;
  }

  protected onCatalogueToggleChange_(e: Event) {
    const toggle = e.target as CrToggleElement;
    const id = toggle.dataset['id'];
    if (!id) {
      return;
    }
    this.listError_ = '';
    this.browserProxy_.setCatalogueList(id, toggle.checked).then(
        state => {
          this.applyState_(state);
          // A refused change leaves the list as it was: draw it that way.
          let on = false;
          for (const group of state.catalogue) {
            on = group.lists.find(l => l.id === id)?.on ?? on;
          }
          toggle.checked = on;
        },
        () => {
          toggle.checked = !toggle.checked;
          this.listError_ = loadTimeData.getString('aerieGuardErrorGeneric');
        });
  }

  protected listToggleLabel_(list: AerieGuardList): string {
    return loadTimeData.getStringF(
        'aerieGuardListToggleAria', this.listTitle_(list));
  }

  protected listUpdateLabel_(list: AerieGuardList): string {
    return loadTimeData.getStringF(
        list.status === 'failed' ? 'aerieGuardListRetryAria' :
                                   'aerieGuardListUpdateNowAria',
        this.listTitle_(list));
  }

  protected listUpdateButton_(list: AerieGuardList): string {
    return loadTimeData.getString(
        list.status === 'failed' ? 'aerieGuardListRetry' :
                                   'aerieGuardListUpdateNow');
  }

  protected onListToggleChange_(e: Event) {
    const toggle = e.target as CrToggleElement;
    const id = toggle.dataset['id'];
    if (!id) {
      return;
    }
    this.listError_ = '';
    this.browserProxy_.setListEnabled(id, toggle.checked).then(
        state => {
          this.applyState_(state);
          // A refused change leaves the list as it was: draw it that way.
          toggle.checked =
              state.lists.find(l => l.id === id)?.enabled ?? toggle.checked;
        },
        () => {
          this.listError_ = loadTimeData.getString('aerieGuardErrorGeneric');
        });
  }

  protected onListUpdateClick_(e: Event) {
    const id = (e.currentTarget as HTMLElement).dataset['id'];
    if (id) {
      this.browserProxy_.updateList(id).then(state => this.applyState_(state));
    }
  }

  protected canSaveCustom_(): boolean {
    return this.customDirty_ && !this.customSaving_;
  }

  // The counts are those of the saved text. They are "in use" only when the
  // entry is on and its last rebuild did not fail, as for the saved message.
  protected customSummaryText_(): string {
    const entry = this.lists_.find(l => l.id === 'custom');
    const inUse = !!entry && entry.enabled && !entry.errorCode;
    const {networkRules, hideRules, blockingRulesText, hidingRulesText} =
        this.customRules_;
    // The plural phrases come from the browser (ICU plural strings); the page
    // only picks which to show and joins them with a template.
    if (networkRules === 0 && hideRules === 0) {
      return loadTimeData.getString(
          inUse ? 'aerieGuardCustomSummaryNone' :
                  'aerieGuardCustomSummaryNoneOff');
    }
    const rules = networkRules > 0 && hideRules > 0 ?
        loadTimeData.getStringF(
            'aerieGuardCustomRulesJoin', blockingRulesText, hidingRulesText) :
        (networkRules > 0 ? blockingRulesText : hidingRulesText);
    return loadTimeData.getStringF(
        inUse ? 'aerieGuardCustomSummary' : 'aerieGuardCustomSummaryOff',
        rules);
  }

  protected issueLineText_(issue: AerieGuardCustomIssue): string {
    return loadTimeData.getStringF(
        'aerieGuardCustomIssueLine', issue.line.toLocaleString());
  }

  protected issuesMoreText_(): string {
    return loadTimeData.getStringF(
        'aerieGuardCustomIssuesMore',
        (this.customRules_.issueCount - this.customRules_.issues.length)
            .toLocaleString());
  }

  // The code is a fixed word of the handler ('too_large'); the page owns the
  // sentence. An unknown code gets the generic one.
  private codeText_(prefix: string, code: string): string {
    const key = prefix +
        code.split('_')
            .map(w => w.charAt(0).toUpperCase() + w.slice(1))
            .join('');
    return loadTimeData.valueExists(key) ?
        loadTimeData.getString(key) :
        loadTimeData.getString('aerieGuardErrorGeneric');
  }

  protected issueReasonText_(issue: AerieGuardCustomIssue): string {
    return this.codeText_('aerieGuardCustomReason', issue.reason);
  }

  protected onCustomInput_(e: Event) {
    this.customDraft_ = (e.target as HTMLTextAreaElement).value;
    this.customDirty_ = true;
    this.customSaved_ = false;
    this.customError_ = '';
  }

  protected onCustomSaveClick_() {
    if (!this.canSaveCustom_()) {
      return;
    }
    this.customSaving_ = true;
    this.customSaved_ = false;
    this.customError_ = '';
    this.browserProxy_.setCustomRules(this.customDraft_).then(
        state => {
          this.customSaving_ = false;
          if (state.customError) {
            // Nothing was saved: the text stays in the box to be fixed.
            this.customError_ =
                this.codeText_('aerieGuardCustomError', state.customError);
          } else {
            this.customDirty_ = false;
            // "In use" only when the entry is on and the engine rebuilt.
            const entry = state.lists.find(l => l.id === 'custom');
            this.customSaved_ = state.customRules.text !== '' && !!entry &&
                entry.enabled && !entry.errorCode;
          }
          this.applyState_(state);
        },
        () => {
          this.customSaving_ = false;
          this.customError_ = loadTimeData.getString('aerieGuardErrorGeneric');
        });
  }

  protected removeSiteLabel_(host: string): string {
    return loadTimeData.getStringF('aerieGuardRemoveSiteAria', host);
  }

  protected canAddSite_(): boolean {
    return this.newSite_.trim().length > 0;
  }

  protected onAutoUpdateChange_(e: Event) {
    const checked = (e.target as CrToggleElement).checked;
    this.browserProxy_.setAutoUpdate(checked).then(
        state => this.applyState_(state));
  }

  protected onDefaultLevelChange_(e: Event) {
    const level = (e.target as HTMLSelectElement).value;
    this.browserProxy_.setDefaultLevel(level).then(
        state => this.applyState_(state),
        // The browser refused the value. Show what it has.
        () => this.browserProxy_.getState().then(
            state => this.applyState_(state)));
  }

  protected onNewSiteValueChanged_(e: CustomEvent<{value: string}>) {
    this.newSite_ = e.detail.value;
    this.siteError_ = '';
  }

  protected onNewSiteKeydown_(e: KeyboardEvent) {
    if (e.key === 'Enter' && this.canAddSite_()) {
      this.onAddSiteClick_();
    }
  }

  protected onAddSiteClick_() {
    if (!this.canAddSite_()) {
      return;
    }
    this.setSiteBlockingOff_(this.newSite_.trim(), true);
  }

  protected onRemoveSiteClick_(e: Event) {
    const host = (e.currentTarget as HTMLElement).dataset['host'];
    if (host) {
      this.setSiteBlockingOff_(host, false);
    }
  }

  private setSiteBlockingOff_(host: string, off: boolean) {
    this.browserProxy_.setException(host, off).then(
        state => {
          this.applyState_(state);
          this.siteError_ = this.errorText_(state.exceptionError);
          if (!state.exceptionError && off) {
            this.newSite_ = '';
          }
        },
        // The browser refused the argument. Nothing changed.
        () => {
          this.siteError_ = loadTimeData.getString('aerieGuardErrorGeneric');
        });
  }

  private errorText_(code: string): string {
    switch (code) {
      case '':
        return '';
      case 'invalid_host':
        return loadTimeData.getString('aerieGuardErrorInvalidSite');
      case 'table_full':
        return loadTimeData.getString('aerieGuardErrorTooManySites');
      default:
        return loadTimeData.getString('aerieGuardErrorGeneric');
    }
  }

  // SettingsPlugin implementation.
  async searchContents(query: string) {
    const searchRequest = await getSearchManager().search(query, this);
    return searchRequest.getSearchResult();
  }
}

declare global {
  interface HTMLElementTagNameMap {
    'settings-aerie-guard-page': SettingsAerieGuardPageElement;
  }
}

customElements.define(
    SettingsAerieGuardPageElement.is, SettingsAerieGuardPageElement);
