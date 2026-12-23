#include "terminal.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <format>
#include <ranges>
#include <stdexcept>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>

namespace
{

// Classic DMG green palette approximated with xterm 256-color cube entries:
// 194 = (215,255,215), 107 = (135,175,95), 65 = (95,135,95), 22 = (0,95,0).
constexpr std::array<unsigned, 4> kPaletteIndices{194, 107, 65, 22};

constexpr const char *kEnterSequence = "\x1b[?1049h\x1b[?25l\x1b[?7l\x1b[2J\x1b[H";
constexpr const char *kLeaveSequence = "\x1b[0m\x1b[?7h\x1b[?25h\x1b[?1049l";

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
                result[top * 4 + bottom] = std::format("\x1b[38;5;{};48;5;{}m",
                                                       kPaletteIndices[top], kPaletteIndices[bottom]);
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
    static_cast<void>(UpdateSize());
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

bool Terminal::UpdateSize() noexcept
{
    int new_width = 80;
    int new_height = 24;
    struct winsize size {};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0 && size.ws_row > 0)
    {
        new_width = size.ws_col;
        new_height = size.ws_row;
    }
    if (new_width == width_ && new_height == height_)
    {
        return false;
    }
    width_ = new_width;
    height_ = new_height;
    return true;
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
    const bool resized = UpdateSize();
    if (resized)
    {
        has_last_frame_ = false;
        force_clear_ = true;
        showing_small_message_ = false;
    }

    if (width_ < MinColumns || height_ < MinRows)
    {
        const std::string message = std::format(
            "lameboy needs at least {}x{} cells (current {}x{}). Resize or zoom out.",
            MinColumns, MinRows, width_, height_);
        if (showing_small_message_ && message == last_message_)
        {
            return;
        }
        showing_small_message_ = true;
        last_message_ = message;
        has_last_frame_ = false;

        output_.clear();
        output_ += "\x1b[2J\x1b[0m\x1b[38;5;255m";
        const int row = std::max(1, height_ / 2);
        const int column = std::max(1, (width_ - static_cast<int>(message.size())) / 2 + 1);
        output_ += std::format("\x1b[{};{}H{}", row, column, message);
        std::fwrite(output_.data(), 1, output_.size(), stdout);
        std::fflush(stdout);
        return;
    }
    showing_small_message_ = false;
    last_message_.clear();

    constexpr std::size_t kPixelCount = PPU::ScreenWidth * PPU::ScreenHeight;
    if (framebuffer.size() != kPixelCount)
    {
        return;
    }

    const bool same_frame = has_last_frame_ && last_status_ == status &&
                            std::ranges::equal(framebuffer, last_framebuffer_);
    if (!force_clear_ && same_frame)
    {
        return;
    }
    std::ranges::copy(framebuffer, last_framebuffer_.begin());
    last_status_ = status;
    has_last_frame_ = true;

    constexpr int kImageColumns = static_cast<int>(PPU::ScreenWidth);
    constexpr int kImageRows = static_cast<int>(PPU::ScreenHeight / 2);
    const int usable_rows = height_ - 1;
    const int top_pad = std::max(0, (usable_rows - kImageRows) / 2);
    const int left_pad = std::max(0, (width_ - kImageColumns) / 2);
    const int status_row = top_pad + kImageRows + 1;

    const auto &colors = ColorSequences();

    output_.clear();
    output_.reserve(static_cast<std::size_t>(kImageColumns * kImageRows) * 6);
    if (force_clear_)
    {
        output_ += "\x1b[2J";
        force_clear_ = false;
    }

    for (int cell_row = 0; cell_row < kImageRows; ++cell_row)
    {
        output_ += std::format("\x1b[{};{}H", top_pad + cell_row + 1, left_pad + 1);
        const std::size_t y0 = static_cast<std::size_t>(cell_row * 2) * PPU::ScreenWidth;
        const std::size_t y1 = y0 + PPU::ScreenWidth;
        int last_pair = -1;
        for (int x = 0; x < kImageColumns; ++x)
        {
            const Byte top_shade = framebuffer[y0 + static_cast<std::size_t>(x)] & 0x3;
            const Byte bottom_shade = framebuffer[y1 + static_cast<std::size_t>(x)] & 0x3;
            const int pair = static_cast<int>(top_shade) * 4 + static_cast<int>(bottom_shade);
            if (pair != last_pair)
            {
                output_ += colors[static_cast<std::size_t>(pair)];
                last_pair = pair;
            }
            output_ += "\u2580";
        }
        output_ += "\x1b[0m";
    }

    const std::size_t max_status_length =
        static_cast<std::size_t>(std::max(0, width_ - 1));
    output_ += std::format("\x1b[{};1H\x1b[0m\x1b[2K\x1b[38;5;255m{}\x1b[0m", status_row,
                           status.substr(0, max_status_length));

    std::fwrite(output_.data(), 1, output_.size(), stdout);
    std::fflush(stdout);
}
