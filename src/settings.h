#pragma once

#include <filesystem>
#include <string>

#include "server.h"

namespace remuda {

struct Settings {
  ServerSettings server;
  std::uint16_t port = 30120;
};

// Reads settings.xml. On a problem, `error` says which value is wrong, and the result has no meaning.
Settings ParseSettings(const std::string& xml, std::string& error);

// The text of a new settings.xml.
std::string DefaultSettings();

}  // namespace remuda
