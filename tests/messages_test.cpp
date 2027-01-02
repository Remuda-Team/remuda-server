#include "remuda_net/messages.h"

#include <doctest/doctest.h>

#include <limits>
#include <random>

using namespace remuda::net;

namespace {
const Message kAll[] = {Query{},
                        Info{.players = 3, .slots = 16, .name = "Armadillo \xC3\xA9"},
                        Hello{.player_name = "John"},
                        Welcome{.player = 7, .session = 70'000, .spawn = {-2170.5f, 16.0f, 2600.25f, 90.0f}},
                        Refused{Reason::NameInUse},
                        State{PlayerState::InWorld}};
}

TEST_CASE("each message comes back as it was") {
  for (const Message& message : kAll) {
    CAPTURE(message.index());
    const auto bytes = Encode(message);
    REQUIRE(!bytes.empty());
    CHECK(bytes.size() <= kMaxMessage);
    const auto back = Decode(bytes);
    REQUIRE(back.has_value());
    CHECK((*back == message));
  }
}

TEST_CASE("a message with a wrong length is refused") {
  for (const Message& message : kAll) {
    CAPTURE(message.index());
    auto bytes = Encode(message);
    for (std::size_t length = 0; length < bytes.size(); ++length) CHECK_FALSE(Decode(std::span(bytes).first(length)).has_value());
    bytes.push_back(0);
    CHECK_FALSE(Decode(bytes).has_value());
  }
}

TEST_CASE("the numbers have the same order on each computer") {
  const auto bytes = Encode(Info{.version = 1, .players = 0x0102, .slots = 0x0304, .name = "A"});
  CHECK((bytes == std::vector<std::uint8_t>{2, 1, 0, 2, 1, 4, 3, 1, 'A'}));
}

TEST_CASE("names have limits") {
  CHECK(ValidName("J", 32));
  CHECK(ValidName(std::string(32, 'a'), 32));
  CHECK(ValidName("J\xC3\xBCrgen <b>", 32));  // the page that shows a name must protect itself from HTML
  for (const std::string& bad : {std::string(), std::string(33, 'a'), std::string("a\nb"), std::string("a\0b", 3), std::string("a\x7F"), std::string(" a"),
                                 std::string("a "), std::string("\xC3"), std::string("\xC0\x80"), std::string("\xED\xA0\x80"), std::string("\xF4\x90\x80\x80"),
                                 std::string("\xC2\x85"), std::string("\xE2\x80\xAE" "abc")}) {
    CAPTURE(bad.size());
    CHECK_FALSE(ValidName(bad, 32));
    CHECK(Encode(Hello{.player_name = bad}).empty());
  }
}

TEST_CASE("values outside their range are refused") {
  CHECK_FALSE(Decode(std::vector<std::uint8_t>{5, 0}).has_value());
  CHECK_FALSE(Decode(std::vector<std::uint8_t>{5, 4}).has_value());
  CHECK_FALSE(Decode(std::vector<std::uint8_t>{6, 3}).has_value());
  CHECK_FALSE(Decode(std::vector<std::uint8_t>{0}).has_value());
  CHECK_FALSE(Decode(std::vector<std::uint8_t>{7, 1}).has_value());
  for (const float bad : {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN(), 1e9f}) {
    CHECK(Encode(Welcome{.player = 1, .session = 1, .spawn = {0, bad, 0, 0}}).empty());
  }
}

TEST_CASE("another version gives its version, also when its message is different") {
  const auto hello = Decode(std::vector<std::uint8_t>{3, 9, 0, 1, 2, 3, 4, 5});
  REQUIRE(hello.has_value());
  CHECK((*hello == Message(Hello{.version = 9})));
  const auto info = Decode(std::vector<std::uint8_t>{2, 9, 0});
  REQUIRE(info.has_value());
  CHECK((*info == Message(Info{.version = 9})));
}

TEST_CASE("random bytes never crash, and each accepted message is valid") {
  std::mt19937 random(1);
  for (int i = 0; i < 200'000; ++i) {
    std::vector<std::uint8_t> bytes(random() % 24);
    for (auto& byte : bytes) byte = static_cast<std::uint8_t>(random());
    if (!bytes.empty()) bytes[0] %= 8;
    if (bytes.size() > 2 && i % 2) bytes[1] = 1, bytes[2] = 0;
    const auto message = Decode(bytes);
    if (!message) continue;
    const auto* hello = std::get_if<Hello>(&*message);
    const auto* info = std::get_if<Info>(&*message);
    const auto* query = std::get_if<Query>(&*message);
    const bool other = (hello && hello->version != kVersion) || (info && info->version != kVersion) || (query && query->version != kVersion);
    if (!other) CHECK(Encode(*message) == bytes);
  }
}
