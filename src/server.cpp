#include "server.h"

#include <algorithm>
#include <format>

namespace remuda {
namespace {
// Two names that differ only in the case of A to Z count as the same name.
bool SameName(std::string_view a, std::string_view b) {
  const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; };
  return std::ranges::equal(a, b, {}, lower, lower);
}
}  // namespace

void Server::OnConnect(ConnectionId id, Time now) { connections_[id] = Connection{.since = now}; }

void Server::OnDisconnect(ConnectionId id) {
  const auto found = connections_.find(id);
  if (found == connections_.end()) return;
  const Connection gone = std::move(found->second);
  connections_.erase(found);
  if (gone.player) output_.log(std::format("player {} \"{}\" left", gone.player, gone.name));
}

void Server::OnMessage(ConnectionId id, std::span<const std::uint8_t> bytes) {
  const auto found = connections_.find(id);
  if (found == connections_.end() || found->second.closing) return;
  Connection& connection = found->second;
  const auto message = net::Decode(bytes);
  if (!message) return Close(id, connection, "bad message");
  if (std::holds_alternative<net::Query>(*message) && !connection.player) {
    output_.send(id, net::Encode(net::Info{.players = PlayerCount(), .slots = settings_.slots, .name = settings_.name}));
  } else if (const auto* hello = std::get_if<net::Hello>(&*message); hello && !connection.player) {
    Join(id, connection, *hello);
  } else if (const auto* state = std::get_if<net::State>(&*message); state && connection.player) {
    if (connection.state == state->state) return;
    connection.state = state->state;
    output_.log(std::format("player {} \"{}\" is {}", connection.player, connection.name,
                            state->state == net::PlayerState::InWorld ? "in the world" : "loading"));
  } else {
    Close(id, connection, "unexpected message");
  }
}

void Server::Join(ConnectionId id, Connection& connection, const net::Hello& hello) {
  const auto refuse = [&](net::Reason reason, std::string_view text) {
    output_.send(id, net::Encode(net::Refused{reason}));
    Close(id, connection, text);
  };
  if (hello.version != net::kVersion) return refuse(net::Reason::Version, "other version");
  if (PlayerCount() >= settings_.slots) return refuse(net::Reason::Full, "server is full");
  const bool used = std::ranges::any_of(connections_, [&](const auto& item) { return item.second.player && SameName(item.second.name, hello.player_name); });
  if (used) return refuse(net::Reason::NameInUse, "name in use");
  connection.player = FreePlayerId();
  connection.name = hello.player_name;
  output_.send(id, net::Encode(net::Welcome{.player = connection.player, .session = kMainSession, .spawn = settings_.spawn}));
  output_.log(std::format("player {} \"{}\" joined", connection.player, connection.name));
}

void Server::Close(ConnectionId id, Connection& connection, std::string_view reason) {
  output_.log(std::format("connection {} closed: {}", id, reason));
  connection.closing = true;
  output_.close(id);  // it can call OnDisconnect, so this is the last use of the connection
}

void Server::OnTick(Time now) {
  std::vector<ConnectionId> late;
  for (const auto& [id, connection] : connections_) {
    if (!connection.player && !connection.closing && now - connection.since >= kHelloLimit) late.push_back(id);
  }
  for (const ConnectionId id : late) Close(id, connections_.at(id), "no player after 10 seconds");
}

std::vector<ConnectionId> Server::Connections() const {
  std::vector<ConnectionId> ids;
  for (const auto& [id, connection] : connections_) ids.push_back(id);
  return ids;
}

std::uint16_t Server::PlayerCount() const {
  return static_cast<std::uint16_t>(std::ranges::count_if(connections_, [](const auto& item) { return item.second.player != 0; }));
}

std::uint16_t Server::FreePlayerId() const {
  std::uint16_t id = 1;
  while (std::ranges::any_of(connections_, [&](const auto& item) { return item.second.player == id; })) ++id;
  return id;
}

std::string Server::Status() const {
  std::string text = std::format("{}: {} of {} players\n", settings_.name, PlayerCount(), settings_.slots);
  std::vector<const Connection*> players;
  for (const auto& [id, connection] : connections_) {
    if (connection.player) players.push_back(&connection);
  }
  std::ranges::sort(players, {}, &Connection::player);
  for (const Connection* player : players) {
    text += std::format("  {} {} ({})\n", player->player, player->name, player->state == net::PlayerState::InWorld ? "in the world" : "loading");
  }
  return text;
}

}  // namespace remuda
