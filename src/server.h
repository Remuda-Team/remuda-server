#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "remuda_net/messages.h"

namespace remuda {

struct ServerSettings {
  std::string name = "Remuda Server";
  std::uint16_t slots = 16;
  net::Place spawn;
};

using ConnectionId = std::uint32_t;

// The rules of the server. It knows nothing about the network: it gets bytes and gives bytes.
class Server {
 public:
  using Time = std::chrono::milliseconds;
  struct Output {
    std::function<void(ConnectionId, const std::vector<std::uint8_t>&)> send;
    // Ends the connection after all sent bytes arrive.
    std::function<void(ConnectionId)> close;
    std::function<void(std::string_view)> log;
  };
  // A connection must become a player in this time. A connection that only asks for the information ends too.
  static constexpr Time kHelloLimit{10'000};
  static constexpr std::uint32_t kMainSession = 1;

  Server(ServerSettings settings, Output output) : settings_(std::move(settings)), output_(std::move(output)) {}

  void OnConnect(ConnectionId id, Time now);
  void OnMessage(ConnectionId id, std::span<const std::uint8_t> bytes);
  void OnDisconnect(ConnectionId id);
  void OnTick(Time now);

  std::uint16_t PlayerCount() const;
  std::vector<ConnectionId> Connections() const;
  // The text of the command "status".
  std::string Status() const;

 private:
  struct Connection {
    Time since{0};
    std::uint16_t player = 0;  // 0 until the server accepts the player
    std::string name;
    net::PlayerState state = net::PlayerState::Loading;
    bool closing = false;
  };
  void Join(ConnectionId id, Connection& connection, const net::Hello& hello);
  void Close(ConnectionId id, Connection& connection, std::string_view reason);
  std::uint16_t FreePlayerId() const;

  ServerSettings settings_;
  Output output_;
  std::map<ConnectionId, Connection> connections_;
};

}  // namespace remuda
