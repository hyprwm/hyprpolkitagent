#include "Dialog.hpp"

#include "../core/Agent.hpp"
#include "../config/Config.hpp"

#include <hyprtoolkit/element/Rectangle.hpp>
#include <hyprtoolkit/element/RowLayout.hpp>
#include <hyprtoolkit/element/ColumnLayout.hpp>
#include <hyprtoolkit/element/Combobox.hpp>
#include <hyprtoolkit/element/ScrollArea.hpp>
#include <hyprtoolkit/types/SizeType.hpp>
#include <hyprtoolkit/types/FontTypes.hpp>
#include <hyprtoolkit/palette/Color.hpp>
#include <hyprtoolkit/core/Input.hpp>

#include <xkbcommon/xkbcommon-keysyms.h>
#include <unistd.h>
#include <print>

using namespace Hyprutils::Memory;
using namespace Hyprutils::Math;
using namespace Hyprtoolkit;

CDialog::CDialog(const CPolkitListener::SAuthRequest& req, CSharedPointer<IBackend> backend) : m_backend(backend), m_req(req) {
    build();
}

CDialog::~CDialog() {
    if (m_window)
        m_window->close();
}

void CDialog::show() {
    if (!m_window)
        return;
    m_window->open();
    if (m_passwordField)
        m_passwordField->focus();
}

void CDialog::close() {
    if (m_window) {
        m_window->close();
        m_window.reset();
    }
}

void CDialog::setPrompt(const std::string& text, bool echo) {
    std::string newPrompt = text;
    while (!newPrompt.empty() && (newPrompt.back() == ' ' || newPrompt.back() == '\t'))
        newPrompt.pop_back();
    if (!newPrompt.empty() && newPrompt.back() == ':')
        newPrompt.pop_back();
    while (!newPrompt.empty() && (newPrompt.back() == ' ' || newPrompt.back() == '\t'))
        newPrompt.pop_back();
    // pam's default prompt is untranslated when the helper runs without a locale
    if (newPrompt.empty() || newPrompt == "Password")
        newPrompt = I18n::localize(I18n::TXT_KEY_PASSWORD);

    // a real password prompt: pam wants typed input now, so reveal the field and button
    // if a preceding cue had hidden them. no-op when already visible (password-only auth).
    const bool firstPrompt = !m_sawPasswordPrompt;
    m_sawPasswordPrompt    = true;
    showPasswordField(true);

    // pam's first prompt can arrive after the user typed ahead (socket helper latency), so keep
    // the text on the first prompt when echo matches. a re-ask (FAILURE, identity switch) clears.
    const bool samePrompt = newPrompt == m_promptText && echo == m_promptEcho;
    const bool clean      = m_currentPassword.empty() ? samePrompt : (firstPrompt && echo == m_promptEcho);

    m_promptText = newPrompt;
    m_promptEcho = echo;

    if (clean) {
        if (m_passwordField)
            m_passwordField->focus();
        return;
    }

    if (!m_passwordField)
        return;

    m_currentPassword.clear();
    m_passwordField->rebuild()->placeholder(std::string{newPrompt})->commence();
    m_passwordField->setText(std::string{});
    m_passwordField->setPassword(!echo);
    if (m_authEnabled != canSubmit() && m_authButton) {
        m_authEnabled = canSubmit();
        m_authButton->setEnabled(m_authEnabled);
    }
    m_passwordField->focus();
}

bool CDialog::canSubmit() const {
    // an empty response makes pam_unix fail and lets pam move on to the next module
    // (e.g. face recognition). never while the field is hidden: pam is not asking then.
    return m_passwordVisible && (g_pConfigManager->get().allowEmptyPassword || !m_currentPassword.empty());
}

