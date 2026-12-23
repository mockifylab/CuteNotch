// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>

namespace cutefish::isle::json {

// A sentence the card can hold, in one line: the desktop puts newlines in what it stores
// where a person pressed return, and a row is one row. Cut on a whole character rather than
// in the middle of one, which is what a byte count does to UTF-8.
inline std::string clip(const std::string &text, size_t most)
{
    std::string out;
    for (const char c: text)
        out += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
    if (out.size() <= most)
        return out;
    size_t at = most;
    while (at > 0 && (uint8_t(out[at]) & 0xc0) == 0x80)
        --at;
    return out.substr(0, at) + "…";
}

// Enough of a JSON reader to walk an array of objects written by a program, which is what
// the desktop keeps its histories as. There is no grammar here beyond what those files
// hold: strings with their escapes, numbers, lists of strings, and other values stepped over
// whole. A file that is not that shape reads as nothing rather than as a guess.
struct Scanner
{
    const std::string &text;
    size_t at = 0;

    void space()
    {
        while (at < text.size() && std::isspace(uint8_t(text[at])))
            ++at;
    }

    // A whole UTF-8 code point written as \uXXXX, which is how these files escape the
    // characters a keyboard has no name for.
    void appendCodepoint(std::string &out, unsigned long code)
    {
        if (code < 0x80)
            out += char(code);
        else if (code < 0x800)
            out += {char(0xc0 | (code >> 6)), char(0x80 | (code & 0x3f))};
        else if (code < 0x10000)
            out += {char(0xe0 | (code >> 12)), char(0x80 | ((code >> 6) & 0x3f)),
                    char(0x80 | (code & 0x3f))};
        else
            out += {char(0xf0 | (code >> 18)), char(0x80 | ((code >> 12) & 0x3f)),
                    char(0x80 | ((code >> 6) & 0x3f)), char(0x80 | (code & 0x3f))};
    }

    std::string string()
    {
        std::string out;
        if (at >= text.size() || text[at] != '"')
            return out;
        ++at;
        while (at < text.size()) {
            const char c = text[at++];
            if (c == '"')
                break;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at >= text.size())
                break;
            const char sign = text[at++];
            switch (sign) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'u': {
                unsigned long code = 0;
                for (int i = 0; i < 4 && at < text.size(); ++i) {
                    const char digit = text[at++];
                    const unsigned long value = std::isdigit(uint8_t(digit))
                            ? unsigned(digit - '0')
                            : (std::isalpha(uint8_t(digit))
                                       ? unsigned(std::tolower(uint8_t(digit)) - 'a' + 10)
                                       : 0UL);
                    code = code * 16 + value;
                }
                appendCodepoint(out, code);
                break;
            }
            default: out += sign; break;
            }
        }
        return out;
    }

    double number()
    {
        const size_t from = at;
        while (at < text.size() && (std::isdigit(uint8_t(text[at])) || text[at] == '-'
                                     || text[at] == '+' || text[at] == '.' || text[at] == 'e'
                                     || text[at] == 'E'))
            ++at;
        return double(std::strtod(text.substr(from, at - from).c_str(), nullptr));
    }

    // The first string of a list, which is all a card row has room for.
    std::string firstOfList()
    {
        std::string out;
        if (at >= text.size() || text[at] != '[')
            return out;
        ++at;
        while (at < text.size()) {
            space();
            if (at >= text.size())
                break;
            if (text[at] == '"') {
                const std::string one = string();
                if (out.empty())
                    out = one;
                continue;
            }
            if (text[at] == ']') {
                ++at;
                break;
            }
            ++at;
        }
        return out;
    }

    // Steps over whatever a value is, keeping the place where it ends.
    void skip()
    {
        space();
        if (at >= text.size())
            return;
        if (text[at] == '"') {
            string();
            return;
        }
        if (text[at] == '{' || text[at] == '[') {
            int depth = 0;
            bool inside = false;
            for (; at < text.size(); ++at) {
                const char c = text[at];
                if (inside) {
                    if (c == '\\')
                        ++at;
                    else if (c == '"')
                        inside = false;
                    continue;
                }
                if (c == '"')
                    inside = true;
                else if (c == '{' || c == '[')
                    ++depth;
                else if (c == '}' || c == ']') {
                    --depth;
                    if (depth <= 0) {
                        ++at;
                        return;
                    }
                }
            }
            return;
        }
        while (at < text.size() && text[at] != ',' && text[at] != '}' && text[at] != ']')
            ++at;
    }
};

// Walks one object, handing each member to `take` as its name, its text where it has text,
// and its number where it has one. `lists` names the keys whose value is a list of paths.
// Leaves `scan` at the member after the object's closing brace.
template<typename Take>
void object(Scanner &scan, const char *const *lists, size_t listCount, Take &&take)
{
    if (scan.at >= scan.text.size() || scan.text[scan.at] != '{')
        return;
    ++scan.at;
    while (scan.at < scan.text.size()) {
        scan.space();
        if (scan.at < scan.text.size() && scan.text[scan.at] == ',')
            ++scan.at;
        scan.space();
        if (scan.at >= scan.text.size())
            return;
        if (scan.text[scan.at] == '}') {
            ++scan.at;
            return;
        }
        const std::string name = scan.string();
        scan.space();
        if (scan.at < scan.text.size() && scan.text[scan.at] == ':')
            ++scan.at;
        scan.space();
        std::string text;
        double number = 0;
        bool isList = false;
        for (size_t i = 0; i < listCount; ++i)
            isList = isList || name == lists[i];
        if (isList)
            text = scan.firstOfList();
        else if (scan.at < scan.text.size() && scan.text[scan.at] == '"')
            text = scan.string();
        else if (scan.at < scan.text.size()
                 && (std::isdigit(uint8_t(scan.text[scan.at])) || scan.text[scan.at] == '-'))
            number = scan.number();
        else
            scan.skip();
        take(name, text, number);
    }
}

// Steps to the next object of the array `scan` is inside and reads it. False once the array
// is done, so a caller can stop early without walking the rest.
template<typename Take>
bool eachObject(Scanner &scan, const char *const *lists, size_t listCount, Take &&take)
{
    while (true) {
        scan.space();
        if (scan.at >= scan.text.size())
            return false;
        const char c = scan.text[scan.at];
        if (c == ',') {
            ++scan.at;
            continue;
        }
        if (c != '{')
            return false;
        object(scan, lists, listCount, take);
        return true;
    }
}

} // namespace cutefish::isle::json
