#include "remuda_net/connection.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <steam/isteamnetworkingutils.h>
#include <steam/steamnetworkingsockets.h>

#include <mutex>
#include <set>

namespace remuda::net {
namespace {
// A change of a connection can arrive after its owner is gone. So each owner is in this list while it exists.
std::mutex g_mutex;
std::set<void*> g_clients, g_listeners;

bool Exists(std::set<void*>& owners, void* owner) {
  std::lock_guard lock(g_mutex);
  return owners.contains(owner);
}
void Add(std::set<void*>& owners, void* owner) {
  std::lock_guard lock(g_mutex);
  owners.insert(owner);
}
void Remove(std::set<void*>& owners, void* owner) {
  std::lock_guard lock(g_mutex);
  owners.erase(owner);
}

constexpr int kBatch = 32;
constexpr int kConnectLimit = 8'000, kSilenceLimit = 10'000;  // milliseconds

void SendBytes(HSteamNetConnection connection, std::span<const std::uint8_t> bytes) {
  if (bytes.empty()) return;
  SteamNetworkingSockets()->SendMessageToConnection(connection, bytes.data(), static_cast<uint32>(bytes.size()), k_nSteamNetworkingSend_Reliable, nullptr);
}
Bytes Take(ISteamNetworkingMessage* message) {
  const auto* data = static_cast<const std::uint8_t*>(message->m_pData);
  Bytes bytes(data, data + message->m_cbSize);
  message->Release();
  return bytes;
}
bool HasEnded(ESteamNetworkingConnectionState state) {
  return state == k_ESteamNetworkingConnectionState_ClosedByPeer || state == k_ESteamNetworkingConnectionState_ProblemDetectedLocally;
}
}  // namespace

struct Callbacks {
  static void OnClient(SteamNetConnectionStatusChangedCallback_t* change) {
    auto* client = reinterpret_cast<Client*>(change->m_info.m_nUserData);
    if (!Exists(g_clients, client) || client->connection_ != change->m_hConn) return;
    if (change->m_info.m_eState == k_ESteamNetworkingConnectionState_Connected) client->state_ = Client::State::Connected;
    if (HasEnded(change->m_info.m_eState)) {
      client->state_ = Client::State::Closed;  // Poll still reads the last messages, and then closes the handle
    }
  }
  static void OnListener(SteamNetConnectionStatusChangedCallback_t* change) {
    auto* listener = reinterpret_cast<Listener*>(change->m_info.m_nUserData);
    if (!Exists(g_listeners, listener)) return;
    const HSteamNetConnection id = change->m_hConn;
    auto* sockets = SteamNetworkingSockets();
    if (change->m_info.m_eState == k_ESteamNetworkingConnectionState_Connecting && !listener->connections_.contains(id)) {
      if (listener->connections_.size() >= listener->limit_ || sockets->AcceptConnection(id) != k_EResultOK) {
        sockets->CloseConnection(id, 0, nullptr, false);
        return;
      }
      sockets->SetConnectionPollGroup(id, listener->group_);
      listener->connections_[id] = false;
      listener->events_.on_connect(id);
    } else if (HasEnded(change->m_info.m_eState)) {
      listener->End(id);
    }
  }
};

bool StartNetwork(std::string* error) {
  static std::string problem;
  static const bool started = [] {
    SteamNetworkingErrMsg message;
    if (GameNetworkingSockets_Init(nullptr, message)) return true;
    problem = message;
    return false;
  }();
  if (!started && error) *error = problem;
  return started;
}

Client::Client(const std::string& address) {
  SteamNetworkingIPAddr ip;
  if (!StartNetwork() || !ip.ParseString(address.c_str()) || ip.m_port == 0) return;
  Add(g_clients, this);
  SteamNetworkingConfigValue_t options[4];
  options[0].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, reinterpret_cast<void*>(&Callbacks::OnClient));
  options[1].SetInt64(k_ESteamNetworkingConfig_ConnectionUserData, reinterpret_cast<int64>(this));
  options[2].SetInt32(k_ESteamNetworkingConfig_TimeoutInitial, kConnectLimit);
  options[3].SetInt32(k_ESteamNetworkingConfig_TimeoutConnected, kSilenceLimit);
  connection_ = SteamNetworkingSockets()->ConnectByIPAddress(ip, 4, options);
  if (connection_ != k_HSteamNetConnection_Invalid) state_ = State::Connecting;
}

Client::~Client() {
  Close();
  Remove(g_clients, this);
}

void Client::Close() {
  if (connection_) SteamNetworkingSockets()->CloseConnection(connection_, 0, nullptr, true);
  connection_ = 0;
  state_ = State::Closed;
}

