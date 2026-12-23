#include "keymap.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <format>
#include <utility>

namespace
{

constexpr std::string_view kSupportedActions =
    "up, down, left, right, a, b, start, select, pause, reset, quit";
constexpr std::string_view kSupportedKeys =
    "single printable characters or up, down, left, right, enter, space, "
    "backspace, tab, escape";

constexpr std::array<std::pair<std::string_view, InputAction>, 11> kActions{{
    {"up", InputAction::Up},
    {"down", InputAction::Down},
    {"left", InputAction::Left},
    {"right", InputAction::Right},
    {"a", InputAction::A},
    {"b", InputAction::B},
    {"start", InputAction::Start},
    {"select", InputAction::Select},
    {"pause", InputAction::Pause},
    {"reset", InputAction::Reset},
    {"quit", InputAction::Quit},
}};

constexpr std::array<std::string_view, 9> kNamedKeys{
    "up",    "down", "left",    "right", "enter",
    "space", "backspace", "tab", "escape",
};

[[nodiscard]] std::string ToLowerAscii(std::string_view text)
{
    std::string lowered;
    lowered.reserve(text.size());
    for (const unsigned char character : text)
    {
        lowered.push_back(static_cast<char>(
            character < 0x80 ? std::tolower(character) : character));
    }
    return lowered;
}

[[nodiscard]] std::string_view Trim(std::string_view text) noexcept
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' ||
                             text.front() == '\r' || text.front() == '\n'))
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' ||
                             text.back() == '\r' || text.back() == '\n'))
    {
        text.remove_suffix(1);
    }
    return text;
}

[[nodiscard]] std::optional<InputAction> ParseAction(std::string_view text)
{
    const std::string lowered = ToLowerAscii(text);
    for (const auto &[name, action] : kActions)
    {
        if (lowered == name)
        {
            return action;
        }
    }
    return std::nullopt;
}

[[nodiscard]] std::optional<std::string> NormalizeKeySpec(std::string_view text)
{
    if (text.size() == 1)
    {
        const auto character = static_cast<unsigned char>(text.front());
        if (character >= 0x21 && character <= 0x7E)
        {
            return std::string(1, static_cast<char>(std::tolower(character)));
        }
        return std::nullopt;
    }

    const std::string lowered = ToLowerAscii(text);
    if (std::ranges::find(kNamedKeys, std::string_view(lowered)) != kNamedKeys.end())
    {
        return lowered;
    }
    return std::nullopt;
}

} // namespace

std::vector<InputAction> AllInputActions()
{
    std::vector<InputAction> actions;
    actions.reserve(kActions.size());
    for (const auto &[name, action] : kActions)
    {
        static_cast<void>(name);
        actions.push_back(action);
    }
    return actions;
}

KeyMap KeyMap::Defaults()
{
    KeyMap map;
    map.AddBinding("up", InputAction::Up);
    map.AddBinding("w", InputAction::Up);
    map.AddBinding("down", InputAction::Down);
    map.AddBinding("s", InputAction::Down);
    map.AddBinding("left", InputAction::Left);
    map.AddBinding("a", InputAction::Left);
    map.AddBinding("right", InputAction::Right);
    map.AddBinding("d", InputAction::Right);
    map.AddBinding("z", InputAction::A);
    map.AddBinding("j", InputAction::A);
    map.AddBinding("x", InputAction::B);
    map.AddBinding("k", InputAction::B);
    map.AddBinding("enter", InputAction::Start);
    map.AddBinding("backspace", InputAction::Select);
    map.AddBinding("p", InputAction::Pause);
    map.AddBinding("r", InputAction::Reset);
    map.AddBinding("q", InputAction::Quit);
    return map;
}

std::expected<KeyMap, std::string> KeyMap::Parse(std::string_view spec)
{
    if (Trim(spec).empty())
    {
        return std::unexpected(std::format(
            "keymap specification is empty; expected action=key pairs "
            "(supported actions: {})",
            kSupportedActions));
    }

    KeyMap map = Defaults();
    std::size_t entry_start = 0;
    while (entry_start <= spec.size())
    {
        const std::size_t comma = spec.find(',', entry_start);
        const bool last_entry = comma == std::string_view::npos;
        const std::string_view raw_entry =
            last_entry ? spec.substr(entry_start) : spec.substr(entry_start, comma - entry_start);
        const std::string_view entry = Trim(raw_entry);
        if (entry.empty())
        {
            return std::unexpected(std::format(
                "empty entry at position {}; expected action=key pairs separated by commas",
                entry_start + 1));
        }

        const std::size_t equals = entry.find('=');
        if (equals == std::string_view::npos)
        {
            return std::unexpected(
                std::format("expected action=key, got '{}'", entry));
        }

        const std::string_view action_text = Trim(entry.substr(0, equals));
        const std::string_view key_text = Trim(entry.substr(equals + 1));
        if (action_text.empty())
        {
            return std::unexpected(std::format("missing action in '{}'", entry));
        }
        if (key_text.empty())
        {
            return std::unexpected(
                std::format("missing key for action '{}'", action_text));
        }

        const auto action = ParseAction(action_text);
        if (!action)
        {
            return std::unexpected(std::format(
                "unknown action '{}' (supported actions: {})", action_text,
                kSupportedActions));
        }

        const auto key = NormalizeKeySpec(key_text);
        if (!key)
        {
            return std::unexpected(std::format(
                "invalid key '{}' for action '{}' (supported keys: {})", key_text,
                action_text, kSupportedKeys));
        }

        map.Rebind(*action, *key);
        if (last_entry)
        {
            break;
        }
        entry_start = comma + 1;
    }

    return map;
}

std::optional<InputAction> KeyMap::Lookup(std::string_view token) const noexcept
{
    // Longest supported token is "backspace" (9 bytes).
    constexpr std::size_t kMaxTokenLength = 15;
    if (token.empty() || token.size() > kMaxTokenLength)
    {
        return std::nullopt;
    }

    char normalized[kMaxTokenLength];
    for (std::size_t i = 0; i < token.size(); ++i)
    {
        const auto character = static_cast<unsigned char>(token[i]);
        if (character < 0x21 || character > 0x7E)
        {
            return std::nullopt;
        }
        normalized[i] =
            static_cast<char>(std::tolower(character));
    }

    const auto it = bindings_.find(std::string_view(normalized, token.size()));
    if (it == bindings_.end())
    {
        return std::nullopt;
    }
    return it->second;
}

std::optional<std::string> KeyMap::KeyFor(InputAction action) const
{
    for (const auto &[key, bound_action] : bindings_)
    {
        if (bound_action == action)
        {
            return key;
        }
    }
    return std::nullopt;
}

void KeyMap::AddBinding(std::string_view key, InputAction action)
{
    bindings_.insert_or_assign(std::string(key), action);
}

void KeyMap::Rebind(InputAction action, std::string_view key)
{
    std::erase_if(bindings_, [action](const auto &entry) {
        return entry.second == action;
    });
    bindings_.insert_or_assign(std::string(key), action);
}
