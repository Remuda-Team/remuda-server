#include "settings.h"

#include <pugixml.hpp>

#include <charconv>
#include <cmath>
#include <cstring>
#include <format>

namespace remuda {
namespace {
// Reads the full text as a number. "16 players" is not a number.
template <typename T>
bool ReadNumber(const char* text, T& out) {
  const char* end = text + std::strlen(text);
  const auto result = std::from_chars(text, end, out);
  return text != end && result.ec == std::errc() && result.ptr == end;
}
}  // namespace

std::string DefaultSettings() {
  return R"(<!-- The settings of this Remuda Server. Restart the server after a change. -->
<settings>
  <name>Remuda Server</name>
  <port>30120</port>
  <slots>16</slots>
  <!-- Where new players stand. The standard place is the street in Armadillo. -->
  <spawn x="-2147.0" y="16.8" z="2603.4" heading="0" />
</settings>
)";
}

Settings ParseSettings(const std::string& xml, std::string& error) {
  Settings settings;
  settings.server.spawn = {-2147.0f, 16.8f, 2603.4f, 0.0f};
  error.clear();
  pugi::xml_document document;
  const auto result = document.load_buffer(xml.data(), xml.size(), pugi::parse_default | pugi::parse_trim_pcdata);
  if (!result) {
    error = std::format("settings.xml is not valid XML: {}", result.description());
    return settings;
  }
  const pugi::xml_node root = document.child("settings");
  if (!root) {
    error = "settings.xml needs the element <settings>.";
    return settings;
  }
  for (const pugi::xml_node node : root.children()) {
    const std::string key = node.name();
    const char* text = node.child_value();
    if (key == "name") {
      settings.server.name = text;
      if (!net::ValidName(settings.server.name, net::kMaxServerName)) error = "<name> must have 1 to 64 bytes of normal text.";
    } else if (key == "port") {
      if (!ReadNumber(text, settings.port) || settings.port == 0) error = "<port> must be a number from 1 to 65535.";
    } else if (key == "slots") {
      // One session of the game has 16 places, and this version has one session.
      if (!ReadNumber(text, settings.server.slots) || settings.server.slots < 1 || settings.server.slots > 16) error = "<slots> must be a number from 1 to 16.";
    } else if (key == "spawn") {
      net::Place& spawn = settings.server.spawn;
      const std::pair<const char*, float*> values[] = {{"x", &spawn.x}, {"y", &spawn.y}, {"z", &spawn.z}, {"heading", &spawn.heading}};
      for (const auto& [name, value] : values) {
        if (!ReadNumber(node.attribute(name).value(), *value) || !std::isfinite(*value) || std::abs(*value) > 100'000) {
          error = std::format("<spawn> needs a correct number for \"{}\".", name);
        }
      }
    } else {
      error = std::format("settings.xml has an unknown element <{}>.", key);
    }
    if (!error.empty()) break;
  }
  return settings;
}

}  // namespace remuda
