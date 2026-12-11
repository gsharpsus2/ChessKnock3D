#include "ui_text.hpp"

#include <array>
#include <cstddef>
#include <string_view>

namespace ui {
namespace {

// One row per id: the texts in the order of Lang.
using Row = std::array<std::string_view, 2>;
#define CHESS3D_UI_ROW(name, ru, en) Row{ru, en},
constexpr std::array<Row, static_cast<std::size_t>(Id::Count)> kTexts = {CHESS3D_UI_TEXTS(CHESS3D_UI_ROW)};
#undef CHESS3D_UI_ROW

Lang& currentLanguage() {
    static Lang lang = Lang::Russian;
    return lang;
}

}  // namespace

Lang language() { return currentLanguage(); }

void setLanguage(Lang lang) { currentLanguage() = lang; }

QString text(Id id) {
    const std::string_view utf8 = kTexts[static_cast<std::size_t>(id)][static_cast<std::size_t>(currentLanguage())];
    return QString::fromUtf8(utf8.data(), static_cast<qsizetype>(utf8.size()));
}

}  // namespace ui
