#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The messages between the launcher, the game module and the server.
// Each side reads them from strangers. Decode thus refuses each message that is not exactly right.
namespace remuda::net {

// It changes when a message changes. Only equal versions can play together.
inline constexpr std::uint16_t kVersion = 1;
inline constexpr std::size_t kMaxServerName = 64, kMaxPlayerName = 32, kMaxMessage = 128;  // in bytes

struct Query {  // launcher to server: "who are you?"
  std::uint16_t version = kVersion;
  bool operator==(const Query&) const = default;
};
struct Info {
  std::uint16_t version = kVersion;
  std::uint16_t players = 0, slots = 0;
  std::string name;
  bool operator==(const Info&) const = default;
};
struct Hello {  // module to server: "can I join?"
  std::uint16_t version = kVersion;
  std::string player_name;
  bool operator==(const Hello&) const = default;
};
struct Place {
  float x = 0, y = 0, z = 0, heading = 0;
  bool operator==(const Place&) const = default;
};
struct Welcome {
  std::uint16_t player = 0;
  std::uint32_t session = 0;
  Place spawn;
  bool operator==(const Welcome&) const = default;
};
enum class Reason : std::uint8_t { Full = 1, Version, NameInUse };
struct Refused {
  Reason reason = Reason::Full;
  bool operator==(const Refused&) const = default;
};
enum class PlayerState : std::uint8_t { Loading = 1, InWorld };
struct State {  // module to server
  PlayerState state = PlayerState::Loading;
  bool operator==(const State&) const = default;
};

using Message = std::variant<Query, Info, Hello, Welcome, Refused, State>;

// Empty if a field is not valid, for example a name that is too long.
std::vector<std::uint8_t> Encode(const Message& message);
// Query, Info and Hello from another version give only their version. The other fields are then empty.
std::optional<Message> Decode(std::span<const std::uint8_t> bytes);

// From 1 to `limit` bytes of valid UTF-8, without control characters and without spaces at the ends.
bool ValidName(std::string_view name, std::size_t limit);

}  // namespace remuda::net
