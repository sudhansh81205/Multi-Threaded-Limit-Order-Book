#ifndef JSONOBJECT_H
#define JSONOBJECT_H

#include <charconv>
#include <map>
#include <string>
#include <utility>

// Request schema: a flat object of strings and signed 32-bit integers.
// Parse the entire body and reject duplicate keys, trailing data and coercion.
class JsonObject
{
    struct Value { std::string text; bool isString = false; };
    std::map<std::string, Value> fields;

public:
    bool parse(const std::string& input)
    {
        fields.clear();
        std::size_t pos = 0;
        auto whitespace = [&] {
            while (pos < input.size() && (input[pos] == ' ' || input[pos] == '\n' ||
                   input[pos] == '\r' || input[pos] == '\t')) ++pos;
        };
        auto quoted = [&](std::string& text) {
            if (pos >= input.size() || input[pos++] != '"') return false;
            while (pos < input.size())
            {
                char c = input[pos++];
                if (c == '"') return true;
                if (static_cast<unsigned char>(c) < 32) return false;
                if (c == '\\')
                {
                    if (pos == input.size()) return false;
                    c = input[pos++];
                    switch (c)
                    {
                    case '"': case '\\': case '/': break;
                    case 'b': c = '\b'; break;
                    case 'f': c = '\f'; break;
                    case 'n': c = '\n'; break;
                    case 'r': c = '\r'; break;
                    case 't': c = '\t'; break;
                    case 'u':
                    {
                        // API names and side values are ASCII; accept ASCII Unicode escapes.
                        if (input.size() - pos < 4) return false;
                        unsigned int code = 0;
                        for (int i = 0; i < 4; ++i)
                        {
                            char digit = input[pos++];
                            code *= 16;
                            if (digit >= '0' && digit <= '9') code += digit - '0';
                            else if (digit >= 'a' && digit <= 'f') code += digit - 'a' + 10;
                            else if (digit >= 'A' && digit <= 'F') code += digit - 'A' + 10;
                            else return false;
                        }
                        if (code > 127) return false;
                        c = static_cast<char>(code);
                        break;
                    }
                    default: return false;
                    }
                }
                text += c;
            }
            return false;
        };
        whitespace();
        if (pos == input.size() || input[pos++] != '{') return false;
        whitespace();
        if (pos < input.size() && input[pos] == '}') ++pos;
        else while (true)
        {
            std::string key;
            if (!quoted(key)) return false;
            whitespace();
            if (pos == input.size() || input[pos++] != ':') return false;
            whitespace();
            Value value;
            if (pos < input.size() && input[pos] == '"')
            {
                value.isString = true;
                if (!quoted(value.text)) return false;
            }
            else
            {
                const auto start = pos;
                if (pos < input.size() && input[pos] == '-') ++pos;
                const auto digits = pos;
                while (pos < input.size() && input[pos] >= '0' && input[pos] <= '9') ++pos;
                if (pos == digits || (pos - digits > 1 && input[digits] == '0')) return false;
                value.text = input.substr(start, pos - start);
                int number = 0;
                const auto result = std::from_chars(value.text.data(), value.text.data() + value.text.size(), number);
                if (result.ec != std::errc{}) return false;
            }
            if (!fields.emplace(key, std::move(value)).second) return false;
            whitespace();
            if (pos == input.size()) return false;
            if (input[pos] == '}') { ++pos; break; }
            if (input[pos++] != ',') return false;
            whitespace();
        }
        whitespace();
        return pos == input.size();
    }

    bool contains(const std::string& key) const { return fields.count(key) != 0; }
    bool getInt(const std::string& key, int& value) const
    {
        const auto it = fields.find(key);
        if (it == fields.end() || it->second.isString) return false;
        const auto& text = it->second.text;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        return result.ec == std::errc{} && result.ptr == text.data() + text.size();
    }
    bool getString(const std::string& key, std::string& value) const
    {
        const auto it = fields.find(key);
        if (it == fields.end() || !it->second.isString) return false;
        value = it->second.text;
        return true;
    }
};

#endif
