#include <catch2/catch_test_macros.hpp>

import std;
import airship.core;

using airship::core::Values;

TEST_CASE("Values are written one to a line, in the order they were set", "[core][values]") {
  Values values;
  values.comment("Where the camera was.");
  values.set_text("title", "  The shadow under the gondola ");
  values.set_numbers("camera.position", std::array{1.5F, 2.0F, -3.0F});
  values.set_flag("display.smooth_edges", true);
  values.set_count("display.spots", 8);
  // Set again: the new value, in the old place.
  values.set_flag("display.smooth_edges", false);

  CHECK(values.to_text() == "# Where the camera was.\n"
                            "title = The shadow under the gondola\n"
                            "camera.position = 1.5 2 -3\n"
                            "display.smooth_edges = no\n"
                            "display.spots = 8\n");
}

TEST_CASE("Values come back from their text as they went in", "[core][values]") {
  // Numbers that have no short decimal form, and the awkward ones.
  const std::array numbers{0.1F,
                           1.0F / 3.0F,
                           -0.0F,
                           5.802e-3F,
                           std::numeric_limits<float>::max(),
                           std::numeric_limits<float>::denorm_min(),
                           std::numbers::pi_v<float>};
  Values written;
  written.set_numbers("numbers", numbers);
  written.set_text("words", "one line\nand another, with a \\ and a = and a # in it");
  written.set_flag("on", true);
  written.set_count("most", std::numeric_limits<std::uint32_t>::max());

  Values read = Values::from_text(written.to_text());
  std::array<float, 7> numbers_back{};
  REQUIRE(read.numbers("numbers", numbers_back));
  for (std::size_t i = 0; i < numbers.size(); ++i) {
    // The same bits, which == would not show for the two zeros.
    CHECK(std::bit_cast<std::uint32_t>(numbers_back.at(i)) ==
          std::bit_cast<std::uint32_t>(numbers.at(i)));
  }
  std::string words;
  REQUIRE(read.text("words", words));
  CHECK(words == "one line\nand another, with a \\ and a = and a # in it");
  bool on = false;
  REQUIRE(read.flag("on", on));
  CHECK(on);
  std::uint32_t most = 0;
  REQUIRE(read.count("most", most));
  CHECK(most == std::numeric_limits<std::uint32_t>::max());
  CHECK(read.problems().empty());
  CHECK(read.unread().empty());
}

TEST_CASE("A file written by hand is read, whatever its spacing and line ends", "[core][values]") {
  Values values = Values::from_text("# A note.\r\n"
                                    "\r\n"
                                    "  title=Fuzz   \r\n"
                                    "\tsun.towards =  0.25\t0.5   -1  \r\n"
                                    "empty =\n"
                                    "last = no");
  std::string title;
  CHECK(values.text("title", title));
  CHECK(title == "Fuzz");
  std::array<float, 3> towards{};
  CHECK(values.numbers("sun.towards", towards));
  CHECK(towards == std::array{0.25F, 0.5F, -1.0F});
  std::string empty = "not yet";
  CHECK(values.text("empty", empty));
  CHECK(empty.empty());
  bool last = true;
  CHECK(values.flag("last", last));
  CHECK_FALSE(last);
  CHECK(values.problems().empty());
  // Written again, the lines are tidied and each value is as it was found.
  CHECK(values.to_text() == "# A note.\n"
                            "title = Fuzz\n"
                            "sun.towards = 0.25\t0.5   -1\n"
                            "empty = \n"
                            "last = no\n");
}

TEST_CASE("A name that is not there leaves what was to be filled as it was", "[core][values]") {
  Values values = Values::from_text("here = 1\n");
  std::string text = "as it was";
  bool flag = true;
  std::uint32_t count = 7;
  std::array numbers{1.0F, 2.0F};
  CHECK_FALSE(values.text("gone", text));
  CHECK_FALSE(values.flag("gone", flag));
  CHECK_FALSE(values.count("gone", count));
  CHECK_FALSE(values.numbers("gone", numbers));
  CHECK(text == "as it was");
  CHECK(flag);
  CHECK(count == 7);
  CHECK(numbers == std::array{1.0F, 2.0F});
  // Not there is not a problem: a file need not say everything.
  CHECK(values.problems().empty());
}

TEST_CASE("A value of the wrong kind is a problem, and changes nothing", "[core][values]") {
  Values values = Values::from_text("flag = maybe\n"
                                    "count = -3\n"
                                    "count.decimal = 2.5\n"
                                    "numbers.few = 1 2\n"
                                    "numbers.many = 1 2 3 4\n"
                                    "numbers.word = 1 two 3\n"
                                    "numbers.tail = 1 2 3x\n");
  bool flag = true;
  std::uint32_t count = 7;
  std::array numbers{9.0F, 8.0F, 7.0F};
  CHECK_FALSE(values.flag("flag", flag));
  CHECK_FALSE(values.count("count", count));
  CHECK_FALSE(values.count("count.decimal", count));
  CHECK_FALSE(values.numbers("numbers.few", numbers));
  CHECK_FALSE(values.numbers("numbers.many", numbers));
  CHECK_FALSE(values.numbers("numbers.word", numbers));
  CHECK_FALSE(values.numbers("numbers.tail", numbers));
  CHECK(flag);
  CHECK(count == 7);
  CHECK(numbers == std::array{9.0F, 8.0F, 7.0F});
  REQUIRE(values.problems().size() == 7);
  CHECK(values.problems()[0] == "'flag' is 'maybe', not yes or no");
  CHECK(values.problems()[3] == "'numbers.few' has 2 number(s) where 3 belong: 1 2");
  CHECK(values.problems()[5] == "'numbers.word' has 'two' in it, which is not a number");
}

TEST_CASE("Lines that are not values, and names given twice, are problems", "[core][values]") {
  Values values = Values::from_text("just some words\n"
                                    "two words = 1\n"
                                    " = 3\n"
                                    "name = first\n"
                                    "name = second\n");
  REQUIRE(values.problems().size() == 4);
  CHECK(values.problems()[0] == "line 1 is not 'name = value': just some words");
  CHECK(values.problems()[3] == "line 5 gives 'name' a second time; the first is kept");
  std::string name;
  CHECK(values.text("name", name));
  CHECK(name == "first");
}

TEST_CASE("The names nothing asked for can be listed", "[core][values]") {
  Values values = Values::from_text("# A comment is not a name.\n"
                                    "known = yes\n"
                                    "from.a.later.version = 4\n"
                                    "misspelt = 1\n");
  bool known = false;
  CHECK(values.flag("known", known));
  CHECK(values.unread() == std::vector<std::string>{"from.a.later.version", "misspelt"});
}

TEST_CASE("A name that could not be read back is refused", "[core][values]") {
  Values values;
  CHECK_THROWS_AS(values.set_flag("", true), std::invalid_argument);
  CHECK_THROWS_AS(values.set_flag("two words", true), std::invalid_argument);
  CHECK_THROWS_AS(values.set_flag("a=b", true), std::invalid_argument);
  CHECK_THROWS_AS(values.set_flag("#hidden", true), std::invalid_argument);
  CHECK(values.to_text().empty());
}