void CDialog::buildPasswordField() {
    const auto& cfg = g_pConfigManager->get();
    m_passwordField = CTextboxBuilder::begin()
                          ->placeholder(std::string{m_promptText})
                          ->password(!m_promptEcho)
                          ->eyeIcon(true)
                          ->multiline(false)
                          ->size({CDynamicSize::HT_SIZE_ABSOLUTE, CDynamicSize::HT_SIZE_ABSOLUTE, {(double)cfg.passwordFieldWidth, 36.0}})
                          ->onTextEdited([this](CSharedPointer<CTextboxElement>, const std::string& s) {
                              m_currentPassword     = s;
                              const bool nowEnabled = canSubmit();
                              if (nowEnabled != m_authEnabled && m_authButton) {
                                  m_authEnabled = nowEnabled;
                                  m_authButton->setEnabled(nowEnabled);
                              }
                              // keep the previous error visible until a new one arrives or the
                              // dialog closes. clearing on first keystroke produced a red flash
                              // because the helper restart resets the field, fires onTextEdited
                              // with an empty string, then again with the first typed char.
                          })
                          ->commence();
}

void CDialog::showStatus(CSharedPointer<IElement>& wrap, bool& shown, bool show) {
    if (!m_statusContainer || !wrap)
        return;
    if (show && !shown) {
        m_statusContainer->addChild(wrap);
        shown = true;
    } else if (!show && shown) {
        m_statusContainer->removeChild(wrap);
        shown = false;
    }
}

void CDialog::showPasswordField(bool show) {
    if (show == m_passwordVisible || !m_passwordWrap)
        return;
    m_passwordVisible = show;
    if (show) {
        m_passwordWrap->addChild(m_passwordField);
        if (m_btnRow && m_authButton)
            m_btnRow->addChild(m_authButton);
        m_passwordField->focus();
    } else {
        m_passwordWrap->removeChild(m_passwordField);
        if (m_btnRow && m_authButton)
            m_btnRow->removeChild(m_authButton);
    }
}

void CDialog::setInfo(const std::string& text) {
    // a pam cue (fingerprint reader, security key) that arrives before any password
    // prompt means pam is not asking for a password yet. hide the field until it does,
    // and reveal it only if pam falls back to a password prompt. matches polkit-gnome.
    if (!text.empty() && !m_sawPasswordPrompt)
        showPasswordField(false);
    if (m_infoLabel)
        m_infoLabel->setText(std::string{text});
    showStatus(m_infoWrap, m_infoShown, !text.empty());
}

void CDialog::askConfirm() {
    // pam is done, nothing left to type. keep only the button that confirms.
    showPasswordField(false);
    m_confirming = true;
    if (m_btnRow && m_authButton) {
        m_btnRow->addChild(m_authButton);
        m_authButton->setEnabled(true);
    }
    setInfo(I18n::localize(I18n::TXT_KEY_CONFIRM_HINT));
}

void CDialog::setError(const std::string& text) {
    if (m_errorLabel)
        m_errorLabel->setText(std::string{text});
    showStatus(m_errWrap, m_errShown, !text.empty());
}

