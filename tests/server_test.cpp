#include "server.h"

#include <doctest/doctest.h>

using namespace remuda;
using namespace std::chrono_literals;

namespace {
struct Fixture {
  std::map<ConnectionId, std::vector<net::Message>> sent;
  std::vector<ConnectionId> closed;
  std::vector<std::string> log;
  Server server;
  explicit Fixture(std::uint16_t slots = 2)
      : server({.name = "Test", .slots = slots, .spawn = {1, 2, 3, 4}},
               {[this](ConnectionId id, const std::vector<std::uint8_t>& bytes) { sent[id].push_back(net::Decode(bytes).value()); },
                [this](ConnectionId id) { closed.push_back(id); }, [this](std::string_view line) { log.emplace_back(line); }}) {}
  void Send(ConnectionId id, const net::Message& message) { server.OnMessage(id, net::Encode(message)); }
  void Join(ConnectionId id, const std::string& name) {
    server.OnConnect(id, 0ms);
    Send(id, net::Hello{.player_name = name});
  }
  bool Got(ConnectionId id, const net::Message& message) { return !sent[id].empty() && sent[id].back() == message; }
};
}  // namespace

TEST_CASE("the launcher gets the information of the server, and does not use a place") {
  Fixture f;
  f.Join(1, "John");
  f.server.OnConnect(2, 0ms);
  f.Send(2, net::Query{});
  CHECK(f.Got(2, net::Info{.players = 1, .slots = 2, .name = "Test"}));
  CHECK(f.server.PlayerCount() == 1);
}

TEST_CASE("a player joins, loads, stands in the world and leaves") {
  Fixture f;
  f.Join(5, "John");
  CHECK(f.Got(5, net::Welcome{.player = 1, .session = 1, .spawn = {1, 2, 3, 4}}));
  CHECK(f.server.Status() == "Test: 1 of 2 players\n  1 John (loading)\n");
  f.Send(5, net::State{net::PlayerState::InWorld});
  CHECK(f.server.Status() == "Test: 1 of 2 players\n  1 John (in the world)\n");
  f.server.OnDisconnect(5);
  CHECK(f.server.Status() == "Test: 0 of 2 players\n");
  CHECK(f.log.back() == "player 1 \"John\" left");
}

TEST_CASE("the server refuses a player with a reason, and closes the connection") {
  Fixture f;
  f.Join(1, "John");
  net::Reason reason{};
  SUBCASE("name") {
    f.Join(3, "JOHN");
    reason = net::Reason::NameInUse;
  }
  SUBCASE("full") {
    f.Join(2, "Bonnie");
    f.Join(3, "Abraham");
    reason = net::Reason::Full;
  }
  SUBCASE("version") {
    f.server.OnConnect(3, 0ms);
    f.server.OnMessage(3, std::vector<std::uint8_t>{3, 9, 0, 1, 2});
    reason = net::Reason::Version;
  }
  CHECK(f.Got(3, net::Refused{reason}));
  CHECK(f.closed == std::vector<ConnectionId>{3});
  // Later messages on the closed connection have no effect.
  const auto count = f.sent[3].size();
  f.Send(3, net::Hello{.player_name = "Other"});
  CHECK(f.sent[3].size() == count);
}

TEST_CASE("a place and an ID are free again after a player leaves") {
  Fixture f;
  f.Join(1, "John");
  f.Join(2, "Bonnie");
  f.server.OnDisconnect(1);
  f.Join(3, "John");
  CHECK(f.Got(3, net::Welcome{.player = 1, .session = 1, .spawn = {1, 2, 3, 4}}));
}

TEST_CASE("bad and unexpected messages close the connection") {
  Fixture f;
  f.server.OnConnect(1, 0ms);
  SUBCASE("bytes") { f.server.OnMessage(1, std::vector<std::uint8_t>{99, 1}); }
  SUBCASE("state before hello") { f.Send(1, net::State{}); }
  SUBCASE("a message that only the server sends") { f.Send(1, net::Refused{}); }
  SUBCASE("second hello") {
    f.Send(1, net::Hello{.player_name = "John"});
    f.Send(1, net::Hello{.player_name = "Jack"});
  }
  CHECK(f.closed == std::vector<ConnectionId>{1});
}

TEST_CASE("a connection that never becomes a player ends after 10 seconds") {
  Fixture f;
  f.Join(1, "John");
  f.server.OnConnect(2, 1s);
  f.Send(2, net::Query{});
  f.server.OnTick(10'999ms);
  CHECK(f.closed.empty());
  f.server.OnTick(11s);
  f.server.OnTick(12s);
  CHECK(f.closed == std::vector<ConnectionId>{2});
}

TEST_CASE("messages from an unknown connection have no effect") {
  Fixture f;
  f.Send(9, net::Hello{.player_name = "John"});
  f.server.OnDisconnect(9);
  CHECK(f.sent.empty());
  CHECK(f.server.PlayerCount() == 0);
}
