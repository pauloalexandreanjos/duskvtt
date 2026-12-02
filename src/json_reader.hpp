#pragma once

#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace vtt::detail {
// Small schema-driven JSON reader shared by campaign and scene metadata.
class JsonReader {
public:
  explicit JsonReader(std::string_view text) : text_(text) {}
  bool consume(char c) {
    whitespace();
    if (position_ == text_.size() || text_[position_] != c)
      return false;
    ++position_;
    return true;
  }
  bool end() {
    whitespace();
    return position_ == text_.size();
  }
  std::optional<uint32_t> integer() {
    whitespace();
    const auto start = position_;
    while (position_ < text_.size() && text_[position_] >= '0' &&
           text_[position_] <= '9')
      ++position_;
    if (position_ == start || (text_[start] == '0' && position_ > start + 1))
      return {};
    uint32_t result = 0;
    const auto parsed =
        std::from_chars(text_.data() + start, text_.data() + position_, result);
    if (parsed.ec != std::errc{})
      return {};
    return result;
  }
  std::optional<double> number() {
    whitespace();
    const auto start = position_;
    if (position_ < text_.size() && text_[position_] == '-')
      ++position_;
    const auto digits = position_;
    if (position_ < text_.size() && text_[position_] == '0')
      ++position_;
    else
      while (position_ < text_.size() && text_[position_] >= '0' &&
             text_[position_] <= '9')
        ++position_;
    if (position_ == digits)
      return {};
    if (position_ < text_.size() && text_[position_] == '.') {
      ++position_;
      const auto fraction = position_;
      while (position_ < text_.size() && text_[position_] >= '0' &&
             text_[position_] <= '9')
        ++position_;
      if (position_ == fraction)
        return {};
    }
    if (position_ < text_.size() &&
        (text_[position_] == 'e' || text_[position_] == 'E')) {
      ++position_;
      if (position_ < text_.size() &&
          (text_[position_] == '+' || text_[position_] == '-'))
        ++position_;
      const auto exponent = position_;
      while (position_ < text_.size() && text_[position_] >= '0' &&
             text_[position_] <= '9')
        ++position_;
      if (position_ == exponent)
        return {};
    }
    double result = 0;
    const auto parsed =
        std::from_chars(text_.data() + start, text_.data() + position_, result);
    if (parsed.ec != std::errc{} || !std::isfinite(result))
      return {};
    return result;
  }
  std::optional<bool> boolean() {
    whitespace();
    for (const auto &[literal, value] :
         {std::pair<std::string_view, bool>{"true", true}, {"false", false}}) {
      if (text_.substr(position_, literal.size()) == literal) {
        position_ += literal.size();
        return value;
      }
    }
    return {};
  }
  std::optional<std::string> string() {
    if (!consume('"'))
      return {};
    std::string result;
    while (position_ < text_.size()) {
      const auto c = static_cast<unsigned char>(text_[position_++]);
      if (c == '"')
        return result;
      if (c < 0x20)
        return {};
      if (c != '\\') {
        result += static_cast<char>(c);
        continue;
      }
      if (position_ == text_.size())
        return {};
      switch (text_[position_++]) {
      case '"':
        result += '"';
        break;
      case '\\':
        result += '\\';
        break;
      case '/':
        result += '/';
        break;
      case 'b':
        result += '\b';
        break;
      case 'f':
        result += '\f';
        break;
      case 'n':
        result += '\n';
        break;
      case 'r':
        result += '\r';
        break;
      case 't':
        result += '\t';
        break;
      case 'u': {
        auto codepoint = hexQuad();
        if (!codepoint)
          return {};
        if (*codepoint >= 0xd800 && *codepoint <= 0xdbff) {
          if (text_.substr(position_, 2) != "\\u")
            return {};
          position_ += 2;
          auto low = hexQuad();
          if (!low || *low < 0xdc00 || *low > 0xdfff)
            return {};
          *codepoint = 0x10000 + ((*codepoint - 0xd800) << 10) + *low - 0xdc00;
        } else if (*codepoint >= 0xdc00 && *codepoint <= 0xdfff)
          return {};
        appendUtf8(result, *codepoint);
        break;
      }
      default:
        return {};
      }
    }
    return {};
  }

private:
  void whitespace() {
    while (position_ < text_.size() &&
           (text_[position_] == ' ' || text_[position_] == '\t' ||
            text_[position_] == '\n' || text_[position_] == '\r'))
      ++position_;
  }
  std::optional<uint32_t> hexQuad() {
    if (text_.size() - position_ < 4)
      return {};
    uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = text_[position_++];
      value <<= 4;
      if (c >= '0' && c <= '9')
        value |= c - '0';
      else if (c >= 'a' && c <= 'f')
        value |= c - 'a' + 10;
      else if (c >= 'A' && c <= 'F')
        value |= c - 'A' + 10;
      else
        return {};
    }
    return value;
  }
  static void appendUtf8(std::string &out, uint32_t codepoint) {
    if (codepoint <= 0x7f)
      out += static_cast<char>(codepoint);
    else if (codepoint <= 0x7ff) {
      out += static_cast<char>(0xc0 | (codepoint >> 6));
      out += static_cast<char>(0x80 | (codepoint & 0x3f));
    } else if (codepoint <= 0xffff) {
      out += static_cast<char>(0xe0 | (codepoint >> 12));
      out += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
      out += static_cast<char>(0x80 | (codepoint & 0x3f));
    } else {
      out += static_cast<char>(0xf0 | (codepoint >> 18));
      out += static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f));
      out += static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f));
      out += static_cast<char>(0x80 | (codepoint & 0x3f));
    }
  }
  std::string_view text_;
  size_t position_ = 0;
};
} // namespace vtt::detail
