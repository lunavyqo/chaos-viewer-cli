#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace chaos::ui {

struct Tone {
    int fg = 252;
    int bg = 234;
    bool bold = false;

    [[nodiscard]] bool operator==(const Tone& other) const { return fg == other.fg && bg == other.bg && bold == other.bold; }
};

struct Palette {
    static constexpr int bg = 234;
    static constexpr int panel = 236;
    static constexpr int border = 240;
    static constexpr int text = 252;
    static constexpr int muted = 245;
    static constexpr int accent = 6;
    static constexpr int key = 3;
    static constexpr int error = 9;
    static constexpr int matched = 2;
    static constexpr int unmatched = 244;
    static constexpr int claim = 3;
    static constexpr int batch = 5;
};

struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    [[nodiscard]] bool empty() const { return w <= 0 || h <= 0; }
};

class Canvas {
public:
    Canvas(int rows, int cols) : rows_(rows < 1 ? 1 : rows), cols_(cols < 1 ? 1 : cols), cells_(static_cast<std::size_t>(rows_ * cols_)) {}

    [[nodiscard]] int rows() const { return rows_; }
    [[nodiscard]] int cols() const { return cols_; }

    void fill(Rect area, Tone tone);
    void text(int x, int y, std::string_view utf8, Tone tone, int max_cols);
    void row(int x, int y, int width, std::string_view utf8, Tone tone);
    [[nodiscard]] Rect box(Rect area, std::string_view title, Tone border, Tone fill_tone);
    [[nodiscard]] std::string ansi() const;

private:
    struct Cell {
        char32_t cp = U' ';
        Tone tone;
    };

    void put(int x, int y, char32_t cp, Tone tone);

    int rows_ = 1;
    int cols_ = 1;
    std::vector<Cell> cells_;
};

[[nodiscard]] inline Rect inset(Rect area) {
    if (area.w < 2 || area.h < 2) {
        return {};
    }
    return Rect{area.x + 1, area.y + 1, area.w - 2, area.h - 2};
}

[[nodiscard]] inline std::vector<Rect> split_vertical(Rect area, const std::vector<int>& heights) {
    std::vector<Rect> out;
    if (area.empty() || heights.empty()) {
        return out;
    }
    int fixed = 0;
    int flex = 0;
    for (const int height : heights) {
        if (height < 0) {
            ++flex;
        } else {
            fixed += height;
        }
    }
    int leftover = area.h - fixed;
    if (leftover < 0) {
        leftover = 0;
    }
    const int each_flex = flex == 0 ? 0 : leftover / flex;
    int extra = flex == 0 ? 0 : leftover % flex;
    int y = area.y;
    int remain = area.h;
    for (const int height : heights) {
        int h = height < 0 ? each_flex : height;
        if (height < 0 && extra > 0) {
            ++h;
            --extra;
        }
        if (h > remain) {
            h = remain;
        }
        out.push_back(Rect{area.x, y, area.w, h});
        y += h;
        remain -= h;
    }
    return out;
}

[[nodiscard]] inline std::vector<Rect> split_horizontal_percent(Rect area, int left_percent) {
    if (area.empty()) {
        return {};
    }
    int left = area.w * left_percent / 100;
    if (left < 1 && area.w > 1) {
        left = 1;
    }
    if (left >= area.w) {
        left = area.w - 1;
    }
    return {Rect{area.x, area.y, left, area.h}, Rect{area.x + left, area.y, area.w - left, area.h}};
}

[[nodiscard]] inline std::vector<Rect> split_vertical_percent(Rect area, int top_percent) {
    if (area.empty()) {
        return {};
    }
    int top = area.h * top_percent / 100;
    if (top < 1 && area.h > 1) {
        top = 1;
    }
    if (top >= area.h) {
        top = area.h - 1;
    }
    return {Rect{area.x, area.y, area.w, top}, Rect{area.x, area.y + top, area.w, area.h - top}};
}

inline void Canvas::put(int x, int y, char32_t cp, Tone tone) {
    if (x < 0 || y < 0 || x >= cols_ || y >= rows_) {
        return;
    }
    cells_[static_cast<std::size_t>(y * cols_ + x)] = Cell{cp, tone};
}

inline void Canvas::fill(Rect area, Tone tone) {
    if (area.empty()) {
        return;
    }
    const int x1 = area.x < 0 ? 0 : area.x;
    const int y1 = area.y < 0 ? 0 : area.y;
    const int x2 = area.x + area.w > cols_ ? cols_ : area.x + area.w;
    const int y2 = area.y + area.h > rows_ ? rows_ : area.y + area.h;
    for (int y = y1; y < y2; ++y) {
        for (int x = x1; x < x2; ++x) {
            put(x, y, U' ', tone);
        }
    }
}

