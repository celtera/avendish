#include <avnd/common/parse_number.hpp>

#include <cstdint>

int main()
{
  int i{};
  if(!avnd::parse_number_prefix("120.75bpm", i) || i != 120)
    return 1;
  for(auto s : {"", "nan", "inf", "-inf", "1e30", "-1e30"})
    if(avnd::parse_number_prefix(s, i) || i != 120)
      return 1;
  std::uint64_t u{};
  if(avnd::parse_number_prefix("18446744073709551616", u))
    return 1;
  double d{};
  if(!avnd::parse_number_prefix(".25e+1ms", d) || d != 2.5)
    return 1;
  for(std::string_view s : {"1e999", "1e-999"})
  {
    const auto r = halp::from_chars(s.data(), s.data() + s.size(), d);
    if(r.ec != std::errc::result_out_of_range || r.ptr != s.data() + s.size() || d != 2.5)
      return 1;
  }
}
