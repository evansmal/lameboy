#pragma once

#include <span>
#include <string>
#include <string_view>
#include <termios.h>
#include <vector>

#include "types.hpp"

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
    Terminal();
    ~Terminal();

    Terminal(const Terminal &) = delete;
    Terminal &operator=(const Terminal &) = delete;

    void Enter();
    void Restore();

    [[nodiscard]] std::vector<Key> PollKeys();
    void Render(std::span<const Byte> framebuffer, std::string_view status);

private:
    void UpdateSize() noexcept;

    struct termios original_ {};
    bool raw_ = false;
    std::string pending_;
    std::string output_;
    int width_ = 80;
    int height_ = 24;
};
