#pragma once

#include <hyprutils/i18n/I18nEngine.hpp>

#include <cstdint>
#include <string>

namespace I18n {

    enum eI18nKeys : uint8_t {
        TXT_KEY_TITLE = 0,
        TXT_KEY_FOR_USER,
        TXT_KEY_PASSWORD,
        TXT_KEY_ALLOW_ACTION,
        TXT_KEY_CAPS_LOCK,
        TXT_KEY_CONFIRM_HINT,
        TXT_KEY_AUTH_FAILED,
        TXT_KEY_CANCEL,
        TXT_KEY_AUTHENTICATE,
        TXT_KEY_SHOW_DETAILS,
        TXT_KEY_HIDE_DETAILS,
        TXT_KEY_DETAILS_ACTION,
        TXT_KEY_DETAILS_VENDOR,
    };

    std::string localize(eI18nKeys key, const Hyprutils::I18n::translationVarMap& vars = {});
}
