#include "terminal.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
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

std::vector<std::string> Terminal::PollKeys()
{
    std::vector<std::string> keys;

    std::array<char, 128> buffer{};
    ssize_t count = 0;
    while ((count = ::read(STDIN_FILENO, buffer.data(), buffer.size())) > 0)
    {
        pending_.append(buffer.data(), static_cast<std::size_t>(count));
    }

    const auto now = std::chrono::steady_clock::now();
    constexpr auto kLoneEscapeTimeout = std::chrono::milliseconds(30);

    std::size_t i = 0;
    while (i < pending_.size())
    {
        const auto character = static_cast<unsigned char>(pending_[i]);
        if (character == 0x1B)
        {
            if (i + 1 >= pending_.size())
            {
                // Could be a lone Escape press or the start of an arrow-key
                // sequence split across reads. Wait briefly before deciding.
                if (!pending_escape_)
                {
                    pending_escape_ = true;
                    pending_escape_since_ = now;
                    break;
                }
                if (now - pending_escape_since_ < kLoneEscapeTimeout)
                {
                    break;
                }
                keys.emplace_back("escape");
                ++i;
                pending_escape_ = false;
                continue;
            }
            pending_escape_ = false;
            const char next = pending_[i + 1];
            if (next == '[' || next == 'O')
            {
                // CSI/SS3 sequence: consume up to and including the final byte.
                std::size_t j = i + 2;
                while (j < pending_.size())
                {
                    const auto candidate = static_cast<unsigned char>(pending_[j]);
                    if (candidate >= 0x40 && candidate <= 0x7E)
                    {
                        break;
                    }
                    ++j;
                }
                if (j >= pending_.size())
                {
                    break;
                }
                switch (pending_[j])
                {
                case 'A':
                    keys.emplace_back("up");
                    break;
                case 'B':
                    keys.emplace_back("down");
                    break;
                case 'C':
                    keys.emplace_back("right");
                    break;
                case 'D':
                    keys.emplace_back("left");
                    break;
                default:
                    break;
                }
                i = j + 1;
                continue;
            }
            keys.emplace_back("escape");
            ++i;
            continue;
        }

        ++i;
        if (character == 0x03)
        {
            keys.emplace_back(kTerminalInterruptToken);
        }
        else if (character == '\r' || character == '\n')
        {
            keys.emplace_back("enter");
        }
        else if (character == ' ')
        {
            keys.emplace_back("space");
        }
        else if (character == 0x7F || character == 0x08)
        {
            keys.emplace_back("backspace");
        }
        else if (character == '\t')
        {
            keys.emplace_back("tab");
        }
        else if (character >= 0x21 && character <= 0x7E)
        {
            const char lowered = static_cast<char>(std::tolower(character));
            keys.emplace_back(1, lowered);
        }
    }
    pending_.erase(0, i);
    if (pending_.empty())
    {
        pending_escape_ = false;
    }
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
