#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

// One encrypted connection between a player and a server, with GameNetworkingSockets.
// The encryption does not prove which server answers. Somebody who controls the network can still stand between both sides.
namespace remuda::net {

// Starts the network library for this program. It can be called more than one time. False if it does not start.
bool StartNetwork(std::string* error = nullptr);

using Bytes = std::vector<std::uint8_t>;

// The player side. Use it on one thread.
class Client {
 public:
  enum class State { Connecting, Connected, Closed };
  // `address` is an IP address with a port, such as 192.168.1.20:30120.
  explicit Client(const std::string& address);
  ~Client();
  Client(const Client&) = delete;
  Client& operator=(const Client&) = delete;

  State Current() const { return state_; }
  void Send(std::span<const std::uint8_t> bytes);
  // Gives each message that arrived. Call it often.
  void Poll(const std::function<void(const Bytes&)>& on_message);
  void Close();  // all sent messages still go out

 private:
  friend struct Callbacks;
  std::uint32_t connection_ = 0;
  State state_ = State::Closed;
};

// The server side. Use it on one thread.
class Listener {
 public:
  struct Events {
    std::function<void(std::uint32_t id)> on_connect;
    std::function<void(std::uint32_t id, const Bytes&)> on_message;
    std::function<void(std::uint32_t id)> on_disconnect;
  };
  // More connections than `limit` are refused, so that strangers cannot fill the memory.
  Listener(std::uint16_t port, std::size_t limit, Events events);
  // Ends all connections at once. To send last messages, call Close for each one and wait a short time first.
  ~Listener();
  Listener(const Listener&) = delete;
  Listener& operator=(const Listener&) = delete;

  bool Ok() const { return socket_ != 0; }
  void Send(std::uint32_t id, std::span<const std::uint8_t> bytes);
  // All sent messages still go out. on_disconnect comes with the next Poll.
  void Close(std::uint32_t id);
  void Poll();

 private:
  friend struct Callbacks;
  void End(std::uint32_t id);

  Events events_;
  std::size_t limit_;
  std::uint32_t socket_ = 0, group_ = 0;
  std::map<std::uint32_t, bool> connections_;  // true: this side closed it
};

constexpr std::uint16_t kDefaultPort = 30120;

// Gives the IP address with the port for a name such as play.example.com:30120. Without a port, it uses the standard port.
// Empty if there is none. It can take some seconds.
std::string Resolve(const std::string& address);

}  // namespace remuda::net
