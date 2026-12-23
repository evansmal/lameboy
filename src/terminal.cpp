#include "terminal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <format>
#include <stdexcept>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>

#include "ppu.hpp"

namespace
{

struct Rgb
{
    unsigned char r;
    unsigned char g;
    unsigned char b;
};

// Classic DMG green palette, shade 0 (lightest) -> shade 3 (darkest).
constexpr std::array<Rgb, 4> kPalette{{
    {224, 248, 208},
    {136, 192, 112},
    {52, 104, 86},
    {15, 56, 15},
}};

constexpr const char *kEnterSequence = "\x1b[?1049h\x1b[?25l\x1b[2J\x1b[H";
constexpr const char *kLeaveSequence = "\x1b[0m\x1b[?25h\x1b[?1049l";

// A cell is rendered with the upper pixel as foreground and the lower pixel as
// background using a half-block glyph. There are only 4x4 shade combinations,
// so precompute the escape sequences once instead of formatting per cell.
[[nodiscard]] const std::array<std::string, 16> &ColorSequences()
{
    static const std::array<std::string, 16> sequences = [] {
        std::array<std::string, 16> result{};
        for (std::size_t top = 0; top < 4; ++top)
        {
            for (std::size_t bottom = 0; bottom < 4; ++bottom)
            {
                const Rgb &fg = kPalette[top];
                const Rgb &bg = kPalette[bottom];
                result[top * 4 + bottom] =
                    std::format("\x1b[38;2;{};{};{}m\x1b[48;2;{};{};{}m\u2580", fg.r, fg.g, fg.b, bg.r,
                                bg.g, bg.b);
            }
        }
        return result;
    }();
    return sequences;
}

} // namespace

Terminal::Terminal() = default;

Terminal::~Terminal()
{
    Restore();
}

void Terminal::Enter()
{
    if (!isatty(STDIN_FILENO) || !isatty(STDOUT_FILENO))
    {
        throw std::runtime_error("Interactive mode requires a terminal (TTY).");
    }
    if (tcgetattr(STDIN_FILENO, &original_) != 0)
    {
        throw std::runtime_error("Failed to read terminal attributes.");
    }

    struct termios raw = original_;
    raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO | ISIG | IEXTEN));
    raw.c_iflag &= static_cast<tcflag_t>(~(IXON | ICRNL | BRKINT | INPCK | ISTRIP));
    raw.c_oflag &= static_cast<tcflag_t>(~(OPOST));
    raw.c_cflag |= CS8;
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 0;

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) != 0)
    {
        throw std::runtime_error("Failed to configure terminal for raw input.");
    }
    raw_ = true;

    std::fwrite(kEnterSequence, 1, std::strlen(kEnterSequence), stdout);
    std::fflush(stdout);
    UpdateSize();
}

void Terminal::Restore()
{
    if (!raw_)
    {
        return;
    }
    raw_ = false;
    std::fwrite(kLeaveSequence, 1, std::strlen(kLeaveSequence), stdout);
    std::fflush(stdout);
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &original_);
}

void Terminal::UpdateSize() noexcept
{
    struct winsize size {};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0 && size.ws_row > 0)
    {
        width_ = size.ws_col;
        height_ = size.ws_row;
    }
}