inline int utf8_cols(std::string_view utf8) {
    int cols = 0;
    std::size_t index = 0;
    while (index < utf8.size()) {
        const auto lead = static_cast<unsigned char>(utf8[index]);
        std::size_t width = 1;
        if ((lead & 0x80U) == 0) {
            width = 1;
        } else if ((lead & 0xE0U) == 0xC0U && index + 1 < utf8.size()) {
            width = 2;
        } else if ((lead & 0xF0U) == 0xE0U && index + 2 < utf8.size()) {
            width = 3;
        } else if ((lead & 0xF8U) == 0xF0U && index + 3 < utf8.size()) {
            width = 4;
        } else {
            ++index;
            continue;
        }
        ++cols;
        index += width;
    }
    return cols;
}

inline void Canvas::text(int x, int y, std::string_view utf8, Tone tone, int max_cols) {
    int col = 0;
    std::size_t index = 0;
    while (index < utf8.size() && col < max_cols) {
        const auto lead = static_cast<unsigned char>(utf8[index]);
        char32_t cp = lead;
        std::size_t width = 1;
        if ((lead & 0x80U) == 0) {
            cp = lead;
        } else if ((lead & 0xE0U) == 0xC0U && index + 1 < utf8.size()) {
            cp = (static_cast<char32_t>(lead & 0x1FU) << 6) | (static_cast<unsigned char>(utf8[index + 1]) & 0x3FU);
            width = 2;
        } else if ((lead & 0xF0U) == 0xE0U && index + 2 < utf8.size()) {
            cp = (static_cast<char32_t>(lead & 0x0FU) << 12) | (static_cast<char32_t>(static_cast<unsigned char>(utf8[index + 1]) & 0x3FU) << 6) |
                 (static_cast<unsigned char>(utf8[index + 2]) & 0x3FU);
            width = 3;
        } else {
            ++index;
            continue;
        }
        put(x + col, y, cp, tone);
        ++col;
        index += width;
    }
}

inline void Canvas::row(int x, int y, int width, std::string_view utf8, Tone tone) {
    for (int col = 0; col < width; ++col) {
        put(x + col, y, U' ', tone);
    }
    text(x, y, utf8, tone, width);
}

inline Rect Canvas::box(Rect area, std::string_view title, Tone border, Tone fill_tone) {
    if (area.w < 2 || area.h < 2) {
        return {};
    }
    fill(area, fill_tone);
    const Tone frame{border.fg, fill_tone.bg, border.bold};
    put(area.x, area.y, U'\u250C', frame);
    put(area.x + area.w - 1, area.y, U'\u2510', frame);
    put(area.x, area.y + area.h - 1, U'\u2514', frame);
    put(area.x + area.w - 1, area.y + area.h - 1, U'\u2518', frame);
    for (int x = area.x + 1; x < area.x + area.w - 1; ++x) {
        put(x, area.y, U'\u2500', frame);
        put(x, area.y + area.h - 1, U'\u2500', frame);
    }
    for (int y = area.y + 1; y < area.y + area.h - 1; ++y) {
        put(area.x, y, U'\u2502', frame);
        put(area.x + area.w - 1, y, U'\u2502', frame);
    }
    if (!title.empty() && area.w > 2) {
        text(area.x + 1, area.y, title, Tone{Palette::text, fill_tone.bg, false}, area.w - 2);
    }
    return inset(area);
}

inline void append_utf8(std::string& out, char32_t cp) {
    const auto value = static_cast<std::uint32_t>(cp);
    if (value < 0x80U) {
        out.push_back(static_cast<char>(value));
        return;
    }
    if (value < 0x800U) {
        out.push_back(static_cast<char>(0xC0U | (value >> 6U)));
        out.push_back(static_cast<char>(0x80U | (value & 0x3FU)));
        return;
    }
    out.push_back(static_cast<char>(0xE0U | (value >> 12U)));
    out.push_back(static_cast<char>(0x80U | ((value >> 6U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (value & 0x3FU)));
}

inline std::string Canvas::ansi() const {
    std::string out;
    out.reserve(static_cast<std::size_t>(rows_ * cols_ * 8));
    out += "\033[48;5;";
    out += std::to_string(Palette::bg);
    out += "m\033[2J\033[H";
    Tone previous{};
    bool styled = false;
    for (int y = 0; y < rows_; ++y) {
        out += "\033[";
        out += std::to_string(y + 1);
        out += ";1H";
        styled = false;
        for (int x = 0; x < cols_; ++x) {
            const Cell& cell = cells_[static_cast<std::size_t>(y * cols_ + x)];
            if (!styled || !(cell.tone == previous)) {
                out += cell.tone.bold ? "\033[1;38;5;" : "\033[0;38;5;";
                out += std::to_string(cell.tone.fg);
                out += ";48;5;";
                out += std::to_string(cell.tone.bg);
                out += "m";
                previous = cell.tone;
                styled = true;
            }
            if (y == rows_ - 1 && x == cols_ - 1) {
                break;
            }
            append_utf8(out, cell.cp);
        }
    }
    out += "\033[0m";
    return out;
}

}  // namespace chaos::ui
