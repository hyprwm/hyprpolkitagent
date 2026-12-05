#include "Engine.hpp"

using namespace I18n;
using namespace Hyprutils::I18n;

namespace {
    struct SEngine {
        CI18nEngine engine;
        std::string locale;

        SEngine();

        void reg(const std::string& locale, eI18nKeys key, std::string&& text) {
            engine.registerEntry(locale, key, std::move(text));
        }
    };

    SEngine::SEngine() {
        engine.setFallbackLocale("en_US");
        locale = engine.getSystemLocale().locale();

        // en_US (English)
        reg("en_US", TXT_KEY_TITLE, "Authentication Required");
        reg("en_US", TXT_KEY_FOR_USER, "for {user}");
        reg("en_US", TXT_KEY_PASSWORD, "Password");
        reg("en_US", TXT_KEY_ALLOW_ACTION, "Allow this action?");
        reg("en_US", TXT_KEY_CAPS_LOCK, "Caps Lock is on");
        reg("en_US", TXT_KEY_CONFIRM_HINT, "Authenticated. Confirm to allow this action.");
        reg("en_US", TXT_KEY_AUTH_FAILED, "Authentication failed");
        reg("en_US", TXT_KEY_CANCEL, "Cancel");
        reg("en_US", TXT_KEY_AUTHENTICATE, "Authenticate");
        reg("en_US", TXT_KEY_SHOW_DETAILS, "Show details");
        reg("en_US", TXT_KEY_HIDE_DETAILS, "Hide details");
        reg("en_US", TXT_KEY_DETAILS_ACTION, "Action");
        reg("en_US", TXT_KEY_DETAILS_VENDOR, "Vendor");

        // hu_HU (Hungarian)
        reg("hu_HU", TXT_KEY_TITLE, "Hitelesítés szükséges");
        reg("hu_HU", TXT_KEY_FOR_USER, "{user} nevében");
        reg("hu_HU", TXT_KEY_PASSWORD, "Jelszó");
        reg("hu_HU", TXT_KEY_ALLOW_ACTION, "Engedélyezi ezt a műveletet?");
        reg("hu_HU", TXT_KEY_CAPS_LOCK, "A Caps Lock be van kapcsolva");
        reg("hu_HU", TXT_KEY_CONFIRM_HINT, "Sikeres hitelesítés. Erősítse meg a művelet engedélyezését.");
        reg("hu_HU", TXT_KEY_AUTH_FAILED, "Sikertelen hitelesítés");
        reg("hu_HU", TXT_KEY_CANCEL, "Mégse");
        reg("hu_HU", TXT_KEY_AUTHENTICATE, "Hitelesítés");
        reg("hu_HU", TXT_KEY_SHOW_DETAILS, "Részletek megjelenítése");
        reg("hu_HU", TXT_KEY_HIDE_DETAILS, "Részletek elrejtése");
        reg("hu_HU", TXT_KEY_DETAILS_ACTION, "Művelet");
        reg("hu_HU", TXT_KEY_DETAILS_VENDOR, "Gyártó");
    }

    SEngine& engine() {
        static SEngine e;
        return e;
    }
}

std::string I18n::localize(eI18nKeys key, const translationVarMap& vars) {
    auto& e = engine();
    return e.engine.localizeEntry(e.locale, key, vars);
}
