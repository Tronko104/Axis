#include "CommandPalette.hpp"

#include "DashboardUI.hpp"
#include "Menu.hpp"
#include "../Core/Config.hpp"
#include "../Hacks/Hacks.hpp"

#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace axis::ui::commands {

using core::Config;

namespace {

enum class Kind { Toggle, Section, Action };

enum ActionId : int {
    ActionUndo = 0,
    ActionDisableAll,
    ActionSettings,
    ActionClearSearch,
    ActionClose,
};

struct Item {
    Kind kind = Kind::Toggle;
    std::string label;
    std::string context;
    std::string key;
    Menu::Section section = Menu::Section::Home;
    int action = 0;
    int score = 0;
};

struct State {
    bool open = false;
    std::string query;
    std::vector<Item> all;
    std::vector<Item> view;
    int selected = 0;
    std::string lastQuery = "\x01";
    double flashUntil = 0.0;
    std::string flash;
};

State s;

char const* kSectionNames[] = {
    "Home", "Gameplay", "Speedhack", "Bot", "Cosmetic",
    "Creator", "Bypass", "Interface", "Keybinds"
};

std::string toLower(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool isAcronym(std::string const& w) {
    static const char* kAcr[] = { "fps", "tps", "cps", "ui", "hud", "p1", "p2", "id", "cbf", "ms" };
    for (auto const* a : kAcr) {
        if (w == a) return true;
    }
    return false;
}

std::string prettify(std::string word) {
    for (char& c : word) {
        if (c == '_') c = ' ';
    }
    if (isAcronym(word)) {
        for (char& c : word) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return word;
    }
    bool cap = true;
    for (char& c : word) {
        if (c == ' ') { cap = true; continue; }
        if (cap) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            cap = false;
        }
    }
    return word;
}

std::vector<std::string> splitKey(std::string const& key) {
    std::vector<std::string> parts;
    std::string cur;
    for (char c : key) {
        if (c == '.') {
            parts.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) parts.push_back(cur);
    return parts;
}

std::string groupForRoot(std::string const& root) {
    if (root == "level") return "Gameplay";
    if (root == "cosmetic") return "Cosmetic";
    if (root == "cheat_safety") return "Safety";
    if (root == "speedhack") return "Speedhack";
    if (root == "display") return "Display";
    if (root == "status") return "HUD";
    if (root == "replay") return "Bot";
    if (root == "creator") return "Creator";
    if (root == "interface") return "Interface";
    if (root == "bypass") return "Bypass";
    if (root == "bot") return "Bot";
    return prettify(root);
}

int matchScore(std::string const& needle, std::string const& hay) {
    if (needle.empty()) return 1;
    int score = 0;
    int from = 0;
    int last = -2;
    for (char nc : needle) {
        size_t found = std::string::npos;
        for (size_t i = static_cast<size_t>(from); i < hay.size(); ++i) {
            if (hay[i] == nc) { found = i; break; }
        }
        if (found == std::string::npos) return -1;
        score += 2;
        if (static_cast<int>(found) == last + 1) score += 4;
        if (found == 0 || hay[found - 1] == ' ' || hay[found - 1] == '.') score += 6;
        last = static_cast<int>(found);
        from = static_cast<int>(found) + 1;
    }
    score -= static_cast<int>(hay.size()) / 10;
    return score;
}

void buildCatalog() {
    s.all.clear();

    for (int i = 0; i < static_cast<int>(Menu::Section::Count); ++i) {
        Item it;
        it.kind = Kind::Section;
        it.label = kSectionNames[i];
        it.context = "Go to section";
        it.section = static_cast<Menu::Section>(i);
        s.all.push_back(std::move(it));
    }

    struct ActionDef { char const* label; char const* context; int id; };
    static ActionDef const kActions[] = {
        { "Undo last change",    "Ctrl Z",   ActionUndo },
        { "Disable all cheats",  "Safety",   ActionDisableAll },
        { "Open Axis settings",  "Shell",    ActionSettings },
        { "Clear search filter", "Shell",    ActionClearSearch },
        { "Close menu",          "Tab",      ActionClose },
    };
    for (auto const& def : kActions) {
        Item it;
        it.kind = Kind::Action;
        it.label = def.label;
        it.context = def.context;
        it.action = def.id;
        s.all.push_back(std::move(it));
    }

    for (auto const& key : Config::get().boolKeys()) {
        // Dashboard's own transient state is not a feature toggle.
        if (key.rfind("home.", 0) == 0) continue;
        auto parts = splitKey(key);
        if (parts.empty()) continue;

        Item it;
        it.kind = Kind::Toggle;
        it.key = key;
        it.label = prettify(parts.back());
        std::string group = groupForRoot(parts.front());
        if (parts.size() > 2) {
            it.context = group + " \xE2\x80\xBA " + prettify(parts[parts.size() - 2]);
        } else {
            it.context = group;
        }
        s.all.push_back(std::move(it));
    }
}

void rebuildView() {
    std::string needle = toLower(s.query);
    s.view.clear();
    if (needle.empty()) {
        s.lastQuery = s.query;
        s.selected = 0;
        return;
    }
    for (auto const& it : s.all) {
        std::string hay = toLower(it.label + " " + it.context + " " + it.key);
        int score = matchScore(needle, hay);
        if (score < 0) continue;
        Item copy = it;
        copy.score = score + (it.kind == Kind::Toggle ? 0 : 8);
        s.view.push_back(std::move(copy));
    }
    std::stable_sort(s.view.begin(), s.view.end(),
                     [](Item const& a, Item const& b) { return a.score > b.score; });
    if (static_cast<int>(s.view.size()) > 60) {
        s.view.resize(60);
    }
    s.selected = std::clamp(s.selected, 0, std::max(0, static_cast<int>(s.view.size()) - 1));
    s.lastQuery = s.query;
}

void flash(std::string const& text) {
    s.flash = text;
    s.flashUntil = ImGui::GetTime() + 2.2;
}

void runToggle(Item const& it) {
    auto& cfg = Config::get();
    bool value = cfg.getBool(it.key, false);
    cfg.setBool(it.key, !value);
    cfg.markDirty();
    flash(std::string(it.label) + (value ? " disabled" : " enabled"));
}

void runAction(int id) {
    auto& cfg = Config::get();
    switch (id) {
        case ActionUndo: {
            if (cfg.journal().empty()) {
                flash("Nothing to undo");
                break;
            }
            auto const& last = cfg.journal().back();
            std::string label = last.key;
            auto parts = splitKey(last.key);
            if (!parts.empty()) label = prettify(parts.back());
            cfg.undoLastChange();
            flash("Undid " + label);
            break;
        }
        case ActionDisableAll:
            cfg.disableAllFlaggedCheats();
            flash("All cheats disabled");
            break;
        case ActionSettings:
            Menu::get().openSettings();
            close();
            break;
        case ActionClearSearch:
            cfg.setString("home.search", "");
            ImGui::ClearActiveID();
            close();
            break;
        case ActionClose:
            close();
            Menu::get().closeMenu();
            break;
        default:
            break;
    }
}

void activate(Item const& it) {
    switch (it.kind) {
        case Kind::Toggle:
            runToggle(it);
            break;
        case Kind::Section:
            Menu::get().setSection(it.section);
            Config::get().setString("home.search", "");
            close();
            break;
        case Kind::Action:
            runAction(it.action);
            break;
    }
}

} // namespace

void open() {
    if (s.open) return;
    s.open = true;
    s.query.clear();
    s.lastQuery = "\x01";
    s.selected = 0;
    s.flashUntil = 0.0;
    s.flash.clear();
    if (s.all.empty()) buildCatalog();
    rebuildView();
    ImGui::ClearActiveID();
}

void close() {
    s.open = false;
    s.query.clear();
    s.lastQuery = "\x01";
}

void toggle() {
    if (s.open) {
        close();
    } else {
        open();
    }
}

bool isOpen() {
    return s.open;
}

void draw(float scale, float alpha) {
    if (!s.open) return;
    ImGuiIO& io = ImGui::GetIO();

    // ---- input -----------------------------------------------------------
    bool queryChanged = false;
    for (ImWchar c : io.InputQueueCharacters) {
        if (c >= 32 && c < 127) {
            s.query.push_back(static_cast<char>(c));
            queryChanged = true;
        }
    }
    io.InputQueueCharacters.clear();

    if (!s.query.empty() && ImGui::IsKeyPressed(ImGuiKey_Backspace, true)) {
        s.query.pop_back();
        queryChanged = true;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        close();
        return;
    }

    if (queryChanged || s.lastQuery != s.query) {
        rebuildView();
    }

    bool emptyQuery = s.query.empty();
    int total = emptyQuery ? 0 : static_cast<int>(s.view.size());

    int step = 0;
    if (!emptyQuery && total > 0) {
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) step = 1;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)) step = -1;
        if (step != 0) {
            s.selected = (s.selected + step + total) % total;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) ||
            ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)) {
            activate(s.view[s.selected]);
            if (!s.open) return;
        }
    }

    // ---- chrome ----------------------------------------------------------
    float pad = 14.0f * scale;
    float rowH = 42.0f * scale;
    int maxRows = 8;
    float headH = 52.0f * scale;
    float footH = 30.0f * scale;
    std::string flashText = (ImGui::GetTime() < s.flashUntil) ? s.flash : std::string();
    float extraFlash = flashText.empty() ? 0.0f : 22.0f * scale;

    float winW = std::min(660.0f * scale, io.DisplaySize.x - 32.0f * scale);
    float rowsH = rowH * static_cast<float>(maxRows);
    float winH = headH + rowsH + footH + extraFlash + pad * 2.0f;
    winH = std::min(winH, io.DisplaySize.y - 40.0f * scale);

    ImVec2 pos((io.DisplaySize.x - winW) * 0.5f, io.DisplaySize.y * 0.09f);

    ImDrawList* fg = ImGui::GetForegroundDrawList();
    fg->AddRectFilled(ImVec2(0.0f, 0.0f), io.DisplaySize,
                      dash::withAlpha(IM_COL32(4, 5, 9, 255), 0.72f * alpha));

    ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(winW, winH), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 18.0f * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, dash::col4(dash::withAlpha(dash::sidebarCol(), alpha)));
    ImGui::PushStyleColor(ImGuiCol_Border, dash::col4(dash::withAlpha(dash::borderCol(), alpha)));

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                             ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;

    bool closedNow = false;
    if (ImGui::Begin("##axis_command_palette", nullptr, flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImVec2 origin = ImGui::GetWindowPos();
        ImFont* font = ImGui::GetFont();
        float fontSize = ImGui::GetFontSize();
        ImU32 acc = dash::accentCol();
        ImU32 txt = dash::textCol();
        ImU32 dim = dash::textDimCol();

        // Header: command glyph + query + caret
        float glyphSz = 15.0f * scale;
        dash::drawIcon(dl, dash::IconCommand,
                       ImVec2(origin.x + pad + 10.0f * scale, origin.y + pad + headH * 0.5f - 4.0f * scale),
                       glyphSz, dash::withAlpha(acc, alpha));

        float textX = origin.x + pad + 30.0f * scale;
        float textY = origin.y + pad + (headH - fontSize) * 0.5f - 2.0f * scale;
        if (emptyQuery) {
            dl->AddText(font, fontSize, ImVec2(textX, textY), dash::withAlpha(dim, 0.85f * alpha),
                        "Search features, sections, settings...");
            float caretA = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 6.0f));
            dl->AddRectFilled(ImVec2(textX - 2.0f * scale, textY - 1.0f),
                              ImVec2(textX, textY + fontSize + 1.0f), dash::withAlpha(acc, caretA * alpha));
        } else {
            dl->AddText(font, fontSize, ImVec2(textX, textY), dash::withAlpha(txt, alpha), s.query.c_str());
            float qw = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, s.query.c_str()).x;
            float caretA = 0.35f + 0.65f * (0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 6.0f));
            dl->AddRectFilled(ImVec2(textX + qw + 2.0f * scale, textY - 1.0f),
                              ImVec2(textX + qw + 3.4f * scale, textY + fontSize + 1.0f),
                              dash::withAlpha(acc, caretA * alpha));
        }

        // Esc hint chip
        {
            char const* escTxt = "ESC";
            float sz = std::max(9.5f, fontSize * 0.72f);
            float tw = font->CalcTextSizeA(sz, FLT_MAX, 0.0f, escTxt).x;
            float cw = tw + 12.0f * scale;
            float ch = sz + 7.0f * scale;
            ImVec2 cMax(origin.x + winW - pad, origin.y + pad + (headH - ch) * 0.5f + 2.0f * scale);
            ImVec2 cMin(cMax.x - cw, cMax.y - ch);
            dl->AddRectFilled(cMin, cMax, dash::withAlpha(dash::surfaceHighCol(), 0.7f * alpha), 5.0f * scale);
            dl->AddText(font, sz, ImVec2(cMin.x + 6.0f * scale, cMin.y + (ch - sz) * 0.5f),
                        dash::withAlpha(dim, alpha), escTxt);
        }

        dl->AddLine(ImVec2(origin.x + 1.0f, origin.y + pad + headH - 4.0f * scale),
                    ImVec2(origin.x + winW - 1.0f, origin.y + pad + headH - 4.0f * scale),
                    dash::withAlpha(dash::borderCol(), 0.85f * alpha), 1.0f);

        // ---- rows --------------------------------------------------------
        float rowsViewH = std::max(40.0f * scale,
                                   std::min(rowsH, winH - headH - footH - pad * 2.0f - extraFlash));
        ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + pad + headH));
        ImGui::BeginChild("##axis_palette_rows", ImVec2(winW, rowsViewH), false,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

        auto drawRowChrome = [&](ImVec2 p, float w, bool selected, bool hovered) {
            if (selected || hovered) {
                dl->AddRectFilled(p, ImVec2(p.x + w, p.y + rowH - 2.0f * scale),
                                  dash::withAlpha(acc, (selected ? 0.13f : 0.06f) * alpha),
                                  9.0f * scale);
            }
            if (selected) {
                dl->AddRectFilled(ImVec2(p.x + 1.0f * scale, p.y + 8.0f * scale),
                                  ImVec2(p.x + 3.0f * scale, p.y + rowH - 10.0f * scale),
                                  dash::withAlpha(acc, alpha), 2.0f * scale);
            }
        };

        auto drawRowBody = [&](ImVec2 p, float w, char const* label, std::string const& context,
                               bool isBool, bool value, bool selected) {
            float x = p.x + 12.0f * scale;
            float midY = p.y + (rowH - 2.0f * scale) * 0.5f;

            if (isBool) {
                float dotR = 3.4f * scale;
                dl->AddCircle(ImVec2(x + dotR, midY), dotR,
                              dash::withAlpha(value ? acc : dash::withAlpha(txt, 0.22f), alpha), 12,
                              std::max(1.0f, 1.4f * scale));
                if (value) dl->AddCircleFilled(ImVec2(x + dotR, midY), dotR * 0.55f,
                                               dash::withAlpha(acc, alpha), 10);
                x += dotR * 2.0f + 12.0f * scale;
            } else {
                dash::drawIcon(dl, dash::IconChevron, ImVec2(x + 4.0f * scale, midY), 10.0f * scale,
                               dash::withAlpha(selected ? acc : dim, alpha));
                x += 22.0f * scale;
            }

            float pillW = 0.0f;
            if (isBool) {
                pillW = 34.0f * scale;
                char const* stateTxt = value ? "ON" : "OFF";
                float sz = std::max(9.0f, fontSize * 0.70f);
                float pw = font->CalcTextSizeA(sz, FLT_MAX, 0.0f, stateTxt).x + 14.0f * scale;
                float ph = sz + 8.0f * scale;
                ImVec2 pMax(p.x + w - 12.0f * scale, midY + ph * 0.5f);
                ImVec2 pMin(pMax.x - pw, pMax.y - ph);
                dl->AddRectFilled(pMin, pMax,
                                  dash::withAlpha(value ? acc : dash::surfaceHighCol(),
                                                  (value ? 0.20f : 0.55f) * alpha), ph * 0.5f);
                if (value) {
                    dl->AddRect(pMin, pMax, dash::withAlpha(acc, 0.45f * alpha), ph * 0.5f);
                }
                dl->AddText(font, sz, ImVec2(pMin.x + 7.0f * scale, pMin.y + (ph - sz) * 0.5f),
                            dash::withAlpha(value ? acc : dim, alpha), stateTxt);
                pillW = pw + 10.0f * scale;
            }

            float labelMax = w - (x - p.x) - pillW - 20.0f * scale;
            std::string shown = label;
            if (font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, shown.c_str()).x > labelMax) {
                while (!shown.empty() &&
                       font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, (shown + "...").c_str()).x > labelMax) {
                    shown.pop_back();
                }
                shown += "...";
            }
            dl->AddText(font, fontSize, ImVec2(x, midY - fontSize * 0.5f),
                        dash::withAlpha((isBool && value) ? acc : txt, alpha), shown.c_str());

            if (!context.empty() && pillW == 0.0f) {
                float sz = std::max(9.5f, fontSize * 0.74f);
                float cw = font->CalcTextSizeA(sz, FLT_MAX, 0.0f, context.c_str()).x;
                dl->AddText(font, sz, ImVec2(p.x + w - cw - 12.0f * scale, midY - sz * 0.5f),
                            dash::withAlpha(dim, 0.9f * alpha), context.c_str());
            }
        };

        if (emptyQuery) {
            auto& cfg = Config::get();
            float w = ImGui::GetContentRegionAvail().x;
            ImVec2 p = ImGui::GetCursorScreenPos();

            float sz = std::max(9.5f, fontSize * 0.72f);
            dl->AddText(font, sz, ImVec2(p.x + 12.0f * scale, p.y + 4.0f * scale),
                        dash::withAlpha(dim, 0.95f * alpha), "RECENT CHANGES");
            ImGui::Dummy(ImVec2(w, 22.0f * scale));

            auto const& journal = cfg.journal();
            int shownJournal = 0;
            for (int i = static_cast<int>(journal.size()) - 1; i >= 0 && shownJournal < 4; --i, ++shownJournal) {
                auto const& rec = journal[static_cast<size_t>(i)];
                auto parts = splitKey(rec.key);
                std::string label = parts.empty() ? rec.key : prettify(parts.back());
                ImVec2 rp = ImGui::GetCursorScreenPos();
                ImGui::PushID(i + 7000);
                bool clicked = ImGui::InvisibleButton("##recent", ImVec2(w, rowH));
                bool hovered = ImGui::IsItemHovered();
                ImGui::PopID();
                drawRowChrome(rp, w, false, hovered);
                float x = rp.x + 12.0f * scale;
                float midY = rp.y + (rowH - 2.0f * scale) * 0.5f;
                dash::drawIcon(dl, dash::IconUndo, ImVec2(x + 6.0f * scale, midY), 11.0f * scale,
                               dash::withAlpha(hovered ? acc : dim, alpha));
                dl->AddText(font, fontSize, ImVec2(x + 22.0f * scale, midY - fontSize * 0.5f),
                            dash::withAlpha(txt, alpha), label.c_str());
                char const* stateTxt = rec.after ? "ON" : "OFF";
                float stSz = std::max(9.0f, fontSize * 0.70f);
                float cw = font->CalcTextSizeA(stSz, FLT_MAX, 0.0f, stateTxt).x;
                dl->AddText(font, stSz, ImVec2(rp.x + w - cw - 14.0f * scale, midY - stSz * 0.5f),
                            dash::withAlpha(hovered ? acc : dim, alpha), stateTxt);
                if (clicked) {
                    cfg.revertChange(static_cast<size_t>(i));
                    flash("Reverted " + label);
                    break;
                }
            }
            if (journal.empty()) {
                float cy = ImGui::GetCursorScreenPos().y;
                dl->AddText(font, fontSize * 0.92f,
                            ImVec2(ImGui::GetCursorScreenPos().x + 12.0f * scale, cy - 2.0f * scale),
                            dash::withAlpha(dim, 0.8f * alpha),
                            "No changes yet. Toggle anything and it will show up here.");
                ImGui::Dummy(ImVec2(w, rowH * 0.9f));
            }

            auto const& favs = cfg.getFavorites();
            if (!favs.empty()) {
                ImVec2 fp = ImGui::GetCursorScreenPos();
                dl->AddText(font, sz, ImVec2(fp.x + 12.0f * scale, fp.y + 8.0f * scale),
                            dash::withAlpha(dim, 0.95f * alpha), "PINNED");
                ImGui::Dummy(ImVec2(w, 26.0f * scale));
                int shownFav = 0;
                for (auto const& fav : favs) {
                    if (shownFav++ >= 4) break;
                    ImVec2 rp = ImGui::GetCursorScreenPos();
                    ImGui::PushID(fav.key.c_str());
                    bool clicked = ImGui::InvisibleButton("##fav", ImVec2(w, rowH));
                    bool hovered = ImGui::IsItemHovered();
                    ImGui::PopID();
                    bool value = cfg.getBool(fav.key, false);
                    drawRowChrome(rp, w, false, hovered);
                    drawRowBody(rp, w, fav.label.c_str(), "", true, value, hovered);
                    if (clicked) {
                        runToggle(Item{ Kind::Toggle, fav.label, "", fav.key });
                    }
                }
            }
        } else if (s.view.empty()) {
            ImGui::Dummy(ImVec2(10.0f, 14.0f * scale));
            dl->AddText(font, fontSize, ImVec2(ImGui::GetCursorScreenPos().x + 14.0f * scale,
                                              ImGui::GetCursorScreenPos().y),
                        dash::withAlpha(dim, alpha), "Nothing matches that search.");
            ImGui::Dummy(ImVec2(10.0f, rowH));
        } else {
            float w = ImGui::GetContentRegionAvail().x;
            int first = std::clamp(s.selected - maxRows + 1, 0, std::max(0, total - maxRows));
            for (int i = first; i < total && i < first + maxRows; ++i) {
                Item const& it = s.view[static_cast<size_t>(i)];
                ImVec2 rp = ImGui::GetCursorScreenPos();
                ImGui::PushID(i);
                bool clicked = ImGui::InvisibleButton("##row", ImVec2(w, rowH));
                bool hovered = ImGui::IsItemHovered();
                ImGui::PopID();
                bool selected = (i == s.selected);
                if (hovered) s.selected = i;
                drawRowChrome(rp, w, selected, hovered);
                bool isBool = (it.kind == Kind::Toggle);
                bool value = isBool && Config::get().getBool(it.key, false);
                drawRowBody(rp, w, it.label.c_str(), it.context, isBool, value, selected);
                if (clicked) {
                    activate(it);
                    if (!s.open) { closedNow = true; break; }
                }
            }
        }

        ImGui::EndChild();

        // ---- footer ------------------------------------------------------
        ImDrawList* fdl = ImGui::GetWindowDrawList();
        float footY = origin.y + winH - footH - (extraFlash > 0.0f ? extraFlash + 2.0f * scale : 0.0f);
        fdl->AddLine(ImVec2(origin.x + 1.0f, footY), ImVec2(origin.x + winW - 1.0f, footY),
                     dash::withAlpha(dash::borderCol(), 0.8f * alpha), 1.0f);
        float hSz = std::max(9.5f, fontSize * 0.72f);
        std::string hints = "\xE2\x86\x91\xE2\x86\x93 navigate   \xC2\xB7   Enter toggle   \xC2\xB7   Esc close";
        fdl->AddText(font, hSz, ImVec2(origin.x + pad, footY + (footH - hSz) * 0.5f),
                     dash::withAlpha(dim, 0.9f * alpha), hints.c_str());

        std::string right = std::to_string(Config::get().journal().size()) + " changes";
        float rw = font->CalcTextSizeA(hSz, FLT_MAX, 0.0f, right.c_str()).x;
        fdl->AddText(font, hSz, ImVec2(origin.x + winW - pad - rw, footY + (footH - hSz) * 0.5f),
                     dash::withAlpha(dim, 0.75f * alpha), right.c_str());

        if (!flashText.empty()) {
            float fy = origin.y + winH - 22.0f * scale;
            fdl->AddText(font, std::max(10.0f, fontSize * 0.78f),
                         ImVec2(origin.x + pad, fy), dash::withAlpha(acc, 0.95f * alpha),
                         flashText.c_str());
        }
    }
    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
    (void)closedNow;
}

} // namespace axis::ui::commands
