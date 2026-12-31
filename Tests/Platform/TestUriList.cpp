#include "Platform/UriList.h"

#include <doctest/doctest.h>

using namespace Glassier::Platform;

TEST_CASE("UriList: paths come back as they were, whatever is in their names") {
    const std::vector<std::string> paths = {"/home/a b/50% done#1?.txt", "/tmp/\xC3\xA9t\xC3\xA9", "/tmp/line\nbreak"};
    CHECK(UriListOf(paths) == "file:///home/a%20b/50%25%20done%231%3F.txt\r\nfile:///tmp/%C3%A9t%C3%A9\r\nfile:///tmp/line%0Abreak\r\n");
    CHECK(PathsOfUriList(UriListOf(paths)) == paths);
}

TEST_CASE("UriList: comments, other addresses and a missing last line's end are read past") {
    CHECK(PathsOfUriList("#from here\r\nhttps://example.com/x\r\nfile://host/tmp/a\nfile:///tmp/b%2") == std::vector<std::string>{"/tmp/a", "/tmp/b%2"});
    CHECK(PathsOfUriList("").empty());
    CHECK(PathOfUri("file://host").empty());
}
