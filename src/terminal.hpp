#pragma once

#include <chrono>
#include <span>
#include <string>
#include <string_view>
#include <termios.h>
#include <vector>

#include "ppu.hpp"

// Token returned for Ctrl-C. Ctrl-C always exits interactive mode and is not
// configurable through --keymap.
inline constexpr std::string_view kTerminalInterruptToken = "ctrl-c";

class Terminal
{
public:
    static constexpr int MinColumns = static_cast<int>(PPU::ScreenWidth);
    static constexpr int MinRows = static_cast<int>(PPU::ScreenHeight / 2) + 1;

    Terminal();
    ~Terminal();

    Terminal(const Terminal &) = delete;
    Terminal &operator=(const Terminal &) = delete;

    void Enter();
    void Restore();

    // Returns normalized key tokens: lowercase printable characters, arrow
    // keys as "up"/"down"/"left"/"right", and named keys such as "enter",
    // "space", "backspace", "tab" and "escape".
    [[nodiscard]] std::vector<std::string> PollKeys();
    void Render(std::span<const Byte> framebuffer, std::string_view status);

private:
    [[nodiscard]] bool UpdateSize() noexcept;

    struct termios original_ {};
    bool raw_ = false;
    std::string pending_;
    std::string output_;
    std::string last_status_;
    std::string last_message_;
    PPU::Framebuffer last_framebuffer_{};
    bool has_last_frame_ = false;
    bool force_clear_ = true;
    bool showing_small_message_ = false;
    bool pending_escape_ = false;
    std::chrono::steady_clock::time_point pending_escape_since_{};
    int width_ = 80;
    int height_ = 24;
};
