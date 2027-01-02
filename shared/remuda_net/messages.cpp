#include "remuda_net/messages.h"

#include <bit>
#include <cmath>

namespace remuda::net {
namespace {
enum Kind : std::uint8_t { kQuery = 1, kInfo, kHello, kWelcome, kRefused, kState };
constexpr float kMaxCoordinate = 100'000.0f;

bool ValidNumber(float value) { return std::isfinite(value) && std::abs(value) <= kMaxCoordinate; }

class Writer {
 public:
  explicit Writer(std::uint8_t kind) { Number(kind); }
  template <typename T>
  void Number(T value) {
    for (std::size_t i = 0; i < sizeof value; ++i) bytes_.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
  }
  void Float(float value) {
    ok_ = ok_ && ValidNumber(value);
    Number(std::bit_cast<std::uint32_t>(value));
  }
  void Name(std::string_view name, std::size_t limit) {
    ok_ = ok_ && ValidName(name, limit);
    Number(static_cast<std::uint8_t>(name.size()));
    bytes_.insert(bytes_.end(), name.begin(), name.end());
  }
  std::vector<std::uint8_t> Take() { return ok_ ? std::move(bytes_) : std::vector<std::uint8_t>{}; }

 private:
  std::vector<std::uint8_t> bytes_;
  bool ok_ = true;
};

// After one read that fails, all later reads give zero and End gives false.
class Reader {
 public:
  explicit Reader(std::span<const std::uint8_t> bytes) : bytes_(bytes) {}
  template <typename T>
  T Number() {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < sizeof(T); ++i) value |= static_cast<std::uint64_t>(Byte()) << (8 * i);
    return static_cast<T>(value);
  }
  float Float() {
    const float value = std::bit_cast<float>(Number<std::uint32_t>());
    ok_ = ok_ && ValidNumber(value);
    return ok_ ? value : 0.0f;
  }
  std::string Name(std::size_t limit) {
    std::string name(Number<std::uint8_t>(), '\0');
    for (char& letter : name) letter = static_cast<char>(Byte());
    ok_ = ok_ && ValidName(name, limit);
    return name;
  }
  template <typename T>
  T Choice(T last) {
    const auto value = Number<std::uint8_t>();
    ok_ = ok_ && value >= 1 && value <= static_cast<std::uint8_t>(last);
    return static_cast<T>(value);
  }
  bool Ok() const { return ok_; }
  bool End() const { return ok_ && at_ == bytes_.size(); }

 private:
  std::uint8_t Byte() {
    if (at_ >= bytes_.size()) ok_ = false;
    return ok_ ? bytes_[at_++] : std::uint8_t{0};
  }
  std::span<const std::uint8_t> bytes_;
  std::size_t at_ = 0;
  bool ok_ = true;
};

struct Encoder {
  std::vector<std::uint8_t> operator()(const Query& m) const {
    Writer w(kQuery);
    w.Number(m.version);
    return w.Take();
  }
  std::vector<std::uint8_t> operator()(const Info& m) const {
    Writer w(kInfo);
    w.Number(m.version);
    w.Number(m.players);
    w.Number(m.slots);
    w.Name(m.name, kMaxServerName);
    return w.Take();
  }
  std::vector<std::uint8_t> operator()(const Hello& m) const {
    Writer w(kHello);
    w.Number(m.version);
    w.Name(m.player_name, kMaxPlayerName);
    return w.Take();
  }
  std::vector<std::uint8_t> operator()(const Welcome& m) const {
    Writer w(kWelcome);
    w.Number(m.player);
    w.Number(m.session);
    for (const float value : {m.spawn.x, m.spawn.y, m.spawn.z, m.spawn.heading}) w.Float(value);
    return w.Take();
  }
  std::vector<std::uint8_t> operator()(const Refused& m) const {
    Writer w(kRefused);
    w.Number(static_cast<std::uint8_t>(m.reason));
    return w.Take();
  }
  std::vector<std::uint8_t> operator()(const State& m) const {
    Writer w(kState);
    w.Number(static_cast<std::uint8_t>(m.state));
    return w.Take();
  }
};
}  // namespace

bool ValidName(std::string_view name, std::size_t limit) {
  if (name.empty() || name.size() > limit || name.front() == ' ' || name.back() == ' ') return false;
  for (std::size_t i = 0; i < name.size();) {
    const auto first = static_cast<std::uint8_t>(name[i]);
    const int length = first < 0x80 ? 1 : (first & 0xE0) == 0xC0 ? 2 : (first & 0xF0) == 0xE0 ? 3 : (first & 0xF8) == 0xF0 ? 4 : 0;
    if (length == 0 || i + length > name.size()) return false;
    std::uint32_t letter = length == 1 ? first : first & (0x7Fu >> length);
    for (int k = 1; k < length; ++k) {
      const auto next = static_cast<std::uint8_t>(name[i + k]);
      if ((next & 0xC0) != 0x80) return false;
      letter = letter << 6 | (next & 0x3Fu);
    }
    constexpr std::uint32_t kSmallest[] = {0, 0, 0x80, 0x800, 0x10000};
    if (letter < kSmallest[length] || letter > 0x10FFFF || (letter >= 0xD800 && letter <= 0xDFFF)) return false;
    if (letter < 0x20 || (letter >= 0x7F && letter <= 0x9F)) return false;
    // Marks that change the direction or hide text. With them, a name can look like another one.
    if ((letter >= 0x200B && letter <= 0x200F) || (letter >= 0x2028 && letter <= 0x202E) || (letter >= 0x2060 && letter <= 0x206F) || letter == 0xFEFF) return false;
    i += length;
  }
  return true;
}

std::vector<std::uint8_t> Encode(const Message& message) { return std::visit(Encoder{}, message); }

std::optional<Message> Decode(std::span<const std::uint8_t> bytes) {
  if (bytes.size() > kMaxMessage) return std::nullopt;
  Reader r(bytes);
  Message message;
  const auto kind = r.Number<std::uint8_t>();
  switch (kind) {
    case kQuery:
    case kInfo:
    case kHello: {
      const auto version = r.Number<std::uint16_t>();
      const bool same = version == kVersion;
      if (kind == kQuery) {
        message = Query{version};
      } else if (kind == kInfo) {
        Info info{.version = version};
        if (same) {
          info.players = r.Number<std::uint16_t>();
          info.slots = r.Number<std::uint16_t>();
          info.name = r.Name(kMaxServerName);
        }
        message = std::move(info);
      } else {
        message = Hello{version, same ? r.Name(kMaxPlayerName) : std::string()};
      }
      if (!same) return r.Ok() ? std::optional(message) : std::nullopt;
      break;
    }
    case kWelcome: {
      Welcome welcome;
      welcome.player = r.Number<std::uint16_t>();
      welcome.session = r.Number<std::uint32_t>();
      for (float* value : {&welcome.spawn.x, &welcome.spawn.y, &welcome.spawn.z, &welcome.spawn.heading}) *value = r.Float();
      message = welcome;
      break;
    }
    case kRefused: message = Refused{r.Choice(Reason::NameInUse)}; break;
    case kState: message = State{r.Choice(PlayerState::InWorld)}; break;
    default: return std::nullopt;
  }
  return r.End() ? std::optional(message) : std::nullopt;
}

}  // namespace remuda::net
