#include <avnd/common/parse_number.hpp>

#include <cstdint>
#include <cstdio>
#include <string_view>

template <typename T>
bool check_range_errors()
{
  for(std::string_view s : {"1e999", "1e-999", "-1e999ms", "-1e-999ms"})
  {
    T value = 2.5;
    const auto r = halp::from_chars(s.data(), s.data() + s.size(), value);
    const auto consumed = s.ends_with("ms") ? s.size() - 2 : s.size();
    if(r.ec != std::errc::result_out_of_range || r.ptr != s.data() + consumed || value != 2.5)
    {
      std::fprintf(stderr, "%zu-bit parse of %s: ec=%d, consumed=%td, value=%g\n",
                   sizeof(T) * 8, s.data(), int(r.ec), r.ptr - s.data(), double(value));
      return false;
    }
  }
  return true;
}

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
  if(!check_range_errors<float>() || !check_range_errors<double>())
    return 1;
}
