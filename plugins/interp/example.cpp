// String interpolation turns tagged literals into typed C++ expressions.
// Holes use ${...}; braces inside the expression remain ordinary C++ syntax.
#include <cstdio>
#include <format>
#include <string>
#include <string_view>

namespace custom_fmt {
template <class... Args>
std::string format(std::string_view fmt, Args&&... args) {
    return "custom:" + std::format(fmt, static_cast<Args&&>(args)...);
}
}

int main() {
    const char* world = "world";
    float pos = 2.0f;
    int values[2] = {3, 4};

    // Default serializer: std::format.
    auto text = fmt`Hello ${world}, this is an expression ${2 + 2 * pos + 1.0f}`;

    // Nested interpolation and nested C++ braces inside a hole.
    auto nested = fmt`outer ${ fmt`inner ${values[0]}` } ${[&]{ return values[1]; }()}`;

    // Optional template argument selects the serializer.
    auto custom = fmt<custom_fmt>`Hello ${world}`;
    auto direct = fmt<custom_fmt::format>`Hello ${world}`;

    // Untagged template strings are built into the compiler and are useful when a
    // plugin or code generator composes C++ source text.
    auto generated = `inline int generated_answer() { return ${values[0] * 10}; }`;

    std::printf("%s\n", text.c_str());
    std::printf("%s\n", nested.c_str());
    std::printf("%s\n", custom.c_str());
    std::printf("%s\n", direct.c_str());
    std::printf("%s\n", generated.c_str());
}