void CDialog::build() {
    const auto&                                      cfg = g_pConfigManager->get();

    constexpr double                                 OUTER_GAP = 12.0;

    std::vector<std::pair<std::string, std::string>> fields;
    if (!m_req.actionId.empty())
        fields.emplace_back(I18n::localize(I18n::TXT_KEY_DETAILS_ACTION), m_req.actionId);
    if (!m_req.vendor.empty())
        fields.emplace_back(I18n::localize(I18n::TXT_KEY_DETAILS_VENDOR), m_req.vendor);
    if (!m_req.vendorUrl.empty())
        fields.emplace_back("URL", m_req.vendorUrl);
    for (const auto& [k, v] : m_req.details)
        fields.emplace_back(k, v);

    // the window is sized once for the details-expanded case and never resizes.
    // details start hidden; toggling them only fills space already reserved here.
    // so the details box is built and measured before the window exists.
    double extraForDetails = 0.0;
    if (cfg.showDetails && !fields.empty()) {
        constexpr double DETAILS_MARGIN     = 12.0;
        constexpr double MAX_DETAILS_HEIGHT = 200.0;

        auto             detailsBoxWrap = CRowLayoutBuilder::begin()->commence();
        detailsBoxWrap->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
        detailsBoxWrap->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);

        auto detailsBox = CRectangleBuilder::begin()
                              ->color([] { return g_pAgent->backend()->getPalette()->m_colors.alternateBase; })
                              ->rounding(g_pAgent->backend()->getPalette()->m_vars.bigRounding)
                              ->size(CDynamicSize{CDynamicSize::HT_SIZE_AUTO, CDynamicSize::HT_SIZE_AUTO, {}})
                              ->commence();

        auto detailsCol = CColumnLayoutBuilder::begin()->gap(4)->commence();
        detailsCol->setMargin(DETAILS_MARGIN);

        // rows get a fixed width so long values wrap and the box is never wider than the password field
        for (const auto& [key, val] : fields) {
            detailsCol->addChild(CTextBuilder::begin()
                                     ->text(key + ": " + val)
                                     ->fontSize({CFontSize::HT_FONT_SMALL})
                                     ->size({CDynamicSize::HT_SIZE_ABSOLUTE, CDynamicSize::HT_SIZE_AUTO, {(double)cfg.passwordFieldWidth - DETAILS_MARGIN * 2.0, 0.0}})
                                     ->noEllipsize(true)
                                     ->color([] { return g_pAgent->backend()->getPalette()->m_colors.text.darken(0.3); })
                                     ->commence());
        }

        detailsBox->addChild(detailsCol);
        detailsBoxWrap->addChild(detailsBox);
        m_detailsContainer = detailsBoxWrap;

        // not in a window yet, so this lays the box out at its natural size
        detailsBox->forceReposition();
        auto detailsSize = detailsBox->size();

        // too tall to reserve space for: scroll the rows inside the box
        if (detailsSize.y > MAX_DETAILS_HEIGHT) {
            detailsSize.y = MAX_DETAILS_HEIGHT;
            auto scroll =
                CScrollAreaBuilder::begin()->scrollY(true)->showScrollbar(true)->size({CDynamicSize::HT_SIZE_ABSOLUTE, CDynamicSize::HT_SIZE_ABSOLUTE, detailsSize})->commence();
            detailsBox->removeChild(detailsCol);
            scroll->addChild(detailsCol);
            detailsBox->addChild(scroll);
        }

        extraForDetails = detailsSize.y + OUTER_GAP;
    }
    // the window height is fixed before the message and command are built, so a wrapped line would
    // spill past it. measure the extra height each needs once wrapped and reserve it now, the same
    // way the details box above does.
    double extraForText = 0.0;
    {
        const auto palette      = g_pAgent->backend()->getPalette();
        auto       wrapOverflow = [](const std::string& s, CFontSize::eSizingBase base, double width, const std::string& family) -> double {
            if (s.empty())
                return 0.0;
            // a detached element lays out to nothing, so hang it off a positioned root before
            // forceReposition, the same shape the details box above measures.
            auto measure = [&](bool wrap) {
                auto b = CTextBuilder::begin()->text(std::string{s})->fontSize({base})->noEllipsize(true)->color([] { return g_pAgent->backend()->getPalette()->m_colors.text; });
                if (!family.empty())
                    b = b->fontFamily(std::string{family});
                if (wrap)
                    b = b->size({CDynamicSize::HT_SIZE_ABSOLUTE, CDynamicSize::HT_SIZE_AUTO, {width, 0.0}});
                auto col = CColumnLayoutBuilder::begin()->commence();
                col->addChild(b->commence());
                auto box = CRectangleBuilder::begin()->size(CDynamicSize{CDynamicSize::HT_SIZE_AUTO, CDynamicSize::HT_SIZE_AUTO, {}})->commence();
                box->addChild(col);
                auto root = CRowLayoutBuilder::begin()->commence();
                root->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
                root->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);
                root->addChild(box);
                box->forceReposition();
                return box->size().y;
            };
            const double extra = measure(true) - measure(false);
            return extra > 0.0 ? extra : 0.0;
        };

        const std::string msg = m_req.command.empty() ? m_req.message : I18n::localize(I18n::TXT_KEY_ALLOW_ACTION);
        extraForText += wrapOverflow(msg, CFontSize::HT_FONT_H3, (double)cfg.passwordFieldWidth, "");
        extraForText += wrapOverflow(m_req.command, CFontSize::HT_FONT_TEXT, (double)cfg.passwordFieldWidth, std::string{palette->m_vars.fontFamilyMonospace});
    }
    const double targetHeight = (double)cfg.windowHeight + extraForDetails + extraForText;

    // the toolkit opens a floating window at its minSize, so preferredSize alone was
    // ignored and the hard-coded 460 min pinned every dialog to 460 wide regardless of
    // window_width. pin the min to the configured width instead. never go narrower than
    // the password field needs, or it overflows the content column and renders invisible;
    // the column is 0.88 of the window minus the two 20px margins.
    double       winWidth   = (double)cfg.windowWidth;
    const double fieldFloor = ((double)cfg.passwordFieldWidth + 64.0) / 0.88; // 40 margins + 24 slack
    if (winWidth < fieldFloor)
        winWidth = fieldFloor;
    if (winWidth < 460.0)
        winWidth = 460.0;
    const double winMax = winWidth > 600.0 ? winWidth : 600.0;

    m_window = CWindowBuilder::begin()
                   ->preferredSize({winWidth, targetHeight})
                   ->minSize({winWidth, targetHeight})
                   ->maxSize({winMax, targetHeight})
                   ->appTitle(I18n::localize(I18n::TXT_KEY_TITLE))
                   ->appClass("hyprpolkitagent")
                   // inhibit compositor keybinds while the prompt is focused so a focus-cycle
                   // bind can't move keyboard off the dialog mid-password. no-ops where the
                   // compositor doesn't advertise the manager.
                   ->inhibitShortcuts(true)
                   ->commence();

    m_authEnabled = canSubmit();

    m_closeListener = m_window->m_events.closeRequest.listen([] { g_pAgent->cancel(); });

    m_keyListener = m_window->m_events.keyboardKey.listen([this](const Input::SKeyboardKeyEvent& ev) {
        const bool caps = ev.modMask & Input::HT_MODIFIER_CAPS;
        if (caps != m_capsLockOn) {
            m_capsLockOn = caps;
            if (m_capsLockLabel && caps)
                m_capsLockLabel->setText(I18n::localize(I18n::TXT_KEY_CAPS_LOCK));
            showStatus(m_capsWrap, m_capsShown, caps);
        }

        if (!ev.down || ev.repeat)
            return;
        if (ev.xkbKeysym == XKB_KEY_Return || ev.xkbKeysym == XKB_KEY_KP_Enter) {
            if (m_confirming)
                g_pAgent->confirm();
            else if (canSubmit())
                g_pAgent->submitPassword(m_currentPassword);
        } else if (ev.xkbKeysym == XKB_KEY_Escape) {
            g_pAgent->cancel();
        }
    });

    m_window->m_rootElement->addChild(CRectangleBuilder::begin()->color([] { return g_pAgent->backend()->getPalette()->m_colors.background; })->commence());

    auto outer = CColumnLayoutBuilder::begin()->size({CDynamicSize::HT_SIZE_PERCENT, CDynamicSize::HT_SIZE_AUTO, {0.88F, 0.0F}})->gap(OUTER_GAP)->commence();
    outer->setMargin(20);
    outer->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
    outer->setPositionFlag(IElement::HT_POSITION_FLAG_CENTER, true);
    m_window->m_rootElement->addChild(outer);

    {
        auto wrap = CRowLayoutBuilder::begin()->commence();
        wrap->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
        wrap->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);
        wrap->addChild(CTextBuilder::begin()
                           ->text(I18n::localize(I18n::TXT_KEY_TITLE))
                           ->fontSize({CFontSize::HT_FONT_H2})
                           ->color([] { return g_pAgent->backend()->getPalette()->m_colors.text; })
                           ->commence());
        outer->addChild(wrap);
    }

    {
        auto wrap = CRowLayoutBuilder::begin()->commence();
        wrap->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
        wrap->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);

        if (m_req.identities.size() > 1) {
            auto                     cb = CComboboxBuilder::begin();
            std::vector<std::string> items;
            for (const auto& id : m_req.identities)
                items.push_back(id.display);
            cb->items(std::move(items));
            const std::string preferred = "unix-user:" + std::to_string(::geteuid());
            int               sel       = 0;
            for (size_t i = 0; i < m_req.identities.size(); i++) {
                if (m_req.identities[i].raw == preferred) {
                    sel = (int)i;
                    break;
                }
            }
            cb->currentItem((size_t)sel);
            cb->onChanged([this](CSharedPointer<CComboboxElement>, size_t idx) {
                if (idx < m_req.identities.size())
                    g_pAgent->selectIdentity(m_req.identities[idx].raw);
            });
            wrap->addChild(cb->commence());
        } else {
            const std::string display = m_req.identities.empty() ? "" : m_req.identities[0].display;
            wrap->addChild(CTextBuilder::begin()
                               ->text(I18n::localize(I18n::TXT_KEY_FOR_USER, {{"user", display}}))
                               ->fontSize({CFontSize::HT_FONT_SMALL})
                               ->clampSize({(double)cfg.passwordFieldWidth, -1.0})
                               ->color([] { return g_pAgent->backend()->getPalette()->m_colors.text.darken(0.3); })
                               ->commence());
        }
        outer->addChild(wrap);
    }

    {
        std::string msg = m_req.message;
        if (!m_req.command.empty())
            msg = I18n::localize(I18n::TXT_KEY_ALLOW_ACTION);

        auto wrap = CRowLayoutBuilder::begin()->commence();
        wrap->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
        wrap->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);
        // wrap instead of ellipsizing so a long message stays readable; the window was grown for it
        wrap->addChild(CTextBuilder::begin()
                           ->text(std::string{msg})
                           ->fontSize({CFontSize::HT_FONT_H3})
                           ->size({CDynamicSize::HT_SIZE_ABSOLUTE, CDynamicSize::HT_SIZE_AUTO, {(double)cfg.passwordFieldWidth, 0.0}})
                           ->noEllipsize(true)
                           ->color([] { return g_pAgent->backend()->getPalette()->m_colors.text; })
                           ->commence());
        outer->addChild(wrap);
    }

    if (!m_req.command.empty()) {
        auto wrap = CRowLayoutBuilder::begin()->commence();
        wrap->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
        wrap->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);

        const std::string cmd     = m_req.command;
        const auto        palette = g_pAgent->backend()->getPalette();
        auto       box     = CRectangleBuilder::begin()
                       ->color([] { return g_pAgent->backend()->getPalette()->m_colors.alternateBase; })
                       ->rounding(palette->m_vars.bigRounding)
                       ->size(CDynamicSize{CDynamicSize::HT_SIZE_AUTO, CDynamicSize::HT_SIZE_AUTO, {}})
                       ->commence();

        auto inner = CRowLayoutBuilder::begin()->gap(0)->commence();
        inner->setMargin(12);
        inner->addChild(CTextBuilder::begin()
                            ->text(std::string{"$ "})
                            ->fontFamily(std::string{palette->m_vars.fontFamilyMonospace})
                            ->color([] { return g_pAgent->backend()->getPalette()->m_colors.accent; })
                            ->commence());
        inner->addChild(CTextBuilder::begin()
                            ->text(std::string{cmd})
                            ->fontFamily(std::string{palette->m_vars.fontFamilyMonospace})
                            ->size({CDynamicSize::HT_SIZE_ABSOLUTE, CDynamicSize::HT_SIZE_AUTO, {(double)cfg.passwordFieldWidth, 0.0}})
                            ->noEllipsize(true)
                            ->color([] { return g_pAgent->backend()->getPalette()->m_colors.text; })
                            ->commence());
        box->addChild(inner);
        wrap->addChild(box);
        outer->addChild(wrap);
    }

    {
        auto wrap = CRowLayoutBuilder::begin()->commence();
        wrap->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
        wrap->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);
        buildPasswordField();
        wrap->addChild(m_passwordField);
        outer->addChild(wrap);
        // kept as a member so the field can be pulled out and put back while a
        // fingerprint or security key is pending (see showPasswordField).
        m_passwordWrap = wrap;
    }

    // wraps are only attached when their label has text, so empty labels reserve no space
    {
        auto statusCol = CColumnLayoutBuilder::begin()->gap(4)->commence();
        statusCol->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
        statusCol->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);
        outer->addChild(statusCol);
        m_statusContainer = statusCol;

        auto makeWrap = [](CSharedPointer<CTextElement> label) {
            auto w = CRowLayoutBuilder::begin()->commence();
            w->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
            w->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);
            w->addChild(label);
            return w;
        };

        m_capsLockLabel = CTextBuilder::begin()->text(std::string{""})->fontSize({CFontSize::HT_FONT_SMALL})->color([] { return CHyprColor{1.0F, 0.75F, 0.2F, 1.F}; })->commence();
        m_errorLabel    = CTextBuilder::begin()->text(std::string{""})->color([] { return CHyprColor{0.9F, 0.4F, 0.4F, 1.F}; })->commence();
        m_infoLabel     = CTextBuilder::begin()->text(std::string{""})->color([] { return g_pAgent->backend()->getPalette()->m_colors.text.darken(0.4); })->commence();

        m_capsWrap = makeWrap(m_capsLockLabel);
        m_errWrap  = makeWrap(m_errorLabel);
        m_infoWrap = makeWrap(m_infoLabel);
    }

    {
        auto btnRow = CRowLayoutBuilder::begin()->gap(10)->commence();
        btnRow->setMargin(8);
        btnRow->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
        btnRow->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);

        btnRow->addChild(
            CButtonBuilder::begin()->label(I18n::localize(I18n::TXT_KEY_CANCEL))->noBorder(true)->noBg(true)->onMainClick([](CSharedPointer<CButtonElement>) { g_pAgent->cancel(); })->commence());

        m_authButton = CButtonBuilder::begin()
                           ->label(I18n::localize(I18n::TXT_KEY_AUTHENTICATE))
                           ->enabled(m_authEnabled)
                           ->onMainClick([this](CSharedPointer<CButtonElement>) {
                               if (m_confirming)
                                   g_pAgent->confirm();
                               else if (canSubmit())
                                   g_pAgent->submitPassword(m_currentPassword);
                           })
                           ->commence();
        btnRow->addChild(m_authButton);
        outer->addChild(btnRow);
        m_btnRow = btnRow;
    }

    if (m_detailsContainer) {
        auto detailsWrap = CRowLayoutBuilder::begin()->commence();
        detailsWrap->setPositionMode(IElement::HT_POSITION_ABSOLUTE);
        detailsWrap->setPositionFlag(IElement::HT_POSITION_FLAG_HCENTER, true);

        m_detailsButton = CButtonBuilder::begin()
                              ->label(I18n::localize(I18n::TXT_KEY_SHOW_DETAILS))
                              ->noBorder(true)
                              ->noBg(true)
                              ->fontSize({CFontSize::HT_FONT_SMALL})
                              ->onMainClick([this](CSharedPointer<CButtonElement>) {
                                  m_detailsVisible = !m_detailsVisible;
                                  if (m_detailsVisible)
                                      m_detailsParent->addChild(m_detailsContainer);
                                  else
                                      m_detailsParent->removeChild(m_detailsContainer);
                                  m_detailsButton->rebuild()->label(I18n::localize(m_detailsVisible ? I18n::TXT_KEY_HIDE_DETAILS : I18n::TXT_KEY_SHOW_DETAILS))->commence();
                              })
                              ->commence();
        detailsWrap->addChild(m_detailsButton);
        outer->addChild(detailsWrap);

        m_detailsParent = outer;
    }

    if (m_passwordField)
        m_passwordField->focus();
}
