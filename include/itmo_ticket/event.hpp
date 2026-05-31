#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace itmo_ticket {

struct Seat {
    std::string id;
    std::string zone;
    double      price{};
    int         row{};
    int         number{};
};

struct Event {
    std::string       id;
    std::string       title;
    std::string       venue;
    std::int64_t      starts_at{};
    std::vector<Seat> seats;
};

}  // namespace itmo_ticket
