#pragma once

#include <cstddef>
#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

enum class InputAction
{
    Up,
    Down,
    Left,
    Right,
    A,
    B,
    Start,
    Select,
    Pause,
    Reset,
    Quit,
};

// Maps normalized terminal key tokens to emulator actions.
//
// Canonical tokens are lowercase single printable characters (for example
// "a", "w", "q") or the named keys "up", "down", "left", "right", "enter",
// "space", "backspace", "tab" and "escape".
class KeyMap
{
public:
    [[nodiscard]] static KeyMap Defaults();

    // Parses a comma-separated list of action=key pairs on top of Defaults().
    // Entries are applied left to right: each entry replaces all previous keys
    // for its action, and if a key was already bound the later entry wins so a
    // key never triggers two actions.
    [[nodiscard]] static std::expected<KeyMap, std::string> Parse(std::string_view spec);

    [[nodiscard]] std::optional<InputAction> Lookup(std::string_view token) const noexcept;
    // Returns one bound key for the action (the alphabetically first token),
    // useful for status/help hints. Returns nullopt if the action is unbound.
    [[nodiscard]] std::optional<std::string> KeyFor(InputAction action) const;
    [[nodiscard]] std::size_t BindingCount() const noexcept { return bindings_.size(); }

private:
    struct StringLess
    {
        using is_transparent = void;

        [[nodiscard]] bool operator()(std::string_view lhs, std::string_view rhs) const noexcept
        {
            return lhs < rhs;
        }
    };

    void AddBinding(std::string_view key, InputAction action);
    void Rebind(InputAction action, std::string_view key);

    std::map<std::string, InputAction, StringLess> bindings_;
};

[[nodiscard]] std::vector<InputAction> AllInputActions();