std::vector<Key> Terminal::PollKeys()
{
    std::vector<Key> keys;

    std::array<char, 64> buffer{};
    ssize_t count = 0;
    while ((count = ::read(STDIN_FILENO, buffer.data(), buffer.size())) > 0)
    {
        pending_.append(buffer.data(), static_cast<std::size_t>(count));
    }

    std::size_t i = 0;
    while (i < pending_.size())
    {
        const auto character = static_cast<unsigned char>(pending_[i]);
        if (character == 0x1B)
        {
            if (i + 1 >= pending_.size())
            {
                break;
            }
            if (pending_[i + 1] == '[')
            {
                if (i + 2 >= pending_.size())
                {
                    break;
                }
                const char code = pending_[i + 2];
                i += 3;
                switch (code)
                {
                case 'A':
                    keys.push_back(Key::Up);
                    break;
                case 'B':
                    keys.push_back(Key::Down);
                    break;
                case 'C':
                    keys.push_back(Key::Right);
                    break;
                case 'D':
                    keys.push_back(Key::Left);
                    break;
                default:
                    break;
                }
            }
            else
            {
                ++i;
            }
            continue;
        }

        ++i;
        if (character == 'q' || character == 'Q' || character == 0x03)
        {
            keys.push_back(Key::Quit);
        }
        else if (character == '\r' || character == '\n')
        {
            keys.push_back(Key::Start);
        }
        else if (character == 0x7F || character == 0x08)
        {
            keys.push_back(Key::Select);
        }
        else if (character == 'z' || character == 'Z' || character == 'j' || character == 'J')
        {
            keys.push_back(Key::A);
        }
        else if (character == 'x' || character == 'X' || character == 'k' || character == 'K')
        {
            keys.push_back(Key::B);
        }
        else if (character == 'w' || character == 'W')
        {
            keys.push_back(Key::Up);
        }
        else if (character == 's' || character == 'S')
        {
            keys.push_back(Key::Down);
        }
        else if (character == 'a' || character == 'A')
        {
            keys.push_back(Key::Left);
        }
        else if (character == 'd' || character == 'D')
        {
            keys.push_back(Key::Right);
        }
    }
    pending_.erase(0, i);
    return keys;
}

void Terminal::Render(std::span<const Byte> framebuffer, std::string_view status)
{
    UpdateSize();

    const int cols = std::max(width_, 20);
    const int rows = std::max(height_ - 1, 10);

    // Each terminal cell is 1 pixel wide and 2 pixels tall (upper/lower half-block).
    const double scale = std::min(
        static_cast<double>(cols) / PPU::ScreenWidth,
        static_cast<double>(rows * 2) / PPU::ScreenHeight);

    int target_w = std::max(1, static_cast<int>(std::lround(PPU::ScreenWidth * scale)));
    int target_h = std::max(2, static_cast<int>(std::lround(PPU::ScreenHeight * scale)));
    target_w = std::min(target_w, cols);
    target_h = std::min(target_h, rows * 2);
    if (target_h % 2 != 0)
    {
        --target_h;
    }
    target_h = std::max(target_h, 2);

    const int cell_rows = target_h / 2;
    const int left_pad = (cols - target_w) / 2;
    const int top_pad = (rows - cell_rows) / 2;

    const auto &colors = ColorSequences();

    output_.clear();
    output_.reserve(static_cast<std::size_t>(cols * rows * 48));

    for (int row = 0; row < rows; ++row)
    {
        output_ += std::format("\x1b[{};1H\x1b[2K", row + 1);

        const int cell_row = row - top_pad;
        if (cell_row < 0 || cell_row >= cell_rows)
        {
            continue;
        }

        output_.append(static_cast<std::size_t>(left_pad), ' ');

        const int src_y0 = std::min(
            static_cast<int>((cell_row * 2 * PPU::ScreenHeight) / target_h),
            static_cast<int>(PPU::ScreenHeight) - 1);
        const int src_y1 = std::min(
            static_cast<int>(((cell_row * 2 + 1) * PPU::ScreenHeight) / target_h),
            static_cast<int>(PPU::ScreenHeight) - 1);

        for (int dx = 0; dx < target_w; ++dx)
        {
            const int src_x = std::min(
                static_cast<int>((dx * PPU::ScreenWidth) / target_w),
                static_cast<int>(PPU::ScreenWidth) - 1);
            const std::size_t top_index =
                static_cast<std::size_t>(src_y0) * PPU::ScreenWidth + src_x;
            const std::size_t bottom_index =
                static_cast<std::size_t>(src_y1) * PPU::ScreenWidth + src_x;
            const Byte top_shade = framebuffer[top_index] & 0x3;
            const Byte bottom_shade = framebuffer[bottom_index] & 0x3;
            output_ += colors[top_shade * 4 + bottom_shade];
        }
        output_ += "\x1b[0m";
    }

    output_ += std::format("\x1b[{};1H\x1b[2K", rows + 1);
    output_.append(status.substr(0, static_cast<std::size_t>(cols)));

    std::fwrite(output_.data(), 1, output_.size(), stdout);
    std::fflush(stdout);
}
