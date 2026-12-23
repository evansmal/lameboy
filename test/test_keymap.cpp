#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

#include "keymap.hpp"

#define ASSERT(condition)                                                             \
    do                                                                                \
    {                                                                                 \
        if (!(condition))                                                             \
        {                                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            std::exit(1);                                                             \
        }                                                                             \
    } while (false)

namespace
{

void TestDefaultBindings()
{
    const KeyMap map = KeyMap::Defaults();

    ASSERT(map.Lookup("up") == InputAction::Up);
    ASSERT(map.Lookup("w") == InputAction::Up);
    ASSERT(map.Lookup("down") == InputAction::Down);
    ASSERT(map.Lookup("s") == InputAction::Down);
    ASSERT(map.Lookup("left") == InputAction::Left);
    ASSERT(map.Lookup("a") == InputAction::Left);
    ASSERT(map.Lookup("right") == InputAction::Right);
    ASSERT(map.Lookup("d") == InputAction::Right);

    ASSERT(map.Lookup("z") == InputAction::A);
    ASSERT(map.Lookup("j") == InputAction::A);
    ASSERT(map.Lookup("x") == InputAction::B);
    ASSERT(map.Lookup("k") == InputAction::B);
    ASSERT(map.Lookup("enter") == InputAction::Start);
    ASSERT(map.Lookup("backspace") == InputAction::Select);

    ASSERT(map.Lookup("p") == InputAction::Pause);
    ASSERT(map.Lookup("r") == InputAction::Reset);
    ASSERT(map.Lookup("q") == InputAction::Quit);

    ASSERT(!map.Lookup("e").has_value());
    ASSERT(!map.Lookup("1").has_value());
    ASSERT(!map.Lookup("space").has_value());
    ASSERT(!map.Lookup("ctrl-c").has_value());
    ASSERT(!map.Lookup("").has_value());

    ASSERT(map.KeyFor(InputAction::Pause) == "p");
    ASSERT(map.KeyFor(InputAction::Reset) == "r");
    ASSERT(map.KeyFor(InputAction::Quit) == "q");
}

void TestOverridesKeepUnspecifiedActions()
{
    const auto parsed =
        KeyMap::Parse("up=i,down=k,left=j,right=l,a=z,b=x,start=enter,select=backspace,quit=q");
    ASSERT(parsed.has_value());
    const KeyMap &map = *parsed;

    ASSERT(map.Lookup("i") == InputAction::Up);
    ASSERT(map.Lookup("k") == InputAction::Down);
    ASSERT(map.Lookup("j") == InputAction::Left);
    ASSERT(map.Lookup("l") == InputAction::Right);
    ASSERT(map.Lookup("z") == InputAction::A);
    ASSERT(map.Lookup("x") == InputAction::B);
    ASSERT(map.Lookup("enter") == InputAction::Start);
    ASSERT(map.Lookup("backspace") == InputAction::Select);
    ASSERT(map.Lookup("q") == InputAction::Quit);

    // Specified actions were rebound to only the new key.
    ASSERT(!map.Lookup("up").has_value());
    ASSERT(!map.Lookup("w").has_value());
    ASSERT(!map.Lookup("s").has_value());
    ASSERT(map.Lookup("backspace") == InputAction::Select);
    ASSERT(!map.Lookup("a").has_value());
    ASSERT(!map.Lookup("d").has_value());
    ASSERT(!map.Lookup("b").has_value());

    // Unspecified actions keep their defaults.
    ASSERT(map.Lookup("p") == InputAction::Pause);
    ASSERT(map.Lookup("r") == InputAction::Reset);
}

void TestSpecifiedExample()
{
    const auto parsed = KeyMap::Parse(
        "up=w,down=s,left=a,right=d,a=z,b=x,start=enter,select=backspace,quit=q");
    ASSERT(parsed.has_value());
    const KeyMap &map = *parsed;

    ASSERT(map.Lookup("w") == InputAction::Up);
    ASSERT(map.Lookup("s") == InputAction::Down);
    ASSERT(map.Lookup("a") == InputAction::Left);
    ASSERT(map.Lookup("d") == InputAction::Right);
    ASSERT(map.Lookup("z") == InputAction::A);
    ASSERT(map.Lookup("x") == InputAction::B);
    ASSERT(map.Lookup("enter") == InputAction::Start);
    ASSERT(map.Lookup("backspace") == InputAction::Select);
    ASSERT(map.Lookup("q") == InputAction::Quit);
    ASSERT(map.Lookup("p") == InputAction::Pause);
    ASSERT(map.Lookup("r") == InputAction::Reset);
    ASSERT(!map.Lookup("j").has_value());
    ASSERT(!map.Lookup("k").has_value());
}

void TestCaseInsensitiveSingleCharacters()
{
    const auto parsed = KeyMap::Parse("up=W,a=Z,b=K,start=Q");
    ASSERT(parsed.has_value());
    const KeyMap &map = *parsed;

    ASSERT(map.Lookup("w") == InputAction::Up);
    ASSERT(map.Lookup("W") == InputAction::Up);
    ASSERT(map.Lookup("z") == InputAction::A);
    ASSERT(map.Lookup("Z") == InputAction::A);
    ASSERT(map.Lookup("k") == InputAction::B);
    ASSERT(map.Lookup("K") == InputAction::B);
    ASSERT(map.Lookup("q") == InputAction::Start);
    ASSERT(map.Lookup("Q") == InputAction::Start);
}

void TestNamedKeys()
{
    const auto parsed = KeyMap::Parse(
        "a=space,b=tab,start=enter,select=backspace,pause=escape,quit=up,reset=down");
    ASSERT(parsed.has_value());
    const KeyMap &map = *parsed;

    ASSERT(map.Lookup("space") == InputAction::A);
    ASSERT(map.Lookup("tab") == InputAction::B);
    ASSERT(map.Lookup("enter") == InputAction::Start);
    ASSERT(map.Lookup("backspace") == InputAction::Select);
    ASSERT(map.Lookup("escape") == InputAction::Pause);
    ASSERT(map.Lookup("up") == InputAction::Quit);
    ASSERT(map.Lookup("down") == InputAction::Reset);
    ASSERT(!map.Lookup("p").has_value());
    ASSERT(!map.Lookup("r").has_value());

    const auto uppercase_named = KeyMap::Parse("a=SPACE,b=Tab,start=ENTER,pause=Escape");
    ASSERT(uppercase_named.has_value());
    ASSERT(uppercase_named->Lookup("space") == InputAction::A);
    ASSERT(uppercase_named->Lookup("tab") == InputAction::B);
    ASSERT(uppercase_named->Lookup("enter") == InputAction::Start);
    ASSERT(uppercase_named->Lookup("escape") == InputAction::Pause);

    const auto with_arrows = KeyMap::Parse("left=left,right=right,up=up,down=down");
    ASSERT(with_arrows.has_value());
    ASSERT(with_arrows->Lookup("left") == InputAction::Left);
    ASSERT(with_arrows->Lookup("right") == InputAction::Right);
    ASSERT(with_arrows->Lookup("up") == InputAction::Up);
    ASSERT(with_arrows->Lookup("down") == InputAction::Down);
}

void TestWhitespaceAndEqualsKey()
{
    const auto parsed = KeyMap::Parse(" up = w , a = = , pause = Space ");
    ASSERT(parsed.has_value());
    ASSERT(parsed->Lookup("w") == InputAction::Up);
    ASSERT(parsed->Lookup("=") == InputAction::A);
    ASSERT(parsed->Lookup("space") == InputAction::Pause);
}

void TestDuplicateHandling()
{
    // Repeated action: last entry wins and replaces the action's earlier keys.
    const auto repeated_action = KeyMap::Parse("a=z,a=x");
    ASSERT(repeated_action.has_value());
    ASSERT(repeated_action->Lookup("x") == InputAction::A);
    ASSERT(!repeated_action->Lookup("z").has_value());
    ASSERT(!repeated_action->Lookup("j").has_value());

    // Same key for two actions: the later entry wins, earlier action loses it.
    const auto shared_key = KeyMap::Parse("a=z,up=z");
    ASSERT(shared_key.has_value());
    ASSERT(shared_key->Lookup("z") == InputAction::Up);
    ASSERT(!shared_key->KeyFor(InputAction::A).has_value());
    ASSERT(!shared_key->Lookup("w").has_value());
    ASSERT(!shared_key->Lookup("up").has_value());

    // Rebinding onto a default key steals it from its default action.
    const auto steal_default = KeyMap::Parse("a=q");
    ASSERT(steal_default.has_value());
    ASSERT(steal_default->Lookup("q") == InputAction::A);
    ASSERT(!steal_default->KeyFor(InputAction::Quit).has_value());

    // Repeating an identical mapping is idempotent.
    const auto once = KeyMap::Parse("a=q");
    const auto twice = KeyMap::Parse("a=q,a=q");
    ASSERT(once.has_value());
    ASSERT(twice.has_value());
    ASSERT(once->BindingCount() == twice->BindingCount());
    ASSERT(twice->Lookup("q") == InputAction::A);
    ASSERT(!twice->KeyFor(InputAction::Quit).has_value());
}

void TestInvalidSpecs()
{
    const auto expect_error = [](std::string_view spec) {
        const auto parsed = KeyMap::Parse(spec);
        ASSERT(!parsed.has_value());
        ASSERT(!parsed.error().empty());
        return parsed.error();
    };

    ASSERT(expect_error("").find("empty") != std::string::npos);
    ASSERT(expect_error("   ").find("empty") != std::string::npos);
    ASSERT(expect_error("up").find("action=key") != std::string::npos);
    ASSERT(expect_error("up=").find("missing key") != std::string::npos);
    ASSERT(expect_error("=w").find("missing action") != std::string::npos);
    ASSERT(expect_error("up=w,").find("empty entry") != std::string::npos);
    ASSERT(expect_error(",up=w").find("empty entry") != std::string::npos);
    ASSERT(expect_error("up=w,,a=z").find("empty entry") != std::string::npos);
    ASSERT(expect_error("bogus=w").find("unknown action") != std::string::npos);
    ASSERT(expect_error("up=notakey").find("invalid key") != std::string::npos);
    ASSERT(expect_error("up=ab").find("invalid key") != std::string::npos);
    ASSERT(expect_error("up=w,a=spacex").find("invalid key") != std::string::npos);
    ASSERT(expect_error("up=w,a= ").find("missing key") != std::string::npos);
    ASSERT(expect_error("up=w,broken").find("action=key") != std::string::npos);
}

} // namespace

int main()
{
    TestDefaultBindings();
    TestOverridesKeepUnspecifiedActions();
    TestSpecifiedExample();
    TestCaseInsensitiveSingleCharacters();
    TestNamedKeys();
    TestWhitespaceAndEqualsKey();
    TestDuplicateHandling();
    TestInvalidSpecs();
    std::puts("keymap tests passed");
    return 0;
}