void Client::Send(std::span<const std::uint8_t> bytes) {
  if (connection_ && state_ != State::Closed) SendBytes(connection_, bytes);
}

void Client::Poll(const std::function<void(const Bytes&)>& on_message) {
  if (!connection_) return;
  SteamNetworkingSockets()->RunCallbacks();
  ISteamNetworkingMessage* messages[kBatch];
  for (int count; connection_ && (count = SteamNetworkingSockets()->ReceiveMessagesOnConnection(connection_, messages, kBatch)) > 0;) {
    for (int i = 0; i < count; ++i) on_message(Take(messages[i]));
  }
  if (state_ == State::Closed) Close();
}

Listener::Listener(std::uint16_t port, std::size_t limit, Events events) : events_(std::move(events)), limit_(limit) {
  if (!StartNetwork()) return;
  SteamNetworkingIPAddr address;
  address.Clear();
  address.m_port = port;
  Add(g_listeners, this);
  SteamNetworkingConfigValue_t options[4];
  options[0].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, reinterpret_cast<void*>(&Callbacks::OnListener));
  options[1].SetInt64(k_ESteamNetworkingConfig_ConnectionUserData, reinterpret_cast<int64>(this));
  options[2].SetInt32(k_ESteamNetworkingConfig_TimeoutInitial, kConnectLimit);
  options[3].SetInt32(k_ESteamNetworkingConfig_TimeoutConnected, kSilenceLimit);
  group_ = SteamNetworkingSockets()->CreatePollGroup();
  socket_ = SteamNetworkingSockets()->CreateListenSocketIP(address, 4, options);
}

Listener::~Listener() {
  Remove(g_listeners, this);
  auto* sockets = SteamNetworkingSockets();
  // Without a wait for open messages: the end of the listening socket stops such a wait, and the player then learns nothing.
  for (const auto& [id, closed] : connections_) {
    if (!closed) sockets->CloseConnection(id, 0, nullptr, false);
  }
  if (socket_) sockets->CloseListenSocket(socket_);
  if (group_) sockets->DestroyPollGroup(group_);
}

void Listener::Send(std::uint32_t id, std::span<const std::uint8_t> bytes) {
  const auto found = connections_.find(id);
  if (found != connections_.end() && !found->second) SendBytes(id, bytes);
}

void Listener::Close(std::uint32_t id) {
  const auto found = connections_.find(id);
  if (found == connections_.end() || found->second) return;
  found->second = true;
  SteamNetworkingSockets()->CloseConnection(id, 0, nullptr, true);
}

void Listener::End(std::uint32_t id) {
  const auto found = connections_.find(id);
  if (found == connections_.end()) return;
  const bool closed = found->second;
  connections_.erase(found);
  if (!closed) SteamNetworkingSockets()->CloseConnection(id, 0, nullptr, false);
  events_.on_disconnect(id);
}

void Listener::Poll() {
  if (!socket_) return;
  SteamNetworkingSockets()->RunCallbacks();
  ISteamNetworkingMessage* messages[kBatch];
  for (int count; (count = SteamNetworkingSockets()->ReceiveMessagesOnPollGroup(group_, messages, kBatch)) > 0;) {
    for (int i = 0; i < count; ++i) {
      const std::uint32_t id = messages[i]->m_conn;
      const Bytes bytes = Take(messages[i]);
      const auto found = connections_.find(id);
      if (found != connections_.end() && !found->second) events_.on_message(id, bytes);
    }
  }
  std::vector<std::uint32_t> closed;
  for (const auto& [id, mine] : connections_) {
    if (mine) closed.push_back(id);
  }
  for (const std::uint32_t id : closed) End(id);
}

std::string Resolve(const std::string& address) {
  const auto colon = address.find(':');
  const std::string host = address.substr(0, colon);
  const std::string port = colon == std::string::npos ? std::to_string(kDefaultPort) : address.substr(colon + 1);
  if (host.empty() || port.empty() || !StartNetwork()) return {};  // StartNetwork also starts Winsock
  addrinfo wanted{};
  wanted.ai_family = AF_INET;
  wanted.ai_socktype = SOCK_DGRAM;
  addrinfo* list = nullptr;
  if (getaddrinfo(host.c_str(), port.c_str(), &wanted, &list) != 0 || !list) return {};
  SteamNetworkingIPAddr ip;
  ip.Clear();
  const auto* first = reinterpret_cast<const sockaddr_in*>(list->ai_addr);
  ip.SetIPv4(ntohl(first->sin_addr.s_addr), ntohs(first->sin_port));
  freeaddrinfo(list);
  char text[SteamNetworkingIPAddr::k_cchMaxString]{};
  ip.ToString(text, sizeof text, true);
  return text;
}

}  // namespace remuda::net
