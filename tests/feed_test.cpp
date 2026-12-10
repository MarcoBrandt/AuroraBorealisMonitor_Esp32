#include "../Esp32_Aurora/AuroraFeed.h"

#include <cassert>
#include <fstream>
#include <iostream>
#include <string>

constexpr int64_t Now = 1796909400; // 2026-12-10 13:30:00 UTC

bool parse(const std::string& payload, int64_t now, aurora::Reading& out) {
  aurora::Feed feed(now);
  for (unsigned char c : payload) if (!feed.push(c)) return false;
  return feed.result(out);
}

int main(int argc, char** argv) {
  assert(aurora::utcTimestamp("2026-12-10T13:30:00") == Now);
  assert(aurora::utcTimestamp("2024-02-29T00:00:00Z") == 1709164800);
  assert(!aurora::utcTimestamp("2026-02-29T00:00:00"));
  assert(!aurora::utcTimestamp("2026-12-10T25:30:00"));
  assert(!aurora::utcTimestamp("2026-12-10T13:30:00+02:00"));

  const std::string latest = R"({"time_tag":"2026-12-10T13:29:00","estimated_kp":5.67,"kp":"6M","extra":"}]\\\"{"})";
  const std::string earlier = R"({"time_tag":"2026-12-10T13:20:00","estimated_kp":2,"kp":"2Z"})";
  const std::string future = R"({"time_tag":"2026-12-10T13:40:00","estimated_kp":9})";
  aurora::Reading reading;
  assert(parse(" [" + latest + ",\n" + earlier + "," + future + "]\n", Now, reading));
  assert(reading.utc == Now - 60 && reading.kp > 5.66f && reading.kp < 5.68f);
  assert(aurora::fresh(reading, reading.utc + aurora::MaxAgeSeconds));
  assert(!aurora::fresh(reading, reading.utc + aurora::MaxAgeSeconds + 1));
  assert(!parse("[" + latest + "]", Now + 30 * 60, reading));
  assert(!parse("[" + latest, Now, reading));
  assert(!parse("[" + latest + ",]", Now, reading));
  assert(!parse("[" + latest + "]junk", Now, reading));
  assert(!parse("[]", Now, reading));
  assert(!parse("<html>500 error</html>", Now, reading));
  assert(!parse(std::string(aurora::MaxFeedBytes, ' ') + "[" + latest + "]", Now, reading));
  assert(!parse("[{\"large\":\"" + std::string(400, 'a') + "\"}," + latest + "]", Now, reading));

  const std::string prefix = R"([{"time_tag":"2026-12-10T13:29:00","estimated_kp":)";
  for (const auto* invalid : {"true", "null", "-1", "9.1", "\"5\""}) {
    assert(!parse(prefix + invalid + "}]", Now, reading));
  }
  assert(!parse(R"([{"time_tag":"2026-12-10T13:29:00","kp":"5Z"}])", Now, reading));
  assert(parse(prefix + "0}]", Now, reading) && reading.kp == 0);

  if (argc == 3) {
    std::ifstream feed(argv[1]);
    assert(feed);
    const std::string payload((std::istreambuf_iterator<char>(feed)), {});
    assert(parse(payload, std::stoll(argv[2]), reading));
    std::cout << "Live NOAA payload: latest UTC epoch " << reading.utc << "; Kp " << reading.kp << '\n';
  }
  std::cout << "Feed tests passed\n";
}
