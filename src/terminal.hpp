#pragma once

#include <span>
#include <string>
#include <string_view>
#include <termios.h>
#include <vector>

#include "ppu.hpp"

enum class Key
{
    Up,
    Down,
    Left,
    Right,
    A,
    B,
    Start,
    Select,
    Quit,
};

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

    [[nodiscard]] std::vector<Key> PollKeys();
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
    int width_ = 80;
    int height_ = 24;
};
