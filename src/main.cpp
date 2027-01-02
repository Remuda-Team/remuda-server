// remuda-server.exe: the program that server owners start. Its files are in the folder of the program.
#include <windows.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <queue>
#include <thread>

#include "remuda_net/connection.h"
#include "server.h"
#include "settings.h"

namespace {
namespace fs = std::filesystem;
std::atomic<bool> g_stop{false};

BOOL WINAPI OnConsoleClose(DWORD) {
  g_stop = true;
  Sleep(2000);  // the main thread says goodbye to the players
  return TRUE;
}

fs::path OwnFolder() {
  std::wstring path(32768, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
  return fs::path(path).parent_path();
}

// The commands arrive on their own thread, because a read of the console waits.
class Commands {
 public:
  Commands() {
    std::thread([this] {
      for (std::string line; std::getline(std::cin, line);) {
        std::lock_guard lock(mutex_);
        lines_.push(line);
      }
    }).detach();
  }
  bool Next(std::string& line) {
    std::lock_guard lock(mutex_);
    if (lines_.empty()) return false;
    line = lines_.front();
    lines_.pop();
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    return true;
  }

 private:
  std::mutex mutex_;
  std::queue<std::string> lines_;
};
}  // namespace

int main() {
  SetConsoleOutputCP(CP_UTF8);
  const fs::path file = OwnFolder() / "settings.xml";
  if (!fs::exists(file)) {
    std::ofstream(file, std::ios::binary) << remuda::DefaultSettings();
    std::cout << "Made a new settings.xml.\n";
  }
  std::ifstream stream(file, std::ios::binary);
  const std::string xml((std::istreambuf_iterator<char>(stream)), {});
  std::string error;
  const remuda::Settings settings = remuda::ParseSettings(xml, error);
  if (error.empty() && !remuda::net::StartNetwork(&error)) error = "The network did not start: " + error;
  if (!error.empty()) {
    std::cout << error << '\n';
    return 1;
  }

  using Clock = std::chrono::steady_clock;
  const auto begin = Clock::now();
  const auto now = [&] { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - begin); };
  remuda::net::Listener* network = nullptr;
  remuda::Server server(settings.server, {[&](auto id, const auto& bytes) { network->Send(id, bytes); }, [&](auto id) { network->Close(id); },
                                          [](std::string_view line) { std::cout << line << std::endl; }});
  remuda::net::Listener listener(settings.port, settings.server.slots + 64u,
                                 {[&](auto id) { server.OnConnect(id, now()); }, [&](auto id, const auto& bytes) { server.OnMessage(id, bytes); },
                                  [&](auto id) { server.OnDisconnect(id); }});
  network = &listener;
  if (!listener.Ok()) {
    std::cout << "The server cannot use port " << settings.port << ". Another program can use it already.\n";
    return 1;
  }
  SetConsoleCtrlHandler(OnConsoleClose, TRUE);
  std::cout << settings.server.name << " runs on port " << settings.port << ". Commands: status, stop" << std::endl;

  static Commands commands;  // its thread can outlive this function
  while (!g_stop) {
    listener.Poll();
    server.OnTick(now());
    for (std::string line; commands.Next(line);) {
      if (line == "status") {
        std::cout << server.Status() << std::flush;
      } else if (line == "stop") {
        g_stop = true;
      } else if (!line.empty()) {
        std::cout << "Unknown command. Commands: status, stop" << std::endl;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  std::cout << "The server stops." << std::endl;
  for (const auto id : server.Connections()) listener.Close(id);
  std::this_thread::sleep_for(std::chrono::milliseconds(500));  // the goodbye goes out
  std::cout.flush();
  ExitProcess(0);  // the command thread still waits for the console
}
