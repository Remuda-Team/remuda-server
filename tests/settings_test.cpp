#include "settings.h"

#include <doctest/doctest.h>

using namespace remuda;

TEST_CASE("the new settings file is correct") {
  std::string error;
  const Settings settings = ParseSettings(DefaultSettings(), error);
  CHECK(error == "");
  CHECK(settings.server.name == "Remuda Server");
  CHECK(settings.port == 30120);
  CHECK(settings.server.slots == 16);
  CHECK((settings.server.spawn == net::Place{-2147.0f, 16.8f, 2603.4f, 0.0f}));
}

TEST_CASE("a wrong value stops the server with the name of the value") {
  const std::pair<const char*, const char*> cases[] = {
      {"<settings><port>0</port></settings>", "<port>"},       {"<settings><port>70000</port></settings>", "<port>"},
      {"<settings><slots>17</slots></settings>", "<slots>"},   {"<settings><slots>16 players</slots></settings>", "<slots>"},
      {"<settings><name></name></settings>", "<name>"},        {"<settings><spawn x='1' y='2' z='3'/></settings>", "heading"},
      {"<settings><spawn x='nan' y='2' z='3' heading='0'/></settings>", "\"x\""},
      {"<settings><slot>3</slot></settings>", "<slot>"},       {"<other/>", "<settings>"},
      {"<settings>", "not valid XML"}};
  for (const auto& [xml, text] : cases) {
    CAPTURE(xml);
    std::string error;
    ParseSettings(xml, error);
    CHECK(error.find(text) != std::string::npos);
  }
}
