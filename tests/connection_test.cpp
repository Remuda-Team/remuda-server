#include "remuda_net/connection.h"

#include <doctest/doctest.h>

#include <memory>
#include <thread>

#include "server.h"

using namespace remuda;
using namespace std::chrono_literals;

namespace {
constexpr std::uint16_t kPort = 30999;
const std::string kHere = "127.0.0.1:30999";

// A real server and real players, in one program.
struct Network {
  std::vector<std::string> log;
  std::unique_ptr<net::Listener> listener;
  Server server;
  explicit Network(std::uint16_t slots = 2, std::size_t limit = 8)
      : server({.name = "Test", .slots = slots, .spawn = {1, 2, 3, 4}},
               {[this](auto id, const auto& bytes) { listener->Send(id, bytes); }, [this](auto id) { listener->Close(id); },
                [this](std::string_view line) { log.emplace_back(line); }}) {
    listener = std::make_unique<net::Listener>(kPort, limit,
                                               net::Listener::Events{[this](auto id) { server.OnConnect(id, 0ms); },
                                                                     [this](auto id, const auto& bytes) { server.OnMessage(id, bytes); },
                                                                     [this](auto id) { server.OnDisconnect(id); }});
    REQUIRE(listener->Ok());
  }
};
struct Player {
  net::Client client{kHere};
  std::vector<net::Message> got;
  void Poll() {
    client.Poll([this](const net::Bytes& bytes) {
      if (const auto message = net::Decode(bytes)) got.push_back(*message);
    });
  }
};
template <typename Done>
bool Run(Network* network, std::vector<Player*> players, Done done, std::chrono::milliseconds limit = 5s) {
  const auto end = std::chrono::steady_clock::now() + limit;
  while (!done()) {
    if (std::chrono::steady_clock::now() > end) return false;
    if (network && network->listener) network->listener->Poll();
    for (Player* player : players) player->Poll();
    std::this_thread::sleep_for(2ms);
  }
  return true;
}
}  // namespace

TEST_CASE("a player joins over a real connection and leaves") {
  Network network;
  auto player = std::make_unique<Player>();
  player->client.Send(net::Encode(net::Hello{.player_name = "John"}));  // also before the connection is ready
  REQUIRE(Run(&network, {player.get()}, [&] { return !player->got.empty(); }));
  CHECK((player->got[0] == net::Message(net::Welcome{.player = 1, .session = 1, .spawn = {1, 2, 3, 4}})));
  CHECK(player->client.Current() == net::Client::State::Connected);
  player.reset();
  CHECK(Run(&network, {}, [&] { return network.server.PlayerCount() == 0; }));
  CHECK(network.log.back() == "player 1 \"John\" left");
}

TEST_CASE("a refused player gets the reason before the connection ends") {
  Network network(1);
  Player first, second;
  first.client.Send(net::Encode(net::Hello{.player_name = "John"}));
  REQUIRE(Run(&network, {&first, &second}, [&] { return !first.got.empty(); }));
  second.client.Send(net::Encode(net::Hello{.player_name = "Bonnie"}));
  REQUIRE(Run(&network, {&first, &second}, [&] { return second.client.Current() == net::Client::State::Closed; }));
  REQUIRE(second.got.size() == 1);
  CHECK((second.got[0] == net::Message(net::Refused{net::Reason::Full})));
  CHECK(first.client.Current() == net::Client::State::Connected);
}

TEST_CASE("the player sees that the server stopped") {
  Network network;
  Player player;
  REQUIRE(Run(&network, {&player}, [&] { return player.client.Current() == net::Client::State::Connected; }));
  network.listener.reset();
  CHECK(Run(nullptr, {&player}, [&] { return player.client.Current() == net::Client::State::Closed; }));
}

TEST_CASE("the attempt ends when no server answers") {
  Player player;
  CHECK(Run(nullptr, {&player}, [&] { return player.client.Current() == net::Client::State::Closed; }, 12s));
}

TEST_CASE("connections over the limit are refused, and the others stay") {
  Network network(2, 2);
  Player a, b, c;
  REQUIRE(Run(&network, {&a, &b}, [&] { return a.client.Current() == net::Client::State::Connected && b.client.Current() == net::Client::State::Connected; }));
  CHECK(Run(&network, {&a, &b, &c}, [&] { return c.client.Current() == net::Client::State::Closed; }));
  CHECK(a.client.Current() == net::Client::State::Connected);
}

TEST_CASE("an address that is not correct closes at once, and names become numbers") {
  CHECK(net::Client("play.example.com:30120").Current() == net::Client::State::Closed);
  CHECK(net::Client("127.0.0.1").Current() == net::Client::State::Closed);
  CHECK(net::Resolve("localhost:30120") == "127.0.0.1:30120");
  CHECK(net::Resolve("192.168.1.20:4000") == "192.168.1.20:4000");
  CHECK(net::Resolve("192.168.1.20") == "192.168.1.20:30120");  // without a port: the standard port
  CHECK(net::Resolve("192.168.1.20:") == "");
  CHECK(net::Resolve("") == "");
  CHECK(net::Resolve("no-such-name.invalid:1") == "");
}
